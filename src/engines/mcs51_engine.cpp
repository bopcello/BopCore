#include "mcs51_engine.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <map>
#include <sstream>

namespace bopcore {

namespace {

std::string trim51(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::string upper51(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return s;
}

uint32_t parseNum51(const std::string& tok) {
    std::string t = trim51(tok);
    if (!t.empty() && t[0] == '#') t = trim51(t.substr(1));
    if (t.empty()) return 0;
    std::string u = upper51(t);
    if (u.back() == 'H' && u.size() > 1) {
        return static_cast<uint32_t>(std::strtoul(u.substr(0, u.size() - 1).c_str(), nullptr, 16));
    }
    return static_cast<uint32_t>(std::strtoul(t.c_str(), nullptr, 0));
}

uint8_t sfrAddrByName(const std::string& name) {
    std::string u = upper51(trim51(name));
    if (u == "P0") return 0x80;
    if (u == "SP") return 0x81;
    if (u == "DPL") return 0x82;
    if (u == "DPH") return 0x83;
    if (u == "TCON") return 0x88;
    if (u == "TMOD") return 0x89;
    if (u == "TL0") return 0x8A;
    if (u == "TH0") return 0x8C;
    if (u == "P1") return 0x90;
    if (u == "SCON") return 0x98;
    if (u == "SBUF") return 0x99;
    if (u == "P2") return 0xA0;
    if (u == "IE") return 0xA8;
    if (u == "P3") return 0xB0;
    if (u == "PSW") return 0xD0;
    if (u == "ACC" || u == "A") return 0xE0;
    if (u == "B") return 0xF0;
    if (u == "TEMP") return 0xF1;
    if (u == "IR") return 0xF2;
    if (u == "TOF") return 0xF3;
    if (u == "ADC") return 0xF4;
    if (u == "DAC") return 0xF5;
    return static_cast<uint8_t>(parseNum51(u));
}

int regNum51(const std::string& s) {
    std::string u = upper51(trim51(s));
    if (u.size() == 2 && u[0] == 'R' && u[1] >= '0' && u[1] <= '7') return u[1] - '0';
    return -1;
}

} // namespace

Mcs51Engine::Mcs51Engine(std::string devId, int clkMHz)
    : devId_(std::move(devId)), clockMHz_(clkMHz) {
    reset();
}

void Mcs51Engine::reset() {
    iram_.fill(0);
    sfr_.fill(0);
    xram_.fill(0);
    sfr_[0x80] = 0xFF; // P0
    sfr_[0x81] = 0x07; // SP
    sfr_[0x90] = 0xFF; // P1
    sfr_[0xA0] = 0xFF; // P2
    sfr_[0xB0] = 0xFF; // P3
    prevIram_ = iram_;
    pc_ = 0;
    prevPc_ = 0;
    dptr_ = 0;
    cycles_ = 0;
    halted_ = false;
    haltReason_.clear();
    uartOut_.clear();
}

uint8_t Mcs51Engine::readSfr(uint8_t addr) const {
    if (bridge_) {
        if (addr == 0xF1) return static_cast<uint8_t>(bridge_->readTempDeciC() / 10);
        if (addr == 0xF2) return static_cast<uint8_t>(bridge_->readIrProximity() >> 2);
        if (addr == 0xF3) return static_cast<uint8_t>(bridge_->readTofDistanceMm() >> 4);
        if (addr == 0xF4) return static_cast<uint8_t>(bridge_->readMicAdcSample() >> 4);
    }
    return sfr_[addr];
}

void Mcs51Engine::writeSfr(uint8_t addr, uint8_t val) {
    sfr_[addr] = val;
    if (addr == 0x99) { // SBUF
        uartOut_.push_back(static_cast<char>(val));
    } else if (addr == 0xF5 && bridge_) {
        bridge_->writeDacSample(static_cast<uint32_t>(val) << 4);
    }
}

void Mcs51Engine::updateParity() {
    uint8_t a = sfr_[0xE0];
    int bits = 0;
    for (int i = 0; i < 8; ++i) if (a & (1 << i)) bits++;
    if (bits & 1) sfr_[0xD0] |= 1;
    else sfr_[0xD0] &= ~1u;
}

AssembleOutput Mcs51Engine::assemble(const std::string& source) {
    reset();
    rom_.clear();
    AssembleOutput out;

    struct RawLine { int line; std::string text; };
    std::vector<RawLine> lines;
    std::istringstream ss(source);
    std::string raw;
    int lineNo = 0;
    std::map<std::string, uint16_t> labels;

    // Pass 1: collect labels & instructions
    uint16_t pc = 0;
    struct Parsed { int line; uint16_t addr; std::string mnem; std::string op1; std::string op2; std::string orig; };
    std::vector<Parsed> parsed;

    while (std::getline(ss, raw)) {
        lineNo++;
        size_t semi = raw.find(';');
        std::string code = trim51(semi == std::string::npos ? raw : raw.substr(0, semi));
        if (code.empty()) continue;

        size_t colon = code.find(':');
        if (colon != std::string::npos) {
            std::string lbl = upper51(trim51(code.substr(0, colon)));
            labels[lbl] = pc;
            code = trim51(code.substr(colon + 1));
            if (code.empty()) continue;
        }

        std::istringstream ls(code);
        std::string mnem;
        ls >> mnem;
        std::string um = upper51(mnem);
        if (um == "ORG" || um == "END" || um == "AREA" || um == "ENTRY") continue;

        std::string rest;
        std::getline(ls, rest);
        std::string op1, op2;
        size_t comma = rest.find(',');
        if (comma == std::string::npos) {
            op1 = trim51(rest);
        } else {
            op1 = trim51(rest.substr(0, comma));
            op2 = trim51(rest.substr(comma + 1));
        }
        parsed.push_back({lineNo, pc, um, op1, op2, code});
        pc++;
    }

    // Pass 2: encode
    for (const auto& p : parsed) {
        Insn ins;
        ins.addr = p.addr;
        ins.text = p.orig;
        std::string u1 = upper51(p.op1), u2 = upper51(p.op2);

        if (p.mnem == "NOP") {
            ins.op = Op::NOP; ins.rawBytes = 0x00;
        } else if (p.mnem == "CLR" && u1 == "A") {
            ins.op = Op::CLR_A; ins.rawBytes = 0xE4;
        } else if (p.mnem == "CPL" && u1 == "A") {
            ins.op = Op::CPL_A; ins.rawBytes = 0xF4;
        } else if (p.mnem == "INC") {
            if (u1 == "A") { ins.op = Op::INC_A; ins.rawBytes = 0x04; }
            else { ins.op = Op::INC_R; ins.a = static_cast<uint8_t>(std::max(0, regNum51(u1))); ins.rawBytes = 0x08 + ins.a; }
        } else if (p.mnem == "DEC") {
            if (u1 == "A") { ins.op = Op::DEC_A; ins.rawBytes = 0x14; }
            else { ins.op = Op::DEC_R; ins.a = static_cast<uint8_t>(std::max(0, regNum51(u1))); ins.rawBytes = 0x18 + ins.a; }
        } else if (p.mnem == "MUL") {
            ins.op = Op::MUL_AB; ins.rawBytes = 0xA4;
        } else if (p.mnem == "DIV") {
            ins.op = Op::DIV_AB; ins.rawBytes = 0x84;
        } else if (p.mnem == "MOV") {
            int r1 = regNum51(u1), r2 = regNum51(u2);
            if (u1 == "A" && !p.op2.empty() && p.op2[0] == '#') {
                ins.op = Op::MOV_A_IMM; ins.b = static_cast<uint16_t>(parseNum51(p.op2) & 0xFF);
                ins.rawBytes = 0x74 | (ins.b << 8);
            } else if (u1 == "A" && r2 >= 0) {
                ins.op = Op::MOV_A_R; ins.a = static_cast<uint8_t>(r2); ins.rawBytes = 0xE8 + ins.a;
            } else if (r1 >= 0 && u2 == "A") {
                ins.op = Op::MOV_R_A; ins.a = static_cast<uint8_t>(r1); ins.rawBytes = 0xF8 + ins.a;
            } else if (r1 >= 0) {
                ins.op = Op::MOV_R_IMM; ins.a = static_cast<uint8_t>(r1);
                ins.b = static_cast<uint16_t>(parseNum51(p.op2) & 0xFF);
                ins.rawBytes = (0x78 + ins.a) | (ins.b << 8);
            } else if (u1 == "A") {
                ins.op = Op::MOV_A_SFR; ins.a = sfrAddrByName(u2); ins.rawBytes = 0xE5 | (ins.a << 8);
            } else if (u2 == "A") {
                ins.op = Op::MOV_SFR_A; ins.a = sfrAddrByName(u1); ins.rawBytes = 0xF5 | (ins.a << 8);
            } else {
                ins.op = Op::MOV_SFR_IMM; ins.a = sfrAddrByName(u1);
                ins.b = static_cast<uint16_t>(parseNum51(p.op2) & 0xFF);
                ins.rawBytes = 0x75 | (ins.a << 8) | (ins.b << 16);
            }
        } else if (p.mnem == "ADD" || p.mnem == "ADDC" || p.mnem == "SUBB" ||
                   p.mnem == "ANL" || p.mnem == "ORL" || p.mnem == "XRL") {
            int r2 = regNum51(u2);
            bool isImm = !p.op2.empty() && p.op2[0] == '#';
            if (p.mnem == "ADD" || p.mnem == "ADDC") {
                ins.op = isImm ? Op::ADD_A_IMM : Op::ADD_A_R;
            } else if (p.mnem == "SUBB") {
                ins.op = isImm ? Op::SUBB_A_IMM : Op::SUBB_A_R;
            } else if (p.mnem == "ANL") {
                ins.op = isImm ? Op::ANL_A_IMM : Op::ANL_A_R;
            } else if (p.mnem == "ORL") {
                ins.op = isImm ? Op::ORL_A_IMM : Op::ORL_A_R;
            } else {
                ins.op = isImm ? Op::XRL_A_IMM : Op::XRL_A_R;
            }
            ins.a = static_cast<uint8_t>(std::max(0, r2));
            ins.b = static_cast<uint16_t>(parseNum51(p.op2) & 0xFF);
            ins.rawBytes = 0x24 | (ins.b << 8);
        } else if (p.mnem == "SJMP" || p.mnem == "LJMP" || p.mnem == "AJMP") {
            if (u1 == "$" || (labels.count(u1) && labels[u1] == p.addr)) {
                ins.op = Op::HALT; ins.rawBytes = 0x80FE;
            } else {
                ins.op = Op::SJMP;
                ins.b = labels.count(u1) ? labels[u1] : static_cast<uint16_t>(parseNum51(u1));
                ins.rawBytes = 0x80 | (ins.b << 8);
            }
        } else if (p.mnem == "JZ" || p.mnem == "JNZ") {
            ins.op = (p.mnem == "JZ") ? Op::JZ : Op::JNZ;
            ins.b = labels.count(u1) ? labels[u1] : static_cast<uint16_t>(parseNum51(u1));
            ins.rawBytes = (p.mnem == "JZ" ? 0x60 : 0x70) | (ins.b << 8);
        } else if (p.mnem == "DJNZ") {
            ins.op = Op::DJNZ_R;
            ins.a = static_cast<uint8_t>(std::max(0, regNum51(u1)));
            ins.b = labels.count(u2) ? labels[u2] : static_cast<uint16_t>(parseNum51(u2));
            ins.rawBytes = (0xD8 + ins.a) | (ins.b << 8);
        } else if (p.mnem == "LCALL" || p.mnem == "ACALL") {
            ins.op = Op::LCALL;
            ins.b = labels.count(u1) ? labels[u1] : static_cast<uint16_t>(parseNum51(u1));
            ins.rawBytes = 0x12 | (ins.b << 8);
        } else if (p.mnem == "RET" || p.mnem == "RETI") {
            ins.op = Op::RET; ins.rawBytes = 0x22;
        } else if (p.mnem == "HALT") {
            ins.op = Op::HALT; ins.rawBytes = 0x80FE;
        } else {
            out.messages.push_back({p.line, false, "8051 warning: treating '" + p.mnem + "' as NOP"});
        }

        rom_.push_back(ins);
        out.codeAddrs.push_back(p.addr);
        out.addrToLine.push_back({p.addr, p.line});
        out.lineToAddr.push_back({p.line, p.addr});
    }

    out.success = true;
    out.entryPoint = 0;
    out.codeSize = static_cast<uint32_t>(rom_.size() * 2);
    out.messages.push_back({0, false, "8051 assembled " + std::to_string(rom_.size()) + " instruction(s)."});
    return out;
}

bool Mcs51Engine::step() {
    if (halted_) return false;
    if (pc_ >= rom_.size()) {
        halted_ = true;
        haltReason_ = "Program end reached (8051).";
        return false;
    }
    if (debugHook_) debugHook_->onInstruction(this, pc_, cycles_);

    prevIram_ = iram_;
    prevPc_ = pc_;
    const Insn& in = rom_[pc_];
    uint16_t nextPc = pc_ + 1;
    uint8_t bank = (sfr_[0xD0] >> 3) & 3u;
    uint8_t rBase = bank * 8;

    auto setA = [&](uint8_t v) { sfr_[0xE0] = v; updateParity(); };

    switch (in.op) {
        case Op::NOP: break;
        case Op::CLR_A: setA(0); break;
        case Op::CPL_A: setA(~sfr_[0xE0]); break;
        case Op::INC_A: setA(sfr_[0xE0] + 1); break;
        case Op::DEC_A: setA(sfr_[0xE0] - 1); break;
        case Op::INC_R: iram_[rBase + in.a]++; break;
        case Op::DEC_R: iram_[rBase + in.a]--; break;
        case Op::MOV_A_IMM: setA(static_cast<uint8_t>(in.b)); break;
        case Op::MOV_A_R: setA(iram_[rBase + in.a]); break;
        case Op::MOV_R_A: iram_[rBase + in.a] = sfr_[0xE0]; break;
        case Op::MOV_R_IMM: iram_[rBase + in.a] = static_cast<uint8_t>(in.b); break;
        case Op::MOV_A_SFR: setA(readSfr(in.a)); break;
        case Op::MOV_SFR_A: writeSfr(in.a, sfr_[0xE0]); break;
        case Op::MOV_SFR_IMM: writeSfr(in.a, static_cast<uint8_t>(in.b)); break;
        case Op::ADD_A_IMM: {
            uint16_t sum = sfr_[0xE0] + (in.b & 0xFF);
            if (sum > 0xFF) sfr_[0xD0] |= 0x80; else sfr_[0xD0] &= ~0x80u;
            setA(static_cast<uint8_t>(sum));
            break;
        }
        case Op::ADD_A_R: {
            uint16_t sum = sfr_[0xE0] + iram_[rBase + in.a];
            if (sum > 0xFF) sfr_[0xD0] |= 0x80; else sfr_[0xD0] &= ~0x80u;
            setA(static_cast<uint8_t>(sum));
            break;
        }
        case Op::SUBB_A_IMM: {
            uint16_t sub = (in.b & 0xFF) + ((sfr_[0xD0] >> 7) & 1u);
            if (sfr_[0xE0] < sub) sfr_[0xD0] |= 0x80; else sfr_[0xD0] &= ~0x80u;
            setA(static_cast<uint8_t>(sfr_[0xE0] - sub));
            break;
        }
        case Op::SUBB_A_R: {
            uint16_t sub = iram_[rBase + in.a] + ((sfr_[0xD0] >> 7) & 1u);
            if (sfr_[0xE0] < sub) sfr_[0xD0] |= 0x80; else sfr_[0xD0] &= ~0x80u;
            setA(static_cast<uint8_t>(sfr_[0xE0] - sub));
            break;
        }
        case Op::ANL_A_IMM: setA(sfr_[0xE0] & static_cast<uint8_t>(in.b)); break;
        case Op::ANL_A_R: setA(sfr_[0xE0] & iram_[rBase + in.a]); break;
        case Op::ORL_A_IMM: setA(sfr_[0xE0] | static_cast<uint8_t>(in.b)); break;
        case Op::ORL_A_R: setA(sfr_[0xE0] | iram_[rBase + in.a]); break;
        case Op::XRL_A_IMM: setA(sfr_[0xE0] ^ static_cast<uint8_t>(in.b)); break;
        case Op::XRL_A_R: setA(sfr_[0xE0] ^ iram_[rBase + in.a]); break;
        case Op::MUL_AB: {
            uint16_t p = static_cast<uint16_t>(sfr_[0xE0]) * static_cast<uint16_t>(sfr_[0xF0]);
            sfr_[0xF0] = static_cast<uint8_t>(p >> 8);
            setA(static_cast<uint8_t>(p & 0xFF));
            break;
        }
        case Op::DIV_AB: {
            if (sfr_[0xF0] != 0) {
                uint8_t q = sfr_[0xE0] / sfr_[0xF0];
                uint8_t r = sfr_[0xE0] % sfr_[0xF0];
                sfr_[0xF0] = r;
                setA(q);
            }
            break;
        }
        case Op::SJMP:
        case Op::LJMP:
            nextPc = in.b;
            break;
        case Op::JZ:
            if (sfr_[0xE0] == 0) nextPc = in.b;
            break;
        case Op::JNZ:
            if (sfr_[0xE0] != 0) nextPc = in.b;
            break;
        case Op::DJNZ_R:
            iram_[rBase + in.a]--;
            if (iram_[rBase + in.a] != 0) nextPc = in.b;
            break;
        case Op::LCALL: {
            uint8_t sp = sfr_[0x81];
            iram_[++sp] = static_cast<uint8_t>(nextPc & 0xFF);
            iram_[++sp] = static_cast<uint8_t>((nextPc >> 8) & 0xFF);
            sfr_[0x81] = sp;
            nextPc = in.b;
            break;
        }
        case Op::RET: {
            uint8_t sp = sfr_[0x81];
            uint16_t hi = iram_[sp--];
            uint16_t lo = iram_[sp--];
            sfr_[0x81] = sp;
            nextPc = (hi << 8) | lo;
            break;
        }
        case Op::HALT:
            halted_ = true;
            haltReason_ = "Halted (8051 SJMP $ / HALT).";
            cycles_ += 12;
            return false;
    }

    pc_ = nextPc;
    cycles_ += 12;
    return true;
}

std::vector<RegValue> Mcs51Engine::getRegisters() const {
    uint8_t bank = (sfr_[0xD0] >> 3) & 3u;
    uint8_t rBase = bank * 8;
    std::vector<RegValue> regs;
    regs.push_back({"A (ACC)", sfr_[0xE0], sfr_[0xE0], 8, "Accumulator (SFR 0xE0)"});
    regs.push_back({"B", sfr_[0xF0], sfr_[0xF0], 8, "B Register (SFR 0xF0)"});
    for (int i = 0; i < 8; ++i) {
        regs.push_back({"R" + std::to_string(i), iram_[rBase + i], prevIram_[rBase + i], 8, ""});
    }
    regs.push_back({"SP", sfr_[0x81], sfr_[0x81], 8, "Stack Pointer (SFR 0x81)"});
    regs.push_back({"DPTR", dptr_, dptr_, 16, "Data Pointer (DPH:DPL)"});
    regs.push_back({"P0", sfr_[0x80], sfr_[0x80], 8, "Port 0 (SFR 0x80)"});
    regs.push_back({"P1", sfr_[0x90], sfr_[0x90], 8, "Port 1 (SFR 0x90)"});
    regs.push_back({"P2", sfr_[0xA0], sfr_[0xA0], 8, "Port 2 (SFR 0xA0)"});
    regs.push_back({"P3", sfr_[0xB0], sfr_[0xB0], 8, "Port 3 (SFR 0xB0)"});
    regs.push_back({"IE", sfr_[0xA8], sfr_[0xA8], 8, "Interrupt Enable (SFR 0xA8)"});
    regs.push_back({"IP", sfr_[0xB8], sfr_[0xB8], 8, "Interrupt Priority (SFR 0xB8)"});
    regs.push_back({"TCON", sfr_[0x88], sfr_[0x88], 8, "Timer Control (SFR 0x88)"});
    regs.push_back({"TMOD", sfr_[0x89], sfr_[0x89], 8, "Timer Mode (SFR 0x89)"});
    regs.push_back({"SCON", sfr_[0x98], sfr_[0x98], 8, "Serial Control (SFR 0x98)"});
    regs.push_back({"PC", pc_, prevPc_, 16, "Program Counter"});
    return regs;
}

std::vector<RegValue> Mcs51Engine::getStatusFlags() const {
    uint8_t psw = sfr_[0xD0];
    return {
        {"PSW", psw, psw, 8, "Program Status Word (SFR 0xD0)"},
        {"CY", (psw >> 7) & 1u, (psw >> 7) & 1u, 1, "Carry (bit 7)"},
        {"AC", (psw >> 6) & 1u, (psw >> 6) & 1u, 1, "Aux Carry (bit 6)"},
        {"F0", (psw >> 5) & 1u, (psw >> 5) & 1u, 1, "User Flag 0 (bit 5)"},
        {"RS1", (psw >> 4) & 1u, (psw >> 4) & 1u, 1, "Reg Bank Sel 1 (bit 4)"},
        {"RS0", (psw >> 3) & 1u, (psw >> 3) & 1u, 1, "Reg Bank Sel 0 (bit 3)"},
        {"OV", (psw >> 2) & 1u, (psw >> 2) & 1u, 1, "Overflow (bit 2)"},
        {"F1", (psw >> 1) & 1u, (psw >> 1) & 1u, 1, "User Flag 1 (bit 1)"},
        {"P",  psw & 1u, psw & 1u, 1, "Parity (bit 0)"},
    };
}

bool Mcs51Engine::setRegister(const std::string& name, uint32_t value) {
    uint8_t v8 = static_cast<uint8_t>(value & 0xFFu);
    uint8_t bank = (sfr_[0xD0] >> 3) & 3u;
    uint8_t rBase = bank * 8;
    if (name == "A (ACC)" || name == "A" || name == "ACC") { writeSfr(0xE0, v8); return true; }
    if (name == "B") { writeSfr(0xF0, v8); return true; }
    if (name.size() == 2 && name[0] == 'R' && name[1] >= '0' && name[1] <= '7') {
        int i = name[1] - '0';
        prevIram_[rBase + i] = iram_[rBase + i];
        iram_[rBase + i] = v8;
        return true;
    }
    if (name == "SP") { writeSfr(0x81, v8); return true; }
    if (name == "DPTR") {
        dptr_ = static_cast<uint16_t>(value & 0xFFFFu);
        sfr_[0x82] = static_cast<uint8_t>(dptr_ & 0xFFu);
        sfr_[0x83] = static_cast<uint8_t>((dptr_ >> 8) & 0xFFu);
        return true;
    }
    if (name == "P0") { writeSfr(0x80, v8); return true; }
    if (name == "P1") { writeSfr(0x90, v8); return true; }
    if (name == "P2") { writeSfr(0xA0, v8); return true; }
    if (name == "P3") { writeSfr(0xB0, v8); return true; }
    if (name == "IE") { writeSfr(0xA8, v8); return true; }
    if (name == "IP") { writeSfr(0xB8, v8); return true; }
    if (name == "TCON") { writeSfr(0x88, v8); return true; }
    if (name == "TMOD") { writeSfr(0x89, v8); return true; }
    if (name == "SCON") { writeSfr(0x98, v8); return true; }
    if (name == "PC") { prevPc_ = pc_; pc_ = static_cast<uint16_t>(value & 0xFFFFu); return true; }
    if (name == "PSW") { return setStatusFlag("PSW", value); }
    return false;
}

bool Mcs51Engine::setStatusFlag(const std::string& name, uint32_t value) {
    if (name == "PSW") { writeSfr(0xD0, static_cast<uint8_t>(value & 0xFFu)); return true; }
    auto setBit = [&](int b) {
        if (value) sfr_[0xD0] |= static_cast<uint8_t>(1u << b);
        else sfr_[0xD0] &= static_cast<uint8_t>(~(1u << b));
        return true;
    };
    if (name == "CY") return setBit(7);
    if (name == "AC") return setBit(6);
    if (name == "F0") return setBit(5);
    if (name == "RS1") return setBit(4);
    if (name == "RS0") return setBit(3);
    if (name == "OV") return setBit(2);
    if (name == "F1") return setBit(1);
    if (name == "P") return setBit(0);
    return false;
}

uint8_t Mcs51Engine::readMem8(uint32_t addr) const {
    if (addr < 256) return iram_[addr];
    if (addr >= 0x8000u && addr < 0x8100u) return readSfr(static_cast<uint8_t>(addr - 0x8000u));
    return xram_[addr & 0xFFFFu];
}

uint32_t Mcs51Engine::readMem32(uint32_t addr) const {
    if (addr < rom_.size()) return rom_[addr].rawBytes;
    return static_cast<uint32_t>(readMem8(addr)) |
           (static_cast<uint32_t>(readMem8(addr + 1)) << 8) |
           (static_cast<uint32_t>(readMem8(addr + 2)) << 16) |
           (static_cast<uint32_t>(readMem8(addr + 3)) << 24);
}

void Mcs51Engine::writeMem32(uint32_t addr, uint32_t value) {
    if (addr < 256) {
        iram_[addr] = static_cast<uint8_t>(value & 0xFF);
        if (debugHook_) debugHook_->onMemAccess(this, MemSpace::IRAM, addr, 1, value & 0xFF, true);
    } else if (addr >= 0x8000u && addr < 0x8100u) {
        writeSfr(static_cast<uint8_t>(addr - 0x8000u), static_cast<uint8_t>(value & 0xFF));
        if (debugHook_) debugHook_->onMemAccess(this, MemSpace::SFR, addr - 0x8000u, 1, value & 0xFF, true);
    } else {
        xram_[addr & 0xFFFFu] = static_cast<uint8_t>(value & 0xFF);
        if (debugHook_) debugHook_->onMemAccess(this, MemSpace::XRAM, addr & 0xFFFFu, 1, value & 0xFF, true);
    }
}

std::string Mcs51Engine::disassembleAt(uint32_t addr) const {
    if (addr < rom_.size()) return rom_[addr].text;
    return "DB 0FFH";
}

std::vector<MemRegionInfo> Mcs51Engine::memoryRegions() const {
    return {
        {"Internal RAM (0x00)", 0x0000u, 256},
        {"SFR Space (0x8000)", 0x8000u, 256},
        {"External XRAM", 0x10000u, 4096},
    };
}

std::string Mcs51Engine::takeUartOutput() {
    std::string s = uartOut_;
    uartOut_.clear();
    return s;
}

uint64_t Mcs51Engine::readGpioOutputMask() const {
    return static_cast<uint64_t>(sfr_[0x80]) |
           (static_cast<uint64_t>(sfr_[0x90]) << 8) |
           (static_cast<uint64_t>(sfr_[0xA0]) << 16) |
           (static_cast<uint64_t>(sfr_[0xB0]) << 24);
}

void Mcs51Engine::writeGpioInputMask(uint64_t externalHighMask, uint64_t drivenMask) {
    uint8_t d0 = static_cast<uint8_t>(drivenMask & 0xFFu);
    sfr_[0x80] = (sfr_[0x80] & ~d0) | (static_cast<uint8_t>(externalHighMask & 0xFFu) & d0);
    uint8_t d1 = static_cast<uint8_t>((drivenMask >> 8) & 0xFFu);
    sfr_[0x90] = (sfr_[0x90] & ~d1) | (static_cast<uint8_t>((externalHighMask >> 8) & 0xFFu) & d1);
    uint8_t d2 = static_cast<uint8_t>((drivenMask >> 16) & 0xFFu);
    sfr_[0xA0] = (sfr_[0xA0] & ~d2) | (static_cast<uint8_t>((externalHighMask >> 16) & 0xFFu) & d2);
    uint8_t d3 = static_cast<uint8_t>((drivenMask >> 24) & 0xFFu);
    sfr_[0xB0] = (sfr_[0xB0] & ~d3) | (static_cast<uint8_t>((externalHighMask >> 24) & 0xFFu) & d3);
}

} // namespace bopcore

