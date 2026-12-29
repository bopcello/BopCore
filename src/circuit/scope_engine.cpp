#include "scope_engine.h"
#include "circuit_importer.h"
#include "circuit_units.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace bopcore {

namespace {

// High-contrast light-theme palette in ImGui ABGR (0xAABBGGRR)
static constexpr uint32_t kScopePalette[] = {
    0xFFC78402, // Cobalt Blue   (R=2,   G=132, B=199)
    0xFF0677D9, // Amber         (R=217, G=119, B=6)
    0xFF249E16, // Emerald       (R=22,  G=158, B=36)
    0xFF2626DC, // Crimson       (R=220, G=38,  B=38)
    0xFFCE3393, // Violet        (R=147, G=51,  B=206)
    0xFF90910E, // Teal          (R=14,  G=145, B=144)
    0xFF7727DB, // Magenta       (R=219, G=39,  B=119)
    0xFF0C58EA, // Burnt Orange  (R=234, G=88,  B=12)
    0xFFAB4939, // Indigo        (R=57,  G=73,  B=171)
    0xFF259E82, // Olive         (R=130, G=158, B=37)
    0xFF8B7D00, // Deep Cyan     (R=0,   G=125, B=139)
    0xFF485579, // Slate Brown   (R=121, G=85,  B=72)
};

std::string abgrToCssHex(uint32_t c) {
    unsigned r = (c >> 0) & 0xFFu;
    unsigned g = (c >> 8) & 0xFFu;
    unsigned b = (c >> 16) & 0xFFu;
    char buf[16];
    std::snprintf(buf, sizeof(buf), "#%02X%02X%02X", r, g, b);
    return buf;
}

std::string xmlEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char ch : s) {
        if (ch == '&') out += "&amp;";
        else if (ch == '<') out += "&lt;";
        else if (ch == '>') out += "&gt;";
        else if (ch == '"') out += "&quot;";
        else out += ch;
    }
    return out;
}

const char* quantityUnit(ScopeQuantity q) {
    switch (q) {
        case ScopeQuantity::Voltage: return "V";
        case ScopeQuantity::Current: return "A";
        case ScopeQuantity::Power:   return "W";
    }
    return "";
}

double sampleProbeFromSim(const CircuitSimulator& sim, const ScopeProbe& p) {
    if (p.compId > 0) {
        for (const auto& c : sim.components()) {
            if (c.id == p.compId) {
                if (p.quantity == ScopeQuantity::Voltage) {
                    if (p.nodeId >= 0) return sim.nodeVoltage(p.nodeId);
                    return c.lastVoltage;
                }
                if (p.quantity == ScopeQuantity::Current) {
                    return c.lastCurrentMa * 1e-3;
                }
                return c.powerWatts;
            }
        }
    }
    if (p.nodeId >= 0) {
        return sim.nodeVoltage(p.nodeId);
    }
    return 0.0;
}

} // namespace

uint32_t nextScopeColor(size_t index) {
    constexpr size_t n = sizeof(kScopePalette) / sizeof(kScopePalette[0]);
    return kScopePalette[index % n];
}

bool parseScopeTime(const std::string& input, double& outSeconds, bool clampRange) {
    double v = 0.0;
    if (!parseEngineeringValue(input, v, false)) return false;
    if (!std::isfinite(v) || v < 0.0) return false;
    if (clampRange && v > 0.0) {
        v = std::clamp(v, 1e-12, 1e12);
    }
    outSeconds = v;
    return true;
}

ScopeCapture runHighResTransient(const CircuitSimulator& liveSim,
                                 NgspiceBackend* ngspice,
                                 bool preferNgspice,
                                 const std::vector<ScopeProbe>& probes,
                                 double tStart,
                                 double tStop,
                                 double tStep,
                                 const std::vector<McuSimState>& mcuStates) {
    ScopeCapture cap;
    cap.isHighRes = true;
    tStart = std::max(0.0, tStart);
    tStop = std::clamp(tStop, 1e-12, 1e12);
    if (tStop <= tStart) tStop = tStart + 1e-9;

    // Cap sample count to keep memory & UI responsive across 24 orders of magnitude (1 ps .. 1 Ts)
    constexpr int kMaxPoints = 20000;
    double span = tStop - tStart;
    if (tStep <= 0.0) tStep = span / 1000.0;
    if (span / tStep > static_cast<double>(kMaxPoints)) {
        tStep = span / static_cast<double>(kMaxPoints);
    }
    tStep = std::max(1e-15, tStep);

    cap.tStart = tStart;
    cap.tStop = tStop;
    cap.tStep = tStep;

    for (const auto& p : probes) {
        ScopeCapture::Series s;
        s.probeId = p.id;
        s.label = p.label;
        s.quantity = p.quantity;
        s.color = p.color;
        cap.series.push_back(std::move(s));
    }

    // Clone simulator for isolated high-res run so live state is untouched
    CircuitSimulator simCopy = liveSim;
    simCopy.syncNets();

    // Try ngspice transient if available, requested, and all probes are node voltages
    bool allVoltageProbes = !probes.empty();
    for (const auto& p : probes) {
        if (p.quantity != ScopeQuantity::Voltage || p.nodeId < 0) {
            allVoltageProbes = false;
            break;
        }
    }

    if (preferNgspice && ngspice && ngspice->isAvailable() && allVoltageProbes) {
        std::string net = CircuitImporter::exportSpiceNetlist(simCopy);
        if (ngspice->ensureNetlistLoaded(net)) {
            std::vector<std::string> vecNames;
            vecNames.reserve(probes.size());
            for (const auto& p : probes) {
                if (p.nodeId <= 0) vecNames.push_back("0");
                else vecNames.push_back("v(n" + std::to_string(p.nodeId) + ")");
            }
            std::vector<double> tVec;
            std::unordered_map<std::string, std::vector<double>> outVecs;
            if (ngspice->runTransient(tStep, tStop, tStart, tVec, vecNames, outVecs) &&
                !tVec.empty()) {
                cap.time = std::move(tVec);
                for (size_t pi = 0; pi < probes.size(); ++pi) {
                    const std::string& vn = vecNames[pi];
                    auto it = outVecs.find(vn);
                    if (it != outVecs.end() && it->second.size() == cap.time.size()) {
                        cap.series[pi].values = it->second;
                    } else {
                        cap.series[pi].values.assign(cap.time.size(), 0.0);
                    }
                }
                cap.valid = true;
                cap.engineUsed = "ngspice+XSPICE";
                cap.statusMsg = "High-res ngspice transient complete (" +
                                std::to_string(cap.time.size()) + " pts).";
                return cap;
            }
        }
    }

    // Isolated MNA Backward-Euler transient solver (handles 1 ps to 1 Ts uniformly)
    simCopy.clearScopeHistory();
    simCopy.resetSimTime(0.0);

    // If tStart > 0, fast-forward in up to 200 coarse steps to reach tStart
    if (tStart > 0.0) {
        int preSteps = 200;
        double preDt = tStart / static_cast<double>(preSteps);
        for (int i = 0; i < preSteps; ++i) {
            simCopy.step(preDt, mcuStates, nullptr, false);
        }
    }

    int steps = std::clamp(static_cast<int>(std::ceil(span / tStep)), 1, kMaxPoints);
    double actualDt = span / static_cast<double>(steps);
    cap.time.reserve(static_cast<size_t>(steps) + 1);
    for (auto& s : cap.series) s.values.reserve(static_cast<size_t>(steps) + 1);

    for (int i = 0; i <= steps; ++i) {
        double tNow = tStart + static_cast<double>(i) * actualDt;
        if (i > 0) {
            simCopy.step(actualDt, mcuStates, nullptr, false);
        }
        cap.time.push_back(tNow);
        for (size_t pi = 0; pi < probes.size(); ++pi) {
            cap.series[pi].values.push_back(sampleProbeFromSim(simCopy, probes[pi]));
        }
    }

    cap.valid = true;
    cap.engineUsed = "MNA High-Res";
    cap.statusMsg = "High-res MNA transient complete (" +
                    std::to_string(cap.time.size()) + " pts, dt=" +
                    formatEngineeringValue(actualDt, "s") + ").";
    return cap;
}

bool exportScopeCsv(const std::string& path,
                    const ScopeCapture& capture,
                    std::string& outError) {
    if (!capture.valid || capture.time.empty()) {
        outError = "No waveform data to export.";
        return false;
    }
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) {
        outError = "Failed to open file for writing: " + path;
        return false;
    }
    f << "Time(s)";
    for (const auto& s : capture.series) {
        f << "," << s.label << "(" << quantityUnit(s.quantity) << ")";
    }
    f << "\n";
    f << std::setprecision(12);
    for (size_t i = 0; i < capture.time.size(); ++i) {
        f << capture.time[i];
        for (const auto& s : capture.series) {
            double v = (i < s.values.size()) ? s.values[i] : 0.0;
            f << "," << v;
        }
        f << "\n";
    }
    return true;
}

bool exportScopeSvg(const std::string& path,
                    const ScopeCapture& capture,
                    int widthPx,
                    int heightPx,
                    std::string& outError) {
    if (!capture.valid || capture.time.size() < 2 || capture.series.empty()) {
        outError = "Need at least 2 time points and 1 channel to export SVG.";
        return false;
    }
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) {
        outError = "Failed to open SVG file for writing: " + path;
        return false;
    }

    widthPx = std::max(640, widthPx);
    heightPx = std::max(360, heightPx);
    const double padL = 78.0, padR = 24.0, padT = 44.0, padB = 54.0;
    const double plotW = static_cast<double>(widthPx) - padL - padR;
    const double plotH = static_cast<double>(heightPx) - padT - padB;

    double tMin = capture.time.front();
    double tMax = capture.time.back();
    if (tMax <= tMin) tMax = tMin + 1e-12;

    double yMin = 1e30, yMax = -1e30;
    for (const auto& s : capture.series) {
        for (double v : s.values) {
            if (std::isfinite(v)) {
                yMin = std::min(yMin, v);
                yMax = std::max(yMax, v);
            }
        }
    }
    if (yMin > yMax) { yMin = 0.0; yMax = 5.0; }
    if (std::abs(yMax - yMin) < 1e-12) {
        yMin -= 0.5;
        yMax += 0.5;
    } else {
        double margin = (yMax - yMin) * 0.08;
        yMin -= margin;
        yMax += margin;
    }

    std::ostringstream svg;
    svg << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << widthPx
        << "\" height=\"" << heightPx << "\" viewBox=\"0 0 " << widthPx << " "
        << heightPx << "\">\n";
    svg << "<rect width=\"100%\" height=\"100%\" fill=\"#F8FAFC\"/>\n";
    svg << "<rect x=\"" << padL << "\" y=\"" << padT << "\" width=\"" << plotW
        << "\" height=\"" << plotH << "\" fill=\"#FFFFFF\" stroke=\"#CBD5E1\" stroke-width=\"1\"/>\n";

    // Title
    svg << "<text x=\"" << padL << "\" y=\"24\" font-family=\"Segoe UI, Arial, sans-serif\" "
        << "font-size=\"14\" font-weight=\"600\" fill=\"#0F172A\">"
        << "BopCore Waveform Export (" << xmlEscape(capture.engineUsed) << ", "
        << formatEngineeringValue(tMin, "s") << " to " << formatEngineeringValue(tMax, "s")
        << ")</text>\n";

    // Gridlines & axis labels
    constexpr int kGridX = 8, kGridY = 6;
    for (int gx = 0; gx <= kGridX; ++gx) {
        double frac = static_cast<double>(gx) / kGridX;
        double x = padL + frac * plotW;
        double tv = tMin + frac * (tMax - tMin);
        svg << "<line x1=\"" << x << "\" y1=\"" << padT << "\" x2=\"" << x << "\" y2=\"" << (padT + plotH)
            << "\" stroke=\"#E2E8F0\" stroke-width=\"1\"/>\n";
        svg << "<text x=\"" << x << "\" y=\"" << (padT + plotH + 18)
            << "\" text-anchor=\"middle\" font-family=\"Consolas, monospace\" font-size=\"11\" fill=\"#475569\">"
            << xmlEscape(formatEngineeringValue(tv, "s")) << "</text>\n";
    }
    for (int gy = 0; gy <= kGridY; ++gy) {
        double frac = static_cast<double>(gy) / kGridY;
        double y = padT + (1.0 - frac) * plotH;
        double yv = yMin + frac * (yMax - yMin);
        svg << "<line x1=\"" << padL << "\" y1=\"" << y << "\" x2=\"" << (padL + plotW) << "\" y2=\"" << y
            << "\" stroke=\"#E2E8F0\" stroke-width=\"1\"/>\n";
        svg << "<text x=\"" << (padL - 8) << "\" y=\"" << (y + 4)
            << "\" text-anchor=\"end\" font-family=\"Consolas, monospace\" font-size=\"11\" fill=\"#475569\">"
            << xmlEscape(formatEngineeringInput(yv)) << "</text>\n";
    }

    // Waveforms (decimate to max 4000 points per trace for compact SVG)
    for (const auto& s : capture.series) {
        if (s.values.size() < 2) continue;
        size_t n = std::min(capture.time.size(), s.values.size());
        size_t stride = std::max<size_t>(1, n / 4000);
        svg << "<polyline fill=\"none\" stroke=\"" << abgrToCssHex(s.color)
            << "\" stroke-width=\"1.8\" points=\"";
        for (size_t i = 0; i < n; i += stride) {
            double x = padL + ((capture.time[i] - tMin) / (tMax - tMin)) * plotW;
            double y = padT + (1.0 - (s.values[i] - yMin) / (yMax - yMin)) * plotH;
            svg << std::fixed << std::setprecision(2) << x << "," << y << " ";
        }
        svg << "\"/>\n";
    }

    // Legend along bottom
    double lx = padL;
    double ly = static_cast<double>(heightPx) - 14.0;
    for (const auto& s : capture.series) {
        std::string col = abgrToCssHex(s.color);
        svg << "<rect x=\"" << lx << "\" y=\"" << (ly - 9) << "\" width=\"12\" height=\"3\" fill=\"" << col << "\"/>\n";
        std::string lbl = s.label + " (" + quantityUnit(s.quantity) + ")";
        svg << "<text x=\"" << (lx + 16) << "\" y=\"" << ly
            << "\" font-family=\"Segoe UI, Arial, sans-serif\" font-size=\"11\" fill=\"#1E293B\">"
            << xmlEscape(lbl) << "</text>\n";
        lx += 24.0 + static_cast<double>(lbl.size()) * 6.8;
        if (lx > static_cast<double>(widthPx) - 100.0) break;
    }

    svg << "</svg>\n";
    std::string out = svg.str();
    f.write(out.data(), static_cast<std::streamsize>(out.size()));
    return true;
}

} // namespace bopcore

