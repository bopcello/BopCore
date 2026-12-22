#include "arm7_engine.h"
#include "../core/catalog.h"
#include <cstdio>

namespace bopcore {

Arm7Engine::Arm7Engine(std::string devId, int clkMHz)
    : devId_(std::move(devId)), clockMHz_(clkMHz) {
    reset();
}

std::string Arm7Engine::archSummary() const {
    const McuEntry* m = McuCatalog::findById(devId_);
    return m ? (m->name + " (" + m->core + ")") : "LPC2148 (ARM7TDMI-S)";
}

AssembleOutput Arm7Engine::assemble(const std::string& source) {
    lastAsm_ = ArmAssembler::assemble(source, cpu_.mem);
    cpu_.state.reset();
    cpu_.state.r[15] = lastAsm_.entryPoint;
    cpu_.state.prev_r[15] = lastAsm_.entryPoint;
    uartCursor_ = 0;

    AssembleOutput out;
    out.success = lastAsm_.success;
    out.entryPoint = lastAsm_.entryPoint;
    out.codeSize = lastAsm_.codeSize;
    out.dataSize = lastAsm_.dataSize;
    out.codeAddrs = lastAsm_.codeAddrs;
    for (const auto& m : lastAsm_.messages) {
        out.messages.push_back({m.line, m.isError, m.text});
    }
    for (const auto& kv : lastAsm_.addrToLine) out.addrToLine.push_back(kv);
    for (const auto& kv : lastAsm_.lineToAddr) out.lineToAddr.push_back(kv);
    return out;
}

void Arm7Engine::reset() {
    cpu_.reset();
    cpu_.state.r[15] = lastAsm_.entryPoint;
    cpu_.state.prev_r[15] = lastAsm_.entryPoint;
    uartCursor_ = 0;
}

bool Arm7Engine::step() {
    return cpu_.step();
}

std::vector<RegValue> Arm7Engine::getRegisters() const {
    static const char* names[16] = {
        "R0", "R1", "R2", "R3", "R4", "R5", "R6", "R7",
        "R8", "R9", "R10", "R11", "R12", "R13 (SP)", "R14 (LR)", "R15 (PC)"
    };
    std::vector<RegValue> regs;
    regs.reserve(16);
    for (int i = 0; i < 16; ++i) {
        regs.push_back({names[i], cpu_.state.r[i], cpu_.state.prev_r[i], 32, ""});
    }
    return regs;
}

std::vector<RegValue> Arm7Engine::getStatusFlags() const {
    std::vector<RegValue> flags;
    flags.push_back({"CPSR", cpu_.state.cpsr, cpu_.state.prev_cpsr, 32, ""});
    flags.push_back({"N", cpu_.state.flagN() ? 1u : 0u, (cpu_.state.prev_cpsr >> 31) & 1u, 1, "Negative"});
    flags.push_back({"Z", cpu_.state.flagZ() ? 1u : 0u, (cpu_.state.prev_cpsr >> 30) & 1u, 1, "Zero"});
    flags.push_back({"C", cpu_.state.flagC() ? 1u : 0u, (cpu_.state.prev_cpsr >> 29) & 1u, 1, "Carry"});
    flags.push_back({"V", cpu_.state.flagV() ? 1u : 0u, (cpu_.state.prev_cpsr >> 28) & 1u, 1, "Overflow"});
    flags.push_back({"Mode", cpu_.state.mode(), cpu_.state.prev_cpsr & 0x1Fu, 5, "CPU Mode"});
    return flags;
}

std::string Arm7Engine::disassembleAt(uint32_t addr) const {
    return ArmCpu::disassemble(addr, cpu_.mem.read32(addr));
}

std::vector<MemRegionInfo> Arm7Engine::memoryRegions() const {
    return {
        {"On-Chip SRAM", Lpc2148Memory::SRAM_BASE, Lpc2148Memory::SRAM_SIZE},
        {"Flash Code", Lpc2148Memory::FLASH_BASE, Lpc2148Memory::FLASH_SIZE},
        {"GPIO0/1", 0xE0028000u, 0x100u},
        {"BopBridge Sensors", 0xE0100000u, 0x100u},
    };
}

std::string Arm7Engine::takeUartOutput() {
    if (uartCursor_ >= cpu_.mem.uartOutput.size()) return "";
    std::string delta = cpu_.mem.uartOutput.substr(uartCursor_);
    uartCursor_ = cpu_.mem.uartOutput.size();
    return delta;
}

} // namespace bopcore

