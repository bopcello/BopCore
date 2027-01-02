#pragma once
#include "../core/component_db.h"
#include "../core/mcu_engine.h"
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace bopcore {

enum class CompType {
  Ground = 0,
  Vcc5V,
  Vcc33V,
  McuPin,
  Resistor,
  Capacitor,
  Inductor,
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
  FuncGen,
  // Expanded database-backed & power/analog/mixed-signal types
  Diode,
  ZenerDiode,
  PnpTransistor,
  NmosFet,
  PmosFet,
  Jfet,
  OpAmp,
  Comparator,
  LinearRegulator,
  Timer555,
  Varistor,
  DiodeBridge,
  Transformer,
  PowerLine,
  RelaySwitch,
  Optocoupler,
  Crystal,
  Fuse,
  DatabaseIc
};

enum class CompCategory {
  Passives = 0,
  PowerSources,
  Semiconductors,
  DigitalLogic,
  ActuatorsIO,
  McuInterface,
  AnalogICs,
  PowerGrid
};

struct ComponentDescriptor {
  CompType type;
  const char *name;
  const char *paletteName;
  const char *category;
  int pinCount;
  const char *pinNames[4];
  double defaultValue;
  const char *valueUnit;  // e.g. "Ohm", "F", "H", "Hz", ""
  const char *valueLabel; // e.g. "Resistance", "Capacitance", "Inductance"
  bool hasEditableValue;
  const char *spicePrefix; // e.g. "R", "C", "L", "D", "Q", "V"
};

struct McuNodeSpec {
  int instanceId = 0;
  std::string mcuId = "lpc2148";
  std::string label = "MCU0";
  double railVoltage = 3.3;
  int x = -190;
  int y = 30;
};

struct McuSimState {
  uint64_t gpioOutMask = 0;
  uint64_t gpioDirMask = 0xFFFFFFFFULL;
  uint32_t dac12Bit = 2048;
  double vHigh = 3.3;
};

struct CircuitComp {
  int id = 0;
  CompType type = CompType::Resistor;
  std::string label;
  int x = 100;
  int y = 100;
  double value =
      1000.0; // Ohms, Farads, Henries, Hz, Vz, Vout, TurnsRatio, or wiper 0..1
  double param2 = 10000.0;   // Secondary parameter (e.g. Potentiometer total
                             // Ohms, or line length km)
  bool closed = false;       // PushButton / Relay state
  int mcuPinIndex = 0;       // 0..31 for GPIO/ADC/DAC
  int mcuInstance = 0;       // 0 = primary MCU, 1+ = secondary MCUs
  double mcuVdd = 3.3;       // Logic high rail voltage for this MCU pin
  std::vector<int> pinNodes; // Net/node ID per pin
  std::vector<std::string> pinNames; // Per-pin labels (from DB or descriptor)

  // Database linkage
  std::string dbPartKey;
  std::string dbLibrary;
  std::string dbPartName;
  std::string mnaClass;
  std::string valueUnit;
  std::string valueLabel;
  bool hasEditableValue = false;

  // Live simulation telemetry
  double lastCurrentMa = 0.0;
  double lastVoltage = 0.0;
  double capStateV = 0.0;
  double indStateI = 0.0;
  double rotorAngle = 0.0;
  bool timerOutHigh = false;
  bool fuseBlown = false;

  // Live thermal & SOA telemetry
  double ambientTempC = 25.0;
  double junctionTempC = 25.0;
  double powerWatts = 0.0;
  double rthJa = 120.0;
  double tjMaxC = 150.0;
  double pdMaxW = 0.5;
  double vMaxV = 30.0;
  double iMaxA = 1.0;
  double iPeakMaxA = 2.0;
  double vPeakMaxV = 33.0;
  double vMinLimitV = -1e9;
  double tThrottleWarnC = 85.0;
  double tThrottleStartC = 95.0;
  double tThermalShutdownC = 125.0;
  double thermalCap = 0.5;
  bool overTempFault = false;
  bool overPowerFault = false;
  bool overCurrentFault = false;
  bool overVoltageFault = false;
  bool underVoltageFault = false;
  bool thermalThrottleWarn = false;
  bool thermalThrottleActive = false;
  bool thermalShutdownFault = false;
  std::string lastFaultMsg;
};

struct SimFault {
  int compId = 0;
  std::string label;
  std::string severity; // "WARN", "ERROR", "CRITICAL"
  std::string message;
  double simTime = 0.0;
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
  std::vector<double> nodeVoltages;                  // indexed by nodeId
  std::vector<std::pair<int, double>> compVoltages;  // (compId, V)
  std::vector<std::pair<int, double>> compCurrentsA; // (compId, A)
  std::vector<std::pair<int, double>> compPowersW;   // (compId, W)

  double nodeV(int nodeId) const {
    return (nodeId >= 0 && static_cast<size_t>(nodeId) < nodeVoltages.size())
               ? nodeVoltages[static_cast<size_t>(nodeId)]
               : 0.0;
  }
  double compV(int compId) const {
    for (const auto &kv : compVoltages) {
      if (kv.first == compId)
        return kv.second;
    }
    return 0.0;
  }
  double compI(int compId) const {
    for (const auto &kv : compCurrentsA) {
      if (kv.first == compId)
        return kv.second;
    }
    return 0.0;
  }
  double compP(int compId) const {
    for (const auto &kv : compPowersW) {
      if (kv.first == compId)
        return kv.second;
    }
    return 0.0;
  }
};

// Real Modified Nodal Analysis (MNA) DC + Backward-Euler Transient + Thermal
// Circuit Solver
class CircuitSimulator {
public:
  CircuitSimulator();

  void clear();
  int addComponent(CompType type, const std::string &label, int x, int y,
                   double value = 1000.0, int mcuPin = 0, int mcuInstance = 0);
  int addDatabaseComponent(const DbPartSummary &part, int x, int y);
  bool attachDatabaseMetadata(int compId, const std::string &partKeyOrName);
  int addMcuNode(const std::string &mcuId, const std::string &label,
                 double railVoltage = 3.3, int x = -190, int y = 30);
  const std::vector<McuNodeSpec> &mcuNodes() const { return mcuNodes_; }
  std::vector<McuNodeSpec> &mcuNodesMut() { return mcuNodes_; }
  void connectPins(int compA, int pinA, int compB, int pinB);
  void removeWireBetween(int compA, int pinA, int compB, int pinB);
  void removeComponent(int compId);
  void toggleButton(int compId);
  void setPotentiometer(int compId, double wiper01);
  void resetThermalAndFaults();
  void setAmbientTemp(double tempC);

  // Advances circuit physics & thermal ODE by dt seconds, coupling MCU pins &
  // BridgeManager
  void step(double dt, uint32_t mcuGpioState, uint32_t mcuDac12Bit,
            IBridgeBus *bridge);
  void step(double dt, const std::vector<McuSimState> &mcuStates,
            IBridgeBus *bridge, bool clampDt = true);

  // Applies solved node voltages from an external SPICE engine (e.g. ngspice)
  // and updates telemetry/thermal/scope
  void applyExternalNodeVoltages(
      const std::unordered_map<std::string, double> &spiceNodes, double dt,
      IBridgeBus *bridge);

  // Ensures net IDs are up-to-date for SPICE export without running a full MNA
  // solve
  int syncNets() { return rebuildNets(); }

  void loadPreset(int presetIndex);
  static std::vector<std::string> presetNames();

  std::string toJson() const;
  bool fromJson(const std::string &json);

  const std::vector<CircuitComp> &components() const { return comps_; }
  std::vector<CircuitComp> &componentsMut() { return comps_; }
  const std::vector<CircuitWire> &wires() const { return wires_; }
  const std::vector<ScopeSample> &scopeHistory() const { return scope_; }
  void clearScopeHistory() { scope_.clear(); }
  const std::vector<SimFault> &faults() const { return faults_; }
  void clearFaults() { faults_.clear(); }
  void resetSimTime(double t = 0.0) { time_ = t; }
  int maxNodeId() const { return static_cast<int>(nodeVoltages_.size()) - 1; }
  double nodeVoltage(int nodeId) const;
  double simTime() const { return time_; }
  static const char *compTypeName(CompType t);
  static int pinCount(CompType t);
  static const ComponentDescriptor &describeComponent(CompType t);
  static const std::vector<ComponentDescriptor> &componentRegistry();
  static CompType compTypeFromMnaClass(const std::string &mnaClass,
                                       const std::string &lib = "");

private:
  int nextId_ = 1;
  double time_ = 0.0;
  double ambientTempC_ = 25.0;
  std::vector<CircuitComp> comps_;
  std::vector<CircuitWire> wires_;
  std::vector<McuNodeSpec> mcuNodes_;
  std::vector<double> nodeVoltages_;
  std::unordered_map<int, double> lastVSourceCurrents_;
  std::vector<ScopeSample> scope_;
  std::vector<SimFault> faults_;

  void recordFault(int compId, const std::string &label,
                   const std::string &severity, const std::string &msg);
  int rebuildNets();
  void updateTelemetryAndScope(double dt, IBridgeBus *bridge);
  bool solveLinearSystem(std::vector<std::vector<double>> &A,
                         std::vector<double> &b, std::vector<double> &x);
};

} // namespace bopcore
