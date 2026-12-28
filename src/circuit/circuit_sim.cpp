#include "circuit_sim.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace bopcore {

namespace {

struct Dsu {
    std::vector<int> p;
    explicit Dsu(int n) : p(n) {
        for (int i = 0; i < n; ++i) p[i] = i;
    }
    int find(int x) { return p[x] == x ? x : (p[x] = find(p[x])); }
    void unite(int a, int b) {
        a = find(a); b = find(b);
        if (a != b) p[b] = a;
    }
};

} // namespace

CircuitSimulator::CircuitSimulator() {
    loadPreset(0);
}

const char* CircuitSimulator::compTypeName(CompType t) {
    switch (t) {
        case CompType::Ground: return "GND";
        case CompType::Vcc5V: return "VCC 5V";
        case CompType::Vcc33V: return "VCC 3.3V";
        case CompType::McuPin: return "MCU Pin";
        case CompType::Resistor: return "Resistor";
        case CompType::Capacitor: return "Capacitor";
        case CompType::Led: return "LED";
        case CompType::PushButton: return "Button";
        case CompType::Potentiometer: return "Potentiometer";
        case CompType::NpnTransistor: return "NPN BJT";
        case CompType::DcMotor: return "DC Motor";
        case CompType::Buzzer: return "Buzzer";
        case CompType::SevenSegment: return "7-Segment";
        case CompType::LogicAnd: return "AND Gate";
        case CompType::LogicOr: return "OR Gate";
        case CompType::LogicNot: return "NOT Gate";
        case CompType::LogicXor: return "XOR Gate";
        case CompType::FuncGen: return "Pulse/Sine Gen";
        default: return "Part";
    }
}

int CircuitSimulator::pinCount(CompType t) {
    switch (t) {
        case CompType::Ground:
        case CompType::Vcc5V:
        case CompType::Vcc33V:
        case CompType::McuPin:
        case CompType::FuncGen:
            return 1;
        case CompType::Potentiometer:
        case CompType::NpnTransistor:
        case CompType::LogicAnd:
        case CompType::LogicOr:
        case CompType::LogicXor:
            return 3;
        case CompType::SevenSegment:
            return 4; // A,B,C,GND (simplified 4-bit BCD or direct drive)
        case CompType::LogicNot:
            return 2;
        default:
            return 2;
    }
}

void CircuitSimulator::clear() {
    comps_.clear();
    wires_.clear();
    nodeVoltages_.clear();
    scope_.clear();
    nextId_ = 1;
    time_ = 0.0;
}

int CircuitSimulator::addComponent(CompType type, const std::string& label, int x, int y, double value, int mcuPin) {
    CircuitComp c;
    c.id = nextId_++;
    c.type = type;
    c.label = label.empty() ? compTypeName(type) : label;
    c.x = x;
    c.y = y;
    c.value = value;
    c.mcuPinIndex = mcuPin;
    c.pinNodes.assign(static_cast<size_t>(pinCount(type)), 0);
    comps_.push_back(c);
    return c.id;
}

void CircuitSimulator::connectPins(int compA, int pinA, int compB, int pinB) {
    if (compA == compB && pinA == pinB) return;
    wires_.push_back({compA, pinA, compB, pinB, 0});
}

void CircuitSimulator::removeWireBetween(int compA, int pinA, int compB, int pinB) {
    wires_.erase(std::remove_if(wires_.begin(), wires_.end(),
                                [&](const CircuitWire& w) {
                                    return (w.fromCompId == compA && w.fromPin == pinA &&
                                            w.toCompId == compB && w.toPin == pinB) ||
                                           (w.fromCompId == compB && w.fromPin == pinB &&
                                            w.toCompId == compA && w.toPin == pinA);
                                }),
                 wires_.end());
}

void CircuitSimulator::removeComponent(int compId) {
    comps_.erase(std::remove_if(comps_.begin(), comps_.end(),
                                [compId](const CircuitComp& c) { return c.id == compId; }),
                 comps_.end());
    wires_.erase(std::remove_if(wires_.begin(), wires_.end(),
                                [compId](const CircuitWire& w) {
                                    return w.fromCompId == compId || w.toCompId == compId;
                                }),
                 wires_.end());
}

void CircuitSimulator::toggleButton(int compId) {
    for (auto& c : comps_) {
        if (c.id == compId && c.type == CompType::PushButton) {
            c.closed = !c.closed;
        }
    }
}

void CircuitSimulator::setPotentiometer(int compId, double wiper01) {
    for (auto& c : comps_) {
        if (c.id == compId && c.type == CompType::Potentiometer) {
            c.value = std::clamp(wiper01, 0.02, 0.98);
        }
    }
}

int CircuitSimulator::rebuildNets() {
    std::vector<int> compPinBase(comps_.size(), 0);
    int totalPins = 0;
    for (size_t i = 0; i < comps_.size(); ++i) {
        compPinBase[i] = totalPins;
        totalPins += static_cast<int>(comps_[i].pinNodes.size());
    }
    if (totalPins == 0) return 1;

    auto findPinIdx = [&](int compId, int pin) -> int {
        for (size_t i = 0; i < comps_.size(); ++i) {
            if (comps_[i].id == compId && pin >= 0 && pin < static_cast<int>(comps_[i].pinNodes.size())) {
                return compPinBase[i] + pin;
            }
        }
        return -1;
    };

    Dsu dsu(totalPins);
    int firstGnd = -1;
    for (size_t i = 0; i < comps_.size(); ++i) {
        if (comps_[i].type == CompType::Ground) {
            int p = compPinBase[i];
            if (firstGnd < 0) firstGnd = p;
            else dsu.unite(firstGnd, p);
        }
    }

    for (const auto& w : wires_) {
        int a = findPinIdx(w.fromCompId, w.fromPin);
        int b = findPinIdx(w.toCompId, w.toPin);
        if (a >= 0 && b >= 0) dsu.unite(a, b);
    }

    std::vector<int> rootToNode(totalPins, -1);
    int gndRoot = (firstGnd >= 0) ? dsu.find(firstGnd) : -1;
    if (gndRoot >= 0) rootToNode[gndRoot] = 0;

    int nextNode = 1;
    for (int i = 0; i < totalPins; ++i) {
        int r = dsu.find(i);
        if (rootToNode[r] < 0) rootToNode[r] = nextNode++;
    }

    for (size_t i = 0; i < comps_.size(); ++i) {
        for (size_t p = 0; p < comps_[i].pinNodes.size(); ++p) {
            comps_[i].pinNodes[p] = rootToNode[dsu.find(compPinBase[i] + static_cast<int>(p))];
        }
    }
    for (auto& w : wires_) {
        int a = findPinIdx(w.fromCompId, w.fromPin);
        w.nodeId = (a >= 0) ? rootToNode[dsu.find(a)] : 0;
    }
    return nextNode;
}

bool CircuitSimulator::solveLinearSystem(std::vector<std::vector<double>>& A,
                                         std::vector<double>& b,
                                         std::vector<double>& x) {
    int n = static_cast<int>(b.size());
    x.assign(n, 0.0);
    if (n == 0) return true;

    for (int col = 0; col < n; ++col) {
        int pivot = col;
        double maxV = std::abs(A[col][col]);
        for (int row = col + 1; row < n; ++row) {
            if (std::abs(A[row][col]) > maxV) {
                maxV = std::abs(A[row][col]);
                pivot = row;
            }
        }
        if (maxV < 1e-14) continue;
        std::swap(A[col], A[pivot]);
        std::swap(b[col], b[pivot]);

        for (int row = col + 1; row < n; ++row) {
            double f = A[row][col] / A[col][col];
            if (std::abs(f) < 1e-15) continue;
            for (int k = col; k < n; ++k) A[row][k] -= f * A[col][k];
            b[row] -= f * b[col];
        }
    }

    for (int i = n - 1; i >= 0; --i) {
        double sum = b[i];
        for (int k = i + 1; k < n; ++k) sum -= A[i][k] * x[k];
        x[i] = (std::abs(A[i][i]) > 1e-14) ? (sum / A[i][i]) : 0.0;
    }
    return true;
}

void CircuitSimulator::step(double dt, uint32_t mcuGpioState, uint32_t mcuDac12Bit, IBridgeBus* bridge) {
    dt = std::clamp(dt, 1e-9, 0.05);
    time_ += dt;
    int numNodes = rebuildNets();
    int unknownNodes = std::max(0, numNodes - 1); // node 0 is GND

    // Count voltage sources (VCC, MCU Pin, FuncGen, Logic Gate outputs)
    std::vector<std::pair<int, double>> vSources; // (node, voltage)
    for (const auto& c : comps_) {
        if (c.pinNodes.empty()) continue;
        if (c.type == CompType::Vcc5V) {
            vSources.push_back({c.pinNodes[0], 5.0});
        } else if (c.type == CompType::Vcc33V) {
            vSources.push_back({c.pinNodes[0], 3.3});
        } else if (c.type == CompType::McuPin) {
            double v = 0.0;
            if (c.label.find("DAC") != std::string::npos || c.mcuPinIndex == 255) { // DAC analog output
                v = 3.3 * (static_cast<double>(mcuDac12Bit & 0xFFFu) / 4095.0);
            } else {
                v = ((mcuGpioState >> (c.mcuPinIndex & 31)) & 1u) ? 3.3 : 0.0;
            }
            vSources.push_back({c.pinNodes[0], v});
        } else if (c.type == CompType::FuncGen) {
            double v = 2.5 + 2.5 * std::sin(2.0 * 3.14159265 * std::max(0.2, c.value) * time_);
            vSources.push_back({c.pinNodes[0], v});
        }
    }

    // Three Newton-style nonlinear passes so logic gates, BJTs, and LEDs settle in one step
    nodeVoltages_.assign(static_cast<size_t>(numNodes), 0.0);
    for (int iter = 0; iter < 3; ++iter) {
        int m = unknownNodes + static_cast<int>(vSources.size());
        std::vector<std::vector<double>> A(m, std::vector<double>(m, 0.0));
        std::vector<double> rhs(m, 0.0);

        // Minimal Gmin to ground so floating nodes never produce singular matrices
        for (int i = 0; i < unknownNodes; ++i) A[i][i] += 1e-9;

        auto stampConductance = [&](int n1, int n2, double g) {
            if (n1 > 0) A[n1 - 1][n1 - 1] += g;
            if (n2 > 0) A[n2 - 1][n2 - 1] += g;
            if (n1 > 0 && n2 > 0) {
                A[n1 - 1][n2 - 1] -= g;
                A[n2 - 1][n1 - 1] -= g;
            }
        };
        auto stampCurrent = [&](int nFrom, int nTo, double iAmp) {
            if (nFrom > 0) rhs[nFrom - 1] -= iAmp;
            if (nTo > 0) rhs[nTo - 1] += iAmp;
        };

        for (const auto& c : comps_) {
            if (c.type == CompType::Resistor && c.pinNodes.size() >= 2) {
                stampConductance(c.pinNodes[0], c.pinNodes[1], 1.0 / std::max(0.1, c.value));
            } else if (c.type == CompType::PushButton && c.pinNodes.size() >= 2) {
                stampConductance(c.pinNodes[0], c.pinNodes[1], c.closed ? 100.0 : 1e-9);
            } else if (c.type == CompType::Potentiometer && c.pinNodes.size() >= 3) {
                double w = std::clamp(c.value, 0.02, 0.98);
                double rTotal = 10000.0;
                stampConductance(c.pinNodes[0], c.pinNodes[1], 1.0 / (rTotal * (1.0 - w)));
                stampConductance(c.pinNodes[1], c.pinNodes[2], 1.0 / (rTotal * w));
            } else if (c.type == CompType::Capacitor && c.pinNodes.size() >= 2) {
                double gc = std::max(1e-13, c.value) / dt;
                stampConductance(c.pinNodes[0], c.pinNodes[1], gc);
                stampCurrent(c.pinNodes[1], c.pinNodes[0], gc * c.capStateV);
            } else if (c.type == CompType::Led && c.pinNodes.size() >= 2) {
                double vd = nodeVoltages_[c.pinNodes[0]] - nodeVoltages_[c.pinNodes[1]];
                if (iter == 0 || vd > 1.7) {
                    // Conducting LED: Vf = 1.8V, Rd = 25 Ohm
                    double g = 1.0 / 25.0;
                    stampConductance(c.pinNodes[0], c.pinNodes[1], g);
                    stampCurrent(c.pinNodes[1], c.pinNodes[0], 1.8 * g);
                } else {
                    stampConductance(c.pinNodes[0], c.pinNodes[1], 1e-8);
                }
            } else if ((c.type == CompType::DcMotor || c.type == CompType::Buzzer) && c.pinNodes.size() >= 2) {
                stampConductance(c.pinNodes[0], c.pinNodes[1], 1.0 / 32.0);
            } else if (c.type == CompType::NpnTransistor && c.pinNodes.size() >= 3) {
                // pins: 0=Base, 1=Collector, 2=Emitter
                stampConductance(c.pinNodes[0], c.pinNodes[2], 1.0 / 1000.0);
                double vbe = nodeVoltages_[c.pinNodes[0]] - nodeVoltages_[c.pinNodes[2]];
                double gce = (vbe > 0.65) ? (1.0 / 5.0) : 1e-8;
                stampConductance(c.pinNodes[1], c.pinNodes[2], gce);
            } else if (c.type == CompType::LogicAnd && c.pinNodes.size() >= 3) {
                bool out = (nodeVoltages_[c.pinNodes[0]] > 1.65) && (nodeVoltages_[c.pinNodes[1]] > 1.65);
                stampConductance(c.pinNodes[2], 0, 1.0 / 50.0);
                if (out) stampCurrent(0, c.pinNodes[2], 3.3 / 50.0);
            } else if (c.type == CompType::LogicOr && c.pinNodes.size() >= 3) {
                bool out = (nodeVoltages_[c.pinNodes[0]] > 1.65) || (nodeVoltages_[c.pinNodes[1]] > 1.65);
                stampConductance(c.pinNodes[2], 0, 1.0 / 50.0);
                if (out) stampCurrent(0, c.pinNodes[2], 3.3 / 50.0);
            } else if (c.type == CompType::LogicXor && c.pinNodes.size() >= 3) {
                bool a = nodeVoltages_[c.pinNodes[0]] > 1.65;
                bool b = nodeVoltages_[c.pinNodes[1]] > 1.65;
                stampConductance(c.pinNodes[2], 0, 1.0 / 50.0);
                if (a ^ b) stampCurrent(0, c.pinNodes[2], 3.3 / 50.0);
            } else if (c.type == CompType::LogicNot && c.pinNodes.size() >= 2) {
                bool out = !(nodeVoltages_[c.pinNodes[0]] > 1.65);
                stampConductance(c.pinNodes[1], 0, 1.0 / 50.0);
                if (out) stampCurrent(0, c.pinNodes[1], 3.3 / 50.0);
            }
        }

        // Stamp voltage sources in MNA
        for (size_t k = 0; k < vSources.size(); ++k) {
            int row = unknownNodes + static_cast<int>(k);
            int node = vSources[k].first;
            if (node > 0) {
                A[node - 1][row] += 1.0;
                A[row][node - 1] += 1.0;
            }
            rhs[row] = vSources[k].second;
        }

        std::vector<double> sol;
        solveLinearSystem(A, rhs, sol);
        for (int n = 1; n < numNodes; ++n) {
            nodeVoltages_[n] = std::clamp(sol[n - 1], -24.0, 24.0);
        }
    }

    // Update component telemetry & capacitor state
    double scopeCh1 = 0.0, scopeCh2 = 0.0;
    bool hasCapScope = false;
    for (auto& c : comps_) {
        if (c.pinNodes.empty()) continue;
        double v0 = nodeVoltages_[c.pinNodes[0]];
        double v1 = (c.pinNodes.size() >= 2) ? nodeVoltages_[c.pinNodes[1]] : 0.0;
        double dv = v0 - v1;
        c.lastVoltage = v0;

        if (c.type == CompType::Resistor) {
            c.lastCurrentMa = (dv / std::max(0.1, c.value)) * 1000.0;
        } else if (c.type == CompType::Capacitor) {
            c.lastCurrentMa = ((dv - c.capStateV) * c.value / dt) * 1000.0;
            c.capStateV = dv;
            scopeCh2 = dv;
            hasCapScope = true;
        } else if (c.type == CompType::Led) {
            c.lastCurrentMa = (dv > 1.7) ? ((dv - 1.8) / 25.0) * 1000.0 : 0.0;
            if (!hasCapScope) scopeCh2 = v0;
        } else if (c.type == CompType::DcMotor) {
            c.lastCurrentMa = (dv / 32.0) * 1000.0;
            c.rotorAngle = std::fmod(c.rotorAngle + c.lastCurrentMa * dt * 0.2, 6.2831853);
            if (!hasCapScope) scopeCh2 = dv;
        } else if (c.type == CompType::Buzzer) {
            c.lastCurrentMa = (dv / 32.0) * 1000.0;
            if (bridge && std::abs(c.lastCurrentMa) > 10.0) {
                bridge->writeDacSample(static_cast<uint32_t>(std::clamp(2048.0 + 1400.0 * std::sin(time_ * 2800.0), 0.0, 4095.0)));
            }
        } else if (c.type == CompType::McuPin || c.type == CompType::FuncGen || c.type == CompType::Vcc5V || c.type == CompType::Vcc33V) {
            scopeCh1 = v0;
        } else if (c.type == CompType::Potentiometer && c.pinNodes.size() >= 2 && !hasCapScope) {
            scopeCh2 = nodeVoltages_[c.pinNodes[1]];
        }
    }

    if (scope_.size() > 160) scope_.erase(scope_.begin());
    scope_.push_back({time_, scopeCh1, scopeCh2});
}

double CircuitSimulator::nodeVoltage(int nodeId) const {
    if (nodeId >= 0 && static_cast<size_t>(nodeId) < nodeVoltages_.size()) {
        return nodeVoltages_[nodeId];
    }
    return 0.0;
}

std::vector<std::string> CircuitSimulator::presetNames() {
    return {
        "1. MCU GPIO0 Blink -> 220 Ohm -> LED -> GND",
        "2. RC Low-Pass Filter & Oscilloscope Step Response",
        "3. Pushbutton Switch + Pull-Down + LED + Buzzer",
        "4. Potentiometer Voltage Divider + Analog Readout",
        "5. NPN Transistor DC Motor Driver Stage",
        "6. Logic Gate Playground (AND / OR / XOR / NOT)"
    };
}

void CircuitSimulator::loadPreset(int presetIndex) {
    clear();
    if (presetIndex == 0) {
        int pin = addComponent(CompType::McuPin, "MCU P0.4", 80, 120, 0, 4);
        int res = addComponent(CompType::Resistor, "220 Ohm", 230, 120, 220.0);
        int led = addComponent(CompType::Led, "Cyan LED", 390, 120, 0);
        int gnd = addComponent(CompType::Ground, "GND", 520, 180, 0);
        connectPins(pin, 0, res, 0);
        connectPins(res, 1, led, 0);
        connectPins(led, 1, gnd, 0);
    } else if (presetIndex == 1) {
        int gen = addComponent(CompType::FuncGen, "1 Hz Pulse", 80, 120, 1.0);
        int res = addComponent(CompType::Resistor, "10 kOhm", 230, 120, 10000.0);
        int cap = addComponent(CompType::Capacitor, "100 uF", 380, 150, 100e-6);
        int gnd = addComponent(CompType::Ground, "GND", 380, 260, 0);
        connectPins(gen, 0, res, 0);
        connectPins(res, 1, cap, 0);
        connectPins(cap, 1, gnd, 0);
    } else if (presetIndex == 2) {
        int vcc = addComponent(CompType::Vcc5V, "5V Rail", 70, 90, 0);
        int btn = addComponent(CompType::PushButton, "User Key", 200, 90, 0);
        int res = addComponent(CompType::Resistor, "150 Ohm", 340, 90, 150.0);
        int led = addComponent(CompType::Led, "Status LED", 480, 90, 0);
        int buz = addComponent(CompType::Buzzer, "Piezo", 340, 200, 0);
        int gnd = addComponent(CompType::Ground, "GND", 480, 260, 0);
        connectPins(vcc, 0, btn, 0);
        connectPins(btn, 1, res, 0);
        connectPins(btn, 1, buz, 0);
        connectPins(res, 1, led, 0);
        connectPins(led, 1, gnd, 0);
        connectPins(buz, 1, gnd, 0);
    } else if (presetIndex == 3) {
        int vcc = addComponent(CompType::Vcc33V, "3.3V", 80, 90, 0);
        int pot = addComponent(CompType::Potentiometer, "10K Pot", 240, 140, 0.5);
        int rload = addComponent(CompType::Resistor, "10K Load", 410, 140, 10000.0);
        int gnd = addComponent(CompType::Ground, "GND", 240, 260, 0);
        connectPins(vcc, 0, pot, 0);
        connectPins(pot, 2, gnd, 0);
        connectPins(pot, 1, rload, 0);
        connectPins(rload, 1, gnd, 0);
    } else if (presetIndex == 4) {
        int vcc = addComponent(CompType::Vcc5V, "5V Motor", 80, 80, 0);
        int mot = addComponent(CompType::DcMotor, "DC Fan", 250, 80, 0);
        int btn = addComponent(CompType::PushButton, "Gate Switch", 100, 200, 0);
        int npn = addComponent(CompType::NpnTransistor, "2N2222 NPN", 260, 200, 0);
        int gnd = addComponent(CompType::Ground, "GND", 440, 250, 0);
        connectPins(vcc, 0, mot, 0);
        connectPins(mot, 1, npn, 1);
        connectPins(vcc, 0, btn, 0);
        connectPins(btn, 1, npn, 0);
        connectPins(npn, 2, gnd, 0);
    } else {
        int vcc = addComponent(CompType::Vcc33V, "3.3V", 60, 70, 0);
        int b1 = addComponent(CompType::PushButton, "Input A", 170, 70, 0);
        int b2 = addComponent(CompType::PushButton, "Input B", 170, 160, 0);
        int gate = addComponent(CompType::LogicXor, "74HC86 XOR", 340, 115, 0);
        int led = addComponent(CompType::Led, "Out LED", 490, 115, 0);
        int gnd = addComponent(CompType::Ground, "GND", 490, 240, 0);
        connectPins(vcc, 0, b1, 0);
        connectPins(vcc, 0, b2, 0);
        connectPins(b1, 1, gate, 0);
        connectPins(b2, 1, gate, 1);
        connectPins(gate, 2, led, 0);
        connectPins(led, 1, gnd, 0);
    }
    step(0.016, 0xFFu, 2048, nullptr);
}

std::string CircuitSimulator::toJson() const {
    std::ostringstream ss;
    ss << "{\n  \"components\": [\n";
    for (size_t i = 0; i < comps_.size(); ++i) {
        const auto& c = comps_[i];
        ss << "    {\"id\":" << c.id << ",\"type\":" << static_cast<int>(c.type)
           << ",\"label\":\"" << c.label << "\",\"x\":" << c.x << ",\"y\":" << c.y
           << ",\"value\":" << c.value << ",\"mcuPin\":" << c.mcuPinIndex << "}";
        if (i + 1 < comps_.size()) ss << ",";
        ss << "\n";
    }
    ss << "  ],\n  \"wires\": [\n";
    for (size_t i = 0; i < wires_.size(); ++i) {
        const auto& w = wires_[i];
        ss << "    {\"a\":" << w.fromCompId << ",\"pa\":" << w.fromPin
           << ",\"b\":" << w.toCompId << ",\"pb\":" << w.toPin << "}";
        if (i + 1 < wires_.size()) ss << ",";
        ss << "\n";
    }
    ss << "  ]\n}\n";
    return ss.str();
}

bool CircuitSimulator::fromJson(const std::string& json) {
    auto extractInt = [](const std::string& obj, const char* key, int defVal) -> int {
        std::string pat = std::string("\"") + key + "\":";
        size_t p = obj.find(pat);
        if (p == std::string::npos) return defVal;
        return std::atoi(obj.c_str() + p + pat.size());
    };
    auto extractDouble = [](const std::string& obj, const char* key, double defVal) -> double {
        std::string pat = std::string("\"") + key + "\":";
        size_t p = obj.find(pat);
        if (p == std::string::npos) return defVal;
        return std::atof(obj.c_str() + p + pat.size());
    };
    auto extractStr = [](const std::string& obj, const char* key) -> std::string {
        std::string pat = std::string("\"") + key + "\":\"";
        size_t p = obj.find(pat);
        if (p == std::string::npos) return "";
        p += pat.size();
        size_t q = obj.find('"', p);
        return (q == std::string::npos) ? "" : obj.substr(p, q - p);
    };

    size_t cArr = json.find("\"components\"");
    size_t wArr = json.find("\"wires\"");
    if (cArr == std::string::npos || wArr == std::string::npos) return false;

    std::vector<CircuitComp> loadedComps;
    std::vector<CircuitWire> loadedWires;
    int maxId = 0;

    std::string cSec = json.substr(cArr, wArr - cArr);
    size_t pos = 0;
    while ((pos = cSec.find('{', pos)) != std::string::npos) {
        size_t end = cSec.find('}', pos);
        if (end == std::string::npos) break;
        std::string obj = cSec.substr(pos, end - pos + 1);
        CircuitComp c;
        c.id = extractInt(obj, "id", 0);
        c.type = static_cast<CompType>(extractInt(obj, "type", 0));
        c.label = extractStr(obj, "label");
        c.x = extractInt(obj, "x", 100);
        c.y = extractInt(obj, "y", 100);
        c.value = extractDouble(obj, "value", 1000.0);
        c.mcuPinIndex = extractInt(obj, "mcuPin", 0);
        c.pinNodes.assign(static_cast<size_t>(pinCount(c.type)), 0);
        if (c.id > 0) {
            maxId = std::max(maxId, c.id);
            loadedComps.push_back(c);
        }
        pos = end + 1;
    }

    std::string wSec = json.substr(wArr);
    pos = 0;
    while ((pos = wSec.find('{', pos)) != std::string::npos) {
        size_t end = wSec.find('}', pos);
        if (end == std::string::npos) break;
        std::string obj = wSec.substr(pos, end - pos + 1);
        CircuitWire w;
        w.fromCompId = extractInt(obj, "a", 0);
        w.fromPin = extractInt(obj, "pa", 0);
        w.toCompId = extractInt(obj, "b", 0);
        w.toPin = extractInt(obj, "pb", 0);
        if (w.fromCompId > 0 && w.toCompId > 0) {
            loadedWires.push_back(w);
        }
        pos = end + 1;
    }

    if (loadedComps.empty()) return false;
    clear();
    comps_ = std::move(loadedComps);
    wires_ = std::move(loadedWires);
    nextId_ = maxId + 1;
    step(0.016, 0xFFu, 2048, nullptr);
    return true;
}

} // namespace bopcore

