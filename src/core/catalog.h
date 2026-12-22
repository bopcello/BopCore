#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace bopcore {

enum class ArchGroup {
    All = 0,
    Bit8 = 1,
    Bit16 = 2,
    ArmCortexM = 3,
    XtensaRiscV = 4,
    AutoIndustrial = 5
};

enum class EmulationTier {
    All = 0,
    Tier1Full = 1,      // Full native / high-fidelity emulation + peripherals
    Tier2IsaSvd = 2,    // Real ISA execution (Renode/QEMU/core) + SVD browser
    Tier3RegisterLab = 3 // SVD/register map + starter templates + behavioral stub
};

struct McuEntry {
    std::string id;             // e.g. "lpc2148"
    std::string name;           // e.g. "LPC2148"
    std::string aliases;        // e.g. "ARM7 uVision"
    std::string vendor;         // e.g. "NXP"
    std::string family;         // e.g. "Legacy ARM7/ARM9"
    std::string core;           // e.g. "ARM7TDMI-S"
    ArchGroup archGroup = ArchGroup::ArmCortexM;
    int bitWidth = 32;
    int clockMHz = 60;
    int flashKB = 512;
    int sramKB = 32;
    EmulationTier tier = EmulationTier::Tier1Full;
    std::string engine;         // e.g. "Built-in ARM7", "Renode", "QEMU", "simavr"
    std::string engineLicense;  // e.g. "MIT", "BSD-3", "GPLv2"
    std::string defaultLang;    // "asm", "c", "ino", "py", "rs"
    std::string peripherals;    // comma-separated summary
    std::string svdOrConfigUrl; // real upstream OSS URL (cmsis-svd-data / PlatformIO / Renode)
    std::string starterExt;     // e.g. ".s", ".ino", ".c", ".py"
    std::string notes;
};

class McuCatalog {
public:
    static const std::vector<McuEntry>& all();
    static const McuEntry* findById(const std::string& id);
    static std::vector<const McuEntry*> filter(
        const std::string& query,
        ArchGroup arch = ArchGroup::All,
        EmulationTier tier = EmulationTier::All);

    static const char* archLabel(ArchGroup g);
    static const char* tierLabel(EmulationTier t);
    static const char* tierShort(EmulationTier t);
    static std::string generateStarterTemplate(const McuEntry& mcu);
    static std::string generateConfigJson(const McuEntry& mcu);
};

} // namespace bopcore

