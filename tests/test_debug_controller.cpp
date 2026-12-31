#include <cassert>
#include <cstdio>

#include "../src/circuit/circuit_sim.h"
#include "../src/core/debug_controller.h"
#include "../src/engines/arm7_engine.h"
#include "../src/engines/mcs51_engine.h"

int main() {
    using namespace bopcore;

    // 1. Expression evaluator
    Arm7Engine arm("lpc2148", 60);
    arm.setRegister("R0", 0x10);
    arm.setRegister("R1", 5);
    uint64_t val = 0;
    std::string err;
    assert(DebugController::evaluateExpression("R0 == 0x10 && R1 >= 5", &arm, val, &err) && val == 1);
    assert(DebugController::evaluateExpression("(R0 + R1) * 2", &arm, val, &err) && val == 42);
    assert(DebugController::evaluateExpression("R0 == 0x20", &arm, val, &err) && val == 0);
    assert(DebugController::evaluateExpression("0b1010 | 0x05", &arm, val, &err) && val == 0x0F);
    assert(DebugController::evaluateExpression("HIT == 3 && VAL == 0xAA", &arm, val, &err, 3, 0x40000000, 0xAA) && val == 1);
    assert(!DebugController::evaluateExpression("NO_SUCH_REG + 1", &arm, val, &err));
    std::printf("[PASS] Expression evaluator\n");

    // 2. Conditional breakpoint + hit count
    DebugController dc;
    arm.setDebugHook(&dc);
    dc.addBreakpoint(0x00000000, "R0 == 0x10", HitCompareMode::AtLeast, 3);
    dc.onInstruction(&arm, 0x00000000, 1);
    assert(!dc.hasBreakEvent());
    dc.onInstruction(&arm, 0x00000000, 2);
    assert(!dc.hasBreakEvent());
    dc.onInstruction(&arm, 0x00000000, 3);
    assert(dc.hasBreakEvent());
    assert(!dc.breakEvent().isWatchpoint);
    dc.clearBreakEvent();
    arm.setRegister("R0", 0x99);
    dc.onInstruction(&arm, 0x00000000, 4);
    assert(!dc.hasBreakEvent());
    std::printf("[PASS] Conditional breakpoints & hit counts\n");

    // 3. MemSpace-aware watchpoints (8051 IRAM vs SFR)
    Mcs51Engine mcs;
    mcs.setDebugHook(&dc);
    dc.clearBreakpoints();
    dc.addWatchpoint(MemSpace::SFR, 0x90, 1, WatchMode::Write);
    mcs.writeMem32(0x90, 0x55);
    assert(!dc.hasBreakEvent());
    mcs.writeMem32(0x8090, 0xAA);
    assert(dc.hasBreakEvent());
    assert(dc.breakEvent().isWatchpoint);
    assert(dc.breakEvent().space == MemSpace::SFR);
    assert(dc.breakEvent().value == 0xAA);
    std::printf("[PASS] 8051 MemSpace watchpoints (IRAM vs SFR)\n");

    // 4. Value-change watchpoint + zero-cost detach
    dc.clearWatchpoints();
    dc.clearBreakEvent();
    dc.addWatchpoint(MemSpace::Unified, 0x40000010, 4, WatchMode::Change);
    arm.writeMem32(0x40000010, 123);
    assert(dc.hasBreakEvent());
    dc.clearBreakEvent();
    arm.writeMem32(0x40000010, 123);
    assert(!dc.hasBreakEvent());
    arm.writeMem32(0x40000010, 456);
    assert(dc.hasBreakEvent());
    dc.clearBreakEvent();
    arm.setDebugHook(nullptr);
    arm.writeMem32(0x40000010, 789);
    assert(!dc.hasBreakEvent());
    arm.setDebugHook(&dc);
    std::printf("[PASS] Change watchpoint & zero-cost detach\n");

    // 5. Phase 2: Call stack & stack watermark + circuit breakpoints
    dc.recordCall(0x100, 0x104, 0x200);
    assert(dc.callStack().size() == 1);
    dc.recordReturn(0x104);
    assert(dc.callStack().empty());
    dc.updateStackWatermark(0x40007F00, 0x40000000, 0x8000);
    assert(dc.stackPeakUsedBytes() == 0x100);
    CircuitSimulator sim;
    dc.addCircuitBreakpoint("VDD", CircuitBreakMetric::VoltageAbove, 3.6);
    // No trip at 0 V
    assert(!dc.evaluateCircuitBreakpoints(sim, 0x100));
    std::printf("[PASS] Call stack, stack watermark & circuit breakpoints\n");

    // 6. Phase 3: Watch expressions, execution trace, pin timeline
    dc.addWatchExpr("R0 + 1");
    dc.evaluateWatchExprs(&arm);
    assert(dc.watchExprs().size() == 1 && dc.watchExprs()[0].valid && dc.watchExprs()[0].value == 0x9A);
    assert(!dc.execTrace().empty());
    dc.recordPinSample(10, 0x01);
    dc.recordPinSample(20, 0x01); // unchanged -> ignored
    dc.recordPinSample(30, 0x03);
    assert(dc.pinTimeline().size() >= 2);
    std::printf("[PASS] Watch expressions, execution trace & pin timeline\n");

    // 7. Phase 4: Coverage, profiler, IRQ stats & snapshot diff
    assert(dc.coveredPcCount() >= 1);
    auto hs = dc.topHotspots(5);
    assert(!hs.empty());
    assert(hs[0].isExact);
    dc.onInterrupt(&arm, 16, true);
    dc.onInterrupt(&arm, 16, false);
    assert(dc.irqStats().at(16).count == 1);
    auto s1 = dc.captureSnapshot(&arm, "S1", 0x40000000, 64);
    arm.setRegister("R0", 0xBEEF);
    arm.writeMem32(0x40000000, 0x12345678);
    auto s2 = dc.captureSnapshot(&arm, "S2", 0x40000000, 64);
    std::string diff = DebugController::diffSnapshots(s1, s2);
    assert(diff.find("0x0000BEEF") != std::string::npos);
    assert(diff.find("4 SRAM bytes") != std::string::npos);
    std::printf("[PASS] Coverage, profiler, IRQ stats & snapshot diff\n");

    std::printf("ALL DEBUG MODE (PHASES 1-4) TESTS PASSED!\n");
    return 0;
}
