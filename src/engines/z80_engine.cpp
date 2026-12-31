#include "z80_engine.h"
#include <algorithm>
#include <cctype>
#include <map>
#include <sstream>

namespace bopcore {

namespace {

std::string trimZ(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::string upZ(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return s;
}

int regZ80(const std::string& s) {
    std::string u = upZ(trimZ(s));
    if (u == "B") return 0;
    if (u == "C") return 1;
    if (u == "D") return 2;
    if (u == "E") return 3;
    if (u == "H") return 4;
    if (u == "L") return 5;
    if (u == "F") return 6;
    if (u == "A") return 7;
    return -1;
}

uint16_t parseNumZ(std::string s) {
    s = upZ(trimZ(s));
    if (s.size() >= 2 && s.front() == '(' && s.back() == ')') {
        s = trimZ(s.substr(1, s.size() - 2));
    }
    if (s.empty()) return 0;
    if (s.back() == 'H' && s.size() > 1) {
        return static_cast<uint16_t>(std::strtoul(s.substr(0, s.size() - 1).c_str(), nullptr, 16));
    }
    return static_cast<uint16_t>(std::strtoul(s.c_str(), nullptr, 0));
}

} // namespace

Z80Engine::Z80Engine(std::string devId, int clkMHz)
    : devId_(std::move(devId)), clockMHz_(clkMHz) {
    reset();
}

void Z80Engine::reset() {
    r_.fill(0);
    prevR_.fill(0);
    sp_ = 0xFFFF;
    ix_ = iy_ = pc_ = prevPc_ = 0;
    mem_.fill(0);
    ports_.fill(0);
    cycles_ = 0;
    halted_ = false;
    haltReason_.clear();
    uartOut_.clear();
}

void Z80Engine::setFlagsSZ(uint8_t v, bool carry) {
    uint8_t f = 0;
    if (v & 0x80) f |= 0x80; // S
    if (v == 0) f |= 0x40;   // Z
    if (carry) f |= 0x01;    // C
    r_[6] = f;
}

AssembleOutput Z80Engine::assemble(const std::string& source) {
    reset();
    code_.clear();
    AssembleOutput out;
    std::istringstream ss(source);
    std::string raw;
    int lineNo = 0;
    uint16_t pc = 0;
    std::map<std::string, uint16_t> labels;

    struct Parsed { int line; uint16_t addr; std::string mnem; std::string op1; std::string op2; std::string orig; };
    std::vector<Parsed> parsed;

    while (std::getline(ss, raw)) {
        lineNo++;
        size_t semi = raw.find(';');
        std::string code = trimZ(semi == std::string::npos ? raw : raw.substr(0, semi));
        if (code.empty()) continue;

        size_t colon = code.find(':');
        if (colon != std::string::npos) {
            labels[upZ(trimZ(code.substr(0, colon)))] = pc;
            code = trimZ(code.substr(colon + 1));
            if (code.empty()) continue;
        }
        std::istringstream ls(code);
        std::string mnem;
        ls >> mnem;
        std::string um = upZ(mnem);
        if (um == "ORG" || um == "END") continue;
        std::string rest;
        std::getline(ls, rest);
        std::string op1, op2;
        size_t comma = rest.find(',');
        if (comma == std::string::npos) op1 = trimZ(rest);
        else { op1 = trimZ(rest.substr(0, comma)); op2 = trimZ(rest.substr(comma + 1)); }
        parsed.push_back({lineNo, pc, um, op1, op2, code});
        pc++;
    }

    for (const auto& p : parsed) {
        Insn ins;
        ins.addr = p.addr;
        ins.text = p.orig;
        int r1 = regZ80(p.op1), r2 = regZ80(p.op2);

        if (p.mnem == "NOP") ins.op = Op::NOP;
        else if (p.mnem == "HALT") ins.op = Op::HALT;
        else if (p.mnem == "LD" && r1 >= 0 && r2 >= 0) {
            ins.op = Op::LD_R_R; ins.r1 = static_cast<uint8_t>(r1); ins.r2 = static_cast<uint8_t>(r2);
        } else if (p.mnem == "LD" && r1 >= 0) {
            ins.op = Op::LD_R_IMM; ins.r1 = static_cast<uint8_t>(r1); ins.imm = parseNumZ(p.op2);
        } else if (p.mnem == "ADD") {
            std::string rhs = p.op2.empty() ? p.op1 : p.op2;
            int rr = regZ80(rhs);
            ins.op = (rr >= 0) ? Op::ADD_A_R : Op::ADD_A_IMM;
            ins.r2 = static_cast<uint8_t>(std::max(0, rr));
            ins.imm = parseNumZ(rhs);
        } else if (p.mnem == "SUB") {
            ins.op = (r1 >= 0) ? Op::SUB_R : Op::SUB_IMM;
            ins.r2 = static_cast<uint8_t>(std::max(0, r1));
            ins.imm = parseNumZ(p.op1);
        } else if (p.mnem == "AND") {
            ins.op = (r1 >= 0) ? Op::AND_R : Op::AND_IMM;
            ins.r2 = static_cast<uint8_t>(std::max(0, r1));
            ins.imm = parseNumZ(p.op1);
        } else if (p.mnem == "OR") {
            ins.op = (r1 >= 0) ? Op::OR_R : Op::OR_IMM;
            ins.r2 = static_cast<uint8_t>(std::max(0, r1));
            ins.imm = parseNumZ(p.op1);
        } else if (p.mnem == "XOR") {
            ins.op = (r1 >= 0) ? Op::XOR_R : Op::XOR_IMM;
            ins.r2 = static_cast<uint8_t>(std::max(0, r1));
            ins.imm = parseNumZ(p.op1);
        } else if (p.mnem == "INC" && r1 >= 0) {
            ins.op = Op::INC_R; ins.r1 = static_cast<uint8_t>(r1);
        } else if (p.mnem == "DEC" && r1 >= 0) {
            ins.op = Op::DEC_R; ins.r1 = static_cast<uint8_t>(r1);
        } else if (p.mnem == "JP" || p.mnem == "JR" || p.mnem == "DJNZ") {
            std::string tgt = p.op2.empty() ? p.op1 : p.op2;
            std::string ut = upZ(tgt);
            ins.op = (p.mnem == "DJNZ") ? Op::DJNZ : Op::JP;
            ins.imm = labels.count(ut) ? labels[ut] : parseNumZ(tgt);
        } else if (p.mnem == "CALL") {
            std::string ut = upZ(p.op1);
            ins.op = Op::CALL;
            ins.imm = labels.count(ut) ? labels[ut] : parseNumZ(p.op1);
        } else if (p.mnem == "RET") {
            ins.op = Op::RET;
        } else if (p.mnem == "OUT") {
            ins.op = Op::OUT_PORT;
            ins.imm = parseNumZ(p.op1);
        } else if (p.mnem == "IN" && r1 >= 0) {
            ins.op = Op::IN_PORT;
            ins.r1 = static_cast<uint8_t>(r1);
            ins.imm = parseNumZ(p.op2);
        }

        code_.push_back(ins);
        out.codeAddrs.push_back(p.addr);
        out.addrToLine.push_back({p.addr, p.line});
        out.lineToAddr.push_back({p.line, p.addr});
    }

    out.success = true;
    out.entryPoint = 0;
    out.codeSize = static_cast<uint32_t>(code_.size() * 2);
    out.messages.push_back({0, false, "Z80 assembled " + std::to_string(code_.size()) + " instruction(s)."});
    return out;
}

bool Z80Engine::step() {
    if (halted_) return false;
    if (pc_ >= code_.size()) {
        halted_ = true;
        haltReason_ = "Program end reached (Z80).";
        return false;
    }
    if (debugHook_) debugHook_->onInstruction(this, pc_, cycles_);

    prevR_ = r_;
    prevPc_ = pc_;
    const Insn& in = code_[pc_];
    uint16_t nextPc = pc_ + 1;

    switch (in.op) {
        case Op::NOP: break;
        case Op::LD_R_IMM: r_[in.r1] = static_cast<uint8_t>(in.imm); break;
        case Op::LD_R_R: r_[in.r1] = r_[in.r2]; break;
        case Op::ADD_A_IMM: {
            uint16_t s = r_[7] + (in.imm & 0xFF);
            r_[7] = static_cast<uint8_t>(s);
            setFlagsSZ(r_[7], s > 0xFF);
            break;
        }
        case Op::ADD_A_R: {
            uint16_t s = r_[7] + r_[in.r2];
            r_[7] = static_cast<uint8_t>(s);
            setFlagsSZ(r_[7], s > 0xFF);
            break;
        }
        case Op::SUB_IMM: {
            uint8_t v = static_cast<uint8_t>(in.imm);
            bool c = r_[7] < v;
            r_[7] = r_[7] - v;
            setFlagsSZ(r_[7], c);
            break;
        }
        case Op::SUB_R: {
            bool c = r_[7] < r_[in.r2];
            r_[7] = r_[7] - r_[in.r2];
            setFlagsSZ(r_[7], c);
            break;
        }
        case Op::AND_IMM: r_[7] &= static_cast<uint8_t>(in.imm); setFlagsSZ(r_[7]); break;
        case Op::AND_R: r_[7] &= r_[in.r2]; setFlagsSZ(r_[7]); break;
        case Op::OR_IMM: r_[7] |= static_cast<uint8_t>(in.imm); setFlagsSZ(r_[7]); break;
        case Op::OR_R: r_[7] |= r_[in.r2]; setFlagsSZ(r_[7]); break;
        case Op::XOR_IMM: r_[7] ^= static_cast<uint8_t>(in.imm); setFlagsSZ(r_[7]); break;
        case Op::XOR_R: r_[7] ^= r_[in.r2]; setFlagsSZ(r_[7]); break;
        case Op::INC_R: r_[in.r1]++; setFlagsSZ(r_[in.r1], (r_[6] & 1) != 0); break;
        case Op::DEC_R: r_[in.r1]--; setFlagsSZ(r_[in.r1], (r_[6] & 1) != 0); break;
        case Op::JP:
        case Op::JR:
            nextPc = in.imm;
            break;
        case Op::DJNZ:
            r_[0]--;
            if (r_[0] != 0) nextPc = in.imm;
            break;
        case Op::CALL:
            mem_[--sp_] = static_cast<uint8_t>((nextPc >> 8) & 0xFF);
            mem_[--sp_] = static_cast<uint8_t>(nextPc & 0xFF);
            nextPc = in.imm;
            break;
        case Op::RET: {
            uint16_t lo = mem_[sp_++];
            uint16_t hi = mem_[sp_++];
            nextPc = (hi << 8) | lo;
            break;
        }
        case Op::OUT_PORT:
            ports_[in.imm & 0xFF] = r_[7];
            if ((in.imm & 0xFF) == 0x00) uartOut_.push_back(static_cast<char>(r_[7]));
            if ((in.imm & 0xFF) == 0x05 && bridge_) bridge_->writeDacSample(static_cast<uint32_t>(r_[7]) << 4);
            break;
        case Op::IN_PORT:
            if (bridge_ && (in.imm & 0xFF) == 0x02) r_[in.r1] = static_cast<uint8_t>(bridge_->readTempDeciC() / 10);
            else if (bridge_ && (in.imm & 0xFF) == 0x04) r_[in.r1] = static_cast<uint8_t>(bridge_->readMicAdcSample() >> 4);
            else r_[in.r1] = ports_[in.imm & 0xFF];
            break;
        case Op::HALT:
            halted_ = true;
            haltReason_ = "Halted (Z80 HALT).";
            cycles_ += 4;
            return false;
    }

    pc_ = nextPc;
    cycles_ += 4;
    return true;
}

std::vector<RegValue> Z80Engine::getRegisters() const {
    return {
        {"A", r_[7], prevR_[7], 8, "Accumulator"},
        {"F", r_[6], prevR_[6], 8, "Flags"},
        {"B", r_[0], prevR_[0], 8, ""},
        {"C", r_[1], prevR_[1], 8, ""},
        {"D", r_[2], prevR_[2], 8, ""},
        {"E", r_[3], prevR_[3], 8, ""},
        {"H", r_[4], prevR_[4], 8, ""},
        {"L", r_[5], prevR_[5], 8, ""},
        {"IX", ix_, ix_, 16, "Index X"},
        {"IY", iy_, iy_, 16, "Index Y"},
        {"SP", sp_, sp_, 16, "Stack Pointer"},
        {"PC", pc_, prevPc_, 16, "Program Counter"},
    };
}

std::vector<RegValue> Z80Engine::getStatusFlags() const {
    uint8_t f = r_[6];
    return {
        {"F", f, prevR_[6], 8, "Status (S Z - H - P/V N C)"},
        {"S", (f >> 7) & 1u, (prevR_[6] >> 7) & 1u, 1, "Sign"},
        {"Z", (f >> 6) & 1u, (prevR_[6] >> 6) & 1u, 1, "Zero"},
        {"H", (f >> 4) & 1u, (prevR_[6] >> 4) & 1u, 1, "Half Carry"},
        {"P/V", (f >> 2) & 1u, (prevR_[6] >> 2) & 1u, 1, "Parity / Overflow"},
        {"N", (f >> 1) & 1u, (prevR_[6] >> 1) & 1u, 1, "Add/Subtract"},
        {"C", f & 1u, prevR_[6] & 1u, 1, "Carry"},
    };
}

bool Z80Engine::setRegister(const std::string& name, uint32_t value) {
    auto setR = [&](int idx) {
        prevR_[idx] = r_[idx];
        r_[idx] = static_cast<uint8_t>(value & 0xFFu);
        return true;
    };
    if (name == "B") return setR(0);
    if (name == "C") return setR(1);
    if (name == "D") return setR(2);
    if (name == "E") return setR(3);
    if (name == "H") return setR(4);
    if (name == "L") return setR(5);
    if (name == "F") return setR(6);
    if (name == "A") return setR(7);
    if (name == "IX") { ix_ = static_cast<uint16_t>(value & 0xFFFFu); return true; }
    if (name == "IY") { iy_ = static_cast<uint16_t>(value & 0xFFFFu); return true; }
    if (name == "SP") { sp_ = static_cast<uint16_t>(value & 0xFFFFu); return true; }
    if (name == "PC") { prevPc_ = pc_; pc_ = static_cast<uint16_t>(value & 0xFFFFu); return true; }
    return false;
}

bool Z80Engine::setStatusFlag(const std::string& name, uint32_t value) {
    prevR_[6] = r_[6];
    if (name == "F") { r_[6] = static_cast<uint8_t>(value & 0xFFu); return true; }
    auto setBit = [&](int b) {
        if (value) r_[6] |= static_cast<uint8_t>(1u << b);
        else r_[6] &= static_cast<uint8_t>(~(1u << b));
        return true;
    };
    if (name == "S") return setBit(7);
    if (name == "Z") return setBit(6);
    if (name == "H") return setBit(4);
    if (name == "P/V") return setBit(2);
    if (name == "N") return setBit(1);
    if (name == "C") return setBit(0);
    return false;
}

uint32_t Z80Engine::readMem32(uint32_t addr) const {
    uint16_t a = static_cast<uint16_t>(addr);
    return static_cast<uint32_t>(mem_[a]) |
           (static_cast<uint32_t>(mem_[static_cast<uint16_t>(a + 1)]) << 8) |
           (static_cast<uint32_t>(mem_[static_cast<uint16_t>(a + 2)]) << 16) |
           (static_cast<uint32_t>(mem_[static_cast<uint16_t>(a + 3)]) << 24);
}

void Z80Engine::writeMem32(uint32_t addr, uint32_t value) {
    uint16_t a = static_cast<uint16_t>(addr);
    mem_[a] = static_cast<uint8_t>(value & 0xFF);
    mem_[static_cast<uint16_t>(a + 1)] = static_cast<uint8_t>((value >> 8) & 0xFF);
    mem_[static_cast<uint16_t>(a + 2)] = static_cast<uint8_t>((value >> 16) & 0xFF);
    mem_[static_cast<uint16_t>(a + 3)] = static_cast<uint8_t>((value >> 24) & 0xFF);
    if (debugHook_) debugHook_->onMemAccess(this, MemSpace::Unified, a, 4, value, true);
}

std::string Z80Engine::disassembleAt(uint32_t addr) const {
    if (addr < code_.size()) return code_[addr].text;
    return "NOP";
}

std::vector<MemRegionInfo> Z80Engine::memoryRegions() const {
    return {{"64KB Address Space", 0x0000u, 65536}};
}

std::string Z80Engine::takeUartOutput() {
    std::string s = uartOut_;
    uartOut_.clear();
    return s;
}

} // namespace bopcore

