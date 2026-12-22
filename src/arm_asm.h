#pragma once
#include "arm_cpu.h"
#include <cstdint>
#include <string>
#include <vector>
#include <unordered_map>

struct AsmMessage {
    int line;       // 1-based
    bool isError;
    std::string text;
};

struct AsmResult {
    bool success = false;
    uint32_t entryPoint = 0;
    uint32_t codeSize = 0;
    uint32_t dataSize = 0;
    std::vector<AsmMessage> messages;
    std::unordered_map<uint32_t, int> addrToLine; // address -> 1-based source line
    std::unordered_map<int, uint32_t> lineToAddr; // 1-based source line -> address
    std::vector<uint32_t> codeAddrs;              // sorted list of instruction/data addresses in flash
    std::unordered_map<uint32_t, std::string> labelsByAddr;
};

class ArmAssembler {
public:
    static AsmResult assemble(const std::string& source, Lpc2148Memory& mem);
};

