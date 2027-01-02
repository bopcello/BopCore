#pragma once
#include "pin_database.h"
#include "project_manager.h"
#include "mcu_engine.h"
#include "../bridge/bridge_manager.h"
#include "../circuit/circuit_sim.h"
#include "../circuit/ngspice_backend.h"
#include <string>
#include <vector>

namespace bopcore {

struct PinUsageReport {
    int pinIndex = -1;
    int lineNumber = 0;
    bool presentInCircuit = false;
    std::string pinName;
    std::string connectedTarget;
    std::vector<std::string> errors;
    std::vector<std::string> warnings;
};

class PinRouter {
public:
    // Scans user code + MCU datasheet + circuit bindings to explain pin-to-peripheral connections and flag capability mismatches.
    static std::vector<PinUsageReport> analyzeCodePinUsage(const std::string& code,
                                                           const McuDatasheet& ds,
                                                           const CircuitSimulator& sim,
                                                           const std::vector<PinBinding>& bindings);

    // Automatically adds any MCU pins (and required I2C/SPI bus pins) referenced in code
    // that are not yet present in the active circuit. Returns the labels of added pins.
    static std::vector<std::string> autoAddMissingPins(const std::string& code,
                                                       const McuDatasheet& ds,
                                                       CircuitSimulator& sim,
                                                       const std::vector<PinBinding>& bindings);

    static std::string formatAnalysisSummary(const std::vector<PinUsageReport>& reports);

    // Bidirectional co-simulation tick:
    // 1. MCU outputs -> Circuit / ngspice voltage sources
    // 2. Circuit solved node voltages -> MCU digital inputs & datasheet-quantized ADC channels
    static void syncStep(IMcuEngine* engine,
                         const McuDatasheet& ds,
                         CircuitSimulator& sim,
                         NgspiceBackend* ngspice,
                         BridgeManager* bridge,
                         double dtSeconds,
                         const std::vector<PinBinding>& bindings);

    static void syncStepMulti(const std::vector<IMcuEngine*>& engines,
                              const std::vector<McuDatasheet>& datasheets,
                              CircuitSimulator& sim,
                              NgspiceBackend* ngspice,
                              BridgeManager* bridge,
                              double dtSeconds,
                              const std::vector<PinBinding>& bindings);

    // Helper: extracts GPIO index from tokens like "16", "P0.16", "GPIO16", "PA5", "GP4", "D13"
    static int resolvePinToken(const std::string& token, const McuDatasheet& ds);
};

} // namespace bopcore

