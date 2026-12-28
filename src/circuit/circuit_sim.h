#pragma once
#include "../core/mcu_engine.h"
#include <cstdint>
#include <string>
#include <vector>

namespace bopcore {

enum class CompType {
    Ground = 0,
    Vcc5V,
    Vcc33V,
    McuPin,
    Resistor,
    Capacitor,
    Led,
    PushButton,
    Potentiometer,
    NpnTransistor,
    DcMotor,
    Buzzer,
    SevenSegment,
    LogicAnd,
    LogicOr,
    LogicNot,
    LogicXor,
    FuncGen
};

struct CircuitComp {
    int id = 0;
    CompType type = CompType::Resistor;
    std::string label;
    int x = 100;
    int y = 100;
    double value = 1000.0; // Ohms, Farads, Hz, or wiper 0..1
    bool closed = false;   // PushButton state
    int mcuPinIndex = 0;   // 0..15 for GPIO/ADC/DAC
    std::vector<int> pinNodes; // Net/node ID per pin

    // Live simulation telemetry
    double lastCurrentMa = 0.0;
    double lastVoltage = 0.0;
    double capStateV = 0.0;
    double rotorAngle = 0.0;
};

struct CircuitWire {
    int fromCompId = 0;
    int fromPin = 0;
    int toCompId = 0;
    int toPin = 0;
    int nodeId = 0;
};

struct ScopeSample {
    double t = 0.0;
    double ch1V = 0.0;
    double ch2V = 0.0;
};

// Real Modified Nodal Analysis (MNA) DC + Backward-Euler Transient Circuit Solver
class CircuitSimulator {
public:
    CircuitSimulator();

    void clear();
    int addComponent(CompType type, const std::string& label, int x, int y, double value = 1000.0, int mcuPin = 0);
    void connectPins(int compA, int pinA, int compB, int pinB);
    void removeWireBetween(int compA, int pinA, int compB, int pinB);
    void removeComponent(int compId);
    void toggleButton(int compId);
    void setPotentiometer(int compId, double wiper01);

    // Advances circuit physics by dt seconds, coupling MCU pins & BridgeManager
    void step(double dt, uint32_t mcuGpioState, uint32_t mcuDac12Bit, IBridgeBus* bridge);

    void loadPreset(int presetIndex);
    static std::vector<std::string> presetNames();

    std::string toJson() const;
    bool fromJson(const std::string& json);

    const std::vector<CircuitComp>& components() const { return comps_; }
    std::vector<CircuitComp>& componentsMut() { return comps_; }
    const std::vector<CircuitWire>& wires() const { return wires_; }
    const std::vector<ScopeSample>& scopeHistory() const { return scope_; }
    double nodeVoltage(int nodeId) const;
    double simTime() const { return time_; }
    static const char* compTypeName(CompType t);
    static int pinCount(CompType t);

private:
    int nextId_ = 1;
    double time_ = 0.0;
    std::vector<CircuitComp> comps_;
    std::vector<CircuitWire> wires_;
    std::vector<double> nodeVoltages_;
    std::vector<ScopeSample> scope_;

    int rebuildNets();
    bool solveLinearSystem(std::vector<std::vector<double>>& A, std::vector<double>& b, std::vector<double>& x);
};

} // namespace bopcore

