#pragma once
#include "../core/mcu_engine.h"
#include <array>
#include <string>
#include <vector>

namespace bopcore {

// Built-in Zilog Z80 CPU + Assembler
class Z80Engine : public IMcuEngine {
public:
    explicit Z80Engine(std::string devId = "z80", int clkMHz = 20);

    std::string deviceId() const override { return devId_; }
    std::string engineName() const override { return "Built-in Zilog Z80 Core"; }
    std::string archSummary() const override { return devId_ + " (8-bit Z80)"; }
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
    uint8_t readMem8(uint32_t addr) const override { return mem_[addr & 0xFFFFu]; }
    uint32_t readMem32(uint32_t addr) const override;
    void writeMem32(uint32_t addr, uint32_t value) override;
    std::string disassembleAt(uint32_t addr) const override;
    std::vector<MemRegionInfo> memoryRegions() const override;
    std::string takeUartOutput() override;

    uint64_t readGpioOutputMask() const override {
        return static_cast<uint64_t>(ports_[1]) | (static_cast<uint64_t>(ports_[2]) << 8);
    }
    uint64_t readGpioDirMask() const override { return 0xFFFFULL; }
    void writeGpioInputMask(uint64_t externalHighMask, uint64_t drivenMask) override {
        uint8_t d1 = static_cast<uint8_t>(drivenMask & 0xFFu);
        ports_[1] = (ports_[1] & ~d1) | (static_cast<uint8_t>(externalHighMask & 0xFFu) & d1);
        uint8_t d2 = static_cast<uint8_t>((drivenMask >> 8) & 0xFFu);
        ports_[2] = (ports_[2] & ~d2) | (static_cast<uint8_t>((externalHighMask >> 8) & 0xFFu) & d2);
    }

private:
    enum class Op {
        NOP, LD_R_IMM, LD_R_R, ADD_A_IMM, ADD_A_R, SUB_IMM, SUB_R,
        AND_IMM, AND_R, OR_IMM, OR_R, XOR_IMM, XOR_R,
        INC_R, DEC_R, JP, JR, DJNZ, CALL, RET, OUT_PORT, IN_PORT, HALT
    };
    struct Insn {
        uint16_t addr = 0;
        Op op = Op::NOP;
        uint8_t r1 = 0;
        uint8_t r2 = 0;
        uint16_t imm = 0;
        std::string text;
    };

    std::string devId_;
    int clockMHz_;
    IBridgeBus* bridge_ = nullptr;

    // 0=B,1=C,2=D,3=E,4=H,5=L,6=F,7=A
    std::array<uint8_t, 8> r_{};
    std::array<uint8_t, 8> prevR_{};
    uint16_t sp_ = 0xFFFF, ix_ = 0, iy_ = 0, pc_ = 0, prevPc_ = 0;
    std::array<uint8_t, 65536> mem_{};
    std::array<uint8_t, 256> ports_{};
    std::vector<Insn> code_;
    uint64_t cycles_ = 0;
    bool halted_ = false;
    std::string haltReason_;
    std::string uartOut_;

    void setFlagsSZ(uint8_t v, bool carry = false);
};

} // namespace bopcore

