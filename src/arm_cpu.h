#pragma once
#include "core/mcu_engine.h"
#include <cstdint>
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>

struct BreakpointMap {
    std::unordered_set<uint32_t> addrs;
};

struct CpuState {
    // ARM7TDMI-S operating modes (CPSR[4:0])
    static constexpr uint32_t MODE_USR = 0x10;
    static constexpr uint32_t MODE_FIQ = 0x11;
    static constexpr uint32_t MODE_IRQ = 0x12;
    static constexpr uint32_t MODE_SVC = 0x13;
    static constexpr uint32_t MODE_ABT = 0x17;
    static constexpr uint32_t MODE_UND = 0x1B;
    static constexpr uint32_t MODE_SYS = 0x1F;

    uint32_t r[16];     // Active view: R0..R12, R13(SP), R14(LR), R15(PC)
    uint32_t cpsr;      // N(31), Z(30), C(29), V(28), Q(27), I(7), F(6), T(5), Mode(4:0)
    uint32_t spsr;      // Active mode SPSR mirror (0 in USR/SYS)

    // Complete ARM7TDMI-S banked register file
    uint32_t r8_usr[5];   // R8..R12 for USR/SYS/IRQ/SVC/ABT/UND
    uint32_t r8_fiq[5];   // R8..R12 for FIQ
    uint32_t r13_usr, r14_usr;
    uint32_t r13_fiq, r14_fiq;
    uint32_t r13_irq, r14_irq;
    uint32_t r13_svc, r14_svc;
    uint32_t r13_abt, r14_abt;
    uint32_t r13_und, r14_und;

    // All 5 ARM7TDMI-S Saved Program Status Registers
    uint32_t spsr_fiq, spsr_irq, spsr_svc, spsr_abt, spsr_und;
    uint32_t prev_spsr_fiq, prev_spsr_irq, prev_spsr_svc, prev_spsr_abt, prev_spsr_und;

    bool haltOnSwi = true; // Debugger option: true=halt on SWI, false=vector to 0x00000008 (SVC)
    uint64_t cycles;
    bool halted;
    std::string haltReason;

    // Previous values for Keil-style change highlighting
    uint32_t prev_r[16];
    uint32_t prev_cpsr;

    static int spsrBankIndex(uint32_t m) {
        switch (m & 0x1Fu) {
            case MODE_FIQ: return 0;
            case MODE_IRQ: return 1;
            case MODE_SVC: return 2;
            case MODE_ABT: return 3;
            case MODE_UND: return 4;
            default:       return -1; // USR / SYS have no SPSR
        }
    }

    static const char* modeName(uint32_t m) {
        switch (m & 0x1Fu) {
            case MODE_USR: return "USR";
            case MODE_FIQ: return "FIQ";
            case MODE_IRQ: return "IRQ";
            case MODE_SVC: return "SVC";
            case MODE_ABT: return "ABT";
            case MODE_UND: return "UND";
            case MODE_SYS: return "SYS";
            default:       return "INV";
        }
    }

    void saveBank(uint32_t m) {
        switch (m & 0x1Fu) {
            case MODE_FIQ:
                for (int i = 0; i < 5; ++i) r8_fiq[i] = r[8 + i];
                r13_fiq = r[13]; r14_fiq = r[14];
                break;
            case MODE_IRQ:
                for (int i = 0; i < 5; ++i) r8_usr[i] = r[8 + i];
                r13_irq = r[13]; r14_irq = r[14];
                break;
            case MODE_SVC:
                for (int i = 0; i < 5; ++i) r8_usr[i] = r[8 + i];
                r13_svc = r[13]; r14_svc = r[14];
                break;
            case MODE_ABT:
                for (int i = 0; i < 5; ++i) r8_usr[i] = r[8 + i];
                r13_abt = r[13]; r14_abt = r[14];
                break;
            case MODE_UND:
                for (int i = 0; i < 5; ++i) r8_usr[i] = r[8 + i];
                r13_und = r[13]; r14_und = r[14];
                break;
            default: // USR / SYS
                for (int i = 0; i < 5; ++i) r8_usr[i] = r[8 + i];
                r13_usr = r[13]; r14_usr = r[14];
                break;
        }
    }

    void loadBank(uint32_t m) {
        switch (m & 0x1Fu) {
            case MODE_FIQ:
                for (int i = 0; i < 5; ++i) r[8 + i] = r8_fiq[i];
                r[13] = r13_fiq; r[14] = r14_fiq;
                spsr = spsr_fiq;
                break;
            case MODE_IRQ:
                for (int i = 0; i < 5; ++i) r[8 + i] = r8_usr[i];
                r[13] = r13_irq; r[14] = r14_irq;
                spsr = spsr_irq;
                break;
            case MODE_SVC:
                for (int i = 0; i < 5; ++i) r[8 + i] = r8_usr[i];
                r[13] = r13_svc; r[14] = r14_svc;
                spsr = spsr_svc;
                break;
            case MODE_ABT:
                for (int i = 0; i < 5; ++i) r[8 + i] = r8_usr[i];
                r[13] = r13_abt; r[14] = r14_abt;
                spsr = spsr_abt;
                break;
            case MODE_UND:
                for (int i = 0; i < 5; ++i) r[8 + i] = r8_usr[i];
                r[13] = r13_und; r[14] = r14_und;
                spsr = spsr_und;
                break;
            default: // USR / SYS
                for (int i = 0; i < 5; ++i) r[8 + i] = r8_usr[i];
                r[13] = r13_usr; r[14] = r14_usr;
                spsr = 0;
                break;
        }
    }

    uint32_t getActiveSpsr() const {
        switch (mode()) {
            case MODE_FIQ: return spsr_fiq;
            case MODE_IRQ: return spsr_irq;
            case MODE_SVC: return spsr_svc;
            case MODE_ABT: return spsr_abt;
            case MODE_UND: return spsr_und;
            default:       return 0;
        }
    }

    void setActiveSpsr(uint32_t val) {
        switch (mode()) {
            case MODE_FIQ: spsr_fiq = val; spsr = val; break;
            case MODE_IRQ: spsr_irq = val; spsr = val; break;
            case MODE_SVC: spsr_svc = val; spsr = val; break;
            case MODE_ABT: spsr_abt = val; spsr = val; break;
            case MODE_UND: spsr_und = val; spsr = val; break;
            default:       spsr = 0; break;
        }
    }

    void switchMode(uint32_t newMode) {
        uint32_t oldM = cpsr & 0x1Fu;
        uint32_t newM = newMode & 0x1Fu;
        if (oldM == newM) return;
        saveBank(oldM);
        cpsr = (cpsr & ~0x1Fu) | newM;
        loadBank(newM);
    }

    void reset() {
        for (int i = 0; i < 16; ++i) {
            r[i] = 0;
            prev_r[i] = 0;
        }
        for (int i = 0; i < 5; ++i) {
            r8_usr[i] = 0;
            r8_fiq[i] = 0;
        }
        r[13] = 0x40008000; // Top of 32KB LPC2148 SRAM
        prev_r[13] = r[13];
        r13_usr = 0x40008000; r14_usr = 0;
        r13_fiq = 0x40007C00; r14_fiq = 0;
        r13_irq = 0x40007800; r14_irq = 0;
        r13_svc = 0x40007E00; r14_svc = 0;
        r13_abt = 0x40007600; r14_abt = 0;
        r13_und = 0x40007400; r14_und = 0;
        cpsr = MODE_USR;    // User mode (default compatible with existing samples)
        prev_cpsr = cpsr;
        spsr = 0;
        spsr_fiq = spsr_irq = spsr_svc = spsr_abt = spsr_und = 0;
        prev_spsr_fiq = prev_spsr_irq = prev_spsr_svc = prev_spsr_abt = prev_spsr_und = 0;
        cycles = 0;
        halted = false;
        haltReason.clear();
    }

    void snapshotPrev() {
        for (int i = 0; i < 16; ++i) prev_r[i] = r[i];
        prev_cpsr = cpsr;
        prev_spsr_fiq = spsr_fiq;
        prev_spsr_irq = spsr_irq;
        prev_spsr_svc = spsr_svc;
        prev_spsr_abt = spsr_abt;
        prev_spsr_und = spsr_und;
    }

    bool flagN() const { return (cpsr >> 31) & 1; }
    bool flagZ() const { return (cpsr >> 30) & 1; }
    bool flagC() const { return (cpsr >> 29) & 1; }
    bool flagV() const { return (cpsr >> 28) & 1; }
    bool flagQ() const { return (cpsr >> 27) & 1; }
    bool flagI() const { return (cpsr >> 7) & 1; }
    bool flagF() const { return (cpsr >> 6) & 1; }
    bool flagT() const { return (cpsr >> 5) & 1; }
    uint32_t mode() const { return cpsr & 0x1F; }

    void setFlagN(bool v) { if (v) cpsr |= (1u << 31); else cpsr &= ~(1u << 31); }
    void setFlagZ(bool v) { if (v) cpsr |= (1u << 30); else cpsr &= ~(1u << 30); }
    void setFlagC(bool v) { if (v) cpsr |= (1u << 29); else cpsr &= ~(1u << 29); }
    void setFlagV(bool v) { if (v) cpsr |= (1u << 28); else cpsr &= ~(1u << 28); }
    void setFlagQ(bool v) { if (v) cpsr |= (1u << 27); else cpsr &= ~(1u << 27); }
    void setFlagI(bool v) { if (v) cpsr |= (1u << 7); else cpsr &= ~(1u << 7); }
    void setFlagF(bool v) { if (v) cpsr |= (1u << 6); else cpsr &= ~(1u << 6); }
    void setFlagT(bool v) { if (v) cpsr |= (1u << 5); else cpsr &= ~(1u << 5); }
};

class Lpc2148Memory {
public:
    static constexpr uint32_t FLASH_BASE = 0x00000000;
    static constexpr uint32_t FLASH_SIZE = 512 * 1024; // 512 KB
    static constexpr uint32_t SRAM_BASE  = 0x40000000;
    static constexpr uint32_t SRAM_SIZE  = 32 * 1024;  // 32 KB

    std::vector<uint8_t> flash;
    std::vector<uint8_t> sram;
    std::vector<uint8_t> prevSram;
    std::unordered_map<uint32_t, uint32_t> periph; // LPC2148 VPB/AHB registers
    std::string uartOutput;
    bopcore::IBridgeBus* bridge = nullptr;
    uint32_t externalAdcMv[16]{};
    bool hasExternalAdc[16]{};

    Lpc2148Memory() : flash(FLASH_SIZE, 0xFF), sram(SRAM_SIZE, 0), prevSram(SRAM_SIZE, 0) {
        resetPeripherals();
    }

    void resetAll() {
        std::fill(flash.begin(), flash.end(), 0xFF);
        std::fill(sram.begin(), sram.end(), 0x00);
        std::fill(prevSram.begin(), prevSram.end(), 0x00);
        resetPeripherals();
        uartOutput.clear();
    }

    void resetRamAndPeriph() {
        std::fill(sram.begin(), sram.end(), 0x00);
        std::fill(prevSram.begin(), prevSram.end(), 0x00);
        resetPeripherals();
        uartOutput.clear();
    }

    void snapshotSram() {
        prevSram = sram;
    }

    void resetPeripherals() {
        periph.clear();
        // GPIO0 & GPIO1
        periph[0xE0028000] = 0; // IOPIN0
        periph[0xE0028004] = 0; // IOSET0
        periph[0xE0028008] = 0; // IODIR0
        periph[0xE002800C] = 0; // IOCLR0
        periph[0xE0028010] = 0; // IOPIN1
        periph[0xE0028014] = 0; // IOSET1
        periph[0xE0028018] = 0; // IODIR1
        periph[0xE002801C] = 0; // IOCLR1
        // PINSEL
        periph[0xE002C000] = 0; // PINSEL0
        periph[0xE002C004] = 0; // PINSEL1
        periph[0xE002C014] = 0; // PINSEL2
        // UART0 LSR ready
        periph[0xE000C014] = 0x60; // U0LSR: THRE | TEMT
    }

    uint8_t  read8(uint32_t addr) const;
    uint16_t read16(uint32_t addr) const;
    uint32_t read32(uint32_t addr) const;

    void write8(uint32_t addr, uint8_t val);
    void write16(uint32_t addr, uint16_t val);
    void write32(uint32_t addr, uint32_t val);

    void writeFlashDirect(uint32_t addr, uint8_t val) {
        if (addr < FLASH_SIZE) flash[addr] = val;
    }
    void writeSramDirect(uint32_t addr, uint8_t val) {
        if (addr >= SRAM_BASE && addr < SRAM_BASE + SRAM_SIZE) {
            sram[addr - SRAM_BASE] = val;
        }
    }
};

class ArmCpu {
public:
    CpuState state;
    Lpc2148Memory mem;

    ArmCpu() { reset(); }

    void reset() {
        state.reset();
        mem.resetRamAndPeriph();
    }

    bool step(); // Returns true if executed, false if halted
    static std::string disassemble(uint32_t addr, uint32_t instr);
};

