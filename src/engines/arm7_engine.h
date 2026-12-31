#pragma once
#include "../core/mcu_engine.h"
#include "../arm_cpu.h"
#include "../arm_asm.h"

namespace bopcore {

class Arm7Engine : public IMcuEngine {
public:
    explicit Arm7Engine(std::string devId = "lpc2148", int clkMHz = 60);

    std::string deviceId() const override { return devId_; }
    std::string engineName() const override { return "Built-in ARM7/Cortex-M Core"; }
    std::string archSummary() const override;
    int clockHz() const override { return clockMHz_ * 1000000; }

    void attachBridge(IBridgeBus* bridge) override { cpu_.mem.bridge = bridge; }
    AssembleOutput assemble(const std::string& source) override;
    void reset() override;
    bool step() override;
    bool isHalted() const override { return cpu_.state.halted; }
    std::string haltReason() const override { return cpu_.state.haltReason; }
    uint64_t cycles() const override { return cpu_.state.cycles; }

    uint32_t getPC() const override { return cpu_.state.r[15]; }
    uint32_t readStackPointer() const override { return cpu_.state.r[13]; }
    uint32_t getLinkRegister() const override { return cpu_.state.r[14]; }
    uint32_t debugCapabilities() const override {
        return DCAP_STEP | DCAP_BREAKPOINTS | DCAP_WATCHPOINTS | DCAP_CYCLE_ACCURATE |
               DCAP_BITFIELDS | DCAP_INTERRUPTS | DCAP_FAULT_CHECKS;
    }
    std::vector<RegValue> getRegisters() const override;
    std::vector<RegValue> getStatusFlags() const override;
    bool setRegister(const std::string& name, uint32_t value) override;
    bool setStatusFlag(const std::string& name, uint32_t value) override;
    void clearHalt() override { cpu_.state.halted = false; cpu_.state.haltReason.clear(); }
    uint8_t readMem8(uint32_t addr) const override { return cpu_.mem.read8(addr); }
    uint32_t readMem32(uint32_t addr) const override { return cpu_.mem.read32(addr); }
    void writeMem32(uint32_t addr, uint32_t value) override {
        cpu_.mem.write32(addr, value);
        if (debugHook_) debugHook_->onMemAccess(this, MemSpace::Unified, addr, 4, value, true);
    }
    std::string disassembleAt(uint32_t addr) const override;
    std::vector<MemRegionInfo> memoryRegions() const override;
    std::string takeUartOutput() override;

    uint64_t readGpioOutputMask() const override;
    uint64_t readGpioDirMask() const override;
    void writeGpioInputMask(uint64_t externalHighMask, uint64_t drivenMask) override;
    void setExternalAnalogMv(int adcChannel, uint32_t mv) override;
    uint32_t readDac12Bit() const override;
    bool loadPrebuiltBinary(const std::vector<uint8_t>& image, uint32_t entryPoint = 0) override;
    std::vector<uint8_t> dumpProgramBinary(uint32_t maxBytes = 65536) const override;

    ArmCpu& rawCpu() { return cpu_; }
    const AsmResult& lastAsm() const { return lastAsm_; }

private:
    std::string devId_;
    int clockMHz_;
    ArmCpu cpu_;
    AsmResult lastAsm_;
    size_t uartCursor_ = 0;
};

} // namespace bopcore

