#pragma once
#include <string>
#include <vector>

namespace bopcore {

enum class SourceLang {
    Unknown = 0,
    Asm,
    C,
    ArduinoIno,
    Python,
    Rust,
    Spin
};

enum class TargetArch {
    Arm = 0,
    Mcs51,
    Avr,
    Z80,
    RiscV,
    Universal
};

struct ToolchainStatus {
    std::string name;
    std::string kind;   // "Compiler", "Emulator", "CLI"
    bool found = false;
    std::string path;
};

struct TranspileResult {
    bool ok = false;
    SourceLang fromLang = SourceLang::Unknown;
    SourceLang toLang = SourceLang::Unknown;
    TargetArch targetArch = TargetArch::Arm;
    std::string code;
    std::vector<std::string> notes;
};

class LangHandler {
public:
    static SourceLang detectLanguage(const std::string& code, const std::string& filename = "");
    static const char* langName(SourceLang lang);
    static TargetArch archForMcuId(const std::string& mcuId);
    static const char* archName(TargetArch arch);

    // Any-language to any-language structural transpiler (C/INO, Python, Rust, Spin, ASM).
    static TranspileResult transpile(const std::string& code, SourceLang from, SourceLang to,
                                     TargetArch targetArch = TargetArch::Arm,
                                     const std::string& mcuId = "");

    // Translates any input source directly into executable assembly for the active MCU architecture.
    static TranspileResult prepareForExecution(const std::string& code, SourceLang from,
                                               const std::string& mcuId);

    // Probes PATH and %LOCALAPPDATA%\bopcello\BopCore\packs\ for real compilers & emulators.
    static std::vector<ToolchainStatus> detectToolchains();
    static std::string formatToolchainReport(const std::vector<ToolchainStatus>& list);
};

} // namespace bopcore
