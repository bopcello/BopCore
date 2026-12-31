#pragma once
#include "lang_handler.h"
#include "mcu_engine.h"
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace bopcore {

struct ProjectSourceFile {
    std::string name;       // e.g. "main.c"
    std::string path;       // optional original/external path
    std::string lang;       // "asm", "c", "ino", "py", "rs", "spin"
    std::string content;    // embedded or loaded text
    std::string sha256;
    bool embedded = true;
};

struct ProjectFirmwareCache {
    bool valid = false;
    std::string sourceSha256;
    std::string mcuId;
    std::string compilerUsed;
    uint32_t entryPoint = 0;
    uint32_t codeSize = 0;
    uint32_t dataSize = 0;
    std::string transpiledAsm;
    std::string intelHex;
    std::vector<uint8_t> flatBinary;
    std::vector<std::pair<int, uint32_t>> lineToAddr;
    std::vector<uint32_t> breakpoints;
};

struct PinBinding {
    std::string mcuPin;     // e.g. "P0.16", "GPIO16", "PA5"
    int gpioIndex = -1;     // 0..63
    std::string netName;    // e.g. "NET_P16", "N001"
    std::string mode;       // "GPIO_OUT", "GPIO_IN", "ADC", "DAC", "PWM", "MATRIX_ROW", "MATRIX_COL"
    std::string targetDesc; // e.g. "R1 -> Red LED -> GND"
};

struct MatrixKeyMapping {
    int row = 0;
    int col = 0;
    std::string label;      // e.g. "A", "1", "C4", "ENTER"
    int hostVk = 0;         // Win32 virtual-key code (0 if unbound)
    int midiNote = -1;      // MIDI note number 0..127 (-1 if unbound)
    std::string directPin;  // Optional direct 1:1 MCU pin (e.g. "P0.0")
};

struct ProjectHidMatrix {
    bool enabled = false;
    std::string mode = "direct"; // "direct", "custom_matrix", "preset_sat75", "preset_broccoli", "preset_skyway96"
    std::string presetName = "Direct Host Input";
    int midiDeviceIdx = -1;      // -1 = disabled, >=0 = WinMM MIDI input device index
    int rows = 1;
    int cols = 1;
    std::string diodeDir = "COL2ROW"; // "COL2ROW", "ROW2COL", "NONE"
    bool activeLow = true;
    std::vector<std::string> rowPins;
    std::vector<std::string> colPins;
    std::vector<MatrixKeyMapping> keys;
};

struct ProjectCircuitConfig {
    std::string format = "bopckt";   // "bopckt", "ngspice", "circ", "asc", "net", "kicad", "wokwi"
    std::string engine = "ngspice";  // "ngspice" or "mna"
    std::string sourceFile;          // optional external circuit file path
    std::string bopcktJson;          // canonical BopCore circuit JSON
    std::string spiceNetlist;        // generated or imported SPICE netlist
    std::vector<PinBinding> bindings;
};

struct BopProject {
    std::string filePath;            // path on disk (.bopproj)
    std::string name = "Untitled";
    std::string author = "bopcello";
    std::string originFormat = "bopcore";
    std::string createdUtc;
    std::string modifiedUtc;

    std::string mcuId = "lpc2148";
    uint32_t clockHz = 60000000;
    int vccMv = 3300;
    int adcBits = 10;

    std::string datasheetSource = "built-in";
    std::string datasheetUrl;
    std::string datasheetLocalFile;
    std::string datasheetSha256;

    std::string activeSourceName = "main.s";
    std::vector<ProjectSourceFile> sources;
    ProjectFirmwareCache firmware;
    ProjectCircuitConfig circuit;
    ProjectHidMatrix hidMatrix;

    ProjectSourceFile* activeSource();
    const ProjectSourceFile* activeSource() const;
};

class ProjectManager {
public:
    static BopProject createDefault(const std::string& mcuId = "lpc2148",
                                    const std::string& projectName = "BopCore_Project");

    // Serialize / Deserialize .bopproj XML
    static std::string toXml(const BopProject& proj);
    static bool fromXml(const std::string& xmlText, BopProject& outProj, std::string& outErr);
    static bool saveProject(BopProject& proj, const std::string& path, std::string& outErr);
    static bool loadProject(const std::string& path, BopProject& outProj, std::string& outErr);

    // Firmware cache helpers (avoid rebuilding when unchanged)
    static bool isFirmwareCacheValid(const BopProject& proj);
    static void updateFirmwareCache(BopProject& proj,
                                    const std::string& compilerUsed,
                                    const AssembleOutput& asmOut,
                                    const std::string& transpiledAsm,
                                    const std::string& intelHex,
                                    const std::vector<uint8_t>& flatBinary,
                                    const std::vector<uint32_t>& breakpoints);
    static bool loadCachedFirmwareIntoEngine(const BopProject& proj, IMcuEngine* engine,
                                             AssembleOutput& outAsm, std::string& outStatus);

    // Utility encoders
    static std::string base64Encode(const std::vector<uint8_t>& data);
    static std::vector<uint8_t> base64Decode(const std::string& b64);
    static std::string currentIsoUtc();
};

} // namespace bopcore

