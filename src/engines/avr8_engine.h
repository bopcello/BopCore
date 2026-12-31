#pragma once
#include "../core/mcu_engine.h"
#include <array>
#include <string>
#include <vector>

namespace bopcore {

// Built-in Microchip AVR8 (ATmega328P, ATmega2560, ATmega32U4, ATtiny85/13A, AVR-DA/DD)
class Avr8Engine : public IMcuEngine {
public:
    explicit Avr8Engine(std::string devId = "atmega328p", int clkMHz = 16);

    std::string deviceId() const override { return devId_; }
    std::string engineName() const override { return "Built-in AVR8 Core"; }
    std::string archSummary() const override { return devId_ + " (8-bit AVR)"; }
    int clockHz() const override { return clockMHz_ * 1000000; }

    void attachBridge(IBridgeBus* bridge) override { bridge_ = bridge; }
    AssembleOutput assemble(const std::string& source) override;
    void reset() override;
    bool step() override;
    bool isHalted() const override { return halted_; }
    std::string haltReason() const override { return haltReason_; }
    uint64_t cycles() const override { return cycles_; }

    uint32_t getPC() const override { return pc_; }
    std::vector<RegValue> getRegisters() const override;
    std::vector<RegValue> getStatusFlags() const override;
    bool setRegister(const std::string& name, uint32_t value) override;
    bool setStatusFlag(const std::string& name, uint32_t value) override;
    void clearHalt() override { halted_ = false; haltReason_.clear(); }
    uint8_t readMem8(uint32_t addr) const override { return data_[addr & 0xFFFFu]; }
    uint32_t readMem32(uint32_t addr) const override;
    void writeMem32(uint32_t addr, uint32_t value) override;
    std::string disassembleAt(uint32_t addr) const override;
    std::vector<MemRegionInfo> memoryRegions() const override;
    std::string takeUartOutput() override;

    uint64_t readGpioOutputMask() const override;
    uint64_t readGpioDirMask() const override;
    void writeGpioInputMask(uint64_t externalHighMask, uint64_t drivenMask) override;
    void setExternalAnalogMv(int adcChannel, uint32_t mv) override;

private:
    enum class Op {
        NOP, LDI, MOV, ADD, ADC, SUB, SUBI, AND, OR, EOR,
        CP, CPI, INC, DEC, RJMP, RCALL, RET, BREQ, BRNE, BRLT, BRGE,
        IN_IO, OUT_IO, LDS, STS, BREAK
    };
    struct Insn {
        uint16_t addr = 0;
        Op op = Op::NOP;
        uint8_t rd = 0;
        uint8_t rr = 0;
        uint16_t imm = 0;
        std::string text;
    };

    std::string devId_;
    int clockMHz_;
    IBridgeBus* bridge_ = nullptr;

    std::array<uint8_t, 32> r_{};
    std::array<uint8_t, 32> prevR_{};
    uint8_t sreg_ = 0; // I T H S V N Z C
    uint8_t prevSreg_ = 0;
    uint16_t sp_ = 0x08FF;
    uint16_t pc_ = 0, prevPc_ = 0;
    std::array<uint8_t, 65536> data_{};
    std::vector<Insn> flash_;
    uint64_t cycles_ = 0;
    bool halted_ = false;
    std::string haltReason_;
    std::string uartOut_;

    void updateNZ(uint8_t v, bool carry = false);
};

} // namespace bopcore

