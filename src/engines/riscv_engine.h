#pragma once
#include "../core/mcu_engine.h"
#include <array>
#include <string>
#include <unordered_map>
#include <vector>

namespace bopcore {

// Built-in RISC-V RV32IMAC CPU + Assembler (ESP32-C3/C6/H2/P4, CH32V, GD32VF103, FE310, BL6xx, RP2350-RV)
class RiscVEngine : public IMcuEngine {
public:
    explicit RiscVEngine(std::string devId = "esp32c3", int clkMHz = 160);

    std::string deviceId() const override { return devId_; }
    std::string engineName() const override { return "Built-in RISC-V RV32IMAC Core"; }
    std::string archSummary() const override { return devId_ + " (32-bit RISC-V)"; }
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
    uint8_t readMem8(uint32_t addr) const override;
    uint32_t readMem32(uint32_t addr) const override;
    void writeMem32(uint32_t addr, uint32_t value) override;
    std::string disassembleAt(uint32_t addr) const override;
    std::vector<MemRegionInfo> memoryRegions() const override;
    std::string takeUartOutput() override;

    uint64_t readGpioOutputMask() const override;
    uint64_t readGpioDirMask() const override;
    void writeGpioInputMask(uint64_t externalHighMask, uint64_t drivenMask) override;

private:
    enum class Op {
        NOP, LI, MV, ADD, SUB, MUL, AND, OR, XOR, ADDI,
        LW, SW, JAL, BEQ, BNE, BLT, BGE, EBREAK
    };
    struct Insn {
        uint32_t addr = 0;
        Op op = Op::NOP;
        uint8_t rd = 0;
        uint8_t rs1 = 0;
        uint8_t rs2 = 0;
        int32_t imm = 0;
        std::string text;
    };

    std::string devId_;
    int clockMHz_;
    IBridgeBus* bridge_ = nullptr;

    std::array<uint32_t, 32> x_{};
    std::array<uint32_t, 32> prevX_{};
    uint32_t pc_ = 0, prevPc_ = 0;
    uint32_t mstatus_ = 0x1800, prevMstatus_ = 0x1800;
    uint32_t mie_ = 0, mtvec_ = 0, mepc_ = 0, mcause_ = 0, mip_ = 0, mscratch_ = 0;
    std::vector<uint8_t> sram_;
    std::unordered_map<uint32_t, uint32_t> mmio_;
    std::vector<Insn> code_;
    uint64_t cycles_ = 0;
    bool halted_ = false;
    std::string haltReason_;
    std::string uartOut_;
};

} // namespace bopcore

