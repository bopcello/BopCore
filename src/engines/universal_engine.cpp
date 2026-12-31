#include "universal_engine.h"
#include "arm7_engine.h"
#include "avr8_engine.h"
#include "mcs51_engine.h"
#include "riscv_engine.h"
#include "../core/catalog.h"
#include "z80_engine.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <sstream>

namespace bopcore {

namespace {

std::string trimU(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::string upU(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return s;
}

int32_t numU(std::string s) {
    s = trimU(s);
    if (!s.empty() && (s[0] == '#' || s[0] == '=')) s = trimU(s.substr(1));
    if (s.empty()) return 0;
    return static_cast<int32_t>(std::strtol(s.c_str(), nullptr, 0));
}

} // namespace

UniversalEngine::UniversalEngine(std::string devId)
    : devId_(std::move(devId)), sram_(64 * 1024, 0) {
    configureForDevice();
    reset();
}

void UniversalEngine::configureForDevice() {
    const McuEntry* m = McuCatalog::findById(devId_);
    if (!m) {
        bitWidth_ = 32;
        clockMHz_ = 48;
        engineLabel_ = "Built-in Universal Core";
        archSummary_ = devId_;
        regNames_ = {"R0", "R1", "R2", "R3", "R4", "R5", "R6", "R7", "R8", "R9", "R10", "R11", "SP", "LR"};
        return;
    }

    bitWidth_ = m->bitWidth;
    clockMHz_ = m->clockMHz;
    engineLabel_ = "Built-in " + m->core + " Core";
    archSummary_ = m->name + " (" + m->core + ")";

    if (m->family.find("PIC (8-bit)") != std::string::npos) {
        sramBase_ = 0x0000u;
        regNames_ = {"WREG", "FSR0", "FSR1", "PORTA", "PORTB", "PORTC", "PORTD", "PCLATH", "R8", "R9", "R10", "R11", "STKPTR", "STATUS"};
    } else if (m->family == "MSP430") {
        sramBase_ = 0x0200u;
        regNames_ = {"R4", "R5", "R6", "R7", "R8", "R9", "R10", "R11", "R12", "R13", "R14", "R15", "R1(SP)", "R2(SR)"};
    } else if (m->family == "Infineon TriCore") {
        sramBase_ = 0x70000000u;
        regNames_ = {"D0", "D1", "D2", "D3", "D4", "D5", "D6", "D7", "A0", "A1", "A2", "A3", "A10(SP)", "A11(RA)"};
    } else if (m->family == "TI C2000 DSP") {
        sramBase_ = 0x00008000u;
        regNames_ = {"ACC", "P", "XT", "AR0", "AR1", "AR2", "AR3", "AR4", "AR5", "AR6", "AR7", "DP", "SP", "RPC"};
    } else if (m->family == "PIC32 (MIPS32)") {
        sramBase_ = 0x80000000u;
        regNames_ = {"$v0", "$v1", "$a0", "$a1", "$a2", "$a3", "$t0", "$t1", "$t2", "$t3", "$s0", "$s1", "$sp", "$ra"};
    } else if (m->family == "Parallax Propeller") {
        sramBase_ = 0x00000000u;
        regNames_ = {"COG0", "COG1", "COG2", "COG3", "INA", "OUTA", "DIRA", "CNT", "CTRA", "CTRB", "R10", "R11", "PTRA", "PTRB"};
    } else if (m->family.find("Xtensa") != std::string::npos) {
        sramBase_ = 0x3FFB0000u;
        regNames_ = {"a0", "a1(sp)", "a2", "a3", "a4", "a5", "a6", "a7", "a8", "a9", "a10", "a11", "a12", "sar"};
    } else {
        sramBase_ = (bitWidth_ <= 16) ? 0x0100u : 0x20000000u;
        regNames_ = {"R0", "R1", "R2", "R3", "R4", "R5", "R6", "R7", "R8", "R9", "R10", "R11", "SP", "LR"};
    }
}

void UniversalEngine::reset() {
    regs_.fill(0);
    regs_[12] = sramBase_ + 0x1000u; // SP
    prevRegs_ = regs_;
    pc_ = prevPc_ = 0;
    sr_ = prevSr_ = 0;
    stack_.clear();
    std::fill(sram_.begin(), sram_.end(), 0);
    ports_.clear();
    cycles_ = 0;
    halted_ = false;
    haltReason_.clear();
    uartOut_.clear();
}

uint32_t UniversalEngine::maskBits(uint32_t v) const {
    if (bitWidth_ == 8) return v & 0xFFu;
    if (bitWidth_ == 16) return v & 0xFFFFu;
    return v;
}

void UniversalEngine::updateFlags(uint32_t v, bool carry) {
    uint32_t mv = maskBits(v);
    sr_ = 0;
    if (carry) sr_ |= 1u;
    if (mv == 0) sr_ |= 2u;
    uint32_t msb = (bitWidth_ == 8) ? 0x80u : (bitWidth_ == 16) ? 0x8000u : 0x80000000u;
    if (mv & msb) sr_ |= 4u;
}

int UniversalEngine::parseRegIndex(const std::string& tok) const {
    std::string u = upU(trimU(tok));
    for (size_t i = 0; i < regNames_.size(); ++i) {
        if (upU(regNames_[i]) == u) return static_cast<int>(i);
    }
    if (u == "W" || u == "WREG" || u == "A" || u == "ACC") return 0;
    if (u == "SP") return 12;
    if (u == "LR" || u == "RA") return 13;
    if (u.size() >= 2 && (u[0] == 'R' || u[0] == 'D' || u[0] == 'A')) {
        int n = std::atoi(u.substr(1).c_str());
        if (n >= 0 && n < 14) return n;
    }
    return -1;
}

AssembleOutput UniversalEngine::assemble(const std::string& source) {
    reset();
    code_.clear();
    AssembleOutput out;
    std::istringstream ss(source);
    std::string raw;
    int lineNo = 0;
    uint32_t pc = 0;
    std::map<std::string, uint32_t> labels;

    struct Parsed { int line; uint32_t addr; std::string mnem; std::vector<std::string> ops; std::string orig; };
    std::vector<Parsed> parsed;

    while (std::getline(ss, raw)) {
        lineNo++;
        size_t semi = raw.find(';');
        std::string code = trimU(semi == std::string::npos ? raw : raw.substr(0, semi));
        if (code.empty()) continue;

        size_t colon = code.find(':');
        if (colon != std::string::npos) {
            labels[upU(trimU(code.substr(0, colon)))] = pc;
            code = trimU(code.substr(colon + 1));
            if (code.empty()) continue;
        }
        std::istringstream ls(code);
        std::string mnem;
        ls >> mnem;
        std::string um = upU(mnem);
        if (um == "AREA" || um == "ENTRY" || um == "END" || um == "ORG" || (!um.empty() && um[0] == '.')) continue;

        std::string rest;
        std::getline(ls, rest);
        std::vector<std::string> ops;
        std::stringstream rs(rest);
        std::string op;
        while (std::getline(rs, op, ',')) {
            op = trimU(op);
            if (!op.empty()) ops.push_back(op);
        }
        parsed.push_back({lineNo, pc, um, ops, code});
        pc++;
    }

    for (const auto& p : parsed) {
        Insn ins;
        ins.addr = p.addr;
        ins.text = p.orig;

        auto isImmTok = [](const std::string& t) {
            if (t.empty()) return false;
            return t[0] == '#' || t[0] == '=' || std::isdigit(static_cast<unsigned char>(t[0])) || t[0] == '-';
        };

        if (p.mnem == "NOP") ins.op = Op::NOP;
        else if (p.mnem == "HALT" || p.mnem == "SWI" || p.mnem == "BREAK" || p.mnem == "SLEEP") ins.op = Op::HALT;
        else if ((p.mnem == "MOV" || p.mnem == "MOVLW" || p.mnem == "LDI" || p.mnem == "LD" || p.mnem == "LDR") && p.ops.size() >= 2) {
            int rd = parseRegIndex(p.ops[0]);
            ins.rd = static_cast<uint8_t>(std::max(0, rd));
            int rs = parseRegIndex(p.ops[1]);
            if (rs >= 0 && !isImmTok(p.ops[1])) {
                ins.op = Op::MOV_R; ins.rs1 = static_cast<uint8_t>(rs);
            } else {
                ins.op = Op::MOV_IMM; ins.imm = numU(p.ops[1]);
            }
        } else if ((p.mnem == "ADD" || p.mnem == "SUB" || p.mnem == "MUL" ||
                    p.mnem == "AND" || p.mnem == "OR" || p.mnem == "ORR" ||
                    p.mnem == "XOR" || p.mnem == "EOR") && p.ops.size() >= 2) {
            ins.op = (p.mnem == "ADD") ? Op::ADD : (p.mnem == "SUB") ? Op::SUB :
                     (p.mnem == "MUL") ? Op::MUL : (p.mnem == "AND") ? Op::AND :
                     (p.mnem == "OR" || p.mnem == "ORR") ? Op::OR : Op::XOR;
            ins.rd = static_cast<uint8_t>(std::max(0, parseRegIndex(p.ops[0])));
            if (p.ops.size() >= 3) {
                ins.rs1 = static_cast<uint8_t>(std::max(0, parseRegIndex(p.ops[1])));
                int r2 = parseRegIndex(p.ops[2]);
                if (r2 >= 0 && !isImmTok(p.ops[2])) ins.rs2 = static_cast<uint8_t>(r2);
                else { ins.useImm = true; ins.imm = numU(p.ops[2]); }
            } else {
                ins.rs1 = ins.rd;
                int r2 = parseRegIndex(p.ops[1]);
                if (r2 >= 0 && !isImmTok(p.ops[1])) ins.rs2 = static_cast<uint8_t>(r2);
                else { ins.useImm = true; ins.imm = numU(p.ops[1]); }
            }
        } else if (p.mnem == "CMP" && p.ops.size() >= 2) {
            ins.op = Op::CMP;
            ins.rs1 = static_cast<uint8_t>(std::max(0, parseRegIndex(p.ops[0])));
            int r2 = parseRegIndex(p.ops[1]);
            if (r2 >= 0 && !isImmTok(p.ops[1])) ins.rs2 = static_cast<uint8_t>(r2);
            else { ins.useImm = true; ins.imm = numU(p.ops[1]); }
        } else if (p.mnem == "JMP" || p.mnem == "GOTO" || p.mnem == "B" || p.mnem == "BRA") {
            ins.op = Op::JMP;
            std::string u1 = p.ops.empty() ? "" : upU(p.ops[0]);
            ins.imm = labels.count(u1) ? static_cast<int32_t>(labels[u1]) : numU(u1);
        } else if (p.mnem == "JZ" || p.mnem == "BEQ" || p.mnem == "JNZ" || p.mnem == "BNE" ||
                   p.mnem == "BGT" || p.mnem == "BLT") {
            ins.op = (p.mnem == "JZ" || p.mnem == "BEQ") ? Op::JZ :
                     (p.mnem == "JNZ" || p.mnem == "BNE") ? Op::JNZ :
                     (p.mnem == "BGT") ? Op::JGT : Op::JLT;
            std::string u1 = p.ops.empty() ? "" : upU(p.ops[0]);
            ins.imm = labels.count(u1) ? static_cast<int32_t>(labels[u1]) : numU(u1);
        } else if (p.mnem == "CALL" || p.mnem == "BL") {
            ins.op = Op::CALL;
            std::string u1 = p.ops.empty() ? "" : upU(p.ops[0]);
            ins.imm = labels.count(u1) ? static_cast<int32_t>(labels[u1]) : numU(u1);
        } else if (p.mnem == "RET" || p.mnem == "RETURN") {
            ins.op = Op::RET;
        } else if (p.mnem == "OUT" && p.ops.size() >= 2) {
            ins.op = Op::OUT_PORT;
            int r2 = parseRegIndex(p.ops[1]);
            if (r2 >= 0 && !isImmTok(p.ops[1])) ins.rs1 = static_cast<uint8_t>(r2);
            else { ins.useImm = true; ins.imm = numU(p.ops[1]); }
        } else if (p.mnem == "SENS" && p.ops.size() >= 2) {
            ins.op = Op::SENS;
            ins.rd = static_cast<uint8_t>(std::max(0, parseRegIndex(p.ops[0])));
            ins.imm = numU(p.ops[1]);
        } else if (p.mnem == "DAC" && !p.ops.empty()) {
            ins.op = Op::DAC;
            int r1 = parseRegIndex(p.ops[0]);
            if (r1 >= 0 && !isImmTok(p.ops[0])) ins.rs1 = static_cast<uint8_t>(r1);
            else { ins.useImm = true; ins.imm = numU(p.ops[0]); }
        } else if (p.mnem == "PRINT") {
            ins.op = Op::PRINT;
            size_t q1 = p.orig.find('"'), q2 = p.orig.rfind('"');
            ins.text = (q1 != std::string::npos && q2 > q1) ? p.orig.substr(q1 + 1, q2 - q1 - 1) : "OK";
        }

        code_.push_back(ins);
        out.codeAddrs.push_back(p.addr);
        out.addrToLine.push_back({p.addr, p.line});
        out.lineToAddr.push_back({p.line, p.addr});
    }

    out.success = true;
    out.entryPoint = 0;
    out.codeSize = static_cast<uint32_t>(code_.size() * 4);
    out.messages.push_back({0, false, engineLabel_ + " assembled " + std::to_string(code_.size()) + " instruction(s)."});
    return out;
}

bool UniversalEngine::step() {
    if (halted_) return false;
    if (pc_ >= code_.size()) {
        halted_ = true;
        haltReason_ = "Program end reached (" + archSummary_ + ").";
        return false;
    }
    if (debugHook_) debugHook_->onInstruction(this, pc_, cycles_);

    prevRegs_ = regs_;
    prevSr_ = sr_;
    prevPc_ = pc_;
    const Insn& in = code_[pc_];
    uint32_t nextPc = pc_ + 1;

    switch (in.op) {
        case Op::NOP: break;
        case Op::MOV_IMM: regs_[in.rd] = maskBits(static_cast<uint32_t>(in.imm)); break;
        case Op::MOV_R: regs_[in.rd] = maskBits(regs_[in.rs1]); break;
        case Op::ADD: {
            uint64_t rhs = in.useImm ? static_cast<uint32_t>(in.imm) : regs_[in.rs2];
            uint64_t sum = static_cast<uint64_t>(regs_[in.rs1]) + rhs;
            regs_[in.rd] = maskBits(static_cast<uint32_t>(sum));
            updateFlags(regs_[in.rd], sum > maskBits(0xFFFFFFFFu));
            break;
        }
        case Op::SUB: {
            uint32_t rhs = in.useImm ? static_cast<uint32_t>(in.imm) : regs_[in.rs2];
            bool c = regs_[in.rs1] < rhs;
            regs_[in.rd] = maskBits(regs_[in.rs1] - rhs);
            updateFlags(regs_[in.rd], c);
            break;
        }
        case Op::MUL: {
            uint32_t rhs = in.useImm ? static_cast<uint32_t>(in.imm) : regs_[in.rs2];
            regs_[in.rd] = maskBits(regs_[in.rs1] * rhs);
            updateFlags(regs_[in.rd]);
            break;
        }
        case Op::AND: {
            uint32_t rhs = in.useImm ? static_cast<uint32_t>(in.imm) : regs_[in.rs2];
            regs_[in.rd] = maskBits(regs_[in.rs1] & rhs);
            updateFlags(regs_[in.rd]);
            break;
        }
        case Op::OR: {
            uint32_t rhs = in.useImm ? static_cast<uint32_t>(in.imm) : regs_[in.rs2];
            regs_[in.rd] = maskBits(regs_[in.rs1] | rhs);
            updateFlags(regs_[in.rd]);
            break;
        }
        case Op::XOR: {
            uint32_t rhs = in.useImm ? static_cast<uint32_t>(in.imm) : regs_[in.rs2];
            regs_[in.rd] = maskBits(regs_[in.rs1] ^ rhs);
            updateFlags(regs_[in.rd]);
            break;
        }
        case Op::CMP: {
            uint32_t rhs = in.useImm ? static_cast<uint32_t>(in.imm) : regs_[in.rs2];
            updateFlags(regs_[in.rs1] - rhs, regs_[in.rs1] < rhs);
            break;
        }
        case Op::JMP: nextPc = static_cast<uint32_t>(in.imm); break;
        case Op::JZ:  if (sr_ & 2u) nextPc = static_cast<uint32_t>(in.imm); break;
        case Op::JNZ: if (!(sr_ & 2u)) nextPc = static_cast<uint32_t>(in.imm); break;
        case Op::JGT: if (!(sr_ & 2u) && !(sr_ & 4u)) nextPc = static_cast<uint32_t>(in.imm); break;
        case Op::JLT: if (sr_ & 4u) nextPc = static_cast<uint32_t>(in.imm); break;
        case Op::CALL:
            stack_.push_back(nextPc);
            nextPc = static_cast<uint32_t>(in.imm);
            break;
        case Op::RET:
            if (!stack_.empty()) {
                nextPc = stack_.back();
                stack_.pop_back();
            }
            break;
        case Op::OUT_PORT:
            ports_[0] = in.useImm ? static_cast<uint32_t>(in.imm) : regs_[in.rs1];
            break;
        case Op::IN_PORT:
            regs_[in.rd] = ports_[0];
            break;
        case Op::SENS:
            regs_[in.rd] = bridge_ ? maskBits(bridge_->readBridgeReg(static_cast<uint32_t>(in.imm))) : 0;
            break;
        case Op::DAC:
            if (bridge_) bridge_->writeDacSample(in.useImm ? static_cast<uint32_t>(in.imm) : regs_[in.rs1]);
            break;
        case Op::PRINT:
            uartOut_ += in.text + "\r\n";
            break;
        case Op::HALT:
            halted_ = true;
            haltReason_ = "Halted (" + archSummary_ + ").";
            cycles_ += 1;
            return false;
    }

    pc_ = nextPc;
    cycles_ += 1;
    return true;
}

std::vector<RegValue> UniversalEngine::getRegisters() const {
    std::vector<RegValue> out;
    for (size_t i = 0; i < regNames_.size() && i < 14; ++i) {
        out.push_back({regNames_[i], regs_[i], prevRegs_[i], bitWidth_, ""});
    }
    out.push_back({"PC", pc_, prevPc_, bitWidth_, "Program Counter"});
    return out;
}

std::vector<RegValue> UniversalEngine::getStatusFlags() const {
    return {
        {"SR", sr_, prevSr_, bitWidth_, "Status Register"},
        {"N", (sr_ >> 2) & 1u, (prevSr_ >> 2) & 1u, 1, "Negative"},
        {"Z", (sr_ >> 1) & 1u, (prevSr_ >> 1) & 1u, 1, "Zero"},
        {"C", sr_ & 1u, prevSr_ & 1u, 1, "Carry"},
    };
}

bool UniversalEngine::setRegister(const std::string& name, uint32_t value) {
    if (name == "PC") { prevPc_ = pc_; pc_ = maskBits(value); return true; }
    if (name == "SR") { return setStatusFlag("SR", value); }
    for (size_t i = 0; i < regNames_.size() && i < 14; ++i) {
        if (name == regNames_[i]) {
            prevRegs_[i] = regs_[i];
            regs_[i] = maskBits(value);
            return true;
        }
    }
    return false;
}

bool UniversalEngine::setStatusFlag(const std::string& name, uint32_t value) {
    prevSr_ = sr_;
    if (name == "SR") { sr_ = maskBits(value); return true; }
    if (name == "N") { if (value) sr_ |= (1u << 2); else sr_ &= ~(1u << 2); return true; }
    if (name == "Z") { if (value) sr_ |= (1u << 1); else sr_ &= ~(1u << 1); return true; }
    if (name == "C") { if (value) sr_ |= 1u; else sr_ &= ~1u; return true; }
    return false;
}

uint8_t UniversalEngine::readMem8(uint32_t addr) const {
    if (addr >= sramBase_ && addr < sramBase_ + sram_.size()) {
        return sram_[addr - sramBase_];
    }
    return 0;
}

uint32_t UniversalEngine::readMem32(uint32_t addr) const {
    uint32_t a = addr & ~3u;
    if (a >= sramBase_ && a + 3 < sramBase_ + sram_.size()) {
        uint32_t o = a - sramBase_;
        return static_cast<uint32_t>(sram_[o]) | (static_cast<uint32_t>(sram_[o + 1]) << 8) |
               (static_cast<uint32_t>(sram_[o + 2]) << 16) | (static_cast<uint32_t>(sram_[o + 3]) << 24);
    }
    if (bridge_ && a >= 0xE0100000u && a <= 0xE01000FFu) {
        return bridge_->readBridgeReg(a - 0xE0100000u);
    }
    return 0;
}

void UniversalEngine::writeMem32(uint32_t addr, uint32_t value) {
    uint32_t a = addr & ~3u;
    if (a >= sramBase_ && a + 3 < sramBase_ + sram_.size()) {
        uint32_t o = a - sramBase_;
        sram_[o] = static_cast<uint8_t>(value & 0xFF);
        sram_[o + 1] = static_cast<uint8_t>((value >> 8) & 0xFF);
        sram_[o + 2] = static_cast<uint8_t>((value >> 16) & 0xFF);
        sram_[o + 3] = static_cast<uint8_t>((value >> 24) & 0xFF);
        if (debugHook_) debugHook_->onMemAccess(this, MemSpace::Unified, a, 4, value, true);
        return;
    }
    if (bridge_ && a >= 0xE0100000u && a <= 0xE01000FFu) {
        bridge_->writeBridgeReg(a - 0xE0100000u, value);
    }
}

std::string UniversalEngine::disassembleAt(uint32_t addr) const {
    if (addr < code_.size()) return code_[addr].text;
    return "NOP";
}

std::vector<MemRegionInfo> UniversalEngine::memoryRegions() const {
    return {
        {"SRAM", sramBase_, 65536},
        {"BopBridge Sensors", 0xE0100000u, 256},
    };
}

std::string UniversalEngine::takeUartOutput() {
    std::string s = uartOut_;
    uartOut_.clear();
    return s;
}

uint64_t UniversalEngine::readGpioOutputMask() const {
    auto it = ports_.find(0);
    return (it != ports_.end()) ? it->second : 0ULL;
}

uint64_t UniversalEngine::readGpioDirMask() const {
    auto it = ports_.find(1);
    return (it != ports_.end()) ? it->second : 0xFFFFFFFFULL;
}

void UniversalEngine::writeGpioInputMask(uint64_t externalHighMask, uint64_t drivenMask) {
    uint32_t drv = static_cast<uint32_t>(drivenMask & 0xFFFFFFFFu);
    uint32_t ext = static_cast<uint32_t>(externalHighMask & 0xFFFFFFFFu) & drv;
    ports_[0] = (ports_[0] & ~drv) | ext;
}

std::unique_ptr<IMcuEngine> createEngineForMcu(const std::string& mcuId) {
    const McuEntry* m = McuCatalog::findById(mcuId);
    if (!m) return std::make_unique<Arm7Engine>("lpc2148", 60);

    if (m->family.find("MCS-51") != std::string::npos) {
        return std::make_unique<Mcs51Engine>(m->id, m->clockMHz);
    }
    if (m->family == "AVR") {
        return std::make_unique<Avr8Engine>(m->id, m->clockMHz);
    }
    if (m->id == "z80") {
        return std::make_unique<Z80Engine>(m->id, m->clockMHz);
    }
    if (m->core.find("RV32") != std::string::npos || m->core.find("RV64") != std::string::npos) {
        return std::make_unique<RiscVEngine>(m->id, m->clockMHz);
    }
    if (m->archGroup == ArchGroup::ArmCortexM) {
        return std::make_unique<Arm7Engine>(m->id, m->clockMHz);
    }
    return std::make_unique<UniversalEngine>(m->id);
}

} // namespace bopcore

