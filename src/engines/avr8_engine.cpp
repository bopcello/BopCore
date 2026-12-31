#include "avr8_engine.h"
#include <algorithm>
#include <cctype>
#include <map>
#include <sstream>

namespace bopcore {

namespace {

std::string trimA(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::string upA(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return s;
}

int regA(const std::string& s) {
    std::string u = upA(trimA(s));
    if (u.size() >= 2 && u[0] == 'R') {
        int n = std::atoi(u.substr(1).c_str());
        if (n >= 0 && n <= 31) return n;
    }
    return -1;
}

uint16_t numA(const std::string& s) {
    std::string t = trimA(s);
    if (!t.empty() && t[0] == '#') t = trimA(t.substr(1));
    std::string u = upA(t);
    if (u == "PORTB") return 0x05;
    if (u == "DDRB") return 0x04;
    if (u == "PINB") return 0x03;
    if (u == "PORTC") return 0x08;
    if (u == "PORTD") return 0x0B;
    if (u == "UDR0") return 0xC6;
    return static_cast<uint16_t>(std::strtoul(t.c_str(), nullptr, 0));
}

} // namespace

Avr8Engine::Avr8Engine(std::string devId, int clkMHz)
    : devId_(std::move(devId)), clockMHz_(clkMHz) {
    reset();
}

void Avr8Engine::reset() {
    r_.fill(0);
    prevR_.fill(0);
    sreg_ = prevSreg_ = 0;
    sp_ = 0x08FF;
    pc_ = prevPc_ = 0;
    data_.fill(0);
    cycles_ = 0;
    halted_ = false;
    haltReason_.clear();
    uartOut_.clear();
}

void Avr8Engine::updateNZ(uint8_t v, bool carry) {
    sreg_ &= ~0x07u; // C(0), Z(1), N(2)
    if (carry) sreg_ |= 0x01;
    if (v == 0) sreg_ |= 0x02;
    if (v & 0x80) sreg_ |= 0x04;
}

AssembleOutput Avr8Engine::assemble(const std::string& source) {
    reset();
    flash_.clear();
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
        std::string code = trimA(semi == std::string::npos ? raw : raw.substr(0, semi));
        if (code.empty()) continue;

        size_t colon = code.find(':');
        if (colon != std::string::npos) {
            labels[upA(trimA(code.substr(0, colon)))] = pc;
            code = trimA(code.substr(colon + 1));
            if (code.empty()) continue;
        }
        std::istringstream ls(code);
        std::string mnem;
        ls >> mnem;
        std::string um = upA(mnem);
        if (!um.empty() && um[0] == '.') continue; // .ORG, .EQU, .DEF, etc.

        std::string rest;
        std::getline(ls, rest);
        std::string op1, op2;
        size_t comma = rest.find(',');
        if (comma == std::string::npos) op1 = trimA(rest);
        else { op1 = trimA(rest.substr(0, comma)); op2 = trimA(rest.substr(comma + 1)); }
        parsed.push_back({lineNo, pc, um, op1, op2, code});
        pc++;
    }

    for (const auto& p : parsed) {
        Insn ins;
        ins.addr = p.addr;
        ins.text = p.orig;
        int r1 = regA(p.op1), r2 = regA(p.op2);
        std::string u1 = upA(p.op1), u2 = upA(p.op2);

        if (p.mnem == "NOP") ins.op = Op::NOP;
        else if (p.mnem == "BREAK" || p.mnem == "SLEEP" || p.mnem == "HALT") ins.op = Op::BREAK;
        else if (p.mnem == "LDI" && r1 >= 0) { ins.op = Op::LDI; ins.rd = static_cast<uint8_t>(r1); ins.imm = numA(p.op2); }
        else if (p.mnem == "MOV" && r1 >= 0 && r2 >= 0) { ins.op = Op::MOV; ins.rd = static_cast<uint8_t>(r1); ins.rr = static_cast<uint8_t>(r2); }
        else if (p.mnem == "ADD" && r1 >= 0 && r2 >= 0) { ins.op = Op::ADD; ins.rd = static_cast<uint8_t>(r1); ins.rr = static_cast<uint8_t>(r2); }
        else if (p.mnem == "ADC" && r1 >= 0 && r2 >= 0) { ins.op = Op::ADC; ins.rd = static_cast<uint8_t>(r1); ins.rr = static_cast<uint8_t>(r2); }
        else if (p.mnem == "SUB" && r1 >= 0 && r2 >= 0) { ins.op = Op::SUB; ins.rd = static_cast<uint8_t>(r1); ins.rr = static_cast<uint8_t>(r2); }
        else if (p.mnem == "SUBI" && r1 >= 0) { ins.op = Op::SUBI; ins.rd = static_cast<uint8_t>(r1); ins.imm = numA(p.op2); }
        else if (p.mnem == "AND" && r1 >= 0 && r2 >= 0) { ins.op = Op::AND; ins.rd = static_cast<uint8_t>(r1); ins.rr = static_cast<uint8_t>(r2); }
        else if (p.mnem == "OR" && r1 >= 0 && r2 >= 0) { ins.op = Op::OR; ins.rd = static_cast<uint8_t>(r1); ins.rr = static_cast<uint8_t>(r2); }
        else if (p.mnem == "EOR" && r1 >= 0 && r2 >= 0) { ins.op = Op::EOR; ins.rd = static_cast<uint8_t>(r1); ins.rr = static_cast<uint8_t>(r2); }
        else if (p.mnem == "CP" && r1 >= 0 && r2 >= 0) { ins.op = Op::CP; ins.rd = static_cast<uint8_t>(r1); ins.rr = static_cast<uint8_t>(r2); }
        else if (p.mnem == "CPI" && r1 >= 0) { ins.op = Op::CPI; ins.rd = static_cast<uint8_t>(r1); ins.imm = numA(p.op2); }
        else if (p.mnem == "INC" && r1 >= 0) { ins.op = Op::INC; ins.rd = static_cast<uint8_t>(r1); }
        else if (p.mnem == "DEC" && r1 >= 0) { ins.op = Op::DEC; ins.rd = static_cast<uint8_t>(r1); }
        else if (p.mnem == "RJMP" || p.mnem == "JMP") {
            ins.op = Op::RJMP; ins.imm = labels.count(u1) ? labels[u1] : numA(p.op1);
        } else if (p.mnem == "RCALL" || p.mnem == "CALL") {
            ins.op = Op::RCALL; ins.imm = labels.count(u1) ? labels[u1] : numA(p.op1);
        } else if (p.mnem == "RET" || p.mnem == "RETI") {
            ins.op = Op::RET;
        } else if (p.mnem == "BREQ") {
            ins.op = Op::BREQ; ins.imm = labels.count(u1) ? labels[u1] : numA(p.op1);
        } else if (p.mnem == "BRNE") {
            ins.op = Op::BRNE; ins.imm = labels.count(u1) ? labels[u1] : numA(p.op1);
        } else if (p.mnem == "BRLT") {
            ins.op = Op::BRLT; ins.imm = labels.count(u1) ? labels[u1] : numA(p.op1);
        } else if (p.mnem == "BRGE") {
            ins.op = Op::BRGE; ins.imm = labels.count(u1) ? labels[u1] : numA(p.op1);
        } else if (p.mnem == "IN" && r1 >= 0) {
            ins.op = Op::IN_IO; ins.rd = static_cast<uint8_t>(r1); ins.imm = numA(p.op2);
        } else if (p.mnem == "OUT" && r2 >= 0) {
            ins.op = Op::OUT_IO; ins.imm = numA(p.op1); ins.rr = static_cast<uint8_t>(r2);
        } else if (p.mnem == "LDS" && r1 >= 0) {
            ins.op = Op::LDS; ins.rd = static_cast<uint8_t>(r1); ins.imm = numA(p.op2);
        } else if (p.mnem == "STS" && r2 >= 0) {
            ins.op = Op::STS; ins.imm = numA(p.op1); ins.rr = static_cast<uint8_t>(r2);
        }

        flash_.push_back(ins);
        out.codeAddrs.push_back(p.addr);
        out.addrToLine.push_back({p.addr, p.line});
        out.lineToAddr.push_back({p.line, p.addr});
    }

    out.success = true;
    out.entryPoint = 0;
    out.codeSize = static_cast<uint32_t>(flash_.size() * 2);
    out.messages.push_back({0, false, "AVR8 assembled " + std::to_string(flash_.size()) + " instruction(s)."});
    return out;
}

bool Avr8Engine::step() {
    if (halted_) return false;
    if (pc_ >= flash_.size()) {
        halted_ = true;
        haltReason_ = "Program end reached (AVR8).";
        return false;
    }
    if (debugHook_) debugHook_->onInstruction(this, pc_, cycles_);

    prevR_ = r_;
    prevSreg_ = sreg_;
    prevPc_ = pc_;
    const Insn& in = flash_[pc_];
    uint16_t nextPc = pc_ + 1;

    switch (in.op) {
        case Op::NOP: break;
        case Op::LDI: r_[in.rd] = static_cast<uint8_t>(in.imm); break;
        case Op::MOV: r_[in.rd] = r_[in.rr]; break;
        case Op::ADD: {
            uint16_t s = r_[in.rd] + r_[in.rr];
            r_[in.rd] = static_cast<uint8_t>(s);
            updateNZ(r_[in.rd], s > 0xFF);
            break;
        }
        case Op::ADC: {
            uint16_t s = r_[in.rd] + r_[in.rr] + (sreg_ & 1u);
            r_[in.rd] = static_cast<uint8_t>(s);
            updateNZ(r_[in.rd], s > 0xFF);
            break;
        }
        case Op::SUB: {
            bool c = r_[in.rd] < r_[in.rr];
            r_[in.rd] -= r_[in.rr];
            updateNZ(r_[in.rd], c);
            break;
        }
        case Op::SUBI: {
            uint8_t k = static_cast<uint8_t>(in.imm);
            bool c = r_[in.rd] < k;
            r_[in.rd] -= k;
            updateNZ(r_[in.rd], c);
            break;
        }
        case Op::AND: r_[in.rd] &= r_[in.rr]; updateNZ(r_[in.rd]); break;
        case Op::OR:  r_[in.rd] |= r_[in.rr]; updateNZ(r_[in.rd]); break;
        case Op::EOR: r_[in.rd] ^= r_[in.rr]; updateNZ(r_[in.rd]); break;
        case Op::CP: {
            uint8_t diff = r_[in.rd] - r_[in.rr];
            updateNZ(diff, r_[in.rd] < r_[in.rr]);
            break;
        }
        case Op::CPI: {
            uint8_t k = static_cast<uint8_t>(in.imm);
            uint8_t diff = r_[in.rd] - k;
            updateNZ(diff, r_[in.rd] < k);
            break;
        }
        case Op::INC: r_[in.rd]++; updateNZ(r_[in.rd], (sreg_ & 1u) != 0); break;
        case Op::DEC: r_[in.rd]--; updateNZ(r_[in.rd], (sreg_ & 1u) != 0); break;
        case Op::RJMP: nextPc = in.imm; break;
        case Op::RCALL:
            data_[sp_--] = static_cast<uint8_t>(nextPc & 0xFF);
            data_[sp_--] = static_cast<uint8_t>((nextPc >> 8) & 0xFF);
            nextPc = in.imm;
            break;
        case Op::RET: {
            uint16_t hi = data_[++sp_];
            uint16_t lo = data_[++sp_];
            nextPc = (hi << 8) | lo;
            break;
        }
        case Op::BREQ: if (sreg_ & 0x02) nextPc = in.imm; break;
        case Op::BRNE: if (!(sreg_ & 0x02)) nextPc = in.imm; break;
        case Op::BRLT: if (sreg_ & 0x04) nextPc = in.imm; break;
        case Op::BRGE: if (!(sreg_ & 0x04)) nextPc = in.imm; break;
        case Op::IN_IO:
            if (bridge_ && in.imm == 0x03) r_[in.rd] = static_cast<uint8_t>(bridge_->readKeyboardMask() & 0xFF);
            else r_[in.rd] = data_[0x20 + (in.imm & 0x3F)];
            break;
        case Op::OUT_IO:
            data_[0x20 + (in.imm & 0x3F)] = r_[in.rr];
            if (in.imm == 0x05 && bridge_) bridge_->writeDacSample(static_cast<uint32_t>(r_[in.rr]) << 4);
            break;
        case Op::LDS:
            if (bridge_ && in.imm == 0x78) r_[in.rd] = static_cast<uint8_t>(bridge_->readMicAdcSample() >> 4);
            else r_[in.rd] = data_[in.imm & 0xFFFFu];
            break;
        case Op::STS:
            data_[in.imm & 0xFFFFu] = r_[in.rr];
            if (in.imm == 0xC6) uartOut_.push_back(static_cast<char>(r_[in.rr]));
            break;
        case Op::BREAK:
            halted_ = true;
            haltReason_ = "Halted (AVR BREAK).";
            cycles_ += 1;
            return false;
    }

    pc_ = nextPc;
    cycles_ += 1;
    return true;
}

std::vector<RegValue> Avr8Engine::getRegisters() const {
    std::vector<RegValue> regs;
    regs.reserve(37);
    for (int i = 0; i < 32; ++i) {
        const char* note = (i == 1) ? "Zero/Mul" : "";
        regs.push_back({"R" + std::to_string(i), r_[i], prevR_[i], 8, note});
    }
    uint16_t x = static_cast<uint16_t>(r_[26] | (static_cast<uint16_t>(r_[27]) << 8));
    uint16_t y = static_cast<uint16_t>(r_[28] | (static_cast<uint16_t>(r_[29]) << 8));
    uint16_t z = static_cast<uint16_t>(r_[30] | (static_cast<uint16_t>(r_[31]) << 8));
    uint16_t px = static_cast<uint16_t>(prevR_[26] | (static_cast<uint16_t>(prevR_[27]) << 8));
    uint16_t py = static_cast<uint16_t>(prevR_[28] | (static_cast<uint16_t>(prevR_[29]) << 8));
    uint16_t pz = static_cast<uint16_t>(prevR_[30] | (static_cast<uint16_t>(prevR_[31]) << 8));
    regs.push_back({"X (R27:R26)", x, px, 16, "X Pointer"});
    regs.push_back({"Y (R29:R28)", y, py, 16, "Y Pointer"});
    regs.push_back({"Z (R31:R30)", z, pz, 16, "Z Pointer"});
    regs.push_back({"SP", sp_, sp_, 16, "Stack Pointer (SPH:SPL)"});
    regs.push_back({"PC", pc_, prevPc_, 16, "Program Counter"});
    return regs;
}

std::vector<RegValue> Avr8Engine::getStatusFlags() const {
    return {
        {"SREG", sreg_, prevSreg_, 8, "AVR Status Register (0x3F / 0x5F)"},
        {"I", (sreg_ >> 7) & 1u, (prevSreg_ >> 7) & 1u, 1, "Global Interrupt Enable"},
        {"T", (sreg_ >> 6) & 1u, (prevSreg_ >> 6) & 1u, 1, "Bit Copy Storage"},
        {"H", (sreg_ >> 5) & 1u, (prevSreg_ >> 5) & 1u, 1, "Half Carry"},
        {"S", (sreg_ >> 4) & 1u, (prevSreg_ >> 4) & 1u, 1, "Sign (N xor V)"},
        {"V", (sreg_ >> 3) & 1u, (prevSreg_ >> 3) & 1u, 1, "Two's Complement Overflow"},
        {"N", (sreg_ >> 2) & 1u, (prevSreg_ >> 2) & 1u, 1, "Negative"},
        {"Z", (sreg_ >> 1) & 1u, (prevSreg_ >> 1) & 1u, 1, "Zero"},
        {"C", sreg_ & 1u, prevSreg_ & 1u, 1, "Carry"},
    };
}

bool Avr8Engine::setRegister(const std::string& name, uint32_t value) {
    if (name.size() >= 2 && name[0] == 'R') {
        try {
            int idx = std::stoi(name.substr(1));
            if (idx >= 0 && idx < 32) {
                prevR_[idx] = r_[idx];
                r_[idx] = static_cast<uint8_t>(value & 0xFFu);
                return true;
            }
        } catch (...) {}
    }
    if (name == "X (R27:R26)" || name == "X") {
        prevR_[26] = r_[26]; prevR_[27] = r_[27];
        r_[26] = static_cast<uint8_t>(value & 0xFFu);
        r_[27] = static_cast<uint8_t>((value >> 8) & 0xFFu);
        return true;
    }
    if (name == "Y (R29:R28)" || name == "Y") {
        prevR_[28] = r_[28]; prevR_[29] = r_[29];
        r_[28] = static_cast<uint8_t>(value & 0xFFu);
        r_[29] = static_cast<uint8_t>((value >> 8) & 0xFFu);
        return true;
    }
    if (name == "Z (R31:R30)" || name == "Z") {
        prevR_[30] = r_[30]; prevR_[31] = r_[31];
        r_[30] = static_cast<uint8_t>(value & 0xFFu);
        r_[31] = static_cast<uint8_t>((value >> 8) & 0xFFu);
        return true;
    }
    if (name == "SP") { sp_ = static_cast<uint16_t>(value & 0xFFFFu); return true; }
    if (name == "PC") { prevPc_ = pc_; pc_ = static_cast<uint16_t>(value & 0xFFFFu); return true; }
    if (name == "SREG") { return setStatusFlag("SREG", value); }
    return false;
}

bool Avr8Engine::setStatusFlag(const std::string& name, uint32_t value) {
    prevSreg_ = sreg_;
    if (name == "SREG") { sreg_ = static_cast<uint8_t>(value & 0xFFu); return true; }
    auto setBit = [&](int b) {
        if (value) sreg_ |= static_cast<uint8_t>(1u << b);
        else sreg_ &= static_cast<uint8_t>(~(1u << b));
        return true;
    };
    if (name == "I") return setBit(7);
    if (name == "T") return setBit(6);
    if (name == "H") return setBit(5);
    if (name == "S") return setBit(4);
    if (name == "V") return setBit(3);
    if (name == "N") return setBit(2);
    if (name == "Z") return setBit(1);
    if (name == "C") return setBit(0);
    return false;
}

uint32_t Avr8Engine::readMem32(uint32_t addr) const {
    uint16_t a = static_cast<uint16_t>(addr);
    return static_cast<uint32_t>(data_[a]) |
           (static_cast<uint32_t>(data_[static_cast<uint16_t>(a + 1)]) << 8) |
           (static_cast<uint32_t>(data_[static_cast<uint16_t>(a + 2)]) << 16) |
           (static_cast<uint32_t>(data_[static_cast<uint16_t>(a + 3)]) << 24);
}

void Avr8Engine::writeMem32(uint32_t addr, uint32_t value) {
    uint16_t a = static_cast<uint16_t>(addr);
    data_[a] = static_cast<uint8_t>(value & 0xFF);
    data_[static_cast<uint16_t>(a + 1)] = static_cast<uint8_t>((value >> 8) & 0xFF);
    data_[static_cast<uint16_t>(a + 2)] = static_cast<uint8_t>((value >> 16) & 0xFF);
    data_[static_cast<uint16_t>(a + 3)] = static_cast<uint8_t>((value >> 24) & 0xFF);
    if (debugHook_) debugHook_->onMemAccess(this, MemSpace::Unified, a, 4, value, true);
}

std::string Avr8Engine::disassembleAt(uint32_t addr) const {
    if (addr < flash_.size()) return flash_[addr].text;
    return "NOP";
}

std::vector<MemRegionInfo> Avr8Engine::memoryRegions() const {
    return {
        {"I/O Registers (0x20)", 0x0020u, 64},
        {"SRAM (0x100)", 0x0100u, 2048},
    };
}

std::string Avr8Engine::takeUartOutput() {
    std::string s = uartOut_;
    uartOut_.clear();
    return s;
}

uint64_t Avr8Engine::readGpioOutputMask() const {
    uint64_t pd = data_[0x2Bu]; // PORTD (bits 0..7)
    uint64_t pb = data_[0x25u]; // PORTB (bits 8..13)
    uint64_t pc = data_[0x28u]; // PORTC (bits 14..19)
    return pd | ((pb & 0x3Fu) << 8) | ((pc & 0x3Fu) << 14);
}

uint64_t Avr8Engine::readGpioDirMask() const {
    uint64_t dd = data_[0x2Au]; // DDRD
    uint64_t db = data_[0x24u]; // DDRB
    uint64_t dc = data_[0x27u]; // DDRC
    return dd | ((db & 0x3Fu) << 8) | ((dc & 0x3Fu) << 14);
}

void Avr8Engine::writeGpioInputMask(uint64_t externalHighMask, uint64_t drivenMask) {
    uint8_t drvD = static_cast<uint8_t>(drivenMask & 0xFFu) & ~data_[0x2Au];
    data_[0x29u] = (data_[0x29u] & ~drvD) | (static_cast<uint8_t>(externalHighMask & 0xFFu) & drvD);

    uint8_t drvB = static_cast<uint8_t>((drivenMask >> 8) & 0x3Fu) & ~data_[0x24u];
    data_[0x23u] = (data_[0x23u] & ~drvB) | (static_cast<uint8_t>((externalHighMask >> 8) & 0x3Fu) & drvB);

    uint8_t drvC = static_cast<uint8_t>((drivenMask >> 14) & 0x3Fu) & ~data_[0x27u];
    data_[0x26u] = (data_[0x26u] & ~drvC) | (static_cast<uint8_t>((externalHighMask >> 14) & 0x3Fu) & drvC);
}

void Avr8Engine::setExternalAnalogMv(int adcChannel, uint32_t mv) {
    if (adcChannel >= 0 && adcChannel < 8) {
        uint16_t adc10 = static_cast<uint16_t>(std::min<uint32_t>(1023u, (mv * 1023u) / 5000u));
        data_[0x78u] = static_cast<uint8_t>(adc10 & 0xFFu); // ADCL
        data_[0x79u] = static_cast<uint8_t>((adc10 >> 8) & 0x03u); // ADCH
    }
}

} // namespace bopcore

