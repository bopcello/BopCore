#pragma once
#include "../core/mcu_engine.h"
#include <atomic>
#include <mutex>
#include <string>
#include <vector>

namespace bopcore {

enum class WaveMode {
    Manual = 0,
    Sine = 1,
    Triangle = 2,
    Square = 3,
    Noise = 4
};

struct SensorSnapshot {
    double tempC = 24.5;
    double humidityPct = 52.0;
    uint32_t irProximity = 180;
    uint32_t irNecCode = 0x00FF6897;
    uint32_t tofDistanceMm = 420;
    int32_t imuX = 0;
    int32_t imuY = 0;
    int32_t imuZ = 1000;
    uint32_t lightLux = 350;
    uint32_t pressureHpa = 1013;
    uint32_t potMv = 1650;

    WaveMode waveMode = WaveMode::Manual;
    bool micEnabled = false;
    bool dacSpeakerEnabled = false;
    bool cameraEnabled = false;
    bool wifiAllowedInternet = false;
    bool wifiConnected = false;
    bool bleLoopback = true;

    uint32_t micAdc = 0;
    uint32_t dacOut = 0;
    uint32_t camLuma = 128;
    uint32_t keyMask = 0;
};

class BridgeManager : public IBridgeBus {
public:
    BridgeManager();
    ~BridgeManager() override;

    // Periodic tick (updates waveform generators, keyboard state, audio buffer)
    void tick(double dtSeconds);

    SensorSnapshot snapshot() const;
    void setManualValues(const SensorSnapshot& s);
    void setWaveMode(WaveMode mode);
    void triggerIrRemoteButton(uint32_t necCode);

    // Host hardware toggles & actions
    std::string setMicEnabled(bool enable);
    std::string setDacSpeakerEnabled(bool enable);
    std::string probeCamera();
    std::string probeWifi(const std::string& host, uint16_t port);
    std::string scanBluetooth();

    // IBridgeBus implementation
    int32_t readTempDeciC() const override;
    int32_t readHumidityDeciPct() const override;
    uint32_t readIrProximity() const override;
    uint32_t readIrNecCode() const override;
    uint32_t readTofDistanceMm() const override;
    int32_t readImuAccelMilliG(int axis) const override;
    uint32_t readLightLux() const override;
    uint32_t readPressureHpa() const override;
    uint32_t readPotMv() const override;

    uint32_t readMicAdcSample() const override;
    void writeDacSample(uint32_t sample12bit) override;
    uint32_t readCameraLuma() const override;
    uint32_t readKeyboardMask() const override;
    uint32_t readWifiStatus() const override;
    uint32_t readBleStatus() const override;

    uint32_t readBridgeReg(uint32_t offset) const override;
    void writeBridgeReg(uint32_t offset, uint32_t value) override;

private:
    mutable std::mutex mtx_;
    SensorSnapshot snap_;
    double phase_ = 0.0;
    void* hWaveIn_ = nullptr;
    void* hWaveOut_ = nullptr;
    std::vector<int16_t> dacRing_;

    void stopAudioCapture();
    void stopAudioPlayback();
    void flushDacAudio();
};

} // namespace bopcore

