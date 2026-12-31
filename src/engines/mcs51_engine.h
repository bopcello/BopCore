#pragma once
#include "../core/mcu_engine.h"
#include <array>
#include <string>
#include <vector>

namespace bopcore {

// Built-in Intel MCS-51 (8051/8052/AT89/EFM8/N76E003/MS51) CPU + Assembler
class Mcs51Engine : public IMcuEngine {
public:
    explicit Mcs51Engine(std::string devId = "i8051", int clkMHz = 12);

    std::string deviceId() const override { return devId_; }
    std::string engineName() const override { return "Built-in MCS-51 (8051)"; }
    std::string archSummary() const override { return devId_ + " (8-bit 8051)"; }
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
    uint64_t readGpioDirMask() const override { return 0xFFFFFFFFULL; }
    void writeGpioInputMask(uint64_t externalHighMask, uint64_t drivenMask) override;

private:
    enum class Op {
        NOP, MOV_R_IMM, MOV_A_IMM, MOV_A_R, MOV_R_A, MOV_SFR_IMM, MOV_SFR_A, MOV_A_SFR,
        ADD_A_IMM, ADD_A_R, SUBB_A_IMM, SUBB_A_R, ANL_A_IMM, ANL_A_R,
        ORL_A_IMM, ORL_A_R, XRL_A_IMM, XRL_A_R,
        INC_A, INC_R, DEC_A, DEC_R, CPL_A, CLR_A, MUL_AB, DIV_AB,
        SJMP, LJMP, JZ, JNZ, DJNZ_R, LCALL, RET, HALT
    };
    struct Insn {
        uint16_t addr = 0;
        Op op = Op::NOP;
        uint8_t a = 0;
        uint16_t b = 0;
        std::string text;
        uint32_t rawBytes = 0;
    };

    std::string devId_;
    int clockMHz_;
    IBridgeBus* bridge_ = nullptr;

    std::array<uint8_t, 256> iram_{};
    std::array<uint8_t, 256> sfr_{};
    std::array<uint8_t, 65536> xram_{};
    std::vector<Insn> rom_;
    std::array<uint8_t, 256> prevIram_{};
    uint16_t pc_ = 0;
    uint16_t prevPc_ = 0;
    uint16_t dptr_ = 0;
    uint64_t cycles_ = 0;
    bool halted_ = false;
    std::string haltReason_;
    std::string uartOut_;

    uint8_t readSfr(uint8_t addr) const;
    void writeSfr(uint8_t addr, uint8_t val);
    void updateParity();
};

} // namespace bopcore

