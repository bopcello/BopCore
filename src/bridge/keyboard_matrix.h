#pragma once
#include "../core/mcu_engine.h"
#include "../core/pin_database.h"
#include "../core/project_manager.h"
#include <array>
#include <mutex>
#include <string>
#include <vector>

namespace bopcore {

// Direct Host Keyboard / MIDI / Keystroke Input Controller with optional
// custom-assigned R x C electrical matrix & standardized PCB presets:
//   - Direct Host Input (1:1 keystroke / MIDI note -> MCU GPIO pin)
//   - Custom Assigned Matrix (arbitrary rows x cols, COL2ROW/ROW2COL/NONE)
//   - Satisfaction75 Rev2 (QMK standard: 5x15 COL2ROW, STM32F072CBT6)
//   - Broccoli Board (84-key: 9x10 COL2ROW)
//   - SKYWAY-96 (99-key: 6x19 COL2ROW)
class KeyboardMatrix {
public:
    KeyboardMatrix();
    ~KeyboardMatrix();

    void configure(const ProjectHidMatrix& cfg, const McuDatasheet& ds);
    const ProjectHidMatrix& config() const { return cfg_; }

    // Default direct host keystroke preset (1:1 key -> GPIO pin)
    static ProjectHidMatrix createDefault4x4Preset(const std::string& mcuId);
    static ProjectHidMatrix createDirectHostPreset(const std::string& mcuId);
    static ProjectHidMatrix createCustomMatrixPreset(const std::string& mcuId, int rows, int cols,
                                                     const std::string& diodeDir = "COL2ROW");
    static ProjectHidMatrix createSatisfaction75Preset(const std::string& mcuId);
    static ProjectHidMatrix createBroccoliBoardPreset(const std::string& mcuId);
    static ProjectHidMatrix createSkyway96Preset(const std::string& mcuId);

    // Host MIDI input device enumeration & live listener (WinMM)
    static std::vector<std::string> listMidiInputDevices();
    bool openMidiDevice(int deviceIdx);
    void closeMidiDevice();
    int activeMidiDevice() const { return activeMidiDev_; }
    bool isMidiNoteDown(int note) const;
    int lastMidiNote() const;

    // Live host keystroke helpers
    static std::string vkToName(int vk);
    static std::string midiNoteToName(int note);
    static int pollAnyPressedHostVk();

    // Polls host Windows keyboard + MIDI note state for all configured mappings
    void pollHostKeyboard();
    void setKeyPressed(int row, int col, bool pressed);
    bool isKeyPressed(int row, int col) const;
    void setMappingPressed(size_t index, bool pressed);
    bool isMappingPressed(size_t index) const;
    void clearAllKeys();

    // Drives MCU GPIO inputs directly (direct mode) or via electrical matrix scan
    void applyMatrixSignalsToMcu(IMcuEngine* engine);

    // Generates SPICE netlist for active matrix switches & diodes
    std::string toSpiceNetlist() const;

    const std::vector<int>& rowGpioIndices() const { return rowGpio_; }
    const std::vector<int>& colGpioIndices() const { return colGpio_; }
    uint64_t lastDrivenMask() const { return lastDrivenMask_; }
    uint64_t lastInputHighMask() const { return lastInputHighMask_; }

    // Internal callback target for WinMM MIDI input
    void onMidiShortMsg(unsigned long dwParam1);

private:
    ProjectHidMatrix cfg_;
    std::vector<int> rowGpio_;
    std::vector<int> colGpio_;
    std::vector<int> directGpio_;
    std::vector<bool> pressed_;
    std::vector<bool> virtualPressed_;
    std::vector<bool> mappingDown_;
    uint64_t lastDrivenMask_ = 0;
    uint64_t lastInputHighMask_ = 0;

    void* hMidiIn_ = nullptr;
    int activeMidiDev_ = -1;
    mutable std::mutex midiMtx_;
    std::array<bool, 128> midiNotes_{};
    int lastMidiNote_ = -1;
};

} // namespace bopcore
