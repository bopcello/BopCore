#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>

#include "keyboard_matrix.h"
#include "../core/pin_router.h"

#include <algorithm>
#include <cstdio>
#include <sstream>

namespace bopcore {

namespace {

void CALLBACK midiInProc(HMIDIIN /*hMidiIn*/, UINT wMsg, DWORD_PTR dwInstance,
                         DWORD_PTR dwParam1, DWORD_PTR /*dwParam2*/) {
    if (wMsg == MIM_DATA && dwInstance != 0) {
        auto* self = reinterpret_cast<KeyboardMatrix*>(dwInstance);
        self->onMidiShortMsg(static_cast<unsigned long>(dwParam1));
    }
}

std::vector<std::string> pickGpioNames(const McuDatasheet& ds, int offset, int count) {
    auto gp = ds.gpioPins();
    std::vector<std::string> out;
    out.reserve(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        size_t idx = static_cast<size_t>(offset + i);
        if (idx < gp.size()) out.push_back(gp[idx]->name);
        else out.push_back("GPIO" + std::to_string(offset + i));
    }
    return out;
}

} // namespace

KeyboardMatrix::KeyboardMatrix() {
    cfg_ = createDirectHostPreset("lpc2148");
    pressed_.assign(1, false);
    virtualPressed_.assign(1, false);
}

KeyboardMatrix::~KeyboardMatrix() {
    closeMidiDevice();
}

// Keep legacy symbol name for callers while defaulting to Direct Host Input
ProjectHidMatrix KeyboardMatrix::createDefault4x4Preset(const std::string& mcuId) {
    return createDirectHostPreset(mcuId);
}

ProjectHidMatrix KeyboardMatrix::createDirectHostPreset(const std::string& mcuId) {
    McuDatasheet ds = McuPinDatabase::getDatasheet(mcuId);
    ProjectHidMatrix m;
    m.enabled = false;
    m.mode = "direct";
    m.presetName = "Direct Host Input (Key/MIDI -> GPIO)";
    m.midiDeviceIdx = -1;
    m.rows = 1;
    m.cols = 1;
    m.diodeDir = "NONE";
    m.activeLow = true;

    auto pins = pickGpioNames(ds, 0, 8);
    const char* labels[8] = {"A", "S", "D", "F", "SPACE", "ENTER", "C4", "D4"};
    const int vks[8] = {'A', 'S', 'D', 'F', VK_SPACE, VK_RETURN, 0, 0};
    const int notes[8] = {-1, -1, -1, -1, -1, -1, 60, 62};
    for (int i = 0; i < 8; ++i) {
        MatrixKeyMapping km;
        km.row = 0;
        km.col = i;
        km.label = labels[i];
        km.hostVk = vks[i];
        km.midiNote = notes[i];
        km.directPin = pins[static_cast<size_t>(i)];
        m.keys.push_back(std::move(km));
    }
    return m;
}

ProjectHidMatrix KeyboardMatrix::createCustomMatrixPreset(const std::string& mcuId, int rows, int cols,
                                                          const std::string& diodeDir) {
    McuDatasheet ds = McuPinDatabase::getDatasheet(mcuId);
    ProjectHidMatrix m;
    m.enabled = true;
    m.mode = "custom_matrix";
    m.presetName = "Custom Matrix (" + std::to_string(rows) + "x" + std::to_string(cols) + ")";
    m.midiDeviceIdx = -1;
    m.rows = std::clamp(rows, 1, 16);
    m.cols = std::clamp(cols, 1, 24);
    m.diodeDir = diodeDir;
    m.activeLow = true;
    m.rowPins = pickGpioNames(ds, 0, m.rows);
    m.colPins = pickGpioNames(ds, m.rows, m.cols);
    return m;
}

// Standardized QMK configuration: CannonKeys Satisfaction75 Rev2 (STM32F072CBT6)
// Doc note: QMK rev2 matrix is 5x15 COL2ROW (image showed 6x15).
ProjectHidMatrix KeyboardMatrix::createSatisfaction75Preset(const std::string& mcuId) {
    ProjectHidMatrix m = createCustomMatrixPreset(mcuId, 5, 15, "COL2ROW");
    m.mode = "preset_sat75";
    m.presetName = "Satisfaction75 Rev2 (QMK 5x15 COL2ROW)";
    static const char* kRow0[] = {"ESC","F1","F2","F3","F4","F5","F6","F7","F8","F9","F10","F11","F12","DEL","HOME"};
    static const int kVk0[]    = {VK_ESCAPE,VK_F1,VK_F2,VK_F3,VK_F4,VK_F5,VK_F6,VK_F7,VK_F8,VK_F9,VK_F10,VK_F11,VK_F12,VK_DELETE,VK_HOME};
    static const char* kRow1[] = {"`","1","2","3","4","5","6","7","8","9","0","-","=","BKSP","PGUP"};
    static const int kVk1[]    = {VK_OEM_3,'1','2','3','4','5','6','7','8','9','0',VK_OEM_MINUS,VK_OEM_PLUS,VK_BACK,VK_PRIOR};
    static const char* kRow2[] = {"TAB","Q","W","E","R","T","Y","U","I","O","P","[","]","\\","PGDN"};
    static const int kVk2[]    = {VK_TAB,'Q','W','E','R','T','Y','U','I','O','P',VK_OEM_4,VK_OEM_6,VK_OEM_5,VK_NEXT};
    static const char* kRow3[] = {"CAPS","A","S","D","F","G","H","J","K","L",";","'","ENTER","UP","END"};
    static const int kVk3[]    = {VK_CAPITAL,'A','S','D','F','G','H','J','K','L',VK_OEM_1,VK_OEM_7,VK_RETURN,VK_UP,VK_END};
    static const char* kRow4[] = {"LSHIFT","Z","X","C","V","B","N","M",",",".","/","RSHIFT","LEFT","DOWN","RIGHT"};
    static const int kVk4[]    = {VK_LSHIFT,'Z','X','C','V','B','N','M',VK_OEM_COMMA,VK_OEM_PERIOD,VK_OEM_2,VK_RSHIFT,VK_LEFT,VK_DOWN,VK_RIGHT};
    const char** rows[5] = {kRow0, kRow1, kRow2, kRow3, kRow4};
    const int* vks[5] = {kVk0, kVk1, kVk2, kVk3, kVk4};
    for (int r = 0; r < 5; ++r) {
        for (int c = 0; c < 15; ++c) {
            m.keys.push_back({r, c, rows[r][c], vks[r][c], -1, ""});
        }
    }
    return m;
}

// Broccoli Board: 84-key compact layout, 9x10 COL2ROW electrical matrix
ProjectHidMatrix KeyboardMatrix::createBroccoliBoardPreset(const std::string& mcuId) {
    ProjectHidMatrix m = createCustomMatrixPreset(mcuId, 9, 10, "COL2ROW");
    m.mode = "preset_broccoli";
    m.presetName = "Broccoli Board (84-key 9x10 COL2ROW)";
    return m;
}

// SKYWAY-96: 99-key 96%/1800-compact layout, 6x19 COL2ROW electrical matrix
ProjectHidMatrix KeyboardMatrix::createSkyway96Preset(const std::string& mcuId) {
    ProjectHidMatrix m = createCustomMatrixPreset(mcuId, 6, 19, "COL2ROW");
    m.mode = "preset_skyway96";
    m.presetName = "SKYWAY-96 (99-key 6x19 COL2ROW)";
    return m;
}

void KeyboardMatrix::configure(const ProjectHidMatrix& cfg, const McuDatasheet& ds) {
    cfg_ = cfg;
    cfg_.rows = std::clamp(cfg_.rows, 1, 16);
    cfg_.cols = std::clamp(cfg_.cols, 1, 24);
    pressed_.assign(static_cast<size_t>(cfg_.rows * cfg_.cols), false);
    virtualPressed_.assign(static_cast<size_t>(cfg_.rows * cfg_.cols), false);
    mappingDown_.assign(cfg_.keys.size(), false);

    rowGpio_.clear();
    colGpio_.clear();
    directGpio_.clear();
    for (const auto& rp : cfg_.rowPins) {
        rowGpio_.push_back(PinRouter::resolvePinToken(rp, ds));
    }
    for (const auto& cp : cfg_.colPins) {
        colGpio_.push_back(PinRouter::resolvePinToken(cp, ds));
    }
    for (const auto& k : cfg_.keys) {
        directGpio_.push_back(k.directPin.empty() ? -1 : PinRouter::resolvePinToken(k.directPin, ds));
    }

    if (cfg_.midiDeviceIdx != activeMidiDev_) {
        if (cfg_.midiDeviceIdx >= 0 && cfg_.enabled) {
            openMidiDevice(cfg_.midiDeviceIdx);
        } else {
            closeMidiDevice();
        }
    }
}

std::vector<std::string> KeyboardMatrix::listMidiInputDevices() {
    std::vector<std::string> out;
    UINT count = midiInGetNumDevs();
    for (UINT i = 0; i < count; ++i) {
        MIDIINCAPSA caps{};
        if (midiInGetDevCapsA(i, &caps, sizeof(caps)) == MMSYSERR_NOERROR) {
            out.push_back(caps.szPname);
        } else {
            out.push_back("MIDI Input " + std::to_string(i));
        }
    }
    return out;
}

bool KeyboardMatrix::openMidiDevice(int deviceIdx) {
    closeMidiDevice();
    if (deviceIdx < 0 || static_cast<UINT>(deviceIdx) >= midiInGetNumDevs()) return false;
    HMIDIIN h = nullptr;
    MMRESULT r = midiInOpen(&h, static_cast<UINT>(deviceIdx),
                            reinterpret_cast<DWORD_PTR>(&midiInProc),
                            reinterpret_cast<DWORD_PTR>(this), CALLBACK_FUNCTION);
    if (r != MMSYSERR_NOERROR || !h) return false;
    midiInStart(h);
    hMidiIn_ = h;
    activeMidiDev_ = deviceIdx;
    return true;
}

void KeyboardMatrix::closeMidiDevice() {
    if (hMidiIn_) {
        HMIDIIN h = static_cast<HMIDIIN>(hMidiIn_);
        midiInStop(h);
        midiInReset(h);
        midiInClose(h);
        hMidiIn_ = nullptr;
    }
    activeMidiDev_ = -1;
    std::lock_guard<std::mutex> lk(midiMtx_);
    midiNotes_.fill(false);
    lastMidiNote_ = -1;
}

void KeyboardMatrix::onMidiShortMsg(unsigned long dwParam1) {
    uint8_t status = static_cast<uint8_t>(dwParam1 & 0xFFu);
    uint8_t data1  = static_cast<uint8_t>((dwParam1 >> 8) & 0x7Fu);
    uint8_t data2  = static_cast<uint8_t>((dwParam1 >> 16) & 0x7Fu);
    uint8_t type   = status & 0xF0u;
    std::lock_guard<std::mutex> lk(midiMtx_);
    if (type == 0x90u && data2 > 0) {
        midiNotes_[data1] = true;
        lastMidiNote_ = static_cast<int>(data1);
    } else if (type == 0x80u || (type == 0x90u && data2 == 0)) {
        midiNotes_[data1] = false;
    }
}

bool KeyboardMatrix::isMidiNoteDown(int note) const {
    if (note < 0 || note >= 128) return false;
    std::lock_guard<std::mutex> lk(midiMtx_);
    return midiNotes_[static_cast<size_t>(note)];
}

int KeyboardMatrix::lastMidiNote() const {
    std::lock_guard<std::mutex> lk(midiMtx_);
    return lastMidiNote_;
}

std::string KeyboardMatrix::vkToName(int vk) {
    if (vk <= 0) return "-";
    if (vk >= '0' && vk <= '9') return std::string(1, static_cast<char>(vk));
    if (vk >= 'A' && vk <= 'Z') return std::string(1, static_cast<char>(vk));
    if (vk >= VK_F1 && vk <= VK_F12) return "F" + std::to_string(vk - VK_F1 + 1);
    switch (vk) {
        case VK_SPACE:   return "SPACE";
        case VK_RETURN:  return "ENTER";
        case VK_ESCAPE:  return "ESC";
        case VK_TAB:     return "TAB";
        case VK_BACK:    return "BKSP";
        case VK_DELETE:  return "DEL";
        case VK_HOME:    return "HOME";
        case VK_END:     return "END";
        case VK_PRIOR:   return "PGUP";
        case VK_NEXT:    return "PGDN";
        case VK_UP:      return "UP";
        case VK_DOWN:    return "DOWN";
        case VK_LEFT:    return "LEFT";
        case VK_RIGHT:   return "RIGHT";
        case VK_LSHIFT:  return "LSHIFT";
        case VK_RSHIFT:  return "RSHIFT";
        case VK_LCONTROL:return "LCTRL";
        case VK_RCONTROL:return "RCTRL";
        case VK_LMENU:   return "LALT";
        case VK_RMENU:   return "RALT";
        case VK_CAPITAL: return "CAPS";
        case VK_OEM_3:   return "`";
        case VK_OEM_MINUS: return "-";
        case VK_OEM_PLUS: return "=";
        case VK_OEM_4:   return "[";
        case VK_OEM_6:   return "]";
        case VK_OEM_5:   return "\\";
        case VK_OEM_1:   return ";";
        case VK_OEM_7:   return "'";
        case VK_OEM_COMMA: return ",";
        case VK_OEM_PERIOD: return ".";
        case VK_OEM_2:   return "/";
        default: {
            char b[16];
            std::snprintf(b, sizeof(b), "VK_%02X", vk & 0xFF);
            return b;
        }
    }
}

std::string KeyboardMatrix::midiNoteToName(int note) {
    if (note < 0 || note > 127) return "-";
    static const char* names[12] = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
    int oct = (note / 12) - 1;
    char b[16];
    std::snprintf(b, sizeof(b), "%s%d", names[note % 12], oct);
    return b;
}

int KeyboardMatrix::pollAnyPressedHostVk() {
    for (int vk = 0x08; vk <= 0xFE; ++vk) {
        if (vk == VK_LBUTTON || vk == VK_RBUTTON || vk == VK_MBUTTON) continue;
        if (GetAsyncKeyState(vk) & 0x8000) return vk;
    }
    return 0;
}

void KeyboardMatrix::pollHostKeyboard() {
    if (!cfg_.enabled) return;
    std::fill(pressed_.begin(), pressed_.end(), false);
    if (mappingDown_.size() != cfg_.keys.size()) {
        mappingDown_.assign(cfg_.keys.size(), false);
    } else {
        std::fill(mappingDown_.begin(), mappingDown_.end(), false);
    }
    for (size_t i = 0; i < virtualPressed_.size(); ++i) {
        if (virtualPressed_[i]) pressed_[i] = true;
    }
    for (size_t i = 0; i < cfg_.keys.size(); ++i) {
        const auto& k = cfg_.keys[i];
        bool down = false;
        if (k.hostVk > 0 && (GetAsyncKeyState(k.hostVk) & 0x8000)) {
            down = true;
        }
        if (k.midiNote >= 0 && isMidiNoteDown(k.midiNote)) {
            down = true;
        }
        mappingDown_[i] = down;
        if (down && cfg_.mode != "direct" &&
            k.row >= 0 && k.row < cfg_.rows && k.col >= 0 && k.col < cfg_.cols) {
            pressed_[static_cast<size_t>(k.row * cfg_.cols + k.col)] = true;
        }
    }
}

void KeyboardMatrix::setKeyPressed(int row, int col, bool pressed) {
    if (row < 0 || row >= cfg_.rows || col < 0 || col >= cfg_.cols) return;
    size_t idx = static_cast<size_t>(row * cfg_.cols + col);
    if (idx < virtualPressed_.size()) {
        virtualPressed_[idx] = pressed;
        pressed_[idx] = pressed;
    }
}

bool KeyboardMatrix::isKeyPressed(int row, int col) const {
    if (row < 0 || row >= cfg_.rows || col < 0 || col >= cfg_.cols) return false;
    size_t idx = static_cast<size_t>(row * cfg_.cols + col);
    return idx < pressed_.size() ? pressed_[idx] : false;
}

void KeyboardMatrix::setMappingPressed(size_t index, bool pressed) {
    if (index < mappingDown_.size()) mappingDown_[index] = pressed;
}

bool KeyboardMatrix::isMappingPressed(size_t index) const {
    return index < mappingDown_.size() ? mappingDown_[index] : false;
}

void KeyboardMatrix::clearAllKeys() {
    std::fill(pressed_.begin(), pressed_.end(), false);
    std::fill(virtualPressed_.begin(), virtualPressed_.end(), false);
    std::fill(mappingDown_.begin(), mappingDown_.end(), false);
}

void KeyboardMatrix::applyMatrixSignalsToMcu(IMcuEngine* engine) {
    if (!cfg_.enabled || !engine) return;

    // Direct 1:1 keystroke / MIDI note -> MCU GPIO pin mode
    if (cfg_.mode == "direct") {
        uint64_t drivenMask = 0ULL;
        uint64_t extHighMask = 0ULL;
        for (size_t i = 0; i < directGpio_.size() && i < cfg_.keys.size(); ++i) {
            int gp = directGpio_[i];
            if (gp < 0 || gp >= 64) continue;
            bool down = (i < mappingDown_.size()) ? mappingDown_[i] : false;
            bool levelHigh = cfg_.activeLow ? !down : down;
            drivenMask |= (1ULL << gp);
            if (levelHigh) extHighMask |= (1ULL << gp);
        }
        lastDrivenMask_ = drivenMask;
        lastInputHighMask_ = extHighMask;
        if (drivenMask != 0ULL) {
            engine->writeGpioInputMask(extHighMask, drivenMask);
        }
        return;
    }

    uint64_t outMask = engine->readGpioOutputMask();
    uint64_t dirMask = engine->readGpioDirMask();

    std::vector<bool> rowState(rowGpio_.size(), cfg_.activeLow);
    std::vector<bool> colState(colGpio_.size(), cfg_.activeLow);

    std::vector<bool> rowIsOut(rowGpio_.size(), false);
    std::vector<bool> colIsOut(colGpio_.size(), false);
    for (size_t r = 0; r < rowGpio_.size(); ++r) {
        int gp = rowGpio_[r];
        if (gp >= 0 && gp < 64) {
            rowIsOut[r] = ((dirMask >> gp) & 1ULL) != 0;
            if (rowIsOut[r]) rowState[r] = ((outMask >> gp) & 1ULL) != 0;
        }
    }
    for (size_t c = 0; c < colGpio_.size(); ++c) {
        int gp = colGpio_[c];
        if (gp >= 0 && gp < 64) {
            colIsOut[c] = ((dirMask >> gp) & 1ULL) != 0;
            if (colIsOut[c]) colState[c] = ((outMask >> gp) & 1ULL) != 0;
        }
    }

    bool diodeCol2Row = (cfg_.diodeDir == "COL2ROW");
    bool diodeRow2Col = (cfg_.diodeDir == "ROW2COL");
    bool noDiode = (cfg_.diodeDir == "NONE");

    for (int pass = 0; pass < 2; ++pass) {
        for (int r = 0; r < cfg_.rows && r < static_cast<int>(rowGpio_.size()); ++r) {
            for (int c = 0; c < cfg_.cols && c < static_cast<int>(colGpio_.size()); ++c) {
                if (!pressed_[static_cast<size_t>(r * cfg_.cols + c)]) continue;

                if (cfg_.activeLow) {
                    if ((diodeCol2Row || noDiode) && !rowState[r] && !colIsOut[c]) {
                        colState[c] = false;
                    }
                    if ((diodeRow2Col || noDiode) && !colState[c] && !rowIsOut[r]) {
                        rowState[r] = false;
                    }
                } else {
                    if ((diodeRow2Col || noDiode) && rowState[r] && !colIsOut[c]) {
                        colState[c] = true;
                    }
                    if ((diodeCol2Row || noDiode) && colState[c] && !rowIsOut[r]) {
                        rowState[r] = true;
                    }
                }
            }
        }
    }

    uint64_t drivenMask = 0ULL;
    uint64_t extHighMask = 0ULL;
    for (size_t r = 0; r < rowGpio_.size(); ++r) {
        int gp = rowGpio_[r];
        if (gp >= 0 && gp < 64 && !rowIsOut[r]) {
            drivenMask |= (1ULL << gp);
            if (rowState[r]) extHighMask |= (1ULL << gp);
        }
    }
    for (size_t c = 0; c < colGpio_.size(); ++c) {
        int gp = colGpio_[c];
        if (gp >= 0 && gp < 64 && !colIsOut[c]) {
            drivenMask |= (1ULL << gp);
            if (colState[c]) extHighMask |= (1ULL << gp);
        }
    }

    lastDrivenMask_ = drivenMask;
    lastInputHighMask_ = extHighMask;
    if (drivenMask != 0ULL) {
        engine->writeGpioInputMask(extHighMask, drivenMask);
    }
}

std::string KeyboardMatrix::toSpiceNetlist() const {
    std::ostringstream ss;
    if (cfg_.mode == "direct") {
        ss << "* BopCore Direct Host Input (" << cfg_.keys.size() << " mappings)\n";
        for (size_t i = 0; i < cfg_.keys.size(); ++i) {
            const auto& k = cfg_.keys[i];
            bool closed = isMappingPressed(i);
            std::string pn = k.directPin.empty() ? ("IN" + std::to_string(i)) : k.directPin;
            ss << "RSW_D" << i << " " << pn << (cfg_.activeLow ? " 0 " : " VCC ")
               << (closed ? 0.05 : 1e9) << "\n";
        }
        return ss.str();
    }
    ss << "* BopCore Custom Matrix (" << cfg_.rows << "x" << cfg_.cols << ", " << cfg_.diodeDir << ")\n";
    for (int r = 0; r < cfg_.rows; ++r) {
        for (int c = 0; c < cfg_.cols; ++c) {
            bool closed = isKeyPressed(r, c);
            std::string rn = (static_cast<size_t>(r) < cfg_.rowPins.size()) ? cfg_.rowPins[r] : ("ROW" + std::to_string(r));
            std::string cn = (static_cast<size_t>(c) < cfg_.colPins.size()) ? cfg_.colPins[c] : ("COL" + std::to_string(c));
            double rval = closed ? 0.05 : 1e9;
            if (cfg_.diodeDir == "NONE") {
                ss << "RSW_" << r << "_" << c << " " << rn << " " << cn << " " << rval << "\n";
            } else {
                std::string mid = "KMID_" + std::to_string(r) + "_" + std::to_string(c);
                ss << "RSW_" << r << "_" << c << " " << rn << " " << mid << " " << rval << "\n";
                if (cfg_.diodeDir == "COL2ROW") {
                    ss << "D_" << r << "_" << c << " " << cn << " " << mid << " BOPC_MAT_D\n";
                } else {
                    ss << "D_" << r << "_" << c << " " << mid << " " << cn << " BOPC_MAT_D\n";
                }
            }
        }
    }
    ss << ".model BOPC_MAT_D D(IS=1e-14 N=1.2)\n";
    return ss.str();
}

} // namespace bopcore
