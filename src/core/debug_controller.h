#pragma once
#include "mcu_engine.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace bopcore {

class CircuitSimulator;
class GdbRspClient;

enum class HitCompareMode : uint8_t {
    Always = 0,  // break on every hit (when condition is true)
    AtLeast = 1, // hitCount >= hitTarget
    Equal = 2,   // hitCount == hitTarget
    Modulo = 3   // (hitCount % hitTarget) == 0
};

enum class WatchMode : uint8_t {
    Write = 0,
    Read = 1,
    ReadWrite = 2,
    Change = 3
};

enum class CircuitBreakMetric : uint8_t {
    VoltageAbove = 0, // node voltage > threshold (V)
    VoltageBelow = 1, // node voltage < threshold (V)
    CurrentAbove = 2, // component |I| > threshold (A)
    TempAbove = 3,    // component Tj > threshold (C)
    SoaExceeded = 4   // thermal / SOA limit flag tripped
};

struct BreakpointEntry {
    uint32_t id = 0;
    uint32_t addr = 0;
    bool enabled = true;
    std::string condition;
    uint64_t hitCount = 0;
    uint64_t hitTarget = 0;
    HitCompareMode hitMode = HitCompareMode::Always;
    int line = -1;
};

struct WatchpointEntry {
    uint32_t id = 0;
    MemSpace space = MemSpace::Unified;
    uint32_t addr = 0;
    uint8_t size = 4; // 1, 2, or 4 bytes
    WatchMode mode = WatchMode::Write;
    bool enabled = true;
    std::string condition;
    uint64_t hitCount = 0;
    uint64_t hitTarget = 0;
    HitCompareMode hitMode = HitCompareMode::Always;
    bool hasLastValue = false;
    uint32_t lastValue = 0;
};

struct CircuitBreakpointEntry {
    uint32_t id = 0;
    std::string target; // node name (e.g. "NET_LED1") or component label (e.g. "R1")
    CircuitBreakMetric metric = CircuitBreakMetric::VoltageAbove;
    double threshold = 3.6;
    bool enabled = true;
    uint64_t hitCount = 0;
};

struct DebugBreakEvent {
    bool triggered = false;
    bool isWatchpoint = false;
    bool isCircuitBreak = false;
    bool isFault = false;
    uint32_t id = 0;
    uint32_t pc = 0;
    uint32_t accessAddr = 0;
    uint32_t value = 0;
    double analogValue = 0.0;
    MemSpace space = MemSpace::Unified;
    bool isWrite = false;
    std::string message;
};

// Phase 2: Call stack & stack watermark
struct CallFrame {
    uint32_t callPc = 0;
    uint32_t returnAddr = 0;
    uint32_t targetPc = 0;
    bool isInterrupt = false;
};

// Phase 3: Instruction execution trace ring buffer
struct ExecTraceEntry {
    uint32_t pc = 0;
    uint64_t cycles = 0;
    std::string disasm;
};

// Phase 3: Watch expression
struct WatchExprEntry {
    uint32_t id = 0;
    std::string expr;
    uint64_t value = 0;
    bool valid = false;
    std::string error;
};

// Phase 3: Pin timeline transition
struct PinTransitionSample {
    uint64_t cycles = 0;
    uint64_t gpioMask = 0;
};

// Phase 4: Profiler & IRQ monitor
struct ProfilerEntry {
    uint32_t pc = 0;
    uint64_t hits = 0;
    uint64_t totalCycles = 0;
    bool isExact = false;
};

struct IrqStatsEntry {
    uint32_t vector = 0;
    uint64_t count = 0;
    uint64_t activeDepth = 0;
    uint64_t lastEntryCycle = 0;
    uint64_t totalActiveCycles = 0;
    bool isExact = false;
};

// Phase 4: State Snapshot & Diff
struct DebugSnapshot {
    std::string name;
    uint32_t pc = 0;
    uint64_t cycles = 0;
    std::vector<RegValue> regs;
    uint32_t sramBase = 0;
    std::vector<uint8_t> sramDump;
    bool liveIoWarning = true;
};

class DebugController : public IDebugHook {
public:
    DebugController() = default;

    // Expression evaluator used by conditional breakpoints, watchpoints, and Watch List.
    static bool evaluateExpression(const std::string& expr,
                                   const IMcuEngine* eng,
                                   uint64_t& outValue,
                                   std::string* outError = nullptr,
                                   uint64_t hitCount = 0,
                                   uint32_t accessAddr = 0,
                                   uint32_t accessValue = 0);

    static const char* memSpaceName(MemSpace s);
    static MemSpace parseMemSpace(const std::string& s);
    static const char* watchModeName(WatchMode m);
    static const char* hitModeName(HitCompareMode m);
    static const char* circuitMetricName(CircuitBreakMetric m);

    // Phase 1: Breakpoints
    uint32_t addBreakpoint(uint32_t addr, const std::string& condition = "",
                           HitCompareMode hitMode = HitCompareMode::Always,
                           uint64_t hitTarget = 0, int line = -1);
    bool removeBreakpointById(uint32_t id);
    bool removeBreakpointAtAddr(uint32_t addr);
    bool toggleBreakpoint(uint32_t addr, int line = -1);
    bool setBreakpointEnabled(uint32_t id, bool enabled);
    bool updateBreakpoint(uint32_t id, const std::string& condition,
                          HitCompareMode hitMode, uint64_t hitTarget, bool enabled);
    void clearBreakpoints();
    bool hasBreakpointAt(uint32_t addr) const;
    const std::vector<BreakpointEntry>& breakpoints() const { return breakpoints_; }
    void syncGdbBreakpoints(GdbRspClient* client, bool enable) const;

    // Phase 1: Watchpoints
    uint32_t addWatchpoint(MemSpace space, uint32_t addr, uint8_t size,
                           WatchMode mode, const std::string& condition = "",
                           HitCompareMode hitMode = HitCompareMode::Always,
                           uint64_t hitTarget = 0);
    bool removeWatchpoint(uint32_t id);
    bool setWatchpointEnabled(uint32_t id, bool enabled);
    void clearWatchpoints();
    const std::vector<WatchpointEntry>& watchpoints() const { return watchpoints_; }

    // Phase 2: Circuit-Aware Breakpoints
    uint32_t addCircuitBreakpoint(const std::string& target, CircuitBreakMetric metric,
                                  double threshold);
    bool removeCircuitBreakpoint(uint32_t id);
    void clearCircuitBreakpoints();
    const std::vector<CircuitBreakpointEntry>& circuitBreakpoints() const { return circuitBps_; }
    bool evaluateCircuitBreakpoints(const CircuitSimulator& sim, uint32_t activePc = 0);

    // Phase 2: Call Stack & Stack Watermark
    void recordCall(uint32_t callPc, uint32_t returnAddr, uint32_t targetPc, bool isIrq = false);
    void recordReturn(uint32_t returnPc);
    void clearCallStack();
    const std::vector<CallFrame>& callStack() const { return callStack_; }
    void updateStackWatermark(uint32_t sp, uint32_t sramBase, uint32_t sramSize);
    uint32_t stackPeakUsedBytes() const { return stackPeakUsed_; }
    uint32_t stackTotalBytes() const { return stackTotalBytes_; }

    // Phase 3: Execution Trace Ring Buffer
    void setTraceEnabled(bool en) { traceEnabled_ = en; }
    bool traceEnabled() const { return traceEnabled_; }
    void clearExecTrace() { execTrace_.clear(); }
    const std::vector<ExecTraceEntry>& execTrace() const { return execTrace_; }

    // Phase 3: Architecture-aware Fault Checks
    void setFaultChecksEnabled(bool en) { faultChecksEnabled_ = en; }
    bool faultChecksEnabled() const { return faultChecksEnabled_; }
    const std::vector<std::string>& faultLog() const { return faultLog_; }
    void clearFaultLog() { faultLog_.clear(); }

    // Phase 3: Watch Expressions
    uint32_t addWatchExpr(const std::string& expr);
    bool removeWatchExpr(uint32_t id);
    void clearWatchExprs() { watchExprs_.clear(); }
    void evaluateWatchExprs(const IMcuEngine* eng);
    const std::vector<WatchExprEntry>& watchExprs() const { return watchExprs_; }

    // Phase 3: Pin Timeline
    void recordPinSample(uint64_t cycles, uint64_t gpioMask);
    void clearPinTimeline() { pinTimeline_.clear(); }
    const std::vector<PinTransitionSample>& pinTimeline() const { return pinTimeline_; }

    // Phase 4: Code Coverage & Cycle Profiler
    void resetCoverageAndProfiler();
    uint64_t coverageHits(uint32_t pc) const;
    size_t coveredPcCount() const { return pcHits_.size(); }
    std::vector<ProfilerEntry> topHotspots(size_t maxCount = 20) const;

    // Phase 4: Interrupt Monitor
    const std::unordered_map<uint32_t, IrqStatsEntry>& irqStats() const { return irqStats_; }
    void clearIrqStats() { irqStats_.clear(); }

    // Phase 4: State Snapshots & Diff
    DebugSnapshot captureSnapshot(const IMcuEngine* eng, const std::string& name,
                                  uint32_t sramBase = 0, uint32_t sramSize = 0) const;
    bool restoreSnapshot(IMcuEngine* eng, const DebugSnapshot& snap) const;
    static std::string diffSnapshots(const DebugSnapshot& a, const DebugSnapshot& b);

    // Reset runtime counters (e.g., on CPU reset)
    void resetHitCounts();

    // Pending break event populated by IDebugHook / circuit breakpoint checks
    void clearBreakEvent() { pendingBreak_ = DebugBreakEvent{}; }
    bool hasBreakEvent() const { return pendingBreak_.triggered; }
    const DebugBreakEvent& breakEvent() const { return pendingBreak_; }

    // IDebugHook
    void onInstruction(IMcuEngine* eng, uint32_t pc, uint64_t cycles) override;
    void onMemAccess(IMcuEngine* eng, MemSpace space, uint32_t addr,
                     uint8_t size, uint32_t value, bool isWrite) override;
    void onInterrupt(IMcuEngine* eng, uint32_t vector, bool entering) override;
    void onBusFault(IMcuEngine* eng, MemSpace space, uint32_t addr,
                    const char* reason) override;

private:
    bool matchesHitTarget(HitCompareMode mode, uint64_t count, uint64_t target) const;
    void rebuildBpIndex();

    uint32_t nextId_ = 1;
    std::vector<BreakpointEntry> breakpoints_;
    std::unordered_map<uint32_t, size_t> bpAddrIndex_;
    std::vector<WatchpointEntry> watchpoints_;
    std::vector<CircuitBreakpointEntry> circuitBps_;
    DebugBreakEvent pendingBreak_;

    // Phase 2
    std::vector<CallFrame> callStack_;
    uint32_t stackPeakUsed_ = 0;
    uint32_t stackTotalBytes_ = 0;

    // Phase 3
    bool traceEnabled_ = true;
    static constexpr size_t kMaxExecTrace = 1024;
    std::vector<ExecTraceEntry> execTrace_;
    bool faultChecksEnabled_ = true;
    std::vector<std::string> faultLog_;
    std::vector<WatchExprEntry> watchExprs_;
    uint64_t lastGpioMask_ = 0;
    bool hasGpioSample_ = false;
    static constexpr size_t kMaxPinSamples = 2048;
    std::vector<PinTransitionSample> pinTimeline_;

    // Phase 4
    bool hasPrevInstr_ = false;
    uint32_t prevInstrPc_ = 0;
    uint64_t prevInstrCycles_ = 0;
    std::unordered_map<uint32_t, uint64_t> pcHits_;
    std::unordered_map<uint32_t, ProfilerEntry> profiler_;
    std::unordered_map<uint32_t, IrqStatsEntry> irqStats_;
};

} // namespace bopcore
