#pragma once
#include "lang_handler.h"
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace bopcore {

struct IntelHexRecord {
    uint32_t address = 0;
    std::vector<uint8_t> bytes;
};

struct CompileOutput {
    bool ok = false;
    bool usedExternalCompiler = false;
    std::string compilerUsed;
    std::string commandLine;
    std::string stdoutLog;
    std::string artifactPath;
    std::vector<uint8_t> flatBinary;
    std::vector<IntelHexRecord> hexRecords;
};

class CompilerRunner {
public:
    // Resolves a bundled tool in <ExeDir>\Toolchains\, local pack cache, or PATH.
    static std::string findBundledTool(const std::string& relativeSubpath, const std::string& exeName);

    // Parses standard Intel HEX (.ihx / .hex) text into records and flat memory image.
    static bool parseIntelHex(const std::string& hexText,
                              std::vector<IntelHexRecord>& outRecords,
                              std::vector<uint8_t>& outFlatBin);

    // Runs a process synchronously, capturing merged stdout+stderr.
    static int runProcessCapture(const std::string& exePath,
                                 const std::string& args,
                                 const std::string& workDir,
                                 std::string& outOutput,
                                 uint32_t timeoutMs = 20000);

    // Compiles source code with the best native/bundled compiler for the active MCU & language.
    static CompileOutput compileWithBundledToolchain(const std::string& code,
                                                     SourceLang lang,
                                                     const std::string& mcuId);

    // Returns detailed inventory of bundled + system toolchains.
    static std::string toolchainInventoryReport();
};

} // namespace bopcore

