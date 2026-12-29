#pragma once
#include "circuit_sim.h"
#include "ngspice_backend.h"
#include <cstdint>
#include <string>
#include <vector>

namespace bopcore {

enum class ScopeQuantity {
    Voltage = 0,
    Current, // Amps
    Power    // Watts
};

struct ScopeProbe {
    int id = 0;
    std::string label;
    ScopeQuantity quantity = ScopeQuantity::Voltage;
    int nodeId = -1;       // >= 0 for node/wire/pin voltage
    int compId = 0;        // > 0 for component V/I/P
    int mcuInstance = -1;  // >= 0 if probing an MCU IC pin directly
    int mcuPinIndex = -1;
    uint32_t color = 0xFF0284C7; // IM_COL32(R,G,B,A)
    bool visible = true;
};

struct ScopeCapture {
    bool valid = false;
    bool isHighRes = false;
    double tStart = 0.0;
    double tStop = 0.0;
    double tStep = 0.0;
    std::string engineUsed;
    std::string statusMsg;
    std::vector<double> time;
    // Parallel to probes list at capture time, keyed by probe id
    struct Series {
        int probeId = 0;
        std::string label;
        ScopeQuantity quantity = ScopeQuantity::Voltage;
        uint32_t color = 0xFF0284C7;
        std::vector<double> values;
    };
    std::vector<Series> series;
};

// Returns a distinct, high-contrast color from an LTspice-inspired palette (ABGR/IM_COL32).
uint32_t nextScopeColor(size_t index);

// Parses a time expression like "1ps", "100ns", "20ms", "1s", "1Ts" into seconds.
// Clamps valid range to [1e-12, 1e12] seconds if clampRange is true.
bool parseScopeTime(const std::string& input, double& outSeconds, bool clampRange = true);

// Runs a high-resolution transient simulation from tStart to tStop with step tStep
// (supports 1 ps to 1 Ts) without disturbing the live real-time CircuitSimulator.
// Uses ngspice when available and requested, falling back to an isolated MNA transient solver.
ScopeCapture runHighResTransient(const CircuitSimulator& liveSim,
                                 NgspiceBackend* ngspice,
                                 bool preferNgspice,
                                 const std::vector<ScopeProbe>& probes,
                                 double tStart,
                                 double tStop,
                                 double tStep,
                                 const std::vector<McuSimState>& mcuStates);

// Exports a ScopeCapture (or live history) to CSV.
bool exportScopeCsv(const std::string& path,
                    const ScopeCapture& capture,
                    std::string& outError);

// Exports a ScopeCapture to a clean, publication-ready vector SVG graph.
bool exportScopeSvg(const std::string& path,
                    const ScopeCapture& capture,
                    int widthPx,
                    int heightPx,
                    std::string& outError);

} // namespace bopcore

