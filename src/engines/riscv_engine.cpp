#include "riscv_engine.h"
#include <algorithm>
#include <cctype>
#include <map>
#include <sstream>

namespace bopcore {

namespace {

std::string trimRV(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::string upRV(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return s;
}

int regRV(const std::string& s) {
    std::string u = upRV(trimRV(s));
    if (u == "ZERO") return 0;
    if (u == "RA") return 1;
    if (u == "SP") return 2;
    if (u == "GP") return 3;
    if (u == "TP") return 4;
    if (u == "T0") return 5;
    if (u == "T1") return 6;
    if (u == "T2") return 7;
    if (u == "S0" || u == "FP") return 8;
    if (u == "S1") return 9;
    if (u.size() == 2 && u[0] == 'A' && u[1] >= '0' && u[1] <= '7') return 10 + (u[1] - '0');
    if (u.size() >= 2 && u[0] == 'X') {
        int n = std::atoi(u.substr(1).c_str());
        if (n >= 0 && n <= 31) return n;
    }
    return -1;
}

uint32_t numRV(const std::string& s) {
    return static_cast<uint32_t>(std::strtoul(trimRV(s).c_str(), nullptr, 0));
}

} // namespace

RiscVEngine::RiscVEngine(std::string devId, int clkMHz)
    : devId_(std::move(devId)), clockMHz_(clkMHz), sram_(64 * 1024, 0) {
    reset();
}

void RiscVEngine::reset() {
    x_.fill(0);
    x_[2] = 0x20010000u; // SP top of 64KB SRAM
    prevX_ = x_;
    pc_ = prevPc_ = 0;
    mstatus_ = prevMstatus_ = 0x1800u;
    mie_ = mtvec_ = mepc_ = mcause_ = mip_ = mscratch_ = 0;
    std::fill(sram_.begin(), sram_.end(), 0);
    mmio_.clear();
    cycles_ = 0;
    halted_ = false;
    haltReason_.clear();
    uartOut_.clear();
}

AssembleOutput RiscVEngine::assemble(const std::string& source) {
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
        size_t hash = raw.find('#');
        size_t cut = std::min(semi, hash);
        std::string code = trimRV(cut == std::string::npos ? raw : raw.substr(0, cut));
        if (code.empty()) continue;

        size_t colon = code.find(':');
        if (colon != std::string::npos) {
            labels[upRV(trimRV(code.substr(0, colon)))] = pc;
            code = trimRV(code.substr(colon + 1));
            if (code.empty()) continue;
        }
        std::istringstream ls(code);
        std::string mnem;
        ls >> mnem;
        std::string um = upRV(mnem);
        if (!um.empty() && um[0] == '.') continue;

        std::string rest;
        std::getline(ls, rest);
        std::vector<std::string> ops;
        std::stringstream rs(rest);
        std::string op;
        while (std::getline(rs, op, ',')) {
            op = trimRV(op);
            if (!op.empty()) ops.push_back(op);
        }
        parsed.push_back({lineNo, pc, um, ops, code});
        pc += 4;
    }

    for (const auto& p : parsed) {
        Insn ins;
        ins.addr = p.addr;
        ins.text = p.orig;
        auto getR = [&](size_t idx) { return idx < p.ops.size() ? std::max(0, regRV(p.ops[idx])) : 0; };

        if (p.mnem == "NOP") ins.op = Op::NOP;
        else if (p.mnem == "EBREAK" || p.mnem == "ECALL" || p.mnem == "HALT") ins.op = Op::EBREAK;
        else if (p.mnem == "LI" && p.ops.size() >= 2) {
            ins.op = Op::LI; ins.rd = static_cast<uint8_t>(getR(0));
            ins.imm = static_cast<int32_t>(numRV(p.ops[1]));
        } else if (p.mnem == "MV" && p.ops.size() >= 2) {
            ins.op = Op::MV; ins.rd = static_cast<uint8_t>(getR(0)); ins.rs1 = static_cast<uint8_t>(getR(1));
        } else if ((p.mnem == "ADD" || p.mnem == "SUB" || p.mnem == "MUL" ||
                    p.mnem == "AND" || p.mnem == "OR" || p.mnem == "XOR") && p.ops.size() >= 3) {
            ins.op = (p.mnem == "ADD") ? Op::ADD : (p.mnem == "SUB") ? Op::SUB :
                     (p.mnem == "MUL") ? Op::MUL : (p.mnem == "AND") ? Op::AND :
                     (p.mnem == "OR") ? Op::OR : Op::XOR;
            ins.rd = static_cast<uint8_t>(getR(0));
            ins.rs1 = static_cast<uint8_t>(getR(1));
            ins.rs2 = static_cast<uint8_t>(getR(2));
        } else if (p.mnem == "ADDI" && p.ops.size() >= 3) {
            ins.op = Op::ADDI; ins.rd = static_cast<uint8_t>(getR(0));
            ins.rs1 = static_cast<uint8_t>(getR(1));
            ins.imm = static_cast<int32_t>(numRV(p.ops[2]));
        } else if ((p.mnem == "LW" || p.mnem == "SW") && p.ops.size() >= 2) {
            ins.op = (p.mnem == "LW") ? Op::LW : Op::SW;
            ins.rd = static_cast<uint8_t>(getR(0));
            ins.rs2 = ins.rd;
            size_t lp = p.ops[1].find('('), rp = p.ops[1].find(')');
            if (lp != std::string::npos && rp != std::string::npos && rp > lp) {
                ins.imm = static_cast<int32_t>(numRV(p.ops[1].substr(0, lp)));
                ins.rs1 = static_cast<uint8_t>(std::max(0, regRV(p.ops[1].substr(lp + 1, rp - lp - 1))));
            }
        } else if ((p.mnem == "J" || p.mnem == "JAL") && !p.ops.empty()) {
            ins.op = Op::JAL;
            std::string tgt = (p.ops.size() >= 2) ? p.ops[1] : p.ops[0];
            ins.rd = (p.ops.size() >= 2) ? static_cast<uint8_t>(getR(0)) : 0;
            std::string ut = upRV(tgt);
            ins.imm = labels.count(ut) ? static_cast<int32_t>(labels[ut]) : static_cast<int32_t>(numRV(tgt));
        } else if ((p.mnem == "BEQ" || p.mnem == "BNE" || p.mnem == "BLT" || p.mnem == "BGE") && p.ops.size() >= 3) {
            ins.op = (p.mnem == "BEQ") ? Op::BEQ : (p.mnem == "BNE") ? Op::BNE :
                     (p.mnem == "BLT") ? Op::BLT : Op::BGE;
            ins.rs1 = static_cast<uint8_t>(getR(0));
            ins.rs2 = static_cast<uint8_t>(getR(1));
            std::string ut = upRV(p.ops[2]);
            ins.imm = labels.count(ut) ? static_cast<int32_t>(labels[ut]) : static_cast<int32_t>(numRV(p.ops[2]));
        }

        code_.push_back(ins);
        out.codeAddrs.push_back(p.addr);
        out.addrToLine.push_back({p.addr, p.line});
        out.lineToAddr.push_back({p.line, p.addr});
    }

    out.success = true;
    out.entryPoint = 0;
    out.codeSize = static_cast<uint32_t>(code_.size() * 4);
    out.messages.push_back({0, false, "RISC-V RV32 assembled " + std::to_string(code_.size()) + " instruction(s)."});
    return out;
}

bool RiscVEngine::step() {
    if (halted_) return false;
    uint32_t idx = pc_ / 4;
    if (idx >= code_.size()) {
        halted_ = true;
        haltReason_ = "Program end reached (RISC-V).";
        return false;
    }
    if (debugHook_) debugHook_->onInstruction(this, pc_, cycles_);

    prevX_ = x_;
    prevPc_ = pc_;
    const Insn& in = code_[idx];
    uint32_t nextPc = pc_ + 4;

    switch (in.op) {
        case Op::NOP: break;
        case Op::LI: x_[in.rd] = static_cast<uint32_t>(in.imm); break;
        case Op::MV: x_[in.rd] = x_[in.rs1]; break;
        case Op::ADD: x_[in.rd] = x_[in.rs1] + x_[in.rs2]; break;
        case Op::SUB: x_[in.rd] = x_[in.rs1] - x_[in.rs2]; break;
        case Op::MUL: x_[in.rd] = x_[in.rs1] * x_[in.rs2]; break;
        case Op::AND: x_[in.rd] = x_[in.rs1] & x_[in.rs2]; break;
        case Op::OR:  x_[in.rd] = x_[in.rs1] | x_[in.rs2]; break;
        case Op::XOR: x_[in.rd] = x_[in.rs1] ^ x_[in.rs2]; break;
        case Op::ADDI: x_[in.rd] = x_[in.rs1] + static_cast<uint32_t>(in.imm); break;
        case Op::LW: x_[in.rd] = readMem32(x_[in.rs1] + static_cast<uint32_t>(in.imm)); break;
        case Op::SW: writeMem32(x_[in.rs1] + static_cast<uint32_t>(in.imm), x_[in.rs2]); break;
        case Op::JAL:
            if (in.rd != 0) x_[in.rd] = nextPc;
            nextPc = static_cast<uint32_t>(in.imm);
            break;
        case Op::BEQ: if (x_[in.rs1] == x_[in.rs2]) nextPc = static_cast<uint32_t>(in.imm); break;
        case Op::BNE: if (x_[in.rs1] != x_[in.rs2]) nextPc = static_cast<uint32_t>(in.imm); break;
        case Op::BLT: if (static_cast<int32_t>(x_[in.rs1]) < static_cast<int32_t>(x_[in.rs2])) nextPc = static_cast<uint32_t>(in.imm); break;
        case Op::BGE: if (static_cast<int32_t>(x_[in.rs1]) >= static_cast<int32_t>(x_[in.rs2])) nextPc = static_cast<uint32_t>(in.imm); break;
        case Op::EBREAK:
            halted_ = true;
            haltReason_ = "Halted (RISC-V EBREAK).";
            cycles_ += 1;
            return false;
    }

    x_[0] = 0; // x0 hardwired zero
    pc_ = nextPc;
    cycles_ += 1;
    return true;
}

std::vector<RegValue> RiscVEngine::getRegisters() const {
    static const char* abi[32] = {
        "x0(zero)", "x1(ra)", "x2(sp)", "x3(gp)", "x4(tp)", "x5(t0)", "x6(t1)", "x7(t2)",
        "x8(s0)", "x9(s1)", "x10(a0)", "x11(a1)", "x12(a2)", "x13(a3)", "x14(a4)", "x15(a5)",
        "x16(a6)", "x17(a7)", "x18(s2)", "x19(s3)", "x20(s4)", "x21(s5)", "x22(s6)", "x23(s7)",
        "x24(s8)", "x25(s9)", "x26(s10)", "x27(s11)", "x28(t3)", "x29(t4)", "x30(t5)", "x31(t6)"
    };
    std::vector<RegValue> regs;
    int count = (devId_ == "ch32v003") ? 16 : 32; // RV32EC has 16 GPRs
    regs.reserve(count + 7);
    for (int i = 0; i < count; ++i) {
        regs.push_back({abi[i], x_[i], prevX_[i], 32, (i == 0) ? "Hardwired Zero" : "", (i != 0)});
    }
    regs.push_back({"PC", pc_, prevPc_, 32, "Program Counter"});
    regs.push_back({"mie", mie_, mie_, 32, "Machine Interrupt Enable CSR (0x304)"});
    regs.push_back({"mtvec", mtvec_, mtvec_, 32, "Machine Trap-Vector Base CSR (0x305)"});
    regs.push_back({"mscratch", mscratch_, mscratch_, 32, "Machine Scratch CSR (0x340)"});
    regs.push_back({"mepc", mepc_, mepc_, 32, "Machine Exception PC CSR (0x341)"});
    regs.push_back({"mcause", mcause_, mcause_, 32, "Machine Trap Cause CSR (0x342)"});
    regs.push_back({"mip", mip_, mip_, 32, "Machine Interrupt Pending CSR (0x344)"});
    return regs;
}

std::vector<RegValue> RiscVEngine::getStatusFlags() const {
    return {
        {"mstatus", mstatus_, prevMstatus_, 32, "Machine Status CSR (0x300)"},
        {"MIE", (mstatus_ >> 3) & 1u, (prevMstatus_ >> 3) & 1u, 1, "Global Machine Int Enable (bit 3)"},
        {"MPIE", (mstatus_ >> 7) & 1u, (prevMstatus_ >> 7) & 1u, 1, "Previous MIE (bit 7)"},
        {"MPP", (mstatus_ >> 11) & 3u, (prevMstatus_ >> 11) & 3u, 2, "Previous Privilege Mode (bits 12:11)"},
    };
}

bool RiscVEngine::setRegister(const std::string& name, uint32_t value) {
    static const char* abi[32] = {
        "x0(zero)", "x1(ra)", "x2(sp)", "x3(gp)", "x4(tp)", "x5(t0)", "x6(t1)", "x7(t2)",
        "x8(s0)", "x9(s1)", "x10(a0)", "x11(a1)", "x12(a2)", "x13(a3)", "x14(a4)", "x15(a5)",
        "x16(a6)", "x17(a7)", "x18(s2)", "x19(s3)", "x20(s4)", "x21(s5)", "x22(s6)", "x23(s7)",
        "x24(s8)", "x25(s9)", "x26(s10)", "x27(s11)", "x28(t3)", "x29(t4)", "x30(t5)", "x31(t6)"
    };
    if (name == "x0(zero)" || name == "x0" || name == "zero") return false; // hardwired 0
    for (int i = 1; i < 32; ++i) {
        if (name == abi[i] || name == ("x" + std::to_string(i))) {
            prevX_[i] = x_[i];
            x_[i] = value;
            return true;
        }
    }
    if (name == "PC") { prevPc_ = pc_; pc_ = value; return true; }
    if (name == "mstatus") { return setStatusFlag("mstatus", value); }
    if (name == "mie") { mie_ = value; return true; }
    if (name == "mtvec") { mtvec_ = value; return true; }
    if (name == "mscratch") { mscratch_ = value; return true; }
    if (name == "mepc") { mepc_ = value; return true; }
    if (name == "mcause") { mcause_ = value; return true; }
    if (name == "mip") { mip_ = value; return true; }
    return false;
}

bool RiscVEngine::setStatusFlag(const std::string& name, uint32_t value) {
    prevMstatus_ = mstatus_;
    if (name == "mstatus") { mstatus_ = value; return true; }
    if (name == "MIE") { if (value) mstatus_ |= (1u << 3); else mstatus_ &= ~(1u << 3); return true; }
    if (name == "MPIE") { if (value) mstatus_ |= (1u << 7); else mstatus_ &= ~(1u << 7); return true; }
    if (name == "MPP") { mstatus_ = (mstatus_ & ~(3u << 11)) | ((value & 3u) << 11); return true; }
    return false;
}

uint8_t RiscVEngine::readMem8(uint32_t addr) const {
    if (addr >= 0x20000000u && addr < 0x20000000u + sram_.size()) {
        return sram_[addr - 0x20000000u];
    }
    return static_cast<uint8_t>(readMem32(addr & ~3u) >> ((addr & 3u) * 8u));
}

uint32_t RiscVEngine::readMem32(uint32_t addr) const {
    uint32_t a = addr & ~3u;
    if (a >= 0x20000000u && a + 3 < 0x20000000u + sram_.size()) {
        uint32_t o = a - 0x20000000u;
        return static_cast<uint32_t>(sram_[o]) | (static_cast<uint32_t>(sram_[o + 1]) << 8) |
               (static_cast<uint32_t>(sram_[o + 2]) << 16) | (static_cast<uint32_t>(sram_[o + 3]) << 24);
    }
    if (bridge_ && a >= 0xE0100000u && a <= 0xE01000FFu) {
        return bridge_->readBridgeReg(a - 0xE0100000u);
    }
    auto it = mmio_.find(a);
    return it != mmio_.end() ? it->second : 0;
}

void RiscVEngine::writeMem32(uint32_t addr, uint32_t value) {
    uint32_t a = addr & ~3u;
    if (a >= 0x20000000u && a + 3 < 0x20000000u + sram_.size()) {
        uint32_t o = a - 0x20000000u;
        sram_[o] = static_cast<uint8_t>(value & 0xFF);
        sram_[o + 1] = static_cast<uint8_t>((value >> 8) & 0xFF);
        sram_[o + 2] = static_cast<uint8_t>((value >> 16) & 0xFF);
        sram_[o + 3] = static_cast<uint8_t>((value >> 24) & 0xFF);
        if (debugHook_) debugHook_->onMemAccess(this, MemSpace::Unified, a, 4, value, true);
        return;
    }
    if (a == 0xE000C000u) {
        uartOut_.push_back(static_cast<char>(value & 0xFF));
        return;
    }
    if (bridge_ && a >= 0xE0100000u && a <= 0xE01000FFu) {
        bridge_->writeBridgeReg(a - 0xE0100000u, value);
        return;
    }
    mmio_[a] = value;
    if (debugHook_) debugHook_->onMemAccess(this, MemSpace::IO, a, 4, value, true);
}

std::string RiscVEngine::disassembleAt(uint32_t addr) const {
    uint32_t idx = addr / 4;
    if (idx < code_.size()) return code_[idx].text;
    return "NOP";
}

std::vector<MemRegionInfo> RiscVEngine::memoryRegions() const {
    return {
        {"SRAM (0x20000000)", 0x20000000u, 65536},
        {"BopBridge Sensors", 0xE0100000u, 256},
    };
}

std::string RiscVEngine::takeUartOutput() {
    std::string s = uartOut_;
    uartOut_.clear();
    return s;
}

uint64_t RiscVEngine::readGpioOutputMask() const {
    auto it = mmio_.find(0xE0028000u);
    if (it != mmio_.end()) return it->second;
    auto it2 = mmio_.find(0x60004004u);
    return (it2 != mmio_.end()) ? it2->second : 0ULL;
}

uint64_t RiscVEngine::readGpioDirMask() const {
    auto it = mmio_.find(0xE0028008u);
    if (it != mmio_.end()) return it->second;
    auto it2 = mmio_.find(0x60004020u);
    return (it2 != mmio_.end()) ? it2->second : 0xFFFFFFFFULL;
}

void RiscVEngine::writeGpioInputMask(uint64_t externalHighMask, uint64_t drivenMask) {
    uint32_t dir = static_cast<uint32_t>(readGpioDirMask() & 0xFFFFFFFFu);
    uint32_t drv = static_cast<uint32_t>(drivenMask & 0xFFFFFFFFu) & ~dir;
    uint32_t ext = static_cast<uint32_t>(externalHighMask & 0xFFFFFFFFu) & drv;
    mmio_[0x6000403Cu] = (mmio_[0x6000403Cu] & ~drv) | ext;
    mmio_[0xE0028000u] = (mmio_[0xE0028000u] & ~drv) | ext;
}

} // namespace bopcore

