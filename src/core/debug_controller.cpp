#include "debug_controller.h"
#include "gdb_rsp_client.h"
#include "../circuit/circuit_sim.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace bopcore {

namespace {

std::string toUpperStr(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) out.push_back(static_cast<char>(std::toupper(c)));
    return out;
}

class ExprParser {
public:
    ExprParser(const std::string& src, const IMcuEngine* eng,
               uint64_t hitCount, uint32_t accessAddr, uint32_t accessValue)
        : src_(src), eng_(eng), hitCount_(hitCount),
          accessAddr_(accessAddr), accessValue_(accessValue) {}

    bool parse(uint64_t& outVal, std::string* outErr) {
        skipWs();
        if (pos_ >= src_.size()) {
            outVal = 1;
            return true;
        }
        uint64_t v = parseLogicalOr();
        skipWs();
        if (!ok_) {
            if (outErr) *outErr = err_;
            return false;
        }
        if (pos_ < src_.size()) {
            err_ = "Unexpected trailing token";
            if (outErr) *outErr = err_;
            return false;
        }
        outVal = v;
        return true;
    }

private:
    const std::string& src_;
    const IMcuEngine* eng_;
    uint64_t hitCount_;
    uint32_t accessAddr_;
    uint32_t accessValue_;
    size_t pos_ = 0;
    bool ok_ = true;
    std::string err_;

    void skipWs() {
        while (pos_ < src_.size() && std::isspace(static_cast<unsigned char>(src_[pos_])))
            ++pos_;
    }

    bool match(const char* tok) {
        skipWs();
        size_t i = 0;
        while (tok[i] && pos_ + i < src_.size() && src_[pos_ + i] == tok[i])
            ++i;
        if (tok[i] == '\0') {
            pos_ += i;
            return true;
        }
        return false;
    }

    void fail(const std::string& m) {
        if (ok_) {
            ok_ = false;
            err_ = m;
        }
    }

    uint64_t parseLogicalOr() {
        uint64_t lhs = parseLogicalAnd();
        while (ok_ && match("||")) {
            uint64_t rhs = parseLogicalAnd();
            lhs = (lhs || rhs) ? 1 : 0;
        }
        return lhs;
    }

    uint64_t parseLogicalAnd() {
        uint64_t lhs = parseBitOr();
        while (ok_ && match("&&")) {
            uint64_t rhs = parseBitOr();
            lhs = (lhs && rhs) ? 1 : 0;
        }
        return lhs;
    }

    uint64_t parseBitOr() {
        uint64_t lhs = parseBitXor();
        while (ok_) {
            skipWs();
            if (pos_ < src_.size() && src_[pos_] == '|' &&
                (pos_ + 1 >= src_.size() || src_[pos_ + 1] != '|')) {
                ++pos_;
                lhs |= parseBitXor();
            } else {
                break;
            }
        }
        return lhs;
    }

    uint64_t parseBitXor() {
        uint64_t lhs = parseBitAnd();
        while (ok_ && match("^")) {
            lhs ^= parseBitAnd();
        }
        return lhs;
    }

    uint64_t parseBitAnd() {
        uint64_t lhs = parseEquality();
        while (ok_) {
            skipWs();
            if (pos_ < src_.size() && src_[pos_] == '&' &&
                (pos_ + 1 >= src_.size() || src_[pos_ + 1] != '&')) {
                ++pos_;
                lhs &= parseEquality();
            } else {
                break;
            }
        }
        return lhs;
    }

    uint64_t parseEquality() {
        uint64_t lhs = parseRelational();
        while (ok_) {
            if (match("==")) {
                lhs = (lhs == parseRelational()) ? 1 : 0;
            } else if (match("!=")) {
                lhs = (lhs != parseRelational()) ? 1 : 0;
            } else {
                break;
            }
        }
        return lhs;
    }

    uint64_t parseRelational() {
        uint64_t lhs = parseShift();
        while (ok_) {
            if (match("<=")) {
                lhs = (lhs <= parseShift()) ? 1 : 0;
            } else if (match(">=")) {
                lhs = (lhs >= parseShift()) ? 1 : 0;
            } else {
                skipWs();
                if (pos_ < src_.size() && src_[pos_] == '<' &&
                    (pos_ + 1 >= src_.size() || src_[pos_ + 1] != '<')) {
                    ++pos_;
                    lhs = (lhs < parseShift()) ? 1 : 0;
                } else if (pos_ < src_.size() && src_[pos_] == '>' &&
                           (pos_ + 1 >= src_.size() || src_[pos_ + 1] != '>')) {
                    ++pos_;
                    lhs = (lhs > parseShift()) ? 1 : 0;
                } else {
                    break;
                }
            }
        }
        return lhs;
    }

    uint64_t parseShift() {
        uint64_t lhs = parseAdd();
        while (ok_) {
            if (match("<<")) {
                lhs <<= (parseAdd() & 63u);
            } else if (match(">>")) {
                lhs >>= (parseAdd() & 63u);
            } else {
                break;
            }
        }
        return lhs;
    }

    uint64_t parseAdd() {
        uint64_t lhs = parseMul();
        while (ok_) {
            if (match("+")) {
                lhs += parseMul();
            } else if (match("-")) {
                lhs -= parseMul();
            } else {
                break;
            }
        }
        return lhs;
    }

    uint64_t parseMul() {
        uint64_t lhs = parseUnary();
        while (ok_) {
            if (match("*")) {
                lhs *= parseUnary();
            } else if (match("/")) {
                uint64_t rhs = parseUnary();
                if (rhs == 0) { fail("Division by zero"); return 0; }
                lhs /= rhs;
            } else if (match("%")) {
                uint64_t rhs = parseUnary();
                if (rhs == 0) { fail("Modulo by zero"); return 0; }
                lhs %= rhs;
            } else {
                break;
            }
        }
        return lhs;
    }

    uint64_t parseUnary() {
        skipWs();
        if (match("!")) return parseUnary() ? 0 : 1;
        if (match("~")) return ~parseUnary();
        if (match("-")) return static_cast<uint64_t>(-static_cast<int64_t>(parseUnary()));
        if (match("+")) return parseUnary();
        return parsePrimary();
    }

    uint64_t resolveIdentifier(const std::string& ident) {
        std::string up = toUpperStr(ident);
        if (up == "HIT") return hitCount_;
        if (up == "ADDR") return accessAddr_;
        if (up == "VAL") return accessValue_;
        if (!eng_) {
            fail("No active engine for symbol: " + ident);
            return 0;
        }
        if (up == "PC") return eng_->getPC();
        if (up == "SP") return eng_->readStackPointer();
        if (up == "LR") return eng_->getLinkRegister();
        if (up == "CYCLES") return eng_->cycles();
        for (const auto& r : eng_->getRegisters()) {
            if (toUpperStr(r.name) == up) return r.value;
        }
        for (const auto& f : eng_->getStatusFlags()) {
            if (toUpperStr(f.name) == up) return f.value;
        }
        fail("Unknown identifier: " + ident);
        return 0;
    }

    uint64_t parsePrimary() {
        skipWs();
        if (pos_ >= src_.size()) {
            fail("Unexpected end of expression");
            return 0;
        }
        if (src_[pos_] == '(') {
            ++pos_;
            uint64_t v = parseLogicalOr();
            if (!match(")")) fail("Missing closing ')'");
            return v;
        }
        if (std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
            if (src_[pos_] == '0' && pos_ + 1 < src_.size() &&
                (src_[pos_ + 1] == 'x' || src_[pos_ + 1] == 'X')) {
                pos_ += 2;
                char* endp = nullptr;
                uint64_t v = std::strtoull(src_.c_str() + pos_, &endp, 16);
                if (endp == src_.c_str() + pos_) { fail("Invalid hex literal"); return 0; }
                pos_ = static_cast<size_t>(endp - src_.c_str());
                return v;
            }
            if (src_[pos_] == '0' && pos_ + 1 < src_.size() &&
                (src_[pos_ + 1] == 'b' || src_[pos_ + 1] == 'B')) {
                pos_ += 2;
                uint64_t v = 0;
                size_t start = pos_;
                while (pos_ < src_.size() && (src_[pos_] == '0' || src_[pos_] == '1')) {
                    v = (v << 1) | static_cast<uint64_t>(src_[pos_] - '0');
                    ++pos_;
                }
                if (pos_ == start) { fail("Invalid binary literal"); return 0; }
                return v;
            }
            char* endp = nullptr;
            uint64_t v = std::strtoull(src_.c_str() + pos_, &endp, 10);
            if (endp == src_.c_str() + pos_) { fail("Invalid integer literal"); return 0; }
            pos_ = static_cast<size_t>(endp - src_.c_str());
            return v;
        }
        if (std::isalpha(static_cast<unsigned char>(src_[pos_])) || src_[pos_] == '_') {
            size_t start = pos_;
            while (pos_ < src_.size() &&
                   (std::isalnum(static_cast<unsigned char>(src_[pos_])) ||
                    src_[pos_] == '_' || src_[pos_] == '.')) {
                ++pos_;
            }
            return resolveIdentifier(src_.substr(start, pos_ - start));
        }
        fail("Unexpected character in expression");
        return 0;
    }
};

} // namespace

bool DebugController::evaluateExpression(const std::string& expr,
                                         const IMcuEngine* eng,
                                         uint64_t& outValue,
                                         std::string* outError,
                                         uint64_t hitCount,
                                         uint32_t accessAddr,
                                         uint32_t accessValue) {
    ExprParser parser(expr, eng, hitCount, accessAddr, accessValue);
    return parser.parse(outValue, outError);
}

const char* DebugController::memSpaceName(MemSpace s) {
    switch (s) {
    case MemSpace::Unified: return "Unified";
    case MemSpace::Code:    return "Code";
    case MemSpace::IRAM:    return "IRAM";
    case MemSpace::XRAM:    return "XRAM";
    case MemSpace::SFR:     return "SFR";
    case MemSpace::IO:      return "IO";
    }
    return "Unified";
}

MemSpace DebugController::parseMemSpace(const std::string& s) {
    std::string up = toUpperStr(s);
    if (up == "CODE" || up == "FLASH") return MemSpace::Code;
    if (up == "IRAM") return MemSpace::IRAM;
    if (up == "XRAM") return MemSpace::XRAM;
    if (up == "SFR")  return MemSpace::SFR;
    if (up == "IO")   return MemSpace::IO;
    return MemSpace::Unified;
}

const char* DebugController::watchModeName(WatchMode m) {
    switch (m) {
    case WatchMode::Write:     return "Write";
    case WatchMode::Read:      return "Read";
    case WatchMode::ReadWrite: return "Read/Write";
    case WatchMode::Change:    return "Change";
    }
    return "Write";
}

const char* DebugController::hitModeName(HitCompareMode m) {
    switch (m) {
    case HitCompareMode::Always:  return "Always";
    case HitCompareMode::AtLeast: return ">=";
    case HitCompareMode::Equal:   return "==";
    case HitCompareMode::Modulo:  return "%";
    }
    return "Always";
}

const char* DebugController::circuitMetricName(CircuitBreakMetric m) {
    switch (m) {
    case CircuitBreakMetric::VoltageAbove: return "V >";
    case CircuitBreakMetric::VoltageBelow: return "V <";
    case CircuitBreakMetric::CurrentAbove: return "|I| >";
    case CircuitBreakMetric::TempAbove:    return "Tj >";
    case CircuitBreakMetric::SoaExceeded:  return "SOA/Fault";
    }
    return "V >";
}

void DebugController::rebuildBpIndex() {
    bpAddrIndex_.clear();
    for (size_t i = 0; i < breakpoints_.size(); ++i) {
        bpAddrIndex_[breakpoints_[i].addr] = i;
    }
}

uint32_t DebugController::addBreakpoint(uint32_t addr, const std::string& condition,
                                        HitCompareMode hitMode, uint64_t hitTarget,
                                        int line) {
    auto it = bpAddrIndex_.find(addr);
    if (it != bpAddrIndex_.end()) {
        auto& bp = breakpoints_[it->second];
        bp.enabled = true;
        bp.condition = condition;
        bp.hitMode = hitMode;
        bp.hitTarget = hitTarget;
        if (line >= 0) bp.line = line;
        return bp.id;
    }
    BreakpointEntry bp;
    bp.id = nextId_++;
    bp.addr = addr;
    bp.enabled = true;
    bp.condition = condition;
    bp.hitMode = hitMode;
    bp.hitTarget = hitTarget;
    bp.line = line;
    breakpoints_.push_back(std::move(bp));
    bpAddrIndex_[addr] = breakpoints_.size() - 1;
    return breakpoints_.back().id;
}

bool DebugController::removeBreakpointById(uint32_t id) {
    for (size_t i = 0; i < breakpoints_.size(); ++i) {
        if (breakpoints_[i].id == id) {
            breakpoints_.erase(breakpoints_.begin() + static_cast<ptrdiff_t>(i));
            rebuildBpIndex();
            return true;
        }
    }
    return false;
}

bool DebugController::removeBreakpointAtAddr(uint32_t addr) {
    auto it = bpAddrIndex_.find(addr);
    if (it == bpAddrIndex_.end()) return false;
    breakpoints_.erase(breakpoints_.begin() + static_cast<ptrdiff_t>(it->second));
    rebuildBpIndex();
    return true;
}

bool DebugController::toggleBreakpoint(uint32_t addr, int line) {
    if (hasBreakpointAt(addr)) {
        removeBreakpointAtAddr(addr);
        return false;
    }
    addBreakpoint(addr, "", HitCompareMode::Always, 0, line);
    return true;
}

bool DebugController::setBreakpointEnabled(uint32_t id, bool enabled) {
    for (auto& bp : breakpoints_) {
        if (bp.id == id) {
            bp.enabled = enabled;
            return true;
        }
    }
    return false;
}

bool DebugController::updateBreakpoint(uint32_t id, const std::string& condition,
                                       HitCompareMode hitMode, uint64_t hitTarget,
                                       bool enabled) {
    for (auto& bp : breakpoints_) {
        if (bp.id == id) {
            bp.condition = condition;
            bp.hitMode = hitMode;
            bp.hitTarget = hitTarget;
            bp.enabled = enabled;
            return true;
        }
    }
    return false;
}

void DebugController::clearBreakpoints() {
    breakpoints_.clear();
    bpAddrIndex_.clear();
}

bool DebugController::hasBreakpointAt(uint32_t addr) const {
    auto it = bpAddrIndex_.find(addr);
    return it != bpAddrIndex_.end() && breakpoints_[it->second].enabled;
}

void DebugController::syncGdbBreakpoints(GdbRspClient* client, bool enable) const {
    if (!client || !client->isConnected()) return;
    for (const auto& bp : breakpoints_) {
        if (bp.enabled) {
            client->setBreakpoint(bp.addr, enable);
        }
    }
}

uint32_t DebugController::addWatchpoint(MemSpace space, uint32_t addr, uint8_t size,
                                        WatchMode mode, const std::string& condition,
                                        HitCompareMode hitMode, uint64_t hitTarget) {
    WatchpointEntry wp;
    wp.id = nextId_++;
    wp.space = space;
    wp.addr = addr;
    wp.size = (size == 1 || size == 2 || size == 4) ? size : 4;
    wp.mode = mode;
    wp.enabled = true;
    wp.condition = condition;
    wp.hitMode = hitMode;
    wp.hitTarget = hitTarget;
    watchpoints_.push_back(std::move(wp));
    return watchpoints_.back().id;
}

bool DebugController::removeWatchpoint(uint32_t id) {
    for (size_t i = 0; i < watchpoints_.size(); ++i) {
        if (watchpoints_[i].id == id) {
            watchpoints_.erase(watchpoints_.begin() + static_cast<ptrdiff_t>(i));
            return true;
        }
    }
    return false;
}

bool DebugController::setWatchpointEnabled(uint32_t id, bool enabled) {
    for (auto& wp : watchpoints_) {
        if (wp.id == id) {
            wp.enabled = enabled;
            return true;
        }
    }
    return false;
}

void DebugController::clearWatchpoints() {
    watchpoints_.clear();
}

uint32_t DebugController::addCircuitBreakpoint(const std::string& target,
                                               CircuitBreakMetric metric,
                                               double threshold) {
    CircuitBreakpointEntry cb;
    cb.id = nextId_++;
    cb.target = target;
    cb.metric = metric;
    cb.threshold = threshold;
    cb.enabled = true;
    circuitBps_.push_back(std::move(cb));
    return circuitBps_.back().id;
}

bool DebugController::removeCircuitBreakpoint(uint32_t id) {
    for (size_t i = 0; i < circuitBps_.size(); ++i) {
        if (circuitBps_[i].id == id) {
            circuitBps_.erase(circuitBps_.begin() + static_cast<ptrdiff_t>(i));
            return true;
        }
    }
    return false;
}

void DebugController::clearCircuitBreakpoints() {
    circuitBps_.clear();
}

bool DebugController::evaluateCircuitBreakpoints(const CircuitSimulator& sim,
                                                 uint32_t activePc) {
    if (pendingBreak_.triggered || circuitBps_.empty()) return false;
    for (auto& cb : circuitBps_) {
        if (!cb.enabled) continue;
        bool trip = false;
        double measured = 0.0;

        if (cb.metric == CircuitBreakMetric::VoltageAbove ||
            cb.metric == CircuitBreakMetric::VoltageBelow) {
            int nodeId = -1;
            char* endp = nullptr;
            long parsed = std::strtol(cb.target.c_str(), &endp, 10);
            if (endp && *endp == '\0' && parsed >= 0) {
                nodeId = static_cast<int>(parsed);
            } else {
                for (const auto& comp : sim.components()) {
                    if (comp.label == cb.target && !comp.pinNodes.empty()) {
                        nodeId = comp.pinNodes[0];
                        break;
                    }
                }
            }
            if (nodeId >= 0) {
                double v = sim.nodeVoltage(nodeId);
                measured = v;
                trip = (cb.metric == CircuitBreakMetric::VoltageAbove)
                           ? (v > cb.threshold)
                           : (v < cb.threshold);
            }
        } else {
            for (const auto& comp : sim.components()) {
                if (comp.label == cb.target || cb.target == "*") {
                    if (cb.metric == CircuitBreakMetric::CurrentAbove) {
                        measured = std::fabs(comp.lastCurrentMa) / 1000.0;
                        if (measured > cb.threshold) { trip = true; break; }
                    } else if (cb.metric == CircuitBreakMetric::TempAbove) {
                        measured = comp.junctionTempC;
                        if (measured > cb.threshold) { trip = true; break; }
                    } else if (cb.metric == CircuitBreakMetric::SoaExceeded) {
                        if (comp.overTempFault || comp.overPowerFault ||
                            comp.overCurrentFault || comp.overVoltageFault ||
                            comp.thermalShutdownFault) {
                            measured = comp.junctionTempC;
                            trip = true;
                            break;
                        }
                    }
                }
            }
        }

        if (trip) {
            ++cb.hitCount;
            pendingBreak_.triggered = true;
            pendingBreak_.isCircuitBreak = true;
            pendingBreak_.id = cb.id;
            pendingBreak_.pc = activePc;
            pendingBreak_.analogValue = measured;
            char msg[224];
            std::snprintf(msg, sizeof(msg),
                          "Circuit breakpoint #%u tripped: %s %s %.3f (measured %.3f)",
                          cb.id, cb.target.c_str(), circuitMetricName(cb.metric),
                          cb.threshold, measured);
            pendingBreak_.message = msg;
            return true;
        }
    }
    return false;
}

void DebugController::recordCall(uint32_t callPc, uint32_t returnAddr,
                                 uint32_t targetPc, bool isIrq) {
    if (callStack_.size() >= 128) callStack_.erase(callStack_.begin());
    callStack_.push_back({callPc, returnAddr, targetPc, isIrq});
}

void DebugController::recordReturn(uint32_t returnPc) {
    for (size_t i = callStack_.size(); i > 0; --i) {
        if (callStack_[i - 1].returnAddr == returnPc) {
            callStack_.resize(i - 1);
            return;
        }
    }
    if (!callStack_.empty()) callStack_.pop_back();
}

void DebugController::clearCallStack() {
    callStack_.clear();
}

void DebugController::updateStackWatermark(uint32_t sp, uint32_t sramBase,
                                           uint32_t sramSize) {
    if (sramSize == 0) return;
    stackTotalBytes_ = sramSize;
    uint32_t sramTop = sramBase + sramSize;
    if (sp >= sramBase && sp <= sramTop) {
        uint32_t used = sramTop - sp;
        if (used > stackPeakUsed_) stackPeakUsed_ = used;
    }
}

uint32_t DebugController::addWatchExpr(const std::string& expr) {
    WatchExprEntry e;
    e.id = nextId_++;
    e.expr = expr;
    watchExprs_.push_back(std::move(e));
    return watchExprs_.back().id;
}

bool DebugController::removeWatchExpr(uint32_t id) {
    for (size_t i = 0; i < watchExprs_.size(); ++i) {
        if (watchExprs_[i].id == id) {
            watchExprs_.erase(watchExprs_.begin() + static_cast<ptrdiff_t>(i));
            return true;
        }
    }
    return false;
}

void DebugController::evaluateWatchExprs(const IMcuEngine* eng) {
    for (auto& e : watchExprs_) {
        e.error.clear();
        e.valid = evaluateExpression(e.expr, eng, e.value, &e.error);
    }
}

void DebugController::recordPinSample(uint64_t cycles, uint64_t gpioMask) {
    if (!hasGpioSample_ || gpioMask != lastGpioMask_) {
        hasGpioSample_ = true;
        lastGpioMask_ = gpioMask;
        if (pinTimeline_.size() >= kMaxPinSamples) {
            pinTimeline_.erase(pinTimeline_.begin());
        }
        pinTimeline_.push_back({cycles, gpioMask});
    }
}

void DebugController::resetCoverageAndProfiler() {
    pcHits_.clear();
    profiler_.clear();
    hasPrevInstr_ = false;
}

uint64_t DebugController::coverageHits(uint32_t pc) const {
    auto it = pcHits_.find(pc);
    return it != pcHits_.end() ? it->second : 0;
}

std::vector<ProfilerEntry> DebugController::topHotspots(size_t maxCount) const {
    std::vector<ProfilerEntry> out;
    out.reserve(profiler_.size());
    for (const auto& kv : profiler_) out.push_back(kv.second);
    std::sort(out.begin(), out.end(),
              [](const ProfilerEntry& a, const ProfilerEntry& b) {
                  return a.totalCycles > b.totalCycles;
              });
    if (out.size() > maxCount) out.resize(maxCount);
    return out;
}

DebugSnapshot DebugController::captureSnapshot(const IMcuEngine* eng,
                                               const std::string& name,
                                               uint32_t sramBase,
                                               uint32_t sramSize) const {
    DebugSnapshot snap;
    snap.name = name;
    snap.liveIoWarning = true;
    if (!eng) return snap;
    snap.pc = eng->getPC();
    snap.cycles = eng->cycles();
    snap.regs = eng->getRegisters();
    snap.sramBase = sramBase;
    if (sramSize > 0) {
        snap.sramDump.resize(sramSize);
        for (uint32_t i = 0; i < sramSize; ++i) {
            snap.sramDump[i] = eng->peekMem8(MemSpace::Unified, sramBase + i);
        }
    }
    return snap;
}

bool DebugController::restoreSnapshot(IMcuEngine* eng,
                                      const DebugSnapshot& snap) const {
    if (!eng) return false;
    for (const auto& r : snap.regs) {
        if (r.editable) eng->setRegister(r.name, r.value);
    }
    if (!snap.sramDump.empty()) {
        for (uint32_t i = 0; i + 3 < snap.sramDump.size(); i += 4) {
            uint32_t word = static_cast<uint32_t>(snap.sramDump[i]) |
                            (static_cast<uint32_t>(snap.sramDump[i + 1]) << 8) |
                            (static_cast<uint32_t>(snap.sramDump[i + 2]) << 16) |
                            (static_cast<uint32_t>(snap.sramDump[i + 3]) << 24);
            eng->writeMem32(snap.sramBase + i, word);
        }
    }
    return true;
}

std::string DebugController::diffSnapshots(const DebugSnapshot& a,
                                           const DebugSnapshot& b) {
    std::ostringstream ss;
    ss << "Diff: " << a.name << " (cyc=" << a.cycles << ") -> "
       << b.name << " (cyc=" << b.cycles << ")\r\n";
    size_t regDiffs = 0;
    for (size_t i = 0; i < a.regs.size() && i < b.regs.size(); ++i) {
        if (a.regs[i].value != b.regs[i].value) {
            char buf[96];
            std::snprintf(buf, sizeof(buf), "  %-10s 0x%08X -> 0x%08X\r\n",
                          a.regs[i].name.c_str(), a.regs[i].value, b.regs[i].value);
            ss << buf;
            ++regDiffs;
        }
    }
    if (regDiffs == 0) ss << "  (no register changes)\r\n";

    size_t memDiffs = 0;
    size_t n = std::min(a.sramDump.size(), b.sramDump.size());
    for (size_t i = 0; i < n; ++i) {
        if (a.sramDump[i] != b.sramDump[i]) {
            if (memDiffs < 32) {
                char buf[96];
                std::snprintf(buf, sizeof(buf), "  [0x%08X] 0x%02X -> 0x%02X\r\n",
                              a.sramBase + static_cast<uint32_t>(i),
                              a.sramDump[i], b.sramDump[i]);
                ss << buf;
            }
            ++memDiffs;
        }
    }
    if (memDiffs > 32) ss << "  ... (" << (memDiffs - 32) << " more bytes)\r\n";
    ss << "Total changed: " << regDiffs << " regs, " << memDiffs << " SRAM bytes\r\n";
    return ss.str();
}

void DebugController::resetHitCounts() {
    for (auto& bp : breakpoints_) bp.hitCount = 0;
    for (auto& wp : watchpoints_) {
        wp.hitCount = 0;
        wp.hasLastValue = false;
    }
    for (auto& cb : circuitBps_) cb.hitCount = 0;
    callStack_.clear();
    stackPeakUsed_ = 0;
    execTrace_.clear();
    faultLog_.clear();
    pinTimeline_.clear();
    hasGpioSample_ = false;
    resetCoverageAndProfiler();
    clearBreakEvent();
}

bool DebugController::matchesHitTarget(HitCompareMode mode, uint64_t count,
                                       uint64_t target) const {
    switch (mode) {
    case HitCompareMode::Always:  return true;
    case HitCompareMode::AtLeast: return count >= target;
    case HitCompareMode::Equal:   return count == target;
    case HitCompareMode::Modulo:  return target > 0 && (count % target) == 0;
    }
    return true;
}

void DebugController::onInstruction(IMcuEngine* eng, uint32_t pc, uint64_t cycles) {
    // Phase 4: Coverage & Cycle Profiler
    bool isExact = eng && ((eng->debugCapabilities() & DCAP_CYCLE_ACCURATE) != 0);
    ++pcHits_[pc];
    if (hasPrevInstr_) {
        uint64_t delta = (cycles >= prevInstrCycles_) ? (cycles - prevInstrCycles_) : 1;
        if (delta == 0) delta = 1;
        auto& pe = profiler_[prevInstrPc_];
        pe.pc = prevInstrPc_;
        pe.hits++;
        pe.totalCycles += delta;
        pe.isExact = isExact;
    }
    hasPrevInstr_ = true;
    prevInstrPc_ = pc;
    prevInstrCycles_ = cycles;

    // Phase 3: Execution Trace Ring Buffer
    if (traceEnabled_ && eng) {
        if (execTrace_.size() >= kMaxExecTrace) {
            execTrace_.erase(execTrace_.begin());
        }
        execTrace_.push_back({pc, cycles, eng->disassembleAt(pc)});
    }

    // Phase 3: Pin Timeline
    if (eng) {
        recordPinSample(cycles, eng->readGpioOutputMask());
    }

    if (pendingBreak_.triggered) return;
    auto it = bpAddrIndex_.find(pc);
    if (it == bpAddrIndex_.end()) return;

    auto& bp = breakpoints_[it->second];
    if (!bp.enabled) return;

    ++bp.hitCount;
    if (!matchesHitTarget(bp.hitMode, bp.hitCount, bp.hitTarget)) return;

    if (!bp.condition.empty()) {
        uint64_t res = 0;
        std::string err;
        if (!evaluateExpression(bp.condition, eng, res, &err, bp.hitCount, pc, 0)) {
            return;
        }
        if (res == 0) return;
    }

    pendingBreak_.triggered = true;
    pendingBreak_.isWatchpoint = false;
    pendingBreak_.isFault = false;
    pendingBreak_.id = bp.id;
    pendingBreak_.pc = pc;
    char msg[192];
    std::snprintf(msg, sizeof(msg), "Breakpoint #%u hit at 0x%08X (hits: %llu)%s%s",
                  bp.id, pc, static_cast<unsigned long long>(bp.hitCount),
                  bp.condition.empty() ? "" : " cond: ",
                  bp.condition.c_str());
    pendingBreak_.message = msg;
}

void DebugController::onMemAccess(IMcuEngine* eng, MemSpace space, uint32_t addr,
                                  uint8_t size, uint32_t value, bool isWrite) {
    // Phase 3: Architecture-aware unaligned check on strict cores
    if (faultChecksEnabled_ && eng && size > 1 && (addr % size) != 0) {
        std::string id = eng->deviceId();
        std::string low;
        for (unsigned char c : id) low.push_back(static_cast<char>(std::tolower(c)));
        if (low.find("m0") != std::string::npos) {
            onBusFault(eng, space, addr, "Unaligned access on Cortex-M0/M0+");
            return;
        }
    }

    if (pendingBreak_.triggered || watchpoints_.empty()) return;

    uint32_t accessEnd = addr + (size ? size : 1);
    for (auto& wp : watchpoints_) {
        if (!wp.enabled) continue;
        if (wp.space != MemSpace::Unified && space != MemSpace::Unified && wp.space != space)
            continue;
        uint32_t wpEnd = wp.addr + wp.size;
        if (accessEnd <= wp.addr || addr >= wpEnd) continue;

        bool modeMatch = false;
        switch (wp.mode) {
        case WatchMode::Write:
            modeMatch = isWrite;
            break;
        case WatchMode::Read:
            modeMatch = !isWrite;
            break;
        case WatchMode::ReadWrite:
            modeMatch = true;
            break;
        case WatchMode::Change:
            if (isWrite) {
                modeMatch = (!wp.hasLastValue || wp.lastValue != value);
                wp.hasLastValue = true;
                wp.lastValue = value;
            }
            break;
        }
        if (!modeMatch) continue;

        ++wp.hitCount;
        if (!matchesHitTarget(wp.hitMode, wp.hitCount, wp.hitTarget)) continue;

        if (!wp.condition.empty()) {
            uint64_t res = 0;
            std::string err;
            if (!evaluateExpression(wp.condition, eng, res, &err, wp.hitCount, addr, value))
                continue;
            if (res == 0) continue;
        }

        pendingBreak_.triggered = true;
        pendingBreak_.isWatchpoint = true;
        pendingBreak_.isFault = false;
        pendingBreak_.id = wp.id;
        pendingBreak_.pc = eng ? eng->getPC() : 0;
        pendingBreak_.accessAddr = addr;
        pendingBreak_.value = value;
        pendingBreak_.space = space;
        pendingBreak_.isWrite = isWrite;
        char msg[224];
        std::snprintf(msg, sizeof(msg),
                      "Watchpoint #%u (%s %s 0x%08X) val=0x%08X at PC=0x%08X (hits: %llu)",
                      wp.id, memSpaceName(space), isWrite ? "WRITE" : "READ",
                      addr, value, pendingBreak_.pc,
                      static_cast<unsigned long long>(wp.hitCount));
        pendingBreak_.message = msg;
        return;
    }
}

void DebugController::onInterrupt(IMcuEngine* eng, uint32_t vector, bool entering) {
    bool isExact = eng && ((eng->debugCapabilities() & DCAP_CYCLE_ACCURATE) != 0);
    uint64_t cyc = eng ? eng->cycles() : 0;
    auto& st = irqStats_[vector];
    st.vector = vector;
    st.isExact = isExact;
    if (entering) {
        st.count++;
        st.activeDepth++;
        st.lastEntryCycle = cyc;
        if (eng) recordCall(eng->getPC(), eng->getLinkRegister(), vector, true);
    } else {
        if (st.activeDepth > 0) st.activeDepth--;
        if (cyc >= st.lastEntryCycle) st.totalActiveCycles += (cyc - st.lastEntryCycle);
        if (eng) recordReturn(eng->getPC());
    }
}

void DebugController::onBusFault(IMcuEngine* eng, MemSpace space, uint32_t addr,
                                 const char* reason) {
    char msg[224];
    uint32_t pc = eng ? eng->getPC() : 0;
    std::snprintf(msg, sizeof(msg), "Bus fault (%s 0x%08X) at PC=0x%08X: %s",
                  memSpaceName(space), addr, pc,
                  reason ? reason : "invalid access");
    if (faultLog_.size() >= 256) faultLog_.erase(faultLog_.begin());
    faultLog_.emplace_back(msg);

    if (pendingBreak_.triggered) return;
    pendingBreak_.triggered = true;
    pendingBreak_.isWatchpoint = false;
    pendingBreak_.isFault = true;
    pendingBreak_.pc = pc;
    pendingBreak_.accessAddr = addr;
    pendingBreak_.space = space;
    pendingBreak_.message = msg;
}

} // namespace bopcore
