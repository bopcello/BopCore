#pragma once
#include "../core/mcu_engine.h"
#include <array>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace bopcore {

// Built-in multi-architecture engine with architecture-specific register sets,
// memory maps, native mnemonic execution, and BopBridge peripheral/sensor support.
class UniversalEngine : public IMcuEngine {
public:
    explicit UniversalEngine(std::string devId);

    std::string deviceId() const override { return devId_; }
    std::string engineName() const override { return engineLabel_; }
    std::string archSummary() const override { return archSummary_; }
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
        NOP, MOV_IMM, MOV_R, ADD, SUB, MUL, AND, OR, XOR, CMP,
        JMP, JZ, JNZ, JGT, JLT, CALL, RET,
        OUT_PORT, IN_PORT, SENS, DAC, PRINT, HALT
    };
    struct Insn {
        uint32_t addr = 0;
        Op op = Op::NOP;
        uint8_t rd = 0;
        uint8_t rs1 = 0;
        uint8_t rs2 = 0;
        bool useImm = false;
        int32_t imm = 0;
        std::string text;
    };

    std::string devId_;
    std::string engineLabel_;
    std::string archSummary_;
    int bitWidth_ = 32;
    int clockMHz_ = 48;
    uint32_t sramBase_ = 0x20000000u;
    IBridgeBus* bridge_ = nullptr;

    std::vector<std::string> regNames_;
    std::array<uint32_t, 16> regs_{};
    std::array<uint32_t, 16> prevRegs_{};
    uint32_t pc_ = 0, prevPc_ = 0;
    uint32_t sr_ = 0, prevSr_ = 0; // bits: 0=C, 1=Z, 2=N
    std::vector<uint32_t> stack_;
    std::vector<uint8_t> sram_;
    std::unordered_map<uint32_t, uint32_t> ports_;
    std::vector<Insn> code_;
    uint64_t cycles_ = 0;
    bool halted_ = false;
    std::string haltReason_;
    std::string uartOut_;

    void configureForDevice();
    uint32_t maskBits(uint32_t v) const;
    void updateFlags(uint32_t v, bool carry = false);
    int parseRegIndex(const std::string& tok) const;
};

// Factory that constructs the optimal engine for any MCU in the catalog.
std::unique_ptr<IMcuEngine> createEngineForMcu(const std::string& mcuId);

} // namespace bopcore

