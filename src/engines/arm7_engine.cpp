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

uint64_t Arm7Engine::readGpioOutputMask() const {
    uint32_t p0 = cpu_.mem.read32(0xE0028000u);
    uint32_t p1 = cpu_.mem.read32(0xE0028010u);
    return static_cast<uint64_t>(p0) | (static_cast<uint64_t>(p1) << 32);
}

uint64_t Arm7Engine::readGpioDirMask() const {
    uint32_t d0 = cpu_.mem.read32(0xE0028008u);
    uint32_t d1 = cpu_.mem.read32(0xE0028018u);
    return static_cast<uint64_t>(d0) | (static_cast<uint64_t>(d1) << 32);
}

void Arm7Engine::writeGpioInputMask(uint64_t externalHighMask, uint64_t drivenMask) {
    uint32_t dir0 = cpu_.mem.read32(0xE0028008u);
    uint32_t drv0 = static_cast<uint32_t>(drivenMask & 0xFFFFFFFFu) & ~dir0;
    uint32_t ext0 = static_cast<uint32_t>(externalHighMask & 0xFFFFFFFFu) & drv0;
    uint32_t cur0 = cpu_.mem.periph[0xE0028000u];
    cpu_.mem.periph[0xE0028000u] = (cur0 & ~drv0) | ext0;

    uint32_t dir1 = cpu_.mem.read32(0xE0028018u);
    uint32_t drv1 = static_cast<uint32_t>((drivenMask >> 32) & 0xFFFFFFFFu) & ~dir1;
    uint32_t ext1 = static_cast<uint32_t>((externalHighMask >> 32) & 0xFFFFFFFFu) & drv1;
    uint32_t cur1 = cpu_.mem.periph[0xE0028010u];
    cpu_.mem.periph[0xE0028010u] = (cur1 & ~drv1) | ext1;
}

void Arm7Engine::setExternalAnalogMv(int adcChannel, uint32_t mv) {
    if (adcChannel >= 0 && adcChannel < 16) {
        cpu_.mem.externalAdcMv[adcChannel] = mv;
        cpu_.mem.hasExternalAdc[adcChannel] = true;
    }
}

uint32_t Arm7Engine::readDac12Bit() const {
    auto it = cpu_.mem.periph.find(0xE006C000u);
    if (it == cpu_.mem.periph.end()) return 2048;
    return ((it->second >> 6) & 0x3FFu) << 2;
}

bool Arm7Engine::loadPrebuiltBinary(const std::vector<uint8_t>& image, uint32_t entryPoint) {
    if (image.empty() || image.size() > Lpc2148Memory::FLASH_SIZE) return false;
    cpu_.mem.resetAll();
    std::copy(image.begin(), image.end(), cpu_.mem.flash.begin());
    lastAsm_ = AsmResult{};
    lastAsm_.success = true;
    lastAsm_.entryPoint = entryPoint;
    lastAsm_.codeSize = static_cast<uint32_t>(image.size());
    cpu_.state.reset();
    cpu_.state.r[15] = entryPoint;
    cpu_.state.prev_r[15] = entryPoint;
    uartCursor_ = 0;
    return true;
}

std::vector<uint8_t> Arm7Engine::dumpProgramBinary(uint32_t maxBytes) const {
    size_t limit = std::min<size_t>(maxBytes, cpu_.mem.flash.size());
    size_t lastNonEmpty = 0;
    for (size_t i = 0; i < limit; ++i) {
        if (cpu_.mem.flash[i] != 0xFFu) lastNonEmpty = i + 1;
    }
    if (lastNonEmpty == 0) return {};
    // Round up to 4-byte boundary
    lastNonEmpty = (lastNonEmpty + 3u) & ~3u;
    return std::vector<uint8_t>(cpu_.mem.flash.begin(), cpu_.mem.flash.begin() + std::min(lastNonEmpty, limit));
}

} // namespace bopcore

