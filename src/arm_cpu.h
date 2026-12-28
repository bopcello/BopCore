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
    uint32_t r[16];     // R0..R12, R13(SP), R14(LR), R15(PC)
    uint32_t cpsr;      // N(31), Z(30), C(29), V(28), Q(27), I(7), F(6), T(5), Mode(4:0)
    uint32_t spsr;
    uint64_t cycles;
    bool halted;
    std::string haltReason;

    // Previous values for Keil-style change highlighting
    uint32_t prev_r[16];
    uint32_t prev_cpsr;

    void reset() {
        for (int i = 0; i < 16; ++i) {
            r[i] = 0;
            prev_r[i] = 0;
        }
        r[13] = 0x40008000; // Top of 32KB LPC2148 SRAM
        prev_r[13] = r[13];
        cpsr = 0x00000010;  // User mode (or 0x13 SVC)
        prev_cpsr = cpsr;
        spsr = 0;
        cycles = 0;
        halted = false;
        haltReason.clear();
    }

    void snapshotPrev() {
        for (int i = 0; i < 16; ++i) prev_r[i] = r[i];
        prev_cpsr = cpsr;
    }

    bool flagN() const { return (cpsr >> 31) & 1; }
    bool flagZ() const { return (cpsr >> 30) & 1; }
    bool flagC() const { return (cpsr >> 29) & 1; }
    bool flagV() const { return (cpsr >> 28) & 1; }
    bool flagI() const { return (cpsr >> 7) & 1; }
    bool flagF() const { return (cpsr >> 6) & 1; }
    bool flagT() const { return (cpsr >> 5) & 1; }
    uint32_t mode() const { return cpsr & 0x1F; }

    void setFlagN(bool v) { if (v) cpsr |= (1u << 31); else cpsr &= ~(1u << 31); }
    void setFlagZ(bool v) { if (v) cpsr |= (1u << 30); else cpsr &= ~(1u << 30); }
    void setFlagC(bool v) { if (v) cpsr |= (1u << 29); else cpsr &= ~(1u << 29); }
    void setFlagV(bool v) { if (v) cpsr |= (1u << 28); else cpsr &= ~(1u << 28); }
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

