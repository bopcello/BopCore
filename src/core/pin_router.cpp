#include "pin_router.h"
#include "../circuit/circuit_importer.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <set>
#include <sstream>

namespace bopcore {

namespace {

std::string toLowerR(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string describeComponentChain(const CircuitSimulator& sim, int mcuCompId) {
    std::set<int> visited;
    std::vector<int> q = {mcuCompId};
    visited.insert(mcuCompId);
    std::vector<std::string> parts;

    while (!q.empty()) {
        int cur = q.back();
        q.pop_back();
        for (const auto& w : sim.wires()) {
            int other = 0;
            if (w.fromCompId == cur) other = w.toCompId;
            else if (w.toCompId == cur) other = w.fromCompId;
            if (other > 0 && !visited.count(other)) {
                visited.insert(other);
                q.push_back(other);
                for (const auto& c : sim.components()) {
                    if (c.id == other) {
                        parts.push_back(c.label.empty() ? CircuitSimulator::compTypeName(c.type) : c.label);
                        break;
                    }
                }
            }
        }
    }
    if (parts.empty()) return "Unwired";
    std::ostringstream ss;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) ss << " -> ";
        ss << parts[i];
    }
    return ss.str();
}

} // namespace

int PinRouter::resolvePinToken(const std::string& token, const McuDatasheet& ds) {
    const PinSpec* p = ds.findPinByName(token);
    if (p && p->gpioIndex >= 0) return p->gpioIndex;

    std::string low = toLowerR(token);
    if (low.rfind("p0.", 0) == 0) return std::atoi(low.c_str() + 3);
    if (low.rfind("gpio", 0) == 0) return std::atoi(low.c_str() + 4);
    if (low.rfind("gp", 0) == 0) return std::atoi(low.c_str() + 2);
    if (low.rfind("d", 0) == 0 && low.size() > 1 && std::isdigit(static_cast<unsigned char>(low[1]))) {
        return std::atoi(low.c_str() + 1);
    }
    for (char c : low) {
        if (std::isdigit(static_cast<unsigned char>(c))) return std::atoi(low.c_str() + (&c - low.c_str()));
    }
    return -1;
}

std::vector<PinUsageReport> PinRouter::analyzeCodePinUsage(const std::string& code,
                                                           const McuDatasheet& ds,
                                                           const CircuitSimulator& sim,
                                                           const std::vector<PinBinding>& bindings) {
    std::vector<PinUsageReport> reports;
    std::set<int> seenPins;

    auto recordPin = [&](int pinIdx, int lineNum, bool wantsAdc, bool wantsPwm, bool wantsDac) {
        if (pinIdx < 0 || seenPins.count(pinIdx)) return;
        seenPins.insert(pinIdx);
        PinUsageReport r;
        r.pinIndex = pinIdx;
        r.lineNumber = lineNum;
        const PinSpec* spec = ds.findPinByGpioIndex(pinIdx);
        r.pinName = spec ? spec->name : ("GPIO" + std::to_string(pinIdx));

        if (!spec) {
            r.errors.push_back("Pin index " + std::to_string(pinIdx) + " is not mapped on " + ds.name);
        } else {
            if (wantsAdc && !spec->hasCap(PIN_CAP_ADC)) {
                r.errors.push_back(spec->name + " does not have ADC capability on " + ds.name);
            }
            if (wantsPwm && !spec->hasCap(PIN_CAP_PWM)) {
                r.warnings.push_back(spec->name + " does not have hardware PWM capability on " + ds.name + " (using software/timer fallback)");
            }
            if (wantsDac && !spec->hasCap(PIN_CAP_DAC)) {
                r.warnings.push_back(spec->name + " does not have hardware DAC capability on " + ds.name);
            }
        }

        // Locate connected circuit components
        for (const auto& c : sim.components()) {
            if (c.type == CompType::McuPin && c.mcuPinIndex == pinIdx) {
                r.presentInCircuit = true;
                r.connectedTarget = describeComponentChain(sim, c.id);
                break;
            }
        }
        if (!r.presentInCircuit) {
            for (const auto& b : bindings) {
                if (b.gpioIndex == pinIdx || toLowerR(b.mcuPin) == toLowerR(r.pinName)) {
                    r.presentInCircuit = true;
                    r.connectedTarget = b.targetDesc.empty() ? b.netName : b.targetDesc;
                    break;
                }
            }
        }
        if (!r.presentInCircuit) {
            r.connectedTarget = "NOT IN CIRCUIT";
            r.errors.push_back("Pin " + r.pinName + " (GPIO" + std::to_string(pinIdx) +
                               ") is referenced in code but is NOT added to the active circuit. "
                               "Add " + r.pinName + " in Circuit Studio (Ctrl+Shift+C) or import a circuit containing it.");
        }
        reports.push_back(std::move(r));
    };

    auto checkBusPresent = [&](PinCapability cap, const char* busName, int lineNum) {
        bool anyInCircuit = false;
        for (const auto& c : sim.components()) {
            if (c.type == CompType::McuPin) {
                const PinSpec* ps = ds.findPinByGpioIndex(c.mcuPinIndex);
                if (ps && ps->hasCap(cap)) {
                    anyInCircuit = true;
                    break;
                }
            }
        }
        if (!anyInCircuit) {
            PinUsageReport r;
            r.pinIndex = -1;
            r.lineNumber = lineNum;
            r.presentInCircuit = false;
            r.pinName = busName;
            r.connectedTarget = "NOT IN CIRCUIT";
            r.errors.push_back(std::string(busName) + " peripheral is used in code (line " +
                               std::to_string(lineNum) + ") but no " + busName +
                               "-capable MCU pin is added in the active circuit.");
            reports.push_back(std::move(r));
        }
    };

    std::istringstream ss(code);
    std::string line;
    int lineNum = 0;
    bool checkedI2c = false;
    bool checkedSpi = false;
    while (std::getline(ss, line)) {
        lineNum++;
        std::string low = toLowerR(line);
        // Strip single-line comments for cleaner detection, except keep "; GPIO" annotations
        std::string trimmed = low;
        size_t firstNonWs = trimmed.find_first_not_of(" \t\r");
        if (firstNonWs == std::string::npos) continue;
        trimmed = trimmed.substr(firstNonWs);
        if (trimmed.rfind("//", 0) == 0 || trimmed.rfind("#", 0) == 0 || trimmed.rfind(";", 0) == 0) {
            continue;
        }

        // Match standard language GPIO/peripheral calls:
        // C/Arduino: digitalWrite, digitalRead, pinMode, gpio_write
        // MicroPython: Pin(...)
        // Rust: gpio_write, set_high, set_low
        // Spin2: pinh, pinl
        for (const char* fn : {"digitalwrite(", "digitalread(", "pinmode(", "gpio_write(", "pin(", "pinh(", "pinl("}) {
            size_t fp = low.find(fn);
            if (fp != std::string::npos) {
                size_t start = fp + std::strlen(fn);
                size_t comma = low.find_first_of(",)", start);
                if (comma != std::string::npos) {
                    int idx = resolvePinToken(low.substr(start, comma - start), ds);
                    if (idx >= 0) recordPin(idx, lineNum, false, false, false);
                }
            }
        }
        // Match 8051/AVR SFR port writes (P0 = ..., P1 = ..., P2 = ..., P3 = ...)
        if (trimmed.size() >= 3 && trimmed[0] == 'p' &&
            (trimmed[1] >= '0' && trimmed[1] <= '3') &&
            (trimmed[2] == ' ' || trimmed[2] == '=')) {
            int portBase = (trimmed[1] - '0') * 8;
            recordPin(portBase, lineNum, false, false, false);
        }
        // Match "analogWrite(16, ...)" / "pwm(16, ...)" / "ledcWrite(16, ...)" / "pwm_set_duty(16, ...)"
        for (const char* fn : {"analogwrite(", "pwm(", "ledcwrite(", "pwm_set_duty("}) {
            size_t fp = low.find(fn);
            if (fp != std::string::npos) {
                size_t start = fp + std::strlen(fn);
                size_t comma = low.find_first_of(",)", start);
                if (comma != std::string::npos) {
                    int idx = resolvePinToken(low.substr(start, comma - start), ds);
                    if (idx >= 0) recordPin(idx, lineNum, false, true, false);
                }
            }
        }
        // Match "writeDAC(15, ...)"
        {
            size_t dp = low.find("writedac(");
            if (dp != std::string::npos) {
                int dacPin = 15;
                for (const auto& p : ds.pins) {
                    if (p.hasCap(PIN_CAP_DAC) && p.gpioIndex >= 0) { dacPin = p.gpioIndex; break; }
                }
                recordPin(dacPin, lineNum, false, false, true);
            }
        }
        // Match "analogRead(A0)"
        size_t ap = low.find("analogread(");
        if (ap != std::string::npos) {
            size_t start = ap + 11;
            size_t end = low.find(')', start);
            if (end != std::string::npos) {
                int idx = resolvePinToken(low.substr(start, end - start), ds);
                if (idx >= 0) recordPin(idx, lineNum, true, false, false);
            }
        }
        // Match I2C / SPI bus usage
        if (!checkedI2c && (low.find("wire.") != std::string::npos ||
                            low.find("i2c.") != std::string::npos ||
                            low.find("i2c_write") != std::string::npos ||
                            low.find("hal_i2c") != std::string::npos)) {
            checkedI2c = true;
            checkBusPresent(PIN_CAP_I2C, "I2C", lineNum);
        }
        if (!checkedSpi && (low.find("spi.") != std::string::npos ||
                            low.find("spi_write") != std::string::npos ||
                            low.find("hal_spi") != std::string::npos)) {
            checkedSpi = true;
            checkBusPresent(PIN_CAP_SPI, "SPI", lineNum);
        }
    }

    return reports;
}

std::string PinRouter::formatAnalysisSummary(const std::vector<PinUsageReport>& reports) {
    if (reports.empty()) return "";
    std::ostringstream ss;
    for (const auto& r : reports) {
        ss << "[PinRouter] " << r.pinName;
        if (r.pinIndex >= 0) ss << " (GPIO" << r.pinIndex << ")";
        ss << " -> " << r.connectedTarget << "\r\n";
        for (const auto& e : r.errors) {
            ss << "  [Error] " << e << "\r\n";
        }
        for (const auto& w : r.warnings) {
            ss << "  [Warning] " << w << "\r\n";
        }
    }
    return ss.str();
}

void PinRouter::syncStep(IMcuEngine* engine,
                         const McuDatasheet& ds,
                         CircuitSimulator& sim,
                         NgspiceBackend* ngspice,
                         BridgeManager* bridge,
                         double dtSeconds,
                         const std::vector<PinBinding>& bindings) {
    syncStepMulti({engine}, {ds}, sim, ngspice, bridge, dtSeconds, bindings);
}

void PinRouter::syncStepMulti(const std::vector<IMcuEngine*>& engines,
                              const std::vector<McuDatasheet>& datasheets,
                              CircuitSimulator& sim,
                              NgspiceBackend* ngspice,
                              BridgeManager* bridge,
                              double dtSeconds,
                              const std::vector<PinBinding>& bindings) {
    if (engines.empty() || datasheets.empty()) return;

    std::vector<McuSimState> mcuStates(engines.size());
    for (size_t i = 0; i < engines.size(); ++i) {
        IMcuEngine* eng = engines[i];
        const McuDatasheet& ds = (i < datasheets.size()) ? datasheets[i] : datasheets[0];
        McuSimState& ms = mcuStates[i];
        ms.gpioOutMask = eng ? eng->readGpioOutputMask() : 0ULL;
        ms.gpioDirMask = eng ? eng->readGpioDirMask() : 0xFFFFFFFFULL;
        ms.dac12Bit = eng ? eng->readDac12Bit() : 2048u;
        if (i == 0 && bridge) {
            uint32_t bDac = bridge->readBridgeReg(0x30);
            if (bDac != 0) ms.dac12Bit = bDac;
        }
        double vHigh = static_cast<double>(ds.vrefMv) / 1000.0;
        if (i < sim.mcuNodes().size() && sim.mcuNodes()[i].railVoltage > 0.5) {
            vHigh = sim.mcuNodes()[i].railVoltage;
        } else if (vHigh < 1.2) {
            vHigh = 3.3;
        }
        ms.vHigh = vHigh;
    }

    // 1. Step ngspice if available & netlist active (single-MCU or primary netlist)
    bool solvedByNgspice = false;
    bool hasReactive = false;
    for (const auto& c : sim.components()) {
        if (c.type == CompType::Capacitor || c.type == CompType::Inductor || c.type == CompType::FuncGen) {
            hasReactive = true;
            break;
        }
    }

    if (ngspice && ngspice->isAvailable() && engines.size() <= 1) {
        sim.syncNets();
        std::string spice = CircuitImporter::exportSpiceNetlist(sim, bindings);
        if (ngspice->ensureNetlistLoaded(spice)) {
            const McuSimState& ms = mcuStates[0];
            const McuDatasheet& ds = datasheets[0];
            for (const auto& c : sim.components()) {
                if (c.type == CompType::McuPin) {
                    int pIdx = c.mcuPinIndex & 63;
                    double v = ((ms.gpioOutMask >> pIdx) & 1ULL) ? ms.vHigh : 0.0;
                    if (pIdx == 15 && ds.dacResolutionBits > 0) {
                        v = ms.vHigh * (static_cast<double>(ms.dac12Bit & 0xFFFu) / 4095.0);
                    }
                    std::string srcName = "VMCU_" + std::to_string(c.mcuPinIndex);
                    for (const auto& b : bindings) {
                        if (b.gpioIndex == c.mcuPinIndex) {
                            srcName = "V_" + b.mcuPin;
                            break;
                        }
                    }
                    ngspice->setSourceVoltage(srcName, v);
                }
            }
            if (!hasReactive) {
                std::unordered_map<std::string, double> ngNodes;
                if (ngspice->solveStep(dtSeconds, ngNodes) && !ngNodes.empty()) {
                    sim.applyExternalNodeVoltages(ngNodes, dtSeconds, bridge);
                    solvedByNgspice = true;
                }
            }
        }
    }

    // 2. Step MNA / behavioral circuit solver for reactive / multi-MCU / fallback circuits
    if (!solvedByNgspice) {
        sim.step(dtSeconds, mcuStates, bridge);
    }

    // 3. Feed solved circuit node voltages back into each MCU's input pins & ADC channels
    std::vector<uint64_t> extHighMasks(engines.size(), 0ULL);
    std::vector<uint64_t> drivenMasks(engines.size(), 0ULL);

    for (const auto& c : sim.components()) {
        if (c.type != CompType::McuPin || c.pinNodes.empty()) continue;
        size_t inst = (c.mcuInstance >= 0 && static_cast<size_t>(c.mcuInstance) < engines.size())
                          ? static_cast<size_t>(c.mcuInstance)
                          : 0;
        IMcuEngine* eng = engines[inst];
        if (!eng) continue;
        const McuDatasheet& ds = (inst < datasheets.size()) ? datasheets[inst] : datasheets[0];
        int pIdx = c.mcuPinIndex;
        if (pIdx < 0 || pIdx >= 64) continue;

        bool isOutput = ((mcuStates[inst].gpioDirMask >> pIdx) & 1ULL) != 0;
        double nodeV = sim.nodeVoltage(c.pinNodes[0]);
        double vih = (c.mcuVdd > 0.5) ? (c.mcuVdd * 0.55) : (static_cast<double>(ds.vihMinMv) / 1000.0);

        if (!isOutput) {
            drivenMasks[inst] |= (1ULL << pIdx);
            if (nodeV >= vih) extHighMasks[inst] |= (1ULL << pIdx);
        }

        const PinSpec* spec = ds.findPinByGpioIndex(pIdx);
        if (spec && spec->hasCap(PIN_CAP_ADC) && spec->adcChannel >= 0) {
            uint32_t mv = static_cast<uint32_t>(std::clamp(nodeV * 1000.0, 0.0, static_cast<double>(ds.vrefMv)));
            eng->setExternalAnalogMv(spec->adcChannel, mv);
        }
    }

    for (size_t i = 0; i < engines.size(); ++i) {
        if (engines[i] && drivenMasks[i] != 0ULL) {
            engines[i]->writeGpioInputMask(extHighMasks[i], drivenMasks[i]);
        }
    }
}

} // namespace bopcore

