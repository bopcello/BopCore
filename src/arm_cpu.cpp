#include "arm_cpu.h"
#include <cstdio>
#include <cstring>

// ============================================================================
// Memory Subsystem (LPC2148 Flash, SRAM, VPB Peripherals)
// ============================================================================

uint8_t Lpc2148Memory::read8(uint32_t addr) const {
    if (addr < FLASH_SIZE) {
        return flash[addr];
    }
    if (addr >= SRAM_BASE && addr < SRAM_BASE + SRAM_SIZE) {
        return sram[addr - SRAM_BASE];
    }
    uint32_t aligned = addr & ~3u;
    auto it = periph.find(aligned);
    if (it != periph.end()) {
        uint32_t shift = (addr & 3u) * 8u;
        return static_cast<uint8_t>((it->second >> shift) & 0xFFu);
    }
    return 0;
}

uint16_t Lpc2148Memory::read16(uint32_t addr) const {
    uint32_t a = addr & ~1u;
    return static_cast<uint16_t>(read8(a)) | (static_cast<uint16_t>(read8(a + 1)) << 8);
}

uint32_t Lpc2148Memory::read32(uint32_t addr) const {
    uint32_t a = addr & ~3u;
    if (a + 3 < FLASH_SIZE) {
        return static_cast<uint32_t>(flash[a]) |
               (static_cast<uint32_t>(flash[a + 1]) << 8) |
               (static_cast<uint32_t>(flash[a + 2]) << 16) |
               (static_cast<uint32_t>(flash[a + 3]) << 24);
    }
    if (a >= SRAM_BASE && a + 3 < SRAM_BASE + SRAM_SIZE) {
        uint32_t off = a - SRAM_BASE;
        return static_cast<uint32_t>(sram[off]) |
               (static_cast<uint32_t>(sram[off + 1]) << 8) |
               (static_cast<uint32_t>(sram[off + 2]) << 16) |
               (static_cast<uint32_t>(sram[off + 3]) << 24);
    }
    if (bridge) {
        if (a >= 0xE0100000u && a <= 0xE01000FFu) {
            return bridge->readBridgeReg(a - 0xE0100000u);
        }
        if (a == 0xE0034004u) { // AD0GDR (10-bit result at bits 15:6, DONE bit 31)
            uint32_t adc10 = (bridge->readMicAdcSample() >> 2) & 0x3FFu;
            return (1u << 31) | (adc10 << 6);
        }
    }
    auto it = periph.find(a);
    if (it != periph.end()) {
        // Reading IOSET0/IOCLR0 returns IOPIN0 on LPC2148
        if (a == 0xE0028004 || a == 0xE002800C) {
            auto pin = periph.find(0xE0028000);
            return pin != periph.end() ? pin->second : 0;
        }
        if (a == 0xE0028014 || a == 0xE002801C) {
            auto pin = periph.find(0xE0028010);
            return pin != periph.end() ? pin->second : 0;
        }
        return it->second;
    }
    return 0;
}

void Lpc2148Memory::write8(uint32_t addr, uint8_t val) {
    if (addr >= SRAM_BASE && addr < SRAM_BASE + SRAM_SIZE) {
        sram[addr - SRAM_BASE] = val;
        return;
    }
    if (addr == 0xE000C000) { // U0THR
        uartOutput.push_back(static_cast<char>(val));
        return;
    }
    if ((addr & 0xF0000000u) == 0xE0000000u) {
        uint32_t aligned = addr & ~3u;
        uint32_t shift = (addr & 3u) * 8u;
        uint32_t cur = read32(aligned);
        cur = (cur & ~(0xFFu << shift)) | (static_cast<uint32_t>(val) << shift);
        write32(aligned, cur);
    }
}

void Lpc2148Memory::write16(uint32_t addr, uint16_t val) {
    uint32_t a = addr & ~1u;
    if (a >= SRAM_BASE && a + 1 < SRAM_BASE + SRAM_SIZE) {
        uint32_t off = a - SRAM_BASE;
        sram[off] = static_cast<uint8_t>(val & 0xFF);
        sram[off + 1] = static_cast<uint8_t>((val >> 8) & 0xFF);
        return;
    }
    if ((a & 0xF0000000u) == 0xE0000000u) {
        write8(a, static_cast<uint8_t>(val & 0xFF));
        write8(a + 1, static_cast<uint8_t>((val >> 8) & 0xFF));
    }
}

void Lpc2148Memory::write32(uint32_t addr, uint32_t val) {
    uint32_t a = addr & ~3u;
    if (a >= SRAM_BASE && a + 3 < SRAM_BASE + SRAM_SIZE) {
        uint32_t off = a - SRAM_BASE;
        sram[off]     = static_cast<uint8_t>(val & 0xFF);
        sram[off + 1] = static_cast<uint8_t>((val >> 8) & 0xFF);
        sram[off + 2] = static_cast<uint8_t>((val >> 16) & 0xFF);
        sram[off + 3] = static_cast<uint8_t>((val >> 24) & 0xFF);
        return;
    }
    if ((a & 0xF0000000u) == 0xE0000000u) {
        // LPC2148 GPIO semantics
        if (a == 0xE0028004) { // IOSET0
            periph[0xE0028000] |= val;
            periph[a] = val;
            return;
        }
        if (a == 0xE002800C) { // IOCLR0
            periph[0xE0028000] &= ~val;
            periph[a] = val;
            return;
        }
        if (a == 0xE0028014) { // IOSET1
            periph[0xE0028010] |= val;
            periph[a] = val;
            return;
        }
        if (a == 0xE002801C) { // IOCLR1
            periph[0xE0028010] &= ~val;
            periph[a] = val;
            return;
        }
        if (a == 0xE000C000) { // U0THR
            uartOutput.push_back(static_cast<char>(val & 0xFF));
            return;
        }
        if (bridge) {
            if (a >= 0xE0100000u && a <= 0xE01000FFu) {
                bridge->writeBridgeReg(a - 0xE0100000u, val);
                return;
            }
            if (a == 0xE006C000u) { // LPC2148 DACR (10-bit value in bits 15:6)
                periph[a] = val;
                bridge->writeDacSample(((val >> 6) & 0x3FFu) << 2);
                return;
            }
        }
        periph[a] = val;
    }
}

// ============================================================================
// ARM7TDMI Helpers
// ============================================================================

static inline uint32_t ror32(uint32_t val, uint32_t rot) {
    rot &= 31u;
    if (rot == 0) return val;
    return (val >> rot) | (val << (32u - rot));
}

static bool checkCond(uint32_t cond, const CpuState& st) {
    bool N = st.flagN();
    bool Z = st.flagZ();
    bool C = st.flagC();
    bool V = st.flagV();
    switch (cond & 0xF) {
        case 0x0: return Z;                  // EQ
        case 0x1: return !Z;                 // NE
        case 0x2: return C;                  // CS/HS
        case 0x3: return !C;                 // CC/LO
        case 0x4: return N;                  // MI
        case 0x5: return !N;                 // PL
        case 0x6: return V;                  // VS
        case 0x7: return !V;                 // VC
        case 0x8: return C && !Z;            // HI
        case 0x9: return !C || Z;            // LS
        case 0xA: return N == V;             // GE
        case 0xB: return N != V;             // LT
        case 0xC: return !Z && (N == V);     // GT
        case 0xD: return Z || (N != V);      // LE
        case 0xE: return true;               // AL
        default:  return false;              // NV
    }
}

static inline uint32_t readRegPipeline(const CpuState& st, uint32_t reg, uint32_t pcVal) {
    if (reg == 15) return pcVal + 8u;
    return st.r[reg & 0xF];
}

static uint32_t barrelShift(uint32_t val, uint32_t type, uint32_t amount, bool regShift, bool carryIn, bool& carryOut) {
    carryOut = carryIn;
    if (regShift) {
        amount &= 0xFFu;
        if (amount == 0) return val;
        switch (type & 3u) {
            case 0: // LSL
                if (amount < 32) { carryOut = (val >> (32 - amount)) & 1; return val << amount; }
                if (amount == 32) { carryOut = val & 1; return 0; }
                carryOut = false; return 0;
            case 1: // LSR
                if (amount < 32) { carryOut = (val >> (amount - 1)) & 1; return val >> amount; }
                if (amount == 32) { carryOut = (val >> 31) & 1; return 0; }
                carryOut = false; return 0;
            case 2: // ASR
                if (amount < 32) {
                    carryOut = (static_cast<int32_t>(val) >> (amount - 1)) & 1;
                    return static_cast<uint32_t>(static_cast<int32_t>(val) >> amount);
                }
                carryOut = (val >> 31) & 1;
                return carryOut ? 0xFFFFFFFFu : 0u;
            case 3: // ROR
                amount &= 31u;
                if (amount == 0) { carryOut = (val >> 31) & 1; return val; }
                val = ror32(val, amount);
                carryOut = (val >> 31) & 1;
                return val;
        }
    } else {
        switch (type & 3u) {
            case 0: // LSL #imm
                if (amount == 0) return val;
                carryOut = (val >> (32 - amount)) & 1;
                return val << amount;
            case 1: // LSR #imm
                if (amount == 0) { carryOut = (val >> 31) & 1; return 0; }
                carryOut = (val >> (amount - 1)) & 1;
                return val >> amount;
            case 2: // ASR #imm
                if (amount == 0) {
                    carryOut = (val >> 31) & 1;
                    return carryOut ? 0xFFFFFFFFu : 0u;
                }
                carryOut = (static_cast<int32_t>(val) >> (amount - 1)) & 1;
                return static_cast<uint32_t>(static_cast<int32_t>(val) >> amount);
            case 3: // ROR #imm / RRX
                if (amount == 0) {
                    carryOut = val & 1;
                    return (static_cast<uint32_t>(carryIn) << 31) | (val >> 1);
                }
                val = ror32(val, amount);
                carryOut = (val >> 31) & 1;
                return val;
        }
    }
    return val;
}

static uint32_t addWithFlags(uint32_t a, uint32_t b, bool cin, bool setFlags, CpuState& st) {
    uint64_t sum = static_cast<uint64_t>(a) + static_cast<uint64_t>(b) + (cin ? 1ull : 0ull);
    uint32_t res = static_cast<uint32_t>(sum);
    if (setFlags) {
        st.setFlagN((res >> 31) & 1);
        st.setFlagZ(res == 0);
        st.setFlagC((sum >> 32) != 0);
        bool overflow = ((~(a ^ b) & (a ^ res)) >> 31) & 1;
        st.setFlagV(overflow);
    }
    return res;
}

static uint32_t subWithFlags(uint32_t a, uint32_t b, bool cin, bool setFlags, CpuState& st) {
    // a - b - !cin == a + ~b + cin
    return addWithFlags(a, ~b, cin, setFlags, st);
}

// ============================================================================
// CPU Step Execution
// ============================================================================

bool ArmCpu::step() {
    if (state.halted) return false;

    uint32_t pc = state.r[15];
    uint32_t instr = mem.read32(pc);

    if (instr == 0xFFFFFFFFu) {
        state.halted = true;
        state.haltReason = "Reached end of code (0xFFFFFFFF)";
        return false;
    }

    state.snapshotPrev();
    mem.snapshotSram();
    state.cycles += 1;

    uint32_t cond = (instr >> 28) & 0xF;
    if (!checkCond(cond, state)) {
        state.r[15] = pc + 4;
        return true;
    }

    uint32_t nextPc = pc + 4;

    // 1. Branch and Exchange (BX)
    if ((instr & 0x0FFFFFF0u) == 0x012FFF10u) {
        uint32_t rm = instr & 0xFu;
        uint32_t target = readRegPipeline(state, rm, pc);
        state.r[15] = target & ~1u;
        if (target & 1u) state.cpsr |= (1u << 5);
        else state.cpsr &= ~(1u << 5);
        return true;
    }

    // 2. Software Interrupt (SWI)
    if ((instr & 0x0F000000u) == 0x0F000000u) {
        uint32_t imm = instr & 0x00FFFFFFu;
        state.r[15] = nextPc;
        state.halted = true;
        char buf[64];
        std::snprintf(buf, sizeof(buf), "Halted by SWI 0x%06X", imm);
        state.haltReason = buf;
        return true;
    }

    // 3. Branch / Branch with Link (B / BL)
    if ((instr & 0x0E000000u) == 0x0A000000u) {
        bool link = (instr >> 24) & 1;
        int32_t off = static_cast<int32_t>(instr << 8) >> 6; // sign-extend 24-bit << 2
        if (link) {
            state.r[14] = nextPc;
        }
        state.r[15] = static_cast<uint32_t>(static_cast<int32_t>(pc + 8) + off);
        return true;
    }

    // 4. Block Data Transfer (LDM / STM)
    if ((instr & 0x0E000000u) == 0x08000000u) {
        bool P = (instr >> 24) & 1;
        bool U = (instr >> 23) & 1;
        bool W = (instr >> 21) & 1;
        bool L = (instr >> 20) & 1;
        uint32_t rn = (instr >> 16) & 0xFu;
        uint32_t regList = instr & 0xFFFFu;

        uint32_t count = 0;
        for (int i = 0; i < 16; ++i) if ((regList >> i) & 1) count++;

        uint32_t base = state.r[rn];
        uint32_t startAddr = base;
        uint32_t newBase = base;

        if (U) {
            startAddr = P ? base + 4 : base;
            newBase = base + count * 4;
        } else {
            startAddr = P ? base - count * 4 : base - count * 4 + 4;
            newBase = base - count * 4;
        }

        uint32_t addr = startAddr;
        bool pcLoaded = false;
        for (int i = 0; i < 16; ++i) {
            if ((regList >> i) & 1) {
                if (L) {
                    uint32_t val = mem.read32(addr);
                    state.r[i] = val;
                    if (i == 15) pcLoaded = true;
                } else {
                    uint32_t val = (i == 15) ? (pc + 12) : state.r[i];
                    mem.write32(addr, val);
                }
                addr += 4;
            }
        }
        if (W && (!L || !((regList >> rn) & 1))) {
            state.r[rn] = newBase;
        }
        if (!pcLoaded) state.r[15] = nextPc;
        return true;
    }

    // 5. Multiply / Multiply-Accumulate / Long Multiply
    if ((instr & 0x0FC000F0u) == 0x00000090u) {
        bool A = (instr >> 21) & 1;
        bool S = (instr >> 20) & 1;
        uint32_t rd = (instr >> 16) & 0xFu;
        uint32_t rn = (instr >> 12) & 0xFu;
        uint32_t rs = (instr >> 8) & 0xFu;
        uint32_t rm = instr & 0xFu;
        uint32_t res = state.r[rm] * state.r[rs] + (A ? state.r[rn] : 0u);
        state.r[rd] = res;
        if (S) {
            state.setFlagN((res >> 31) & 1);
            state.setFlagZ(res == 0);
        }
        state.r[15] = nextPc;
        return true;
    }
    if ((instr & 0x0F8000F0u) == 0x00800090u) {
        bool U = (instr >> 22) & 1; // signed if 1
        bool A = (instr >> 21) & 1;
        bool S = (instr >> 20) & 1;
        uint32_t rdHi = (instr >> 16) & 0xFu;
        uint32_t rdLo = (instr >> 12) & 0xFu;
        uint32_t rs = (instr >> 8) & 0xFu;
        uint32_t rm = instr & 0xFu;

        uint64_t acc = A ? ((static_cast<uint64_t>(state.r[rdHi]) << 32) | state.r[rdLo]) : 0ull;
        uint64_t res = 0;
        if (U) {
            int64_t sres = static_cast<int64_t>(static_cast<int32_t>(state.r[rm])) *
                           static_cast<int64_t>(static_cast<int32_t>(state.r[rs])) +
                           static_cast<int64_t>(acc);
            res = static_cast<uint64_t>(sres);
        } else {
            res = static_cast<uint64_t>(state.r[rm]) * static_cast<uint64_t>(state.r[rs]) + acc;
        }
        state.r[rdLo] = static_cast<uint32_t>(res & 0xFFFFFFFFu);
        state.r[rdHi] = static_cast<uint32_t>(res >> 32);
        if (S) {
            state.setFlagN((state.r[rdHi] >> 31) & 1);
            state.setFlagZ(res == 0);
        }
        state.r[15] = nextPc;
        return true;
    }

    // 6. Single Data Swap (SWP / SWPB)
    if ((instr & 0x0FB00FF0u) == 0x01000090u) {
        bool B = (instr >> 22) & 1;
        uint32_t rn = (instr >> 16) & 0xFu;
        uint32_t rd = (instr >> 12) & 0xFu;
        uint32_t rm = instr & 0xFu;
        uint32_t addr = state.r[rn];
        if (B) {
            uint8_t oldv = mem.read8(addr);
            mem.write8(addr, static_cast<uint8_t>(state.r[rm] & 0xFF));
            state.r[rd] = oldv;
        } else {
            uint32_t oldv = mem.read32(addr);
            mem.write32(addr, state.r[rm]);
            state.r[rd] = oldv;
        }
        state.r[15] = nextPc;
        return true;
    }

    // 7. Halfword / Signed Data Transfer (LDRH, STRH, LDRSB, LDRSH)
    if ((instr & 0x0E000090u) == 0x00000090u && (instr & 0x60u) != 0) {
        bool P = (instr >> 24) & 1;
        bool U = (instr >> 23) & 1;
        bool I = (instr >> 22) & 1;
        bool W = (instr >> 21) & 1;
        bool L = (instr >> 20) & 1;
        uint32_t rn = (instr >> 16) & 0xFu;
        uint32_t rd = (instr >> 12) & 0xFu;
        uint32_t sh = (instr >> 5) & 3u;

        uint32_t offset = I ? (((instr >> 4) & 0xF0u) | (instr & 0xFu)) : state.r[instr & 0xFu];
        uint32_t base = readRegPipeline(state, rn, pc);
        uint32_t eff = U ? (base + offset) : (base - offset);
        uint32_t addr = P ? eff : base;

        if (L) {
            uint32_t val = 0;
            if (sh == 1) val = mem.read16(addr);
            else if (sh == 2) val = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(mem.read8(addr))));
            else if (sh == 3) val = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(mem.read16(addr))));
            state.r[rd] = val;
        } else {
            if (sh == 1) mem.write16(addr, static_cast<uint16_t>(state.r[rd] & 0xFFFFu));
        }

        if ((!P || W) && rn != 15 && (!L || rd != rn)) {
            state.r[rn] = eff;
        }
        if (!(L && rd == 15)) state.r[15] = nextPc;
        return true;
    }

    // 8. PSR Transfer (MRS / MSR)
    if ((instr & 0x0FBF0FFFu) == 0x010F0000u) {
        bool useSpsr = (instr >> 22) & 1;
        uint32_t rd = (instr >> 12) & 0xFu;
        state.r[rd] = useSpsr ? state.spsr : state.cpsr;
        state.r[15] = nextPc;
        return true;
    }
    if ((instr & 0x0DB0F000u) == 0x0120F000u) {
        bool I = (instr >> 25) & 1;
        bool useSpsr = (instr >> 22) & 1;
        uint32_t mask = 0;
        if ((instr >> 19) & 1) mask |= 0xFF000000u; // f
        if ((instr >> 18) & 1) mask |= 0x00FF0000u; // s
        if ((instr >> 17) & 1) mask |= 0x0000FF00u; // x
        if ((instr >> 16) & 1) mask |= 0x000000FFu; // c
        uint32_t val = 0;
        if (I) {
            uint32_t imm = instr & 0xFFu;
            uint32_t rot = ((instr >> 8) & 0xFu) * 2u;
            val = ror32(imm, rot);
        } else {
            val = state.r[instr & 0xFu];
        }
        uint32_t& dst = useSpsr ? state.spsr : state.cpsr;
        dst = (dst & ~mask) | (val & mask);
        state.r[15] = nextPc;
        return true;
    }

    // 9. Single Data Transfer (LDR / STR / LDRB / STRB)
    if ((instr & 0x0C000000u) == 0x04000000u) {
        bool I = (instr >> 25) & 1; // 1 = register offset
        bool P = (instr >> 24) & 1;
        bool U = (instr >> 23) & 1;
        bool B = (instr >> 22) & 1;
        bool W = (instr >> 21) & 1;
        bool L = (instr >> 20) & 1;
        uint32_t rn = (instr >> 16) & 0xFu;
        uint32_t rd = (instr >> 12) & 0xFu;

        uint32_t offset = 0;
        if (!I) {
            offset = instr & 0xFFFu;
        } else {
            uint32_t rm = instr & 0xFu;
            uint32_t stype = (instr >> 5) & 3u;
            uint32_t samount = (instr >> 7) & 0x1Fu;
            bool dummyC = state.flagC();
            offset = barrelShift(readRegPipeline(state, rm, pc), stype, samount, false, state.flagC(), dummyC);
        }

        uint32_t base = readRegPipeline(state, rn, pc);
        uint32_t eff = U ? (base + offset) : (base - offset);
        uint32_t addr = P ? eff : base;

        if (L) {
            uint32_t val = B ? static_cast<uint32_t>(mem.read8(addr)) : mem.read32(addr);
            state.r[rd] = val;
        } else {
            uint32_t val = (rd == 15) ? (pc + 12) : state.r[rd];
            if (B) mem.write8(addr, static_cast<uint8_t>(val & 0xFFu));
            else   mem.write32(addr, val);
        }

        if ((!P || W) && rn != 15 && (!L || rd != rn)) {
            state.r[rn] = eff;
        }
        if (!(L && rd == 15)) state.r[15] = nextPc;
        return true;
    }

    // 10. Data Processing
    if ((instr & 0x0C000000u) == 0x00000000u) {
        bool I = (instr >> 25) & 1;
        uint32_t op = (instr >> 21) & 0xFu;
        bool S = (instr >> 20) & 1;
        uint32_t rn = (instr >> 16) & 0xFu;
        uint32_t rd = (instr >> 12) & 0xFu;

        bool shifterCarry = state.flagC();
        uint32_t op2 = 0;
        bool regShift = false;

        if (I) {
            uint32_t imm = instr & 0xFFu;
            uint32_t rot = ((instr >> 8) & 0xFu) * 2u;
            op2 = ror32(imm, rot);
            if (rot != 0) shifterCarry = (op2 >> 31) & 1;
        } else {
            regShift = ((instr >> 4) & 1) != 0;
            uint32_t rm = instr & 0xFu;
            uint32_t stype = (instr >> 5) & 3u;
            uint32_t samount = regShift ? state.r[(instr >> 8) & 0xFu] : ((instr >> 7) & 0x1Fu);
            uint32_t rmVal = readRegPipeline(state, rm, pc + (regShift ? 4u : 0u));
            op2 = barrelShift(rmVal, stype, samount, regShift, state.flagC(), shifterCarry);
        }

        uint32_t op1 = readRegPipeline(state, rn, pc + (regShift ? 4u : 0u));
        uint32_t res = 0;
        bool writeRd = true;
        bool isLogic = false;

        switch (op) {
            case 0x0: res = op1 & op2; isLogic = true; break;                        // AND
            case 0x1: res = op1 ^ op2; isLogic = true; break;                        // EOR
            case 0x2: res = subWithFlags(op1, op2, true, S, state); break;           // SUB
            case 0x3: res = subWithFlags(op2, op1, true, S, state); break;           // RSB
            case 0x4: res = addWithFlags(op1, op2, false, S, state); break;          // ADD
            case 0x5: res = addWithFlags(op1, op2, state.flagC(), S, state); break;  // ADC
            case 0x6: res = subWithFlags(op1, op2, state.flagC(), S, state); break;  // SBC
            case 0x7: res = subWithFlags(op2, op1, state.flagC(), S, state); break;  // RSC
            case 0x8: res = op1 & op2; writeRd = false; isLogic = true; break;       // TST
            case 0x9: res = op1 ^ op2; writeRd = false; isLogic = true; break;       // TEQ
            case 0xA: res = subWithFlags(op1, op2, true, true, state); writeRd = false; break; // CMP
            case 0xB: res = addWithFlags(op1, op2, false, true, state); writeRd = false; break;// CMN
            case 0xC: res = op1 | op2; isLogic = true; break;                        // ORR
            case 0xD: res = op2; isLogic = true; break;                              // MOV
            case 0xE: res = op1 & ~op2; isLogic = true; break;                       // BIC
            case 0xF: res = ~op2; isLogic = true; break;                             // MVN
        }

        if (isLogic && S) {
            state.setFlagN((res >> 31) & 1);
            state.setFlagZ(res == 0);
            state.setFlagC(shifterCarry);
        }

        if (writeRd) {
            state.r[rd] = res;
            if (rd != 15) state.r[15] = nextPc;
        } else {
            state.r[15] = nextPc;
        }
        return true;
    }

    state.r[15] = nextPc;
    return true;
}

// ============================================================================
// Keil-Style ARM Disassembler
// ============================================================================

static const char* COND_NAMES[16] = {
    "EQ","NE","CS","CC","MI","PL","VS","VC",
    "HI","LS","GE","LT","GT","LE","","NV"
};

static const char* REG_NAMES[16] = {
    "R0","R1","R2","R3","R4","R5","R6","R7",
    "R8","R9","R10","R11","R12","SP","LR","PC"
};

static const char* SHIFT_NAMES[4] = { "LSL", "LSR", "ASR", "ROR" };

static std::string fmtRegList(uint32_t mask) {
    std::string out = "{";
    bool first = true;
    for (int i = 0; i < 16; ++i) {
        if ((mask >> i) & 1) {
            if (!first) out += ",";
            out += REG_NAMES[i];
            first = false;
        }
    }
    out += "}";
    return out;
}

std::string ArmCpu::disassemble(uint32_t addr, uint32_t instr) {
    if (instr == 0xFFFFFFFFu) return "DCD      0xFFFFFFFF";
    if (instr == 0xE1A00000u) return "NOP";

    const char* cond = COND_NAMES[(instr >> 28) & 0xF];
    char buf[128];

    // BX
    if ((instr & 0x0FFFFFF0u) == 0x012FFF10u) {
        std::snprintf(buf, sizeof(buf), "BX%s      %s", cond, REG_NAMES[instr & 0xFu]);
        return buf;
    }

    // SWI
    if ((instr & 0x0F000000u) == 0x0F000000u) {
        std::snprintf(buf, sizeof(buf), "SWI%s     #0x%06X", cond, instr & 0x00FFFFFFu);
        return buf;
    }

    // B / BL
    if ((instr & 0x0E000000u) == 0x0A000000u) {
        bool L = (instr >> 24) & 1;
        int32_t off = static_cast<int32_t>(instr << 8) >> 6;
        uint32_t target = static_cast<uint32_t>(static_cast<int32_t>(addr + 8) + off);
        std::snprintf(buf, sizeof(buf), "%s%s     0x%08X", L ? "BL" : "B", cond, target);
        return buf;
    }

    // LDM / STM
    if ((instr & 0x0E000000u) == 0x08000000u) {
        bool P = (instr >> 24) & 1;
        bool U = (instr >> 23) & 1;
        bool W = (instr >> 21) & 1;
        bool L = (instr >> 20) & 1;
        uint32_t rn = (instr >> 16) & 0xFu;
        const char* mode = U ? (P ? "IB" : "IA") : (P ? "DB" : "DA");
        if (rn == 13) {
            if (L && !P && U) mode = "FD";
            else if (!L && P && !U) mode = "FD";
        }
        std::string rl = fmtRegList(instr & 0xFFFFu);
        std::snprintf(buf, sizeof(buf), "%s%s%s   %s%s,%s", L ? "LDM" : "STM", cond, mode,
                      REG_NAMES[rn], W ? "!" : "", rl.c_str());
        return buf;
    }

    // MUL / MLA
    if ((instr & 0x0FC000F0u) == 0x00000090u) {
        bool A = (instr >> 21) & 1;
        bool S = (instr >> 20) & 1;
        uint32_t rd = (instr >> 16) & 0xFu;
        uint32_t rn = (instr >> 12) & 0xFu;
        uint32_t rs = (instr >> 8) & 0xFu;
        uint32_t rm = instr & 0xFu;
        if (A) {
            std::snprintf(buf, sizeof(buf), "MLA%s%s   %s,%s,%s,%s", cond, S ? "S" : "",
                          REG_NAMES[rd], REG_NAMES[rm], REG_NAMES[rs], REG_NAMES[rn]);
        } else {
            std::snprintf(buf, sizeof(buf), "MUL%s%s   %s,%s,%s", cond, S ? "S" : "",
                          REG_NAMES[rd], REG_NAMES[rm], REG_NAMES[rs]);
        }
        return buf;
    }

    // Single Data Transfer (LDR / STR)
    if ((instr & 0x0C000000u) == 0x04000000u) {
        bool I = (instr >> 25) & 1;
        bool P = (instr >> 24) & 1;
        bool U = (instr >> 23) & 1;
        bool B = (instr >> 22) & 1;
        bool W = (instr >> 21) & 1;
        bool L = (instr >> 20) & 1;
        uint32_t rn = (instr >> 16) & 0xFu;
        uint32_t rd = (instr >> 12) & 0xFu;

        std::string rhs;
        if (!I) {
            uint32_t off = instr & 0xFFFu;
            if (rn == 15 && P && off != 0) {
                uint32_t target = U ? (addr + 8 + off) : (addr + 8 - off);
                std::snprintf(buf, sizeof(buf), "%s%s%s   %s,[PC,#%s0x%X] ; 0x%08X",
                              L ? "LDR" : "STR", cond, B ? "B" : "", REG_NAMES[rd],
                              U ? "" : "-", off, target);
                return buf;
            }
            if (off == 0) {
                rhs = std::string("[") + REG_NAMES[rn] + "]";
            } else if (P) {
                char ob[32];
                std::snprintf(ob, sizeof(ob), "[%s,#%s0x%X]%s", REG_NAMES[rn], U ? "" : "-", off, W ? "!" : "");
                rhs = ob;
            } else {
                char ob[32];
                std::snprintf(ob, sizeof(ob), "[%s],#%s0x%X", REG_NAMES[rn], U ? "" : "-", off);
                rhs = ob;
            }
        } else {
            uint32_t rm = instr & 0xFu;
            uint32_t st = (instr >> 5) & 3u;
            uint32_t sa = (instr >> 7) & 0x1Fu;
            char shb[32] = "";
            if (sa != 0) std::snprintf(shb, sizeof(shb), ",%s #%u", SHIFT_NAMES[st], sa);
            if (P) {
                char ob[64];
                std::snprintf(ob, sizeof(ob), "[%s,%s%s%s]%s", REG_NAMES[rn], U ? "" : "-", REG_NAMES[rm], shb, W ? "!" : "");
                rhs = ob;
            } else {
                char ob[64];
                std::snprintf(ob, sizeof(ob), "[%s],%s%s%s", REG_NAMES[rn], U ? "" : "-", REG_NAMES[rm], shb);
                rhs = ob;
            }
        }
        std::snprintf(buf, sizeof(buf), "%s%s%s   %s,%s", L ? "LDR" : "STR", cond, B ? "B" : "", REG_NAMES[rd], rhs.c_str());
        return buf;
    }

    // Data Processing
    if ((instr & 0x0C000000u) == 0x00000000u) {
        static const char* DP_OPS[16] = {
            "AND","EOR","SUB","RSB","ADD","ADC","SBC","RSC",
            "TST","TEQ","CMP","CMN","ORR","MOV","BIC","MVN"
        };
        bool I = (instr >> 25) & 1;
        uint32_t op = (instr >> 21) & 0xFu;
        bool S = (instr >> 20) & 1;
        uint32_t rn = (instr >> 16) & 0xFu;
        uint32_t rd = (instr >> 12) & 0xFu;

        std::string op2s;
        if (I) {
            uint32_t imm = instr & 0xFFu;
            uint32_t rot = ((instr >> 8) & 0xFu) * 2u;
            uint32_t val = ror32(imm, rot);
            char ib[32];
            std::snprintf(ib, sizeof(ib), "#0x%08X", val);
            op2s = ib;
        } else {
            bool regShift = ((instr >> 4) & 1) != 0;
            uint32_t rm = instr & 0xFu;
            uint32_t st = (instr >> 5) & 3u;
            if (regShift) {
                uint32_t rs = (instr >> 8) & 0xFu;
                char rb[32];
                std::snprintf(rb, sizeof(rb), "%s,%s %s", REG_NAMES[rm], SHIFT_NAMES[st], REG_NAMES[rs]);
                op2s = rb;
            } else {
                uint32_t sa = (instr >> 7) & 0x1Fu;
                if (sa == 0 && st == 0) {
                    op2s = REG_NAMES[rm];
                } else if (sa == 0 && st == 3) {
                    op2s = std::string(REG_NAMES[rm]) + ",RRX";
                } else {
                    char rb[32];
                    std::snprintf(rb, sizeof(rb), "%s,%s #%u", REG_NAMES[rm], SHIFT_NAMES[st], sa ? sa : 32);
                    op2s = rb;
                }
            }
        }

        bool noRd = (op >= 8 && op <= 11);
        bool noRn = (op == 13 || op == 15);
        std::string mnem = std::string(DP_OPS[op]) + cond + ((S && !noRd) ? "S" : "");
        while (mnem.size() < 8) mnem.push_back(' ');

        if (noRd) {
            std::snprintf(buf, sizeof(buf), "%s%s,%s", mnem.c_str(), REG_NAMES[rn], op2s.c_str());
        } else if (noRn) {
            std::snprintf(buf, sizeof(buf), "%s%s,%s", mnem.c_str(), REG_NAMES[rd], op2s.c_str());
        } else {
            std::snprintf(buf, sizeof(buf), "%s%s,%s,%s", mnem.c_str(), REG_NAMES[rd], REG_NAMES[rn], op2s.c_str());
        }
        return buf;
    }

    std::snprintf(buf, sizeof(buf), "DCD      0x%08X", instr);
    return buf;
}

