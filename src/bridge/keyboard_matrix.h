#pragma once
#include "../core/mcu_engine.h"
#include "../core/pin_database.h"
#include "../core/project_manager.h"
#include <string>
#include <vector>

namespace bopcore {

class KeyboardMatrix {
public:
    KeyboardMatrix();

    void configure(const ProjectHidMatrix& cfg, const McuDatasheet& ds);
    const ProjectHidMatrix& config() const { return cfg_; }

    // Default 4x4 numeric keypad preset mapped to P0.0..P0.3 (rows) and P0.4..P0.7 (cols)
    static ProjectHidMatrix createDefault4x4Preset(const std::string& mcuId);

    // Polls host Windows keys mapped in cfg_.keys (or sets virtual button presses from UI/tests)
    void pollHostKeyboard();
    void setKeyPressed(int row, int col, bool pressed);
    bool isKeyPressed(int row, int col) const;
    void clearAllKeys();

    // Evaluates electrical row-to-column conduction (with diode direction & pull-up/down polarity)
    // and drives the resulting signals directly into the MCU's input pins!
    void applyMatrixSignalsToMcu(IMcuEngine* engine);

    // Generates a real SPICE subcircuit/netlist representing the active matrix switches & diodes
    std::string toSpiceNetlist() const;

    const std::vector<int>& rowGpioIndices() const { return rowGpio_; }
    const std::vector<int>& colGpioIndices() const { return colGpio_; }
    uint64_t lastDrivenMask() const { return lastDrivenMask_; }
    uint64_t lastInputHighMask() const { return lastInputHighMask_; }

private:
    ProjectHidMatrix cfg_;
    std::vector<int> rowGpio_;
    std::vector<int> colGpio_;
    std::vector<bool> pressed_;
    std::vector<bool> virtualPressed_;
    uint64_t lastDrivenMask_ = 0;
    uint64_t lastInputHighMask_ = 0;
};

} // namespace bopcore

