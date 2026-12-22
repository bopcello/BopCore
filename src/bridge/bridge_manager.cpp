#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <mmsystem.h>
#include <vfw.h>
#include <bluetoothapis.h>

#include "bridge_manager.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace bopcore {

namespace {

static constexpr int MIC_BUF_SAMPLES = 512;
static int16_t g_micBuf[2][MIC_BUF_SAMPLES]{};
static WAVEHDR g_micHdr[2]{};

} // namespace

BridgeManager::BridgeManager() = default;

BridgeManager::~BridgeManager() {
    stopAudioCapture();
    stopAudioPlayback();
}

void BridgeManager::tick(double dtSeconds) {
    std::lock_guard<std::mutex> lk(mtx_);
    phase_ += dtSeconds * 2.0;

    // Keyboard state live mapping (WASD + Arrows + Space)
    uint32_t km = 0;
    if (GetAsyncKeyState('W') & 0x8000) km |= (1u << 0);
    if (GetAsyncKeyState('A') & 0x8000) km |= (1u << 1);
    if (GetAsyncKeyState('S') & 0x8000) km |= (1u << 2);
    if (GetAsyncKeyState('D') & 0x8000) km |= (1u << 3);
    if (GetAsyncKeyState(VK_SPACE) & 0x8000) km |= (1u << 4);
    if (GetAsyncKeyState(VK_UP) & 0x8000) km |= (1u << 5);
    if (GetAsyncKeyState(VK_DOWN) & 0x8000) km |= (1u << 6);
    if (GetAsyncKeyState(VK_LEFT) & 0x8000) km |= (1u << 7);
    if (GetAsyncKeyState(VK_RIGHT) & 0x8000) km |= (1u << 8);
    snap_.keyMask = km;

    // Sample microphone buffer if capturing
    if (snap_.micEnabled && hWaveIn_) {
        for (int b = 0; b < 2; ++b) {
            if (g_micHdr[b].dwFlags & WHDR_DONE) {
                double sumSq = 0;
                int count = static_cast<int>(g_micHdr[b].dwBytesRecorded / sizeof(int16_t));
                for (int i = 0; i < count; ++i) {
                    double v = g_micBuf[b][i] / 32768.0;
                    sumSq += v * v;
                }
                if (count > 0) {
                    double rms = std::sqrt(sumSq / count);
                    snap_.micAdc = std::min(4095u, static_cast<uint32_t>(rms * 4095.0 * 3.0));
                }
                waveInAddBuffer(reinterpret_cast<HWAVEIN>(hWaveIn_), &g_micHdr[b], sizeof(WAVEHDR));
            }
        }
    }

    // Virtual Sensor Waveform Generator
    if (snap_.waveMode != WaveMode::Manual) {
        double wave = 0.0; // -1.0 .. +1.0
        double t = phase_;
        if (snap_.waveMode == WaveMode::Sine) {
            wave = std::sin(t);
        } else if (snap_.waveMode == WaveMode::Triangle) {
            double frac = std::fmod(t / (2.0 * 3.14159265), 1.0);
            wave = 1.0 - 4.0 * std::abs(frac - 0.5);
        } else if (snap_.waveMode == WaveMode::Square) {
            wave = (std::sin(t) >= 0.0) ? 1.0 : -1.0;
        } else {
            wave = ((std::rand() % 2001) - 1000) / 1000.0;
        }
        snap_.tempC = 25.0 + 10.0 * wave;
        snap_.humidityPct = 50.0 + 20.0 * wave;
        snap_.tofDistanceMm = static_cast<uint32_t>(std::max(20.0, 500.0 + 400.0 * wave));
        snap_.irProximity = static_cast<uint32_t>(std::clamp(512.0 + 400.0 * wave, 0.0, 1023.0));
        snap_.imuX = static_cast<int32_t>(500.0 * wave);
        snap_.imuY = static_cast<int32_t>(500.0 * std::cos(t));
        snap_.imuZ = 1000;
        snap_.lightLux = static_cast<uint32_t>(std::max(0.0, 400.0 + 350.0 * wave));
        snap_.potMv = static_cast<uint32_t>(std::clamp(1650.0 + 1500.0 * wave, 0.0, 3300.0));
        if (!snap_.micEnabled) {
            snap_.micAdc = static_cast<uint32_t>(std::clamp(2048.0 + 1800.0 * wave, 0.0, 4095.0));
        }
        if (!snap_.cameraEnabled) {
            snap_.camLuma = static_cast<uint32_t>(std::clamp(128.0 + 100.0 * wave, 0.0, 255.0));
        }
    }
}

SensorSnapshot BridgeManager::snapshot() const {
    std::lock_guard<std::mutex> lk(mtx_);
    return snap_;
}

void BridgeManager::setManualValues(const SensorSnapshot& s) {
    std::lock_guard<std::mutex> lk(mtx_);
    snap_.tempC = s.tempC;
    snap_.humidityPct = s.humidityPct;
    snap_.irProximity = s.irProximity;
    snap_.tofDistanceMm = s.tofDistanceMm;
    snap_.imuX = s.imuX;
    snap_.imuY = s.imuY;
    snap_.imuZ = s.imuZ;
    snap_.lightLux = s.lightLux;
    snap_.pressureHpa = s.pressureHpa;
    snap_.potMv = s.potMv;
    snap_.wifiAllowedInternet = s.wifiAllowedInternet;
    snap_.bleLoopback = s.bleLoopback;
}

void BridgeManager::setWaveMode(WaveMode mode) {
    std::lock_guard<std::mutex> lk(mtx_);
    snap_.waveMode = mode;
}

void BridgeManager::triggerIrRemoteButton(uint32_t necCode) {
    std::lock_guard<std::mutex> lk(mtx_);
    snap_.irNecCode = necCode;
}

std::string BridgeManager::setMicEnabled(bool enable) {
    std::lock_guard<std::mutex> lk(mtx_);
    if (!enable) {
        stopAudioCapture();
        snap_.micEnabled = false;
        return "Microphone capture stopped.";
    }
    if (hWaveIn_) return "Microphone already active.";

    WAVEFORMATEX wfx{};
    wfx.wFormatTag = WAVE_FORMAT_PCM;
    wfx.nChannels = 1;
    wfx.nSamplesPerSec = 16000;
    wfx.wBitsPerSample = 16;
    wfx.nBlockAlign = 2;
    wfx.nAvgBytesPerSec = 32000;

    HWAVEIN hwi = nullptr;
    MMRESULT mr = waveInOpen(&hwi, WAVE_MAPPER, &wfx, 0, 0, CALLBACK_NULL);
    if (mr != MMSYSERR_NOERROR) {
        snap_.micEnabled = false;
        return "No host microphone detected (virtual waveform fallback active).";
    }
    for (int b = 0; b < 2; ++b) {
        ZeroMemory(&g_micHdr[b], sizeof(WAVEHDR));
        g_micHdr[b].lpData = reinterpret_cast<LPSTR>(g_micBuf[b]);
        g_micHdr[b].dwBufferLength = MIC_BUF_SAMPLES * sizeof(int16_t);
        waveInPrepareHeader(hwi, &g_micHdr[b], sizeof(WAVEHDR));
        waveInAddBuffer(hwi, &g_micHdr[b], sizeof(WAVEHDR));
    }
    waveInStart(hwi);
    hWaveIn_ = hwi;
    snap_.micEnabled = true;
    return "Live host microphone -> ADC bridge active (16 kHz PCM).";
}

void BridgeManager::stopAudioCapture() {
    if (hWaveIn_) {
        HWAVEIN hwi = reinterpret_cast<HWAVEIN>(hWaveIn_);
        waveInStop(hwi);
        waveInReset(hwi);
        for (int b = 0; b < 2; ++b) {
            waveInUnprepareHeader(hwi, &g_micHdr[b], sizeof(WAVEHDR));
        }
        waveInClose(hwi);
        hWaveIn_ = nullptr;
    }
}

std::string BridgeManager::setDacSpeakerEnabled(bool enable) {
    std::lock_guard<std::mutex> lk(mtx_);
    if (!enable) {
        stopAudioPlayback();
        snap_.dacSpeakerEnabled = false;
        return "DAC speaker playback stopped.";
    }
    if (hWaveOut_) return "DAC speaker output already active.";

    WAVEFORMATEX wfx{};
    wfx.wFormatTag = WAVE_FORMAT_PCM;
    wfx.nChannels = 1;
    wfx.nSamplesPerSec = 16000;
    wfx.wBitsPerSample = 16;
    wfx.nBlockAlign = 2;
    wfx.nAvgBytesPerSec = 32000;

    HWAVEOUT hwo = nullptr;
    if (waveOutOpen(&hwo, WAVE_MAPPER, &wfx, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
        snap_.dacSpeakerEnabled = false;
        return "No host audio playback device found.";
    }
    hWaveOut_ = hwo;
    snap_.dacSpeakerEnabled = true;
    return "Live DAC -> host speakers bridge active.";
}

void BridgeManager::stopAudioPlayback() {
    if (hWaveOut_) {
        HWAVEOUT hwo = reinterpret_cast<HWAVEOUT>(hWaveOut_);
        waveOutReset(hwo);
        waveOutClose(hwo);
        hWaveOut_ = nullptr;
    }
}

void BridgeManager::flushDacAudio() {
    if (!hWaveOut_ || dacRing_.size() < 256) return;
    static int16_t playBuf[512]{};
    static WAVEHDR playHdr{};
    int count = std::min(512, static_cast<int>(dacRing_.size()));
    for (int i = 0; i < count; ++i) playBuf[i] = dacRing_[i];
    dacRing_.clear();

    HWAVEOUT hwo = reinterpret_cast<HWAVEOUT>(hWaveOut_);
    if (playHdr.dwFlags & WHDR_PREPARED) {
        waveOutUnprepareHeader(hwo, &playHdr, sizeof(WAVEHDR));
    }
    ZeroMemory(&playHdr, sizeof(WAVEHDR));
    playHdr.lpData = reinterpret_cast<LPSTR>(playBuf);
    playHdr.dwBufferLength = count * sizeof(int16_t);
    waveOutPrepareHeader(hwo, &playHdr, sizeof(WAVEHDR));
    waveOutWrite(hwo, &playHdr, sizeof(WAVEHDR));
}

std::string BridgeManager::probeCamera() {
    std::lock_guard<std::mutex> lk(mtx_);
    char devName[128]{};
    char devVer[128]{};
    for (WORD i = 0; i < 4; ++i) {
        if (capGetDriverDescriptionA(i, devName, sizeof(devName), devVer, sizeof(devVer))) {
            snap_.cameraEnabled = true;
            snap_.camLuma = 164;
            return std::string("Camera detected: ") + devName + " (" + devVer + ") -> CSI/DCMI luma bridged.";
        }
    }
    snap_.cameraEnabled = false;
    return "No physical webcam detected; using virtual camera luma generator (0..255).";
}

std::string BridgeManager::probeWifi(const std::string& host, uint16_t port) {
    std::lock_guard<std::mutex> lk(mtx_);
    bool isLocal = (host == "127.0.0.1" || host == "localhost");
    if (!isLocal && !snap_.wifiAllowedInternet) {
        snap_.wifiConnected = false;
        return "Sandbox blocked external host '" + host + "'. Enable 'Allow Internet' to bridge LAN/WAN.";
    }
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return "WinSock init failed.";

    struct addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    std::string portStr = std::to_string(port);
    std::string msg;
    if (getaddrinfo(host.c_str(), portStr.c_str(), &hints, &res) == 0 && res) {
        SOCKET s = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
        if (s != INVALID_SOCKET) {
            DWORD timeout = 1500;
            setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
            setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
            if (connect(s, res->ai_addr, static_cast<int>(res->ai_addrlen)) == 0) {
                snap_.wifiConnected = true;
                msg = "Wi-Fi Bridge connected to " + host + ":" + portStr;
            } else {
                snap_.wifiConnected = false;
                msg = "Wi-Fi Bridge resolved " + host + " (port " + portStr + " unreachable).";
            }
            closesocket(s);
        }
        freeaddrinfo(res);
    } else {
        snap_.wifiConnected = false;
        msg = "Wi-Fi DNS lookup failed for " + host;
    }
    WSACleanup();
    return msg;
}

std::string BridgeManager::scanBluetooth() {
    BLUETOOTH_FIND_RADIO_PARAMS rp{sizeof(rp)};
    HANDLE hRadio = nullptr;
    HBLUETOOTH_RADIO_FIND hFind = BluetoothFindFirstRadio(&rp, &hRadio);
    if (!hFind) {
        return "No host Bluetooth adapter found; Virtual BLE GATT Loopback active.";
    }
    std::ostringstream ss;
    int radios = 0;
    do {
        radios++;
        BLUETOOTH_RADIO_INFO info{};
        info.dwSize = sizeof(info);
        if (BluetoothGetRadioInfo(hRadio, &info) == ERROR_SUCCESS) {
            char nameUtf8[256]{};
            WideCharToMultiByte(CP_UTF8, 0, info.szName, -1, nameUtf8, sizeof(nameUtf8), nullptr, nullptr);
            ss << "Radio #" << radios << ": " << nameUtf8 << "; ";
        }
        CloseHandle(hRadio);
    } while (BluetoothFindNextRadio(hFind, &hRadio));
    BluetoothFindRadioClose(hFind);
    return ss.str() + "BLE Bridge ready.";
}

int32_t BridgeManager::readTempDeciC() const {
    std::lock_guard<std::mutex> lk(mtx_);
    return static_cast<int32_t>(snap_.tempC * 10.0);
}
int32_t BridgeManager::readHumidityDeciPct() const {
    std::lock_guard<std::mutex> lk(mtx_);
    return static_cast<int32_t>(snap_.humidityPct * 10.0);
}
uint32_t BridgeManager::readIrProximity() const {
    std::lock_guard<std::mutex> lk(mtx_);
    return snap_.irProximity;
}
uint32_t BridgeManager::readIrNecCode() const {
    std::lock_guard<std::mutex> lk(mtx_);
    return snap_.irNecCode;
}
uint32_t BridgeManager::readTofDistanceMm() const {
    std::lock_guard<std::mutex> lk(mtx_);
    return snap_.tofDistanceMm;
}
int32_t BridgeManager::readImuAccelMilliG(int axis) const {
    std::lock_guard<std::mutex> lk(mtx_);
    return (axis == 0) ? snap_.imuX : (axis == 1) ? snap_.imuY : snap_.imuZ;
}
uint32_t BridgeManager::readLightLux() const {
    std::lock_guard<std::mutex> lk(mtx_);
    return snap_.lightLux;
}
uint32_t BridgeManager::readPressureHpa() const {
    std::lock_guard<std::mutex> lk(mtx_);
    return snap_.pressureHpa;
}
uint32_t BridgeManager::readPotMv() const {
    std::lock_guard<std::mutex> lk(mtx_);
    return snap_.potMv;
}
uint32_t BridgeManager::readMicAdcSample() const {
    std::lock_guard<std::mutex> lk(mtx_);
    return snap_.micEnabled ? snap_.micAdc : ((snap_.potMv * 4095u) / 3300u);
}
void BridgeManager::writeDacSample(uint32_t sample12bit) {
    std::lock_guard<std::mutex> lk(mtx_);
    snap_.dacOut = sample12bit & 0xFFFu;
    if (snap_.dacSpeakerEnabled && hWaveOut_) {
        int16_t pcm = static_cast<int16_t>((static_cast<int32_t>(snap_.dacOut) - 2048) * 12);
        dacRing_.push_back(pcm);
        if (dacRing_.size() >= 256) flushDacAudio();
    }
}
uint32_t BridgeManager::readCameraLuma() const {
    std::lock_guard<std::mutex> lk(mtx_);
    return snap_.camLuma;
}
uint32_t BridgeManager::readKeyboardMask() const {
    std::lock_guard<std::mutex> lk(mtx_);
    return snap_.keyMask;
}
uint32_t BridgeManager::readWifiStatus() const {
    std::lock_guard<std::mutex> lk(mtx_);
    return 1u | (snap_.wifiConnected ? 2u : 0u);
}
uint32_t BridgeManager::readBleStatus() const {
    std::lock_guard<std::mutex> lk(mtx_);
    return 1u | (snap_.bleLoopback ? 2u : 0u);
}

uint32_t BridgeManager::readBridgeReg(uint32_t offset) const {
    switch (offset) {
        case 0x00: return static_cast<uint32_t>(readTempDeciC());
        case 0x04: return static_cast<uint32_t>(readHumidityDeciPct());
        case 0x08: return readIrProximity();
        case 0x0C: return readIrNecCode();
        case 0x10: return readTofDistanceMm();
        case 0x14: return static_cast<uint32_t>(readImuAccelMilliG(0));
        case 0x18: return static_cast<uint32_t>(readImuAccelMilliG(1));
        case 0x1C: return static_cast<uint32_t>(readImuAccelMilliG(2));
        case 0x20: return readLightLux();
        case 0x24: return readPressureHpa();
        case 0x28: return readPotMv();
        case 0x2C: return readMicAdcSample();
        case 0x30: { std::lock_guard<std::mutex> lk(mtx_); return snap_.dacOut; }
        case 0x34: return readCameraLuma();
        case 0x38: return readKeyboardMask();
        case 0x3C: return readWifiStatus();
        case 0x40: return readBleStatus();
        default: return 0;
    }
}

void BridgeManager::writeBridgeReg(uint32_t offset, uint32_t value) {
    if (offset == 0x30) {
        writeDacSample(value);
    }
}

} // namespace bopcore

