#pragma once
#include "circuit_sim.h"
#include "../core/project_manager.h"
#include <string>
#include <vector>

namespace bopcore {

struct CircuitImportResult {
    bool ok = false;
    std::string detectedFormat; // "bopckt", "spice", "circ", "asc", "kicad", "eagle", "dig", "sim1", "wokwi", "easyeda", "fzz", "circuitjs", "edif"
    std::string summary;
    std::string spiceNetlist;
    std::string extractedCode;      // e.g. embedded .ino inside .fzz
    std::string suggestedMcuId;     // if schematic contains an MCU part
    std::vector<PinBinding> bindings;
    std::vector<std::string> warnings;
};

class CircuitImporter {
public:
    static std::string detectFormat(const std::string& filePath, const std::string& content);

    // Imports any supported circuit/schematic/netlist file into CircuitSimulator + SPICE netlist + PinBindings.
    static CircuitImportResult importFile(const std::string& filePath, CircuitSimulator& outSim);
    static CircuitImportResult importContent(const std::string& content,
                                             const std::string& formatHint,
                                             const std::string& sourceName,
                                             CircuitSimulator& outSim);

    // Standard industry exports from BopCore's canonical circuit model
    static std::string exportSpiceNetlist(const CircuitSimulator& sim,
                                          const std::vector<PinBinding>& bindings = {},
                                          const std::string& title = "BopCore Circuit");
    static std::string exportKicadNetlist(const CircuitSimulator& sim, const std::string& title = "BopCore");
    static std::string exportWokwiDiagramJson(const CircuitSimulator& sim, const std::string& mcuId);
};

} // namespace bopcore

