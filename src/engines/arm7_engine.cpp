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
    if (debugHook_) {
        debugHook_->onInstruction(this, cpu_.state.r[15], cpu_.state.cycles);
    }
    return cpu_.step();
}

std::vector<RegValue> Arm7Engine::getRegisters() const {
    static const char* names[16] = {
        "R0", "R1", "R2", "R3", "R4", "R5", "R6", "R7",
        "R8", "R9", "R10", "R11", "R12", "R13 (SP)", "R14 (LR)", "R15 (PC)"
    };
    std::vector<RegValue> regs;
    regs.reserve(21);
    for (int i = 0; i < 16; ++i) {
        regs.push_back({names[i], cpu_.state.r[i], cpu_.state.prev_r[i], 32, ""});
    }
    regs.push_back({"SPSR_fiq", cpu_.state.spsr_fiq, cpu_.state.prev_spsr_fiq, 32, "Saved PSR (FIQ mode)"});
    regs.push_back({"SPSR_irq", cpu_.state.spsr_irq, cpu_.state.prev_spsr_irq, 32, "Saved PSR (IRQ mode)"});
    regs.push_back({"SPSR_svc", cpu_.state.spsr_svc, cpu_.state.prev_spsr_svc, 32, "Saved PSR (SVC mode)"});
    regs.push_back({"SPSR_abt", cpu_.state.spsr_abt, cpu_.state.prev_spsr_abt, 32, "Saved PSR (Abort mode)"});
    regs.push_back({"SPSR_und", cpu_.state.spsr_und, cpu_.state.prev_spsr_und, 32, "Saved PSR (Undefined mode)"});
    return regs;
}

std::vector<RegValue> Arm7Engine::getStatusFlags() const {
    std::vector<RegValue> flags;
    flags.push_back({"CPSR", cpu_.state.cpsr, cpu_.state.prev_cpsr, 32, "Current Program Status Register (N Z C V Q | I F T M)"});
    flags.push_back({"N", cpu_.state.flagN() ? 1u : 0u, (cpu_.state.prev_cpsr >> 31) & 1u, 1, "Negative (bit 31)"});
    flags.push_back({"Z", cpu_.state.flagZ() ? 1u : 0u, (cpu_.state.prev_cpsr >> 30) & 1u, 1, "Zero (bit 30)"});
    flags.push_back({"C", cpu_.state.flagC() ? 1u : 0u, (cpu_.state.prev_cpsr >> 29) & 1u, 1, "Carry (bit 29)"});
    flags.push_back({"V", cpu_.state.flagV() ? 1u : 0u, (cpu_.state.prev_cpsr >> 28) & 1u, 1, "Overflow (bit 28)"});
    flags.push_back({"Q", cpu_.state.flagQ() ? 1u : 0u, (cpu_.state.prev_cpsr >> 27) & 1u, 1, "Saturation (bit 27, E variants)"});
    flags.push_back({"I (IFTM)", cpu_.state.flagI() ? 1u : 0u, (cpu_.state.prev_cpsr >> 7) & 1u, 1, "IRQ Disable (bit 7)"});
    flags.push_back({"F (IFTM)", cpu_.state.flagF() ? 1u : 0u, (cpu_.state.prev_cpsr >> 6) & 1u, 1, "FIQ Disable (bit 6)"});
    flags.push_back({"T (IFTM)", cpu_.state.flagT() ? 1u : 0u, (cpu_.state.prev_cpsr >> 5) & 1u, 1, "Thumb State (bit 5)"});
    flags.push_back({"M (Mode)", cpu_.state.mode(), cpu_.state.prev_cpsr & 0x1Fu, 5, CpuState::modeName(cpu_.state.mode())});
    return flags;
}

bool Arm7Engine::setRegister(const std::string& name, uint32_t value) {
    static const char* names[16] = {
        "R0", "R1", "R2", "R3", "R4", "R5", "R6", "R7",
        "R8", "R9", "R10", "R11", "R12", "R13 (SP)", "R14 (LR)", "R15 (PC)"
    };
    for (int i = 0; i < 16; ++i) {
        if (name == names[i]) {
            cpu_.state.prev_r[i] = cpu_.state.r[i];
            cpu_.state.r[i] = value;
            return true;
        }
    }
    if (name == "SP") { cpu_.state.prev_r[13] = cpu_.state.r[13]; cpu_.state.r[13] = value; return true; }
    if (name == "LR") { cpu_.state.prev_r[14] = cpu_.state.r[14]; cpu_.state.r[14] = value; return true; }
    if (name == "PC") { cpu_.state.prev_r[15] = cpu_.state.r[15]; cpu_.state.r[15] = value; return true; }
    if (name == "SPSR_fiq") { cpu_.state.prev_spsr_fiq = cpu_.state.spsr_fiq; cpu_.state.spsr_fiq = value; if (cpu_.state.mode() == CpuState::MODE_FIQ) cpu_.state.spsr = value; return true; }
    if (name == "SPSR_irq") { cpu_.state.prev_spsr_irq = cpu_.state.spsr_irq; cpu_.state.spsr_irq = value; if (cpu_.state.mode() == CpuState::MODE_IRQ) cpu_.state.spsr = value; return true; }
    if (name == "SPSR_svc") { cpu_.state.prev_spsr_svc = cpu_.state.spsr_svc; cpu_.state.spsr_svc = value; if (cpu_.state.mode() == CpuState::MODE_SVC) cpu_.state.spsr = value; return true; }
    if (name == "SPSR_abt") { cpu_.state.prev_spsr_abt = cpu_.state.spsr_abt; cpu_.state.spsr_abt = value; if (cpu_.state.mode() == CpuState::MODE_ABT) cpu_.state.spsr = value; return true; }
    if (name == "SPSR_und") { cpu_.state.prev_spsr_und = cpu_.state.spsr_und; cpu_.state.spsr_und = value; if (cpu_.state.mode() == CpuState::MODE_UND) cpu_.state.spsr = value; return true; }
    if (name == "SPSR") { cpu_.state.setActiveSpsr(value); return true; }
    if (name == "CPSR") { return setStatusFlag("CPSR", value); }
    return false;
}

bool Arm7Engine::setStatusFlag(const std::string& name, uint32_t value) {
    cpu_.state.prev_cpsr = cpu_.state.cpsr;
    if (name == "CPSR") {
        uint32_t newMode = value & 0x1Fu;
        if (newMode != cpu_.state.mode()) cpu_.state.switchMode(newMode);
        cpu_.state.cpsr = (cpu_.state.cpsr & 0x1Fu) | (value & ~0x1Fu);
        return true;
    }
    if (name == "N") { cpu_.state.setFlagN(value != 0); return true; }
    if (name == "Z") { cpu_.state.setFlagZ(value != 0); return true; }
    if (name == "C") { cpu_.state.setFlagC(value != 0); return true; }
    if (name == "V") { cpu_.state.setFlagV(value != 0); return true; }
    if (name == "Q") { cpu_.state.setFlagQ(value != 0); return true; }
    if (name == "I (IFTM)" || name == "I") { cpu_.state.setFlagI(value != 0); return true; }
    if (name == "F (IFTM)" || name == "F") { cpu_.state.setFlagF(value != 0); return true; }
    if (name == "T (IFTM)" || name == "T") { cpu_.state.setFlagT(value != 0); return true; }
    if (name == "M (Mode)" || name == "Mode") {
        cpu_.state.switchMode(value & 0x1Fu);
        return true;
    }
    return false;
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

