#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace bopcore {

// Unified Hardware & Virtual Sensor Bridge interface exposed to all MCU engines
// Memory-mapped at 0xE0100000..0xE01000FF (32-bit engines) and via port/SFR hooks (8/16-bit)
class IBridgeBus {
public:
    virtual ~IBridgeBus() = default;

    // Virtual & Host Sensors (integer/fixed-point MCU-friendly values)
    virtual int32_t readTempDeciC() const = 0;      // e.g. 245 = 24.5 C
    virtual int32_t readHumidityDeciPct() const = 0;// e.g. 520 = 52.0 %
    virtual uint32_t readIrProximity() const = 0;   // 0..1023
    virtual uint32_t readIrNecCode() const = 0;     // 32-bit NEC code
    virtual uint32_t readTofDistanceMm() const = 0; // 20..4000 mm
    virtual int32_t readImuAccelMilliG(int axis) const = 0; // 0=X,1=Y,2=Z
    virtual uint32_t readLightLux() const = 0;
    virtual uint32_t readPressureHpa() const = 0;
    virtual uint32_t readPotMv() const = 0;         // 0..3300 mV

    // Host Hardware Bridges
    virtual uint32_t readMicAdcSample() const = 0;  // 0..4095 (12-bit PCM/RMS)
    virtual void writeDacSample(uint32_t sample12bit) = 0;
    virtual uint32_t readCameraLuma() const = 0;    // 0..255 average brightness
    virtual uint32_t readKeyboardMask() const = 0;  // Live key states bitmask
    virtual uint32_t readWifiStatus() const = 0;    // bit0=ready, bit1=connected
    virtual uint32_t readBleStatus() const = 0;     // bit0=radio, bit1=connected

    virtual uint32_t readBridgeReg(uint32_t offset) const = 0;
    virtual void writeBridgeReg(uint32_t offset, uint32_t value) = 0;
};

struct RegValue {
    std::string name;
    uint32_t value = 0;
    uint32_t prevValue = 0;
    int bitWidth = 32; // 8, 16, or 32
    std::string desc;
    bool editable = true;
};

struct DisasmLine {
    uint32_t addr = 0;
    uint32_t raw = 0;
    std::string text;
};

struct MemRegionInfo {
    std::string name;
    uint32_t base = 0;
    uint32_t size = 0;
};

struct EngineMessage {
    int line = 0;
    bool isError = false;
    std::string text;
};

struct AssembleOutput {
    bool success = false;
    uint32_t entryPoint = 0;
    uint32_t codeSize = 0;
    uint32_t dataSize = 0;
    std::vector<EngineMessage> messages;
    std::vector<uint32_t> codeAddrs;
    std::vector<std::pair<uint32_t, int>> addrToLine;
    std::vector<std::pair<int, uint32_t>> lineToAddr;
};

enum class MemSpace : uint8_t {
    Unified = 0,
    Code    = 1,
    IRAM    = 2,
    XRAM    = 3,
    SFR     = 4,
    IO      = 5
};

enum DebugCap : uint32_t {
    DCAP_NONE           = 0,
    DCAP_STEP           = 1u << 0,
    DCAP_BREAKPOINTS    = 1u << 1,
    DCAP_WATCHPOINTS    = 1u << 2,
    DCAP_CYCLE_ACCURATE = 1u << 3,
    DCAP_BITFIELDS      = 1u << 4,
    DCAP_INTERRUPTS     = 1u << 5,
    DCAP_FAULT_CHECKS   = 1u << 6,
    DCAP_SNAPSHOTS      = 1u << 7,
    DCAP_EXTERNAL_GDB   = 1u << 8
};

class IMcuEngine;

struct IDebugHook {
    virtual ~IDebugHook() = default;
    virtual void onInstruction(IMcuEngine* eng, uint32_t pc, uint64_t cycles) = 0;
    virtual void onMemAccess(IMcuEngine* eng, MemSpace space, uint32_t addr,
                             uint8_t size, uint32_t value, bool isWrite) = 0;
    virtual void onInterrupt(IMcuEngine* eng, uint32_t vector, bool entering) {
        (void)eng; (void)vector; (void)entering;
    }
    virtual void onBusFault(IMcuEngine* eng, MemSpace space, uint32_t addr,
                            const char* reason) {
        (void)eng; (void)space; (void)addr; (void)reason;
    }
};

class IMcuEngine {
public:
    virtual ~IMcuEngine() = default;

    virtual std::string deviceId() const = 0;
    virtual std::string engineName() const = 0;
    virtual std::string archSummary() const = 0;
    virtual int clockHz() const { return 16000000; }

    virtual void attachBridge(IBridgeBus* bridge) = 0;
    virtual AssembleOutput assemble(const std::string& source) = 0;
    virtual void reset() = 0;
    virtual bool step() = 0;
    virtual bool isHalted() const = 0;
    virtual std::string haltReason() const = 0;
    virtual uint64_t cycles() const = 0;

    // Debug foundation: null-checked fast path so Debug Mode OFF costs ~0.
    void setDebugHook(IDebugHook* hook) { debugHook_ = hook; }
    IDebugHook* debugHook() const { return debugHook_; }
    virtual uint32_t debugCapabilities() const {
        return DCAP_STEP | DCAP_BREAKPOINTS | DCAP_WATCHPOINTS | DCAP_BITFIELDS;
    }

    virtual uint32_t getPC() const = 0;
    virtual uint32_t readStackPointer() const { return 0; }
    virtual uint32_t getLinkRegister() const { return 0; }
    virtual std::vector<RegValue> getRegisters() const = 0;
    virtual std::vector<RegValue> getStatusFlags() const = 0;
    virtual bool setRegister(const std::string& name, uint32_t value) {
        (void)name; (void)value; return false;
    }
    virtual bool setStatusFlag(const std::string& name, uint32_t value) {
        (void)name; (void)value; return false;
    }
    virtual void clearHalt() {}
    virtual uint8_t readMem8(uint32_t addr) const = 0;
    virtual uint32_t readMem32(uint32_t addr) const = 0;
    // Side-effect-free peek helpers for inspectors, watch expressions, and decoders.
    virtual uint8_t peekMem8(MemSpace space, uint32_t addr) const {
        (void)space; return readMem8(addr);
    }
    virtual uint32_t peekMem32(MemSpace space, uint32_t addr) const {
        (void)space; return readMem32(addr);
    }
    virtual void writeMem32(uint32_t addr, uint32_t value) = 0;
    virtual std::string disassembleAt(uint32_t addr) const = 0;
    virtual std::vector<MemRegionInfo> memoryRegions() const = 0;
    virtual std::string takeUartOutput() = 0;

    // Unified GPIO / Analog / Prebuilt Binary hooks for Circuit & .bopproj coupling
    virtual uint64_t readGpioOutputMask() const { return 0; }
    virtual uint64_t readGpioDirMask() const { return 0; }
    virtual void writeGpioInputMask(uint64_t externalHighMask, uint64_t drivenMask) {
        (void)externalHighMask; (void)drivenMask;
    }
    virtual void setExternalAnalogMv(int adcChannel, uint32_t mv) {
        (void)adcChannel; (void)mv;
    }
    virtual uint32_t readDac12Bit() const { return 2048; }
    virtual bool loadPrebuiltBinary(const std::vector<uint8_t>& image, uint32_t entryPoint = 0) {
        (void)image; (void)entryPoint; return false;
    }
    virtual std::vector<uint8_t> dumpProgramBinary(uint32_t maxBytes = 65536) const {
        (void)maxBytes; return {};
    }

protected:
    IDebugHook* debugHook_ = nullptr;
};

} // namespace bopcore
