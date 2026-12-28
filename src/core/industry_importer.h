#pragma once
#include "project_manager.h"
#include <string>
#include <vector>

namespace bopcore {

struct IndustryImportResult {
    bool ok = false;
    std::string detectedTool; // "bopproj", "keil", "cubemx", "platformio", "arduino", "mplabx", "zephyr", "fritzing", "wokwi", "firmware", "circuit"
    BopProject project;
    std::string summary;
    std::vector<std::string> warnings;
};

class IndustryImporter {
public:
    // Auto-detects and imports almost any electrical/embedded project, schematic, or firmware file into a BopProject (.bopproj).
    static IndustryImportResult importAnyFile(const std::string& filePath);

    // Parses Motorola S-Record (.srec/.s19) or ELF32 (.elf) PT_LOAD image into flat binary.
    static bool parseSrec(const std::string& srecText, std::vector<uint8_t>& outBin, uint32_t& outEntry);
    static bool parseElf32(const std::vector<uint8_t>& elfBytes, std::vector<uint8_t>& outFlatBin, uint32_t& outEntry);

    // Maps vendor part strings / PlatformIO boards / Arduino FQBNs / Keil device names to BopCore catalog IDs.
    static std::string resolveMcuId(const std::string& hint);
};

} // namespace bopcore

