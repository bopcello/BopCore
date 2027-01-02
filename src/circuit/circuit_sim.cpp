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
    for (int i = 0; i < n; ++i)
      p[i] = i;
  }
  int find(int x) { return p[x] == x ? x : (p[x] = find(p[x])); }
  void unite(int a, int b) {
    a = find(a);
    b = find(b);
    if (a != b)
      p[b] = a;
  }
};

} // namespace

CircuitSimulator::CircuitSimulator() = default;

const std::vector<ComponentDescriptor> &CircuitSimulator::componentRegistry() {
  static const std::vector<ComponentDescriptor> reg = {
      {CompType::Resistor,
       "Resistor",
       "Resistor",
       "Passives",
       2,
       {"1", "2", nullptr, nullptr},
       220.0,
       "Ohm",
       "Resistance",
       true,
       "R"},
      {CompType::Capacitor,
       "Capacitor",
       "Capacitor",
       "Passives",
       2,
       {"+", "-", nullptr, nullptr},
       100e-6,
       "F",
       "Capacitance",
       true,
       "C"},
      {CompType::Inductor,
       "Inductor",
       "Inductor",
       "Passives",
       2,
       {"1", "2", nullptr, nullptr},
       10e-3,
       "H",
       "Inductance",
       true,
       "L"},
      {CompType::Potentiometer,
       "Potentiometer",
       "Potentiometer",
       "Passives",
       3,
       {"VCC", "WIPER", "GND", nullptr},
       0.5,
       "",
       "Wiper (0-1)",
       true,
       "R"},
      {CompType::Crystal,
       "Crystal",
       "Quartz Crystal",
       "Passives",
       2,
       {"X1", "X2", nullptr, nullptr},
       16e6,
       "Hz",
       "Frequency",
       true,
       "X"},
      {CompType::Fuse,
       "Fuse",
       "Thermal Fuse",
       "Passives",
       2,
       {"1", "2", nullptr, nullptr},
       1.0,
       "A",
       "Trip Current",
       true,
       "F"},
      {CompType::Vcc5V,
       "VCC 5V",
       "VCC 5V Rail",
       "Power & Sources",
       1,
       {"+5V", nullptr, nullptr, nullptr},
       5.0,
       "V",
       "Voltage",
       false,
       "V"},
      {CompType::Vcc33V,
       "VCC 3.3V",
       "VCC 3.3V Rail",
       "Power & Sources",
       1,
       {"+3.3V", nullptr, nullptr, nullptr},
       3.3,
       "V",
       "Voltage",
       false,
       "V"},
      {CompType::Ground,
       "GND",
       "Ground (GND)",
       "Power & Sources",
       1,
       {"GND", nullptr, nullptr, nullptr},
       0.0,
       "",
       "",
       false,
       ""},
      {CompType::FuncGen,
       "Pulse/Sine Gen",
       "Pulse/Sine Gen",
       "Power & Sources",
       1,
       {"OUT", nullptr, nullptr, nullptr},
       2.0,
       "Hz",
       "Frequency",
       true,
       "V"},
      {CompType::McuPin,
       "MCU Pin",
       "MCU Pin Header",
       "MCU Interface",
       1,
       {"IO", nullptr, nullptr, nullptr},
       0.0,
       "",
       "",
       false,
       "V"},
      {CompType::Led,
       "LED",
       "LED Indicator",
       "Semiconductors",
       2,
       {"A(+)", "K(-)", nullptr, nullptr},
       0.0,
       "",
       "",
       false,
       "D"},
      {CompType::Diode,
       "Diode",
       "Rectifier Diode",
       "Semiconductors",
       2,
       {"A(+)", "K(-)", nullptr, nullptr},
       0.7,
       "V",
       "Vf (Drop)",
       true,
       "D"},
      {CompType::ZenerDiode,
       "Zener Diode",
       "Zener Diode",
       "Semiconductors",
       2,
       {"A(+)", "K(-)", nullptr, nullptr},
       5.1,
       "V",
       "Vz (Zener)",
       true,
       "D"},
      {CompType::Varistor,
       "Varistor",
       "MOV Varistor",
       "Semiconductors",
       2,
       {"1", "2", nullptr, nullptr},
       18.0,
       "V",
       "Vclamp",
       true,
       "R"},
      {CompType::DiodeBridge,
       "Bridge Rectifier",
       "Diode Bridge",
       "Semiconductors",
       4,
       {"AC1", "AC2", "DC+", "DC-"},
       0.7,
       "V",
       "Vf",
       false,
       "X"},
      {CompType::NpnTransistor,
       "NPN BJT",
       "NPN Transistor",
       "Semiconductors",
       3,
       {"B", "C", "E", nullptr},
       150.0,
       "",
       "Beta (hFE)",
       true,
       "Q"},
      {CompType::PnpTransistor,
       "PNP BJT",
       "PNP Transistor",
       "Semiconductors",
       3,
       {"B", "C", "E", nullptr},
       150.0,
       "",
       "Beta (hFE)",
       true,
       "Q"},
      {CompType::NmosFet,
       "NMOS FET",
       "N-Channel MOSFET",
       "Semiconductors",
       3,
       {"G", "D", "S", nullptr},
       2.0,
       "V",
       "Vth",
       true,
       "M"},
      {CompType::PmosFet,
       "PMOS FET",
       "P-Channel MOSFET",
       "Semiconductors",
       3,
       {"G", "D", "S", nullptr},
       -2.0,
       "V",
       "Vth",
       true,
       "M"},
      {CompType::Jfet,
       "JFET",
       "N-JFET Transistor",
       "Semiconductors",
       3,
       {"G", "D", "S", nullptr},
       -2.0,
       "V",
       "Vp (Pinch)",
       true,
       "J"},
      {CompType::OpAmp,
       "Op-Amp",
       "Operational Amp",
       "Analog ICs",
       4,
       {"IN+", "IN-", "OUT", "GND"},
       1000.0,
       "V/V",
       "Open-Loop Gain",
       true,
       "X"},
      {CompType::Comparator,
       "Comparator",
       "Voltage Comparator",
       "Analog ICs",
       4,
       {"IN+", "IN-", "OUT", "GND"},
       5.0,
       "V",
       "Voh",
       true,
       "X"},
      {CompType::LinearRegulator,
       "Linear Reg",
       "Linear Regulator",
       "Analog ICs",
       3,
       {"IN", "OUT", "GND", nullptr},
       5.0,
       "V",
       "Vout",
       true,
       "X"},
      {CompType::Timer555,
       "555 Timer",
       "NE555 Timer IC",
       "Analog ICs",
       4,
       {"TRIG", "THRES", "OUT", "GND"},
       5.0,
       "V",
       "Vcc",
       true,
       "X"},
      {CompType::Optocoupler,
       "Optocoupler",
       "Optoisolator",
       "Analog ICs",
       4,
       {"LED+", "LED-", "COL", "EMIT"},
       1.2,
       "V",
       "Vf_LED",
       false,
       "X"},
      {CompType::PushButton,
       "Button",
       "Pushbutton Switch",
       "Actuators & I/O",
       2,
       {"IN", "OUT", nullptr, nullptr},
       0.0,
       "",
       "",
       false,
       "R"},
      {CompType::RelaySwitch,
       "Relay",
       "Relay Switch",
       "Actuators & I/O",
       4,
       {"COIL+", "COIL-", "NO", "COM"},
       2.5,
       "V",
       "Vpull-in",
       true,
       "S"},
      {CompType::DcMotor,
       "DC Motor",
       "DC Motor",
       "Actuators & I/O",
       2,
       {"+", "-", nullptr, nullptr},
       0.0,
       "",
       "",
       false,
       "R"},
      {CompType::Buzzer,
       "Buzzer",
       "Piezo Buzzer",
       "Actuators & I/O",
       2,
       {"+", "-", nullptr, nullptr},
       0.0,
       "",
       "",
       false,
       "R"},
      {CompType::SevenSegment,
       "7-Segment",
       "7-Segment Display",
       "Actuators & I/O",
       4,
       {"A", "B", "C", "GND"},
       0.0,
       "",
       "",
       false,
       "R"},
      {CompType::LogicAnd,
       "AND Gate",
       "74HC08 AND Gate",
       "Digital Logic",
       3,
       {"A", "B", "Y", nullptr},
       0.0,
       "",
       "",
       false,
       "A"},
      {CompType::LogicOr,
       "OR Gate",
       "74HC32 OR Gate",
       "Digital Logic",
       3,
       {"A", "B", "Y", nullptr},
       0.0,
       "",
       "",
       false,
       "A"},
      {CompType::LogicNot,
       "NOT Gate",
       "74HC04 NOT Gate",
       "Digital Logic",
       2,
       {"IN", "OUT", nullptr, nullptr},
       0.0,
       "",
       "",
       false,
       "A"},
      {CompType::LogicXor,
       "XOR Gate",
       "74HC86 XOR Gate",
       "Digital Logic",
       3,
       {"A", "B", "Y", nullptr},
       0.0,
       "",
       "",
       false,
       "A"},
      {CompType::Transformer,
       "Transformer",
       "Power Transformer",
       "Power Grid",
       4,
       {"P1", "P2", "S1", "S2"},
       0.1,
       ":1",
       "Turns Ratio",
       true,
       "X"},
      {CompType::PowerLine,
       "Power Line",
       "Distribution Line",
       "Power Grid",
       2,
       {"IN", "OUT", nullptr, nullptr},
       0.5,
       "Ohm",
       "Line R (km)",
       true,
       "R"},
      {CompType::DatabaseIc,
       "Database IC",
       "Database Component",
       "Analog ICs",
       4,
       {"P1", "P2", "P3", "P4"},
       1000.0,
       "",
       "Param",
       true,
       "X"},
  };
  return reg;
}

const ComponentDescriptor &CircuitSimulator::describeComponent(CompType t) {
  const auto &reg = componentRegistry();
  for (const auto &d : reg) {
    if (d.type == t)
      return d;
  }
  return reg.front();
}

const char *CircuitSimulator::compTypeName(CompType t) {
  return describeComponent(t).name;
}

int CircuitSimulator::pinCount(CompType t) {
  return describeComponent(t).pinCount;
}

CompType CircuitSimulator::compTypeFromMnaClass(const std::string &mnaClass,
                                                const std::string &lib) {
  if (mnaClass == "resistor")
    return CompType::Resistor;
  if (mnaClass == "capacitor")
    return CompType::Capacitor;
  if (mnaClass == "inductor" || mnaClass == "ferrite_core" ||
      mnaClass == "femm_core")
    return CompType::Inductor;
  if (mnaClass == "potentiometer")
    return CompType::Potentiometer;
  if (mnaClass == "crystal")
    return CompType::Crystal;
  if (mnaClass == "fuse")
    return CompType::Fuse;
  if (mnaClass == "vcc5v")
    return CompType::Vcc5V;
  if (mnaClass == "vcc33v")
    return CompType::Vcc33V;
  if (mnaClass == "ground")
    return CompType::Ground;
  if (mnaClass == "funcgen")
    return CompType::FuncGen;
  if (mnaClass == "mcu_pin")
    return CompType::McuPin;
  if (mnaClass == "led")
    return CompType::Led;
  if (mnaClass == "pushbutton")
    return CompType::PushButton;
  if (mnaClass == "relay")
    return CompType::RelaySwitch;
  if (mnaClass == "dcmotor")
    return CompType::DcMotor;
  if (mnaClass == "buzzer")
    return CompType::Buzzer;
  if (mnaClass == "sevenseg")
    return CompType::SevenSegment;
  if (mnaClass == "optocoupler")
    return CompType::Optocoupler;
  if (mnaClass == "logic_and")
    return CompType::LogicAnd;
  if (mnaClass == "logic_or")
    return CompType::LogicOr;
  if (mnaClass == "logic_not")
    return CompType::LogicNot;
  if (mnaClass == "logic_xor")
    return CompType::LogicXor;
  if (mnaClass == "diode" || mnaClass == "schottky")
    return CompType::Diode;
  if (mnaClass == "zener")
    return CompType::ZenerDiode;
  if (mnaClass == "bjt_npn")
    return CompType::NpnTransistor;
  if (mnaClass == "bjt_pnp")
    return CompType::PnpTransistor;
  if (mnaClass == "mosfet_n")
    return CompType::NmosFet;
  if (mnaClass == "mosfet_p")
    return CompType::PmosFet;
  if (mnaClass == "jfet_n" || mnaClass == "jfet_p")
    return CompType::Jfet;
  if (mnaClass == "opamp")
    return CompType::OpAmp;
  if (mnaClass == "comparator")
    return CompType::Comparator;
  if (mnaClass == "regulator")
    return CompType::LinearRegulator;
  if (mnaClass == "timer555")
    return CompType::Timer555;
  if (mnaClass == "varistor")
    return CompType::Varistor;
  if (mnaClass == "diode_bridge")
    return CompType::DiodeBridge;
  if (mnaClass == "power_line")
    return CompType::PowerLine;
  if (mnaClass == "power_trafo")
    return CompType::Transformer;
  if (lib.find("OpAmp") != std::string::npos ||
      lib.find("Amplifier_Operational") != std::string::npos)
    return CompType::OpAmp;
  if (lib.find("Regulator_Linear") != std::string::npos)
    return CompType::LinearRegulator;
  if (lib.find("Relay") != std::string::npos)
    return CompType::RelaySwitch;
  if (lib.find("Isolator") != std::string::npos)
    return CompType::Optocoupler;
  if (lib.find("Transistor_FET") != std::string::npos)
    return CompType::NmosFet;
  if (lib.find("Transistor_BJT") != std::string::npos)
    return CompType::NpnTransistor;
  if (lib.find("Diode_Bridge") != std::string::npos)
    return CompType::DiodeBridge;
  if (lib.find("Diode") != std::string::npos)
    return CompType::Diode;
  if (lib.find("74xx") != std::string::npos)
    return CompType::LogicAnd;
  return CompType::DatabaseIc;
}

void CircuitSimulator::clear() {
  comps_.clear();
  wires_.clear();
  mcuNodes_.clear();
  nodeVoltages_.clear();
  scope_.clear();
  faults_.clear();
  nextId_ = 1;
  time_ = 0.0;
}

int CircuitSimulator::addMcuNode(const std::string &mcuId,
                                 const std::string &label, double railVoltage,
                                 int x, int y) {
  int id = static_cast<int>(mcuNodes_.size());
  mcuNodes_.push_back({id, mcuId, label, railVoltage, x, y});
  return id;
}

int CircuitSimulator::addComponent(CompType type, const std::string &label,
                                   int x, int y, double value, int mcuPin,
                                   int mcuInstance) {
  CircuitComp c;
  c.id = nextId_++;
  c.type = type;
  c.label = label.empty() ? compTypeName(type) : label;
  c.x = x;
  c.y = y;
  const auto &desc = describeComponent(type);
  c.value =
      (value == 0.0 && desc.defaultValue != 0.0) ? desc.defaultValue : value;
  c.mcuPinIndex = mcuPin;
  c.mcuInstance = mcuInstance;
  c.valueUnit = desc.valueUnit ? desc.valueUnit : "";
  c.valueLabel = desc.valueLabel ? desc.valueLabel : "";
  c.hasEditableValue = desc.hasEditableValue;
  c.ambientTempC = ambientTempC_;
  c.junctionTempC = ambientTempC_;
  int pCnt = pinCount(type);
  c.pinNodes.assign(static_cast<size_t>(pCnt), 0);
  for (int i = 0; i < pCnt && i < 4; ++i) {
    c.pinNames.push_back(desc.pinNames[i] ? desc.pinNames[i]
                                          : ("P" + std::to_string(i + 1)));
  }
  comps_.push_back(c);
  return c.id;
}

int CircuitSimulator::addDatabaseComponent(const DbPartSummary &part, int x,
                                           int y) {
  CompType t = compTypeFromMnaClass(part.mnaClass, part.library);
  double defVal = (part.defaultValue != 0.0)
                      ? part.defaultValue
                      : describeComponent(t).defaultValue;
  if (part.mnaClass == "power_line") {
    DbPowerType pt = ComponentDatabase::instance().getPowerStdType(part.name);
    if (pt.found)
      defVal = std::max(0.01, pt.rOhmPerKm);
  } else if (part.mnaClass == "power_trafo") {
    DbPowerType pt = ComponentDatabase::instance().getPowerStdType(part.name);
    if (pt.found && pt.vnHvKv > 0.0)
      defVal = pt.vnLvKv / pt.vnHvKv;
  } else if (part.mnaClass == "femm_core") {
    DbFemmMaterial fm =
        ComponentDatabase::instance().getFemmMaterial(part.name);
    if (fm.found)
      defVal = std::max(1e-6, fm.muX * 1e-5);
  } else if (part.mnaClass == "regulator" &&
             part.sourceTable == "kicad_symbols") {
    if (part.name.find("3.3") != std::string::npos ||
        part.name.find("3V3") != std::string::npos)
      defVal = 3.3;
    else if (part.name.find("1.8") != std::string::npos ||
             part.name.find("1V8") != std::string::npos)
      defVal = 1.8;
    else if (part.name.find("12") != std::string::npos)
      defVal = 12.0;
    else
      defVal = 5.0;
  }

  int id = addComponent(t, part.name, x, y, defVal, 0, 0);
  for (auto &c : comps_) {
    if (c.id == id) {
      c.dbPartKey = part.partKey;
      c.dbLibrary = part.library;
      c.dbPartName = part.name;
      c.mnaClass = part.mnaClass;
      if (!part.valueUnit.empty())
        c.valueUnit = part.valueUnit;
      if (!part.valueLabel.empty())
        c.valueLabel = part.valueLabel;
      if (part.hasEditableValue)
        c.hasEditableValue = true;
      c.tjMaxC = part.tjMaxC;
      c.rthJa = part.rthJa;
      c.pdMaxW = part.pdMaxW;

      // Populate real pin count & pin names from DB (up to 16 pins)
      std::vector<std::string> resolvedPins = part.pinNames;
      if (part.sourceTable == "spice_models") {
        DbSpiceModel sm = ComponentDatabase::instance().getSpiceModel(
            part.library, part.name);
        if (sm.found && !sm.pinNames.empty())
          resolvedPins = sm.pinNames;
      } else if (part.sourceTable == "kicad_symbols") {
        auto kpins =
            ComponentDatabase::instance().getKiCadPins(part.library, part.name);
        if (!kpins.empty()) {
          resolvedPins.clear();
          for (size_t i = 0; i < kpins.size() && i < 16; ++i) {
            std::string pname = kpins[i].pinName.empty() ? kpins[i].pinNumber
                                                         : kpins[i].pinName;
            resolvedPins.push_back(pname);
          }
        }
      }
      if (t == CompType::DatabaseIc && !resolvedPins.empty()) {
        int pc = std::clamp(static_cast<int>(resolvedPins.size()), 1, 16);
        c.pinNodes.assign(static_cast<size_t>(pc), 0);
        c.pinNames.assign(resolvedPins.begin(), resolvedPins.begin() + pc);
      } else if (!resolvedPins.empty() &&
                 resolvedPins.size() >= c.pinNodes.size()) {
        for (size_t i = 0; i < c.pinNodes.size() && i < resolvedPins.size();
             ++i) {
          c.pinNames[i] = resolvedPins[i];
        }
      }

      attachDatabaseMetadata(id, part.partKey);
      break;
    }
  }
  return id;
}

bool CircuitSimulator::attachDatabaseMetadata(
    int compId, const std::string &partKeyOrName) {
  auto &db = ComponentDatabase::instance();
  DbThermalSpec spec = db.getThermalSpec(partKeyOrName);
  DbFullRatings full = db.getFullRatings(partKeyOrName);
  if (!spec.found && !full.found)
    return false;
  for (auto &c : comps_) {
    if (c.id == compId) {
      if (spec.found) {
        c.dbPartKey = spec.partKey;
        c.dbLibrary = spec.library;
        c.dbPartName = spec.partName;
        c.rthJa = spec.rthJa;
        c.tjMaxC = spec.tjMaxC;
        c.pdMaxW = spec.pdMaxW;
        c.vMaxV = spec.vMaxV;
        c.iMaxA = spec.iMaxA;
        c.thermalCap = std::max(0.05, spec.thermalCap);
      }
      if (full.found) {
        if (c.dbPartKey.empty()) {
          c.dbPartKey = full.partKey;
          c.dbLibrary = full.library;
          c.dbPartName = full.partName;
        }
        if (full.rthJaCPerW)
          c.rthJa = *full.rthJaCPerW;
        if (full.tMaxC)
          c.tjMaxC = *full.tMaxC;
        if (full.pMaxW)
          c.pdMaxW = *full.pMaxW;
        if (full.vMaxWorkingV)
          c.vMaxV = *full.vMaxWorkingV;
        if (full.iRmsA)
          c.iMaxA = *full.iRmsA;
        if (full.iPeakA)
          c.iPeakMaxA = *full.iPeakA;
        else
          c.iPeakMaxA = c.iMaxA * 2.0;
        if (full.vPeakV)
          c.vPeakMaxV = *full.vPeakV;
        else if (full.vDssV)
          c.vPeakMaxV = *full.vDssV;
        else if (full.capRatedDcV)
          c.vPeakMaxV = *full.capRatedDcV;
        else if (full.pivOrVbrV)
          c.vPeakMaxV = *full.pivOrVbrV;
        else
          c.vPeakMaxV = c.vMaxV * 1.1;
        if (c.type == CompType::Fuse && full.fuseAmpRatingA &&
            *full.fuseAmpRatingA > 0.0) {
          c.value = *full.fuseAmpRatingA;
          c.iMaxA = *full.fuseAmpRatingA;
          c.iPeakMaxA = *full.fuseAmpRatingA * 1.5;
        }
      }
      return true;
    }
  }
  return false;
}

void CircuitSimulator::recordFault(int compId, const std::string &label,
                                   const std::string &severity,
                                   const std::string &msg) {
  // Deduplicate repeated identical fault on the same component in the last 16
  // entries
  size_t start = faults_.size() > 16 ? faults_.size() - 16 : 0;
  for (size_t i = start; i < faults_.size(); ++i) {
    if (faults_[i].compId == compId && faults_[i].message == msg) {
      faults_[i].simTime = time_;
      return;
    }
  }
  if (faults_.size() >= 256)
    faults_.erase(faults_.begin());
  faults_.push_back({compId, label, severity, msg, time_});
}

void CircuitSimulator::resetThermalAndFaults() {
  faults_.clear();
  for (auto &c : comps_) {
    c.junctionTempC = ambientTempC_;
    c.ambientTempC = ambientTempC_;
    c.powerWatts = 0.0;
    c.overTempFault = false;
    c.overPowerFault = false;
    c.overCurrentFault = false;
    c.overVoltageFault = false;
    c.underVoltageFault = false;
    c.thermalThrottleWarn = false;
    c.thermalThrottleActive = false;
    c.thermalShutdownFault = false;
    c.lastFaultMsg.clear();
    c.fuseBlown = false;
  }
}

void CircuitSimulator::setAmbientTemp(double tempC) {
  ambientTempC_ = std::clamp(tempC, -55.0, 150.0);
  for (auto &c : comps_) {
    c.ambientTempC = ambientTempC_;
  }
}

void CircuitSimulator::connectPins(int compA, int pinA, int compB, int pinB) {
  if (compA == compB && pinA == pinB)
    return;
  wires_.push_back({compA, pinA, compB, pinB, 0});
}

void CircuitSimulator::removeWireBetween(int compA, int pinA, int compB,
                                         int pinB) {
  wires_.erase(
      std::remove_if(wires_.begin(), wires_.end(),
                     [&](const CircuitWire &w) {
                       return (w.fromCompId == compA && w.fromPin == pinA &&
                               w.toCompId == compB && w.toPin == pinB) ||
                              (w.fromCompId == compB && w.fromPin == pinB &&
                               w.toCompId == compA && w.toPin == pinA);
                     }),
      wires_.end());
}

void CircuitSimulator::removeComponent(int compId) {
  comps_.erase(
      std::remove_if(comps_.begin(), comps_.end(),
                     [compId](const CircuitComp &c) { return c.id == compId; }),
      comps_.end());
  wires_.erase(std::remove_if(wires_.begin(), wires_.end(),
                              [compId](const CircuitWire &w) {
                                return w.fromCompId == compId ||
                                       w.toCompId == compId;
                              }),
               wires_.end());
}

void CircuitSimulator::toggleButton(int compId) {
  for (auto &c : comps_) {
    if (c.id == compId && c.type == CompType::PushButton) {
      c.closed = !c.closed;
    }
  }
}

void CircuitSimulator::setPotentiometer(int compId, double wiper01) {
  for (auto &c : comps_) {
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
  if (totalPins == 0)
    return 1;

  auto findPinIdx = [&](int compId, int pin) -> int {
    for (size_t i = 0; i < comps_.size(); ++i) {
      if (comps_[i].id == compId && pin >= 0 &&
          pin < static_cast<int>(comps_[i].pinNodes.size())) {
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
      if (firstGnd < 0)
        firstGnd = p;
      else
        dsu.unite(firstGnd, p);
    }
  }

  for (const auto &w : wires_) {
    int a = findPinIdx(w.fromCompId, w.fromPin);
    int b = findPinIdx(w.toCompId, w.toPin);
    if (a >= 0 && b >= 0)
      dsu.unite(a, b);
  }

  std::vector<int> rootToNode(totalPins, -1);
  int gndRoot = (firstGnd >= 0) ? dsu.find(firstGnd) : -1;
  if (gndRoot >= 0)
    rootToNode[gndRoot] = 0;

  int nextNode = 1;
  for (int i = 0; i < totalPins; ++i) {
    int r = dsu.find(i);
    if (rootToNode[r] < 0)
      rootToNode[r] = nextNode++;
  }

  for (size_t i = 0; i < comps_.size(); ++i) {
    for (size_t p = 0; p < comps_[i].pinNodes.size(); ++p) {
      comps_[i].pinNodes[p] =
          rootToNode[dsu.find(compPinBase[i] + static_cast<int>(p))];
    }
  }
  for (auto &w : wires_) {
    int a = findPinIdx(w.fromCompId, w.fromPin);
    w.nodeId = (a >= 0) ? rootToNode[dsu.find(a)] : 0;
  }
  return nextNode;
}

bool CircuitSimulator::solveLinearSystem(std::vector<std::vector<double>> &A,
                                         std::vector<double> &b,
                                         std::vector<double> &x) {
  int n = static_cast<int>(b.size());
  x.assign(n, 0.0);
  if (n == 0)
    return true;

  for (int col = 0; col < n; ++col) {
    int pivot = col;
    double maxV = std::abs(A[col][col]);
    for (int row = col + 1; row < n; ++row) {
      if (std::abs(A[row][col]) > maxV) {
        maxV = std::abs(A[row][col]);
        pivot = row;
      }
    }
    if (maxV < 1e-14)
      continue;
    std::swap(A[col], A[pivot]);
    std::swap(b[col], b[pivot]);

    for (int row = col + 1; row < n; ++row) {
      double f = A[row][col] / A[col][col];
      if (std::abs(f) < 1e-15)
        continue;
      for (int k = col; k < n; ++k)
        A[row][k] -= f * A[col][k];
      b[row] -= f * b[col];
    }
  }

  for (int i = n - 1; i >= 0; --i) {
    double sum = b[i];
    for (int k = i + 1; k < n; ++k)
      sum -= A[i][k] * x[k];
    x[i] = (std::abs(A[i][i]) > 1e-14) ? (sum / A[i][i]) : 0.0;
  }
  return true;
}

void CircuitSimulator::step(double dt, uint32_t mcuGpioState,
                            uint32_t mcuDac12Bit, IBridgeBus *bridge) {
  McuSimState s;
  s.gpioOutMask = mcuGpioState;
  s.gpioDirMask = 0xFFFFFFFFULL;
  s.dac12Bit = mcuDac12Bit;
  s.vHigh = 3.3;
  step(dt, std::vector<McuSimState>{s}, bridge);
}

void CircuitSimulator::step(double dt,
                            const std::vector<McuSimState> &mcuStates,
                            IBridgeBus *bridge, bool clampDt) {
  dt = clampDt ? std::clamp(dt, 1e-9, 0.05) : std::max(1e-18, dt);
  time_ += dt;
  int numNodes = rebuildNets();
  int unknownNodes = std::max(0, numNodes - 1);

  std::vector<std::pair<int, double>> vSources;
  std::vector<int> vSourceCompIds;
  lastVSourceCurrents_.clear();
  for (const auto &c : comps_) {
    if (c.pinNodes.empty())
      continue;
    if (c.type == CompType::Vcc5V) {
      vSources.push_back({c.pinNodes[0], 5.0});
      vSourceCompIds.push_back(c.id);
    } else if (c.type == CompType::Vcc33V) {
      vSources.push_back({c.pinNodes[0], 3.3});
      vSourceCompIds.push_back(c.id);
    } else if (c.type == CompType::McuPin) {
      McuSimState st;
      if (c.mcuInstance >= 0 &&
          static_cast<size_t>(c.mcuInstance) < mcuStates.size()) {
        st = mcuStates[static_cast<size_t>(c.mcuInstance)];
      } else if (!mcuStates.empty()) {
        st = mcuStates[0];
      }
      double vHi = (c.mcuVdd > 0.5) ? c.mcuVdd : st.vHigh;
      int pIdx = c.mcuPinIndex & 63;
      bool isOutput = ((st.gpioDirMask >> pIdx) & 1ULL) != 0;
      if (c.label.find("DAC") != std::string::npos || c.mcuPinIndex == 255) {
        double v = vHi * (static_cast<double>(st.dac12Bit & 0xFFFu) / 4095.0);
        vSources.push_back({c.pinNodes[0], v});
        vSourceCompIds.push_back(c.id);
      } else if (isOutput) {
        double v = ((st.gpioOutMask >> pIdx) & 1ULL) ? vHi : 0.0;
        vSources.push_back({c.pinNodes[0], v});
        vSourceCompIds.push_back(c.id);
      }
    } else if (c.type == CompType::FuncGen) {
      double freq = std::max(0.2, c.value);
      double v = 0.0;
      if (c.param2 < 0.0 || c.label.find("AC") != std::string::npos) {
        double amp = (c.param2 < 0.0) ? std::abs(c.param2) : 12.0;
        v = amp * std::sin(2.0 * 3.14159265 * freq * time_);
      } else {
        v = 2.5 + 2.5 * std::sin(2.0 * 3.14159265 * freq * time_);
      }
      vSources.push_back({c.pinNodes[0], v});
      vSourceCompIds.push_back(c.id);
    }
  }

  nodeVoltages_.assign(static_cast<size_t>(numNodes), 0.0);
  for (int iter = 0; iter < 3; ++iter) {
    int m = unknownNodes + static_cast<int>(vSources.size());
    std::vector<std::vector<double>> A(m, std::vector<double>(m, 0.0));
    std::vector<double> rhs(m, 0.0);

    for (int i = 0; i < unknownNodes; ++i)
      A[i][i] += 1e-9;

    auto stampConductance = [&](int n1, int n2, double g) {
      if (n1 > 0)
        A[n1 - 1][n1 - 1] += g;
      if (n2 > 0)
        A[n2 - 1][n2 - 1] += g;
      if (n1 > 0 && n2 > 0) {
        A[n1 - 1][n2 - 1] -= g;
        A[n2 - 1][n1 - 1] -= g;
      }
    };
    auto stampCurrent = [&](int nFrom, int nTo, double iAmp) {
      if (nFrom > 0)
        rhs[nFrom - 1] -= iAmp;
      if (nTo > 0)
        rhs[nTo - 1] += iAmp;
    };

    for (auto &c : comps_) {
      if (c.type == CompType::Resistor && c.pinNodes.size() >= 2) {
        stampConductance(c.pinNodes[0], c.pinNodes[1],
                         1.0 / std::max(0.001, c.value));
      } else if (c.type == CompType::PowerLine && c.pinNodes.size() >= 2) {
        double r = std::max(
            0.01,
            c.value * std::max(0.1, c.param2 > 0.0 ? c.param2 * 0.0001 : 1.0));
        stampConductance(c.pinNodes[0], c.pinNodes[1], 1.0 / r);
      } else if (c.type == CompType::Fuse && c.pinNodes.size() >= 2) {
        stampConductance(c.pinNodes[0], c.pinNodes[1],
                         c.fuseBlown ? 1e-9 : (1.0 / 0.05));
      } else if (c.type == CompType::PushButton && c.pinNodes.size() >= 2) {
        stampConductance(c.pinNodes[0], c.pinNodes[1], c.closed ? 100.0 : 1e-9);
      } else if (c.type == CompType::RelaySwitch && c.pinNodes.size() >= 4) {
        stampConductance(c.pinNodes[0], c.pinNodes[1], 1.0 / 120.0); // Coil
        double vcoil = std::abs(nodeVoltages_[c.pinNodes[0]] -
                                nodeVoltages_[c.pinNodes[1]]);
        bool pulled = vcoil >= std::max(1.0, c.value);
        c.closed = pulled;
        stampConductance(c.pinNodes[2], c.pinNodes[3], pulled ? 20.0 : 1e-9);
      } else if (c.type == CompType::Potentiometer && c.pinNodes.size() >= 3) {
        double w = std::clamp(c.value, 0.02, 0.98);
        double rTotal = (c.param2 > 1.0) ? c.param2 : 10000.0;
        stampConductance(c.pinNodes[0], c.pinNodes[1],
                         1.0 / (rTotal * (1.0 - w)));
        stampConductance(c.pinNodes[1], c.pinNodes[2], 1.0 / (rTotal * w));
      } else if (c.type == CompType::Capacitor && c.pinNodes.size() >= 2) {
        double gc = std::max(1e-15, c.value) / dt;
        stampConductance(c.pinNodes[0], c.pinNodes[1], gc);
        stampCurrent(c.pinNodes[1], c.pinNodes[0], gc * c.capStateV);
      } else if ((c.type == CompType::Inductor ||
                  c.type == CompType::Crystal) &&
                 c.pinNodes.size() >= 2) {
        double lVal =
            (c.type == CompType::Crystal) ? 10e-3 : std::max(1e-12, c.value);
        double gl = dt / lVal;
        stampConductance(c.pinNodes[0], c.pinNodes[1], gl);
        stampCurrent(c.pinNodes[0], c.pinNodes[1], c.indStateI);
      } else if (c.type == CompType::Led && c.pinNodes.size() >= 2) {
        double vd = nodeVoltages_[c.pinNodes[0]] - nodeVoltages_[c.pinNodes[1]];
        if (iter == 0 || vd > 1.7) {
          double g = 1.0 / 25.0;
          stampConductance(c.pinNodes[0], c.pinNodes[1], g);
          stampCurrent(c.pinNodes[1], c.pinNodes[0], 1.8 * g);
        } else {
          stampConductance(c.pinNodes[0], c.pinNodes[1], 1e-8);
        }
      } else if (c.type == CompType::Diode && c.pinNodes.size() >= 2) {
        double vf = (c.value > 0.1 && c.value < 2.5) ? c.value : 0.7;
        double vd = nodeVoltages_[c.pinNodes[0]] - nodeVoltages_[c.pinNodes[1]];
        if (iter == 0 || vd > vf - 0.05) {
          double g = 1.0 / 5.0;
          stampConductance(c.pinNodes[0], c.pinNodes[1], g);
          stampCurrent(c.pinNodes[1], c.pinNodes[0], vf * g);
        } else {
          stampConductance(c.pinNodes[0], c.pinNodes[1], 1e-8);
        }
      } else if (c.type == CompType::ZenerDiode && c.pinNodes.size() >= 2) {
        double vz = std::max(1.8, c.value);
        double vd = nodeVoltages_[c.pinNodes[0]] - nodeVoltages_[c.pinNodes[1]];
        if (vd > 0.65) {
          double g = 1.0 / 5.0;
          stampConductance(c.pinNodes[0], c.pinNodes[1], g);
          stampCurrent(c.pinNodes[1], c.pinNodes[0], 0.7 * g);
        } else if (vd < -vz) {
          double g = 1.0 / 10.0;
          stampConductance(c.pinNodes[0], c.pinNodes[1], g);
          stampCurrent(c.pinNodes[0], c.pinNodes[1], vz * g);
        } else {
          stampConductance(c.pinNodes[0], c.pinNodes[1], 1e-8);
        }
      } else if (c.type == CompType::Varistor && c.pinNodes.size() >= 2) {
        double vclamp = std::max(3.0, c.value);
        double vd = nodeVoltages_[c.pinNodes[0]] - nodeVoltages_[c.pinNodes[1]];
        if (std::abs(vd) > vclamp) {
          double g = 1.0 / 2.0;
          stampConductance(c.pinNodes[0], c.pinNodes[1], g);
          double sign = (vd > 0) ? 1.0 : -1.0;
          stampCurrent(c.pinNodes[1], c.pinNodes[0], sign * vclamp * g);
        } else {
          stampConductance(c.pinNodes[0], c.pinNodes[1], 1e-7);
        }
      } else if (c.type == CompType::DiodeBridge && c.pinNodes.size() >= 4) {
        // pins: 0=AC1, 1=AC2, 2=DC+, 3=DC-
        auto stampD = [&](int a, int k) {
          double vd = nodeVoltages_[a] - nodeVoltages_[k];
          if (iter == 0 || vd > 0.65) {
            double g = 1.0 / 4.0;
            stampConductance(a, k, g);
            stampCurrent(k, a, 0.7 * g);
          } else {
            stampConductance(a, k, 1e-8);
          }
        };
        stampD(c.pinNodes[0], c.pinNodes[2]);
        stampD(c.pinNodes[1], c.pinNodes[2]);
        stampD(c.pinNodes[3], c.pinNodes[0]);
        stampD(c.pinNodes[3], c.pinNodes[1]);
      } else if ((c.type == CompType::DcMotor || c.type == CompType::Buzzer) &&
                 c.pinNodes.size() >= 2) {
        stampConductance(c.pinNodes[0], c.pinNodes[1], 1.0 / 32.0);
      } else if (c.type == CompType::NpnTransistor && c.pinNodes.size() >= 3) {
        stampConductance(c.pinNodes[0], c.pinNodes[2], 1.0 / 1000.0);
        double vbe =
            nodeVoltages_[c.pinNodes[0]] - nodeVoltages_[c.pinNodes[2]];
        double gce = (vbe > 0.65) ? (1.0 / 5.0) : 1e-8;
        stampConductance(c.pinNodes[1], c.pinNodes[2], gce);
      } else if (c.type == CompType::PnpTransistor && c.pinNodes.size() >= 3) {
        stampConductance(c.pinNodes[2], c.pinNodes[0], 1.0 / 1000.0);
        double veb =
            nodeVoltages_[c.pinNodes[2]] - nodeVoltages_[c.pinNodes[0]];
        double gec = (veb > 0.65) ? (1.0 / 5.0) : 1e-8;
        stampConductance(c.pinNodes[2], c.pinNodes[1], gec);
      } else if (c.type == CompType::NmosFet && c.pinNodes.size() >= 3) {
        // pins: 0=G, 1=D, 2=S
        stampConductance(c.pinNodes[0], c.pinNodes[2], 1e-9);
        double vgs =
            nodeVoltages_[c.pinNodes[0]] - nodeVoltages_[c.pinNodes[2]];
        double vth = (c.value > 0.2) ? c.value : 2.0;
        double gds = (vgs > vth) ? (1.0 / 0.2) : 1e-8;
        stampConductance(c.pinNodes[1], c.pinNodes[2], gds);
      } else if (c.type == CompType::PmosFet && c.pinNodes.size() >= 3) {
        stampConductance(c.pinNodes[2], c.pinNodes[0], 1e-9);
        double vsg =
            nodeVoltages_[c.pinNodes[2]] - nodeVoltages_[c.pinNodes[0]];
        double vth = std::abs(c.value) > 0.2 ? std::abs(c.value) : 2.0;
        double gsd = (vsg > vth) ? (1.0 / 0.2) : 1e-8;
        stampConductance(c.pinNodes[2], c.pinNodes[1], gsd);
      } else if (c.type == CompType::Jfet && c.pinNodes.size() >= 3) {
        stampConductance(c.pinNodes[0], c.pinNodes[2], 1e-9);
        double vgs =
            nodeVoltages_[c.pinNodes[0]] - nodeVoltages_[c.pinNodes[2]];
        double vp = (c.value < -0.1) ? c.value : -2.0;
        double gds = (vgs > vp) ? (1.0 / 50.0) : 1e-8;
        stampConductance(c.pinNodes[1], c.pinNodes[2], gds);
      } else if (c.type == CompType::OpAmp && c.pinNodes.size() >= 4) {
        // pins: 0=IN+, 1=IN-, 2=OUT, 3=GND
        stampConductance(c.pinNodes[0], c.pinNodes[3], 1e-7);
        stampConductance(c.pinNodes[1], c.pinNodes[3], 1e-7);
        double vdiff =
            nodeVoltages_[c.pinNodes[0]] - nodeVoltages_[c.pinNodes[1]];
        double gain = std::clamp(c.value, 1.0, 10000.0);
        double vout = std::clamp(vdiff * gain, 0.0, 5.0);
        double gout = 1.0 / 20.0;
        stampConductance(c.pinNodes[2], c.pinNodes[3], gout);
        stampCurrent(c.pinNodes[3], c.pinNodes[2], vout * gout);
      } else if (c.type == CompType::Comparator && c.pinNodes.size() >= 4) {
        stampConductance(c.pinNodes[0], c.pinNodes[3], 1e-7);
        stampConductance(c.pinNodes[1], c.pinNodes[3], 1e-7);
        double vout =
            (nodeVoltages_[c.pinNodes[0]] > nodeVoltages_[c.pinNodes[1]])
                ? std::max(1.0, c.value)
                : 0.0;
        double gout = 1.0 / 25.0;
        stampConductance(c.pinNodes[2], c.pinNodes[3], gout);
        stampCurrent(c.pinNodes[3], c.pinNodes[2], vout * gout);
      } else if (c.type == CompType::LinearRegulator &&
                 c.pinNodes.size() >= 3) {
        // pins: 0=IN, 1=OUT, 2=GND
        double vin =
            nodeVoltages_[c.pinNodes[0]] - nodeVoltages_[c.pinNodes[2]];
        double vtarget = std::clamp(c.value, 1.2, 24.0);
        double vout =
            (vin > 1.5) ? std::min(vtarget, std::max(0.0, vin - 1.2)) : 0.0;
        stampConductance(c.pinNodes[0], c.pinNodes[2],
                         1.0 / 500.0); // quiescent bias
        double gout = 1.0 / 0.5;
        stampConductance(c.pinNodes[1], c.pinNodes[2], gout);
        stampCurrent(c.pinNodes[2], c.pinNodes[1], vout * gout);
      } else if (c.type == CompType::Timer555 && c.pinNodes.size() >= 4) {
        // pins: 0=TRIG, 1=THRES, 2=OUT, 3=GND
        double vcc = std::max(3.0, c.value);
        double vtrig =
            nodeVoltages_[c.pinNodes[0]] - nodeVoltages_[c.pinNodes[3]];
        double vthres =
            nodeVoltages_[c.pinNodes[1]] - nodeVoltages_[c.pinNodes[3]];
        if (vtrig < vcc / 3.0)
          c.timerOutHigh = true;
        else if (vthres > (2.0 * vcc) / 3.0)
          c.timerOutHigh = false;
        double vout = c.timerOutHigh ? (vcc - 0.5) : 0.1;
        double gout = 1.0 / 25.0;
        stampConductance(c.pinNodes[2], c.pinNodes[3], gout);
        stampCurrent(c.pinNodes[3], c.pinNodes[2], vout * gout);
      } else if (c.type == CompType::Optocoupler && c.pinNodes.size() >= 4) {
        // pins: 0=LED+, 1=LED-, 2=COL, 3=EMIT
        double vd = nodeVoltages_[c.pinNodes[0]] - nodeVoltages_[c.pinNodes[1]];
        if (iter == 0 || vd > 1.1) {
          double g = 1.0 / 30.0;
          stampConductance(c.pinNodes[0], c.pinNodes[1], g);
          stampCurrent(c.pinNodes[1], c.pinNodes[0], 1.2 * g);
        } else {
          stampConductance(c.pinNodes[0], c.pinNodes[1], 1e-8);
        }
        bool ledOn = (vd > 1.2);
        stampConductance(c.pinNodes[2], c.pinNodes[3],
                         ledOn ? (1.0 / 10.0) : 1e-8);
      } else if (c.type == CompType::Transformer && c.pinNodes.size() >= 4) {
        // pins: 0=P1, 1=P2, 2=S1, 3=S2
        stampConductance(c.pinNodes[0], c.pinNodes[1], 1.0 / 10.0);
        double vpri =
            nodeVoltages_[c.pinNodes[0]] - nodeVoltages_[c.pinNodes[1]];
        double ratio = (c.value > 0.0) ? c.value : 0.1;
        double gsec = 1.0 / 1.0;
        stampConductance(c.pinNodes[2], c.pinNodes[3], gsec);
        stampCurrent(c.pinNodes[3], c.pinNodes[2], vpri * ratio * gsec);
      } else if (c.type == CompType::LogicAnd && c.pinNodes.size() >= 3) {
        bool out = (nodeVoltages_[c.pinNodes[0]] > 1.65) &&
                   (nodeVoltages_[c.pinNodes[1]] > 1.65);
        stampConductance(c.pinNodes[2], 0, 1.0 / 50.0);
        if (out)
          stampCurrent(0, c.pinNodes[2], 3.3 / 50.0);
      } else if (c.type == CompType::LogicOr && c.pinNodes.size() >= 3) {
        bool out = (nodeVoltages_[c.pinNodes[0]] > 1.65) ||
                   (nodeVoltages_[c.pinNodes[1]] > 1.65);
        stampConductance(c.pinNodes[2], 0, 1.0 / 50.0);
        if (out)
          stampCurrent(0, c.pinNodes[2], 3.3 / 50.0);
      } else if (c.type == CompType::LogicXor && c.pinNodes.size() >= 3) {
        bool a = nodeVoltages_[c.pinNodes[0]] > 1.65;
        bool b = nodeVoltages_[c.pinNodes[1]] > 1.65;
        stampConductance(c.pinNodes[2], 0, 1.0 / 50.0);
        if (a ^ b)
          stampCurrent(0, c.pinNodes[2], 3.3 / 50.0);
      } else if (c.type == CompType::LogicNot && c.pinNodes.size() >= 2) {
        bool out = !(nodeVoltages_[c.pinNodes[0]] > 1.65);
        stampConductance(c.pinNodes[1], 0, 1.0 / 50.0);
        if (out)
          stampCurrent(0, c.pinNodes[1], 3.3 / 50.0);
      } else if (c.type == CompType::DatabaseIc && !c.pinNodes.empty()) {
        // Multi-pin database IC behavioral model: high-Z inputs +
        // supply/ground load
        double rLoad = std::max(100.0, c.value > 0.0 ? c.value : 1000.0);
        if (c.pinNodes.size() >= 2) {
          stampConductance(c.pinNodes[0], c.pinNodes.back(), 1.0 / rLoad);
          for (size_t pi = 1; pi + 1 < c.pinNodes.size(); ++pi) {
            stampConductance(c.pinNodes[pi], c.pinNodes.back(), 1e-5);
          }
        } else {
          stampConductance(c.pinNodes[0], 0, 1.0 / rLoad);
        }
      }
    }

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
      nodeVoltages_[n] = std::clamp(sol[n - 1], -500.0, 500.0);
    }
    if (iter == 2) {
      for (size_t k = 0; k < vSourceCompIds.size(); ++k) {
        int idx = unknownNodes + static_cast<int>(k);
        if (idx < static_cast<int>(sol.size()) && std::isfinite(sol[idx])) {
          // MNA sign: current flowing OUT of the voltage source into the node
          lastVSourceCurrents_[vSourceCompIds[k]] = -sol[idx];
        }
      }
    }
  }

  updateTelemetryAndScope(dt, bridge);
}

void CircuitSimulator::applyExternalNodeVoltages(
    const std::unordered_map<std::string, double> &spiceNodes, double dt,
    IBridgeBus *bridge) {
  dt = std::clamp(dt, 1e-9, 0.05);
  time_ += dt;
  int numNodes = rebuildNets();
  lastVSourceCurrents_.clear();
  nodeVoltages_.assign(static_cast<size_t>(numNodes), 0.0);

  for (int n = 1; n < numNodes; ++n) {
    std::string key1 = "n" + std::to_string(n);
    std::string key2 = "v(" + key1 + ")";
    auto it = spiceNodes.find(key2);
    if (it == spiceNodes.end())
      it = spiceNodes.find(key1);
    if (it != spiceNodes.end() && std::isfinite(it->second)) {
      nodeVoltages_[n] = std::clamp(it->second, -500.0, 500.0);
    }
  }
  updateTelemetryAndScope(dt, bridge);
}

void CircuitSimulator::updateTelemetryAndScope(double dt, IBridgeBus *bridge) {
  for (auto &c : comps_) {
    if (c.pinNodes.empty())
      continue;
    double v0 = nodeVoltages_[c.pinNodes[0]];
    double v1 = (c.pinNodes.size() >= 2) ? nodeVoltages_[c.pinNodes[1]] : 0.0;
    double dv = v0 - v1;
    c.lastVoltage = v0;
    c.powerWatts = 0.0;

    if (c.type == CompType::Resistor) {
      double iAmp = dv / std::max(1e-6, c.value);
      c.lastCurrentMa = iAmp * 1000.0;
      c.powerWatts = std::abs(dv * iAmp);
    } else if (c.type == CompType::PowerLine) {
      double r = std::max(
          0.01,
          c.value * std::max(0.1, c.param2 > 0.0 ? c.param2 * 0.0001 : 1.0));
      double iAmp = dv / r;
      c.lastCurrentMa = iAmp * 1000.0;
      c.powerWatts = iAmp * iAmp * r;
    } else if (c.type == CompType::Fuse) {
      double iAmp = c.fuseBlown ? 0.0 : (dv / 0.05);
      c.lastCurrentMa = iAmp * 1000.0;
      c.powerWatts = iAmp * iAmp * 0.05;
      double tripA = (c.value > 0.01) ? c.value : c.iMaxA;
      if (!c.fuseBlown && std::abs(iAmp) > tripA) {
        c.fuseBlown = true;
      }
    } else if (c.type == CompType::Capacitor) {
      double iAmp = (dv - c.capStateV) * c.value / dt;
      c.lastCurrentMa = iAmp * 1000.0;
      c.capStateV = dv;
      c.powerWatts = std::abs(dv * iAmp) * 0.01; // ESR loss estimate
    } else if (c.type == CompType::Inductor || c.type == CompType::Crystal) {
      double lVal =
          (c.type == CompType::Crystal) ? 10e-3 : std::max(1e-12, c.value);
      c.indStateI += (dv * dt) / lVal;
      c.lastCurrentMa = c.indStateI * 1000.0;
      c.powerWatts = c.indStateI * c.indStateI * 0.2;
    } else if (c.type == CompType::Led) {
      double iAmp = (dv > 1.7) ? ((dv - 1.8) / 25.0) : 0.0;
      c.lastCurrentMa = iAmp * 1000.0;
      c.powerWatts = std::abs(dv * iAmp);
    } else if (c.type == CompType::Diode || c.type == CompType::ZenerDiode) {
      double vf = (c.type == CompType::Diode && c.value > 0.1 && c.value < 2.5)
                      ? c.value
                      : 0.7;
      double iAmp = 0.0;
      if (dv > vf)
        iAmp = (dv - vf) / 5.0;
      else if (c.type == CompType::ZenerDiode && dv < -std::max(1.8, c.value))
        iAmp = (dv + c.value) / 10.0;
      c.lastCurrentMa = iAmp * 1000.0;
      c.powerWatts = std::abs(dv * iAmp);
    } else if (c.type == CompType::Varistor) {
      double vclamp = std::max(3.0, c.value);
      double iAmp = (std::abs(dv) > vclamp) ? ((std::abs(dv) - vclamp) / 2.0) *
                                                  (dv >= 0.0 ? 1.0 : -1.0)
                                            : 0.0;
      c.lastCurrentMa = iAmp * 1000.0;
      c.powerWatts = std::abs(dv * iAmp);
    } else if (c.type == CompType::DiodeBridge && c.pinNodes.size() >= 4) {
      auto evalD = [&](int a, int k, double &iOut, double &pOut) {
        double vd = nodeVoltages_[a] - nodeVoltages_[k];
        if (vd > 0.65) {
          double iD = (vd - 0.7) / 4.0;
          iOut = std::max(iOut, std::abs(iD));
          pOut += std::abs(vd * iD);
        }
      };
      double iMax = 0.0, pTot = 0.0;
      evalD(c.pinNodes[0], c.pinNodes[2], iMax, pTot);
      evalD(c.pinNodes[1], c.pinNodes[2], iMax, pTot);
      evalD(c.pinNodes[3], c.pinNodes[0], iMax, pTot);
      evalD(c.pinNodes[3], c.pinNodes[1], iMax, pTot);
      c.lastCurrentMa = iMax * 1000.0;
      c.powerWatts = pTot;
    } else if (c.type == CompType::Optocoupler && c.pinNodes.size() >= 4) {
      // pins: 0=LED+, 1=LED-, 2=COL, 3=EMIT (matches step() MNA stamp)
      double vLed = nodeVoltages_[c.pinNodes[0]] - nodeVoltages_[c.pinNodes[1]];
      double vCe = nodeVoltages_[c.pinNodes[2]] - nodeVoltages_[c.pinNodes[3]];
      double iLed = (vLed > 1.1) ? ((vLed - 1.2) / 30.0) : 0.0;
      double iCe = (vLed > 1.2) ? (vCe / 10.0) : 0.0;
      double pLed = (iLed > 0.0) ? std::abs(vLed * iLed) : 0.0;
      double pCe = (vLed > 1.2) ? std::abs(vCe * iCe) : 0.0;
      c.lastCurrentMa = (std::abs(iLed) + std::abs(iCe)) * 1000.0;
      c.powerWatts = pLed + pCe;
    } else if (c.type == CompType::RelaySwitch && c.pinNodes.size() >= 4) {
      double vCoil =
          nodeVoltages_[c.pinNodes[0]] - nodeVoltages_[c.pinNodes[1]];
      double vContact =
          nodeVoltages_[c.pinNodes[2]] - nodeVoltages_[c.pinNodes[3]];
      double iCoil = vCoil / 120.0;
      double iContact = c.closed ? (vContact * 20.0) : 0.0;
      c.lastCurrentMa = std::max(std::abs(iCoil), std::abs(iContact)) * 1000.0;
      c.powerWatts = std::abs(vCoil * iCoil) + std::abs(vContact * iContact);
    } else if (c.type == CompType::Transformer && c.pinNodes.size() >= 4) {
      double vPri = nodeVoltages_[c.pinNodes[0]] - nodeVoltages_[c.pinNodes[1]];
      double iPri = vPri / 10.0;
      c.lastCurrentMa = std::abs(iPri) * 1000.0;
      c.powerWatts = std::abs(vPri * iPri);
    } else if (c.type == CompType::NpnTransistor && c.pinNodes.size() >= 3) {
      double vbe = nodeVoltages_[c.pinNodes[0]] - nodeVoltages_[c.pinNodes[2]];
      double vce = nodeVoltages_[c.pinNodes[1]] - nodeVoltages_[c.pinNodes[2]];
      double iB = std::abs(vbe) / 1000.0;
      double iC = (vbe > 0.65) ? (std::abs(vce) / 5.0) : 0.0;
      c.lastCurrentMa = iC * 1000.0;
      c.powerWatts = std::abs(vbe * iB) + std::abs(vce * iC);
    } else if (c.type == CompType::PnpTransistor && c.pinNodes.size() >= 3) {
      double veb = nodeVoltages_[c.pinNodes[2]] - nodeVoltages_[c.pinNodes[0]];
      double vec = nodeVoltages_[c.pinNodes[2]] - nodeVoltages_[c.pinNodes[1]];
      double iB = std::abs(veb) / 1000.0;
      double iC = (veb > 0.65) ? (std::abs(vec) / 5.0) : 0.0;
      c.lastCurrentMa = iC * 1000.0;
      c.powerWatts = std::abs(veb * iB) + std::abs(vec * iC);
    } else if (c.type == CompType::NmosFet && c.pinNodes.size() >= 3) {
      // pins: 0=G, 1=D, 2=S (matches step() MNA stamp: Rds_on = 0.2 Ohm)
      double vgs = nodeVoltages_[c.pinNodes[0]] - nodeVoltages_[c.pinNodes[2]];
      double vds = nodeVoltages_[c.pinNodes[1]] - nodeVoltages_[c.pinNodes[2]];
      double vth = (c.value > 0.2) ? c.value : 2.0;
      double iD = (vgs > vth) ? (std::abs(vds) / 0.2) : 0.0;
      c.lastCurrentMa = iD * 1000.0;
      c.powerWatts = std::abs(vds * iD);
    } else if (c.type == CompType::PmosFet && c.pinNodes.size() >= 3) {
      double vsg = nodeVoltages_[c.pinNodes[2]] - nodeVoltages_[c.pinNodes[0]];
      double vsd = nodeVoltages_[c.pinNodes[2]] - nodeVoltages_[c.pinNodes[1]];
      double vth = (std::abs(c.value) > 0.2) ? std::abs(c.value) : 2.0;
      double iD = (vsg > vth) ? (std::abs(vsd) / 0.2) : 0.0;
      c.lastCurrentMa = iD * 1000.0;
      c.powerWatts = std::abs(vsd * iD);
    } else if (c.type == CompType::Jfet && c.pinNodes.size() >= 3) {
      double vgs = nodeVoltages_[c.pinNodes[0]] - nodeVoltages_[c.pinNodes[2]];
      double vds = nodeVoltages_[c.pinNodes[1]] - nodeVoltages_[c.pinNodes[2]];
      double vp = (c.value < -0.1) ? c.value : -2.0;
      double iD = (vgs > vp) ? (std::abs(vds) / 50.0) : 0.0;
      c.lastCurrentMa = iD * 1000.0;
      c.powerWatts = std::abs(vds * iD);
    } else if (c.type == CompType::LinearRegulator && c.pinNodes.size() >= 3) {
      double vin = nodeVoltages_[c.pinNodes[0]] - nodeVoltages_[c.pinNodes[2]];
      double vout = nodeVoltages_[c.pinNodes[1]] - nodeVoltages_[c.pinNodes[2]];
      double iOut = std::max(0.0, vout / 100.0);
      c.lastCurrentMa = iOut * 1000.0;
      c.powerWatts = std::max(0.0, (vin - vout) * iOut);
    } else if (c.type == CompType::OpAmp || c.type == CompType::Comparator ||
               c.type == CompType::Timer555) {
      if (c.pinNodes.size() >= 4) {
        double vout =
            nodeVoltages_[c.pinNodes[2]] - nodeVoltages_[c.pinNodes[3]];
        c.lastCurrentMa = (vout / 25.0) * 1000.0;
        c.powerWatts = std::abs(vout * (vout / 25.0)) * 0.2;
      }
    } else if (c.type == CompType::DcMotor) {
      double iAmp = dv / 32.0;
      c.lastCurrentMa = iAmp * 1000.0;
      c.powerWatts = std::abs(dv * iAmp);
      c.rotorAngle =
          std::fmod(c.rotorAngle + c.lastCurrentMa * dt * 0.2, 6.2831853);
    } else if (c.type == CompType::Buzzer) {
      double iAmp = dv / 32.0;
      c.lastCurrentMa = iAmp * 1000.0;
      c.powerWatts = std::abs(dv * iAmp);
      if (bridge && std::abs(c.lastCurrentMa) > 10.0) {
        bridge->writeDacSample(static_cast<uint32_t>(std::clamp(
            2048.0 + 1400.0 * std::sin(time_ * 2800.0), 0.0, 4095.0)));
      }
    } else if (c.type == CompType::McuPin || c.type == CompType::FuncGen ||
               c.type == CompType::Vcc5V || c.type == CompType::Vcc33V) {
      double iAmp = 0.0;
      auto itCur = lastVSourceCurrents_.find(c.id);
      if (itCur != lastVSourceCurrents_.end()) {
        iAmp = itCur->second;
      } else {
        // Fallback when external solver (ngspice) provides node voltages
        // without branch currents: sum current leaving this pin's net.
        int pinNode = c.pinNodes[0];
        if (pinNode > 0) {
          for (const auto &other : comps_) {
            if (other.id == c.id || other.pinNodes.size() < 2)
              continue;
            int n0 = other.pinNodes[0];
            int n1 = other.pinNodes[1];
            if (n0 != pinNode && n1 != pinNode)
              continue;
            double vDrop = nodeVoltages_[n0] - nodeVoltages_[n1];
            double dir = (n0 == pinNode) ? 1.0 : -1.0;
            if (other.type == CompType::Resistor) {
              iAmp += dir * (vDrop / std::max(1e-6, other.value));
            } else if (other.type == CompType::PowerLine) {
              double r = std::max(0.01, other.value *
                                            std::max(0.1, other.param2 > 0.0
                                                              ? other.param2 *
                                                                    0.0001
                                                              : 1.0));
              iAmp += dir * (vDrop / r);
            } else if (other.type == CompType::Fuse && !other.fuseBlown) {
              iAmp += dir * (vDrop / 0.05);
            } else if (other.type == CompType::Led && vDrop > 1.7) {
              iAmp += dir * ((vDrop - 1.8) / 25.0);
            } else if (other.type == CompType::DcMotor ||
                       other.type == CompType::Buzzer) {
              iAmp += dir * (vDrop / 32.0);
            }
          }
        }
      }
      c.lastCurrentMa = iAmp * 1000.0;
      c.powerWatts = std::abs(c.lastVoltage * iAmp);
    } else if (c.type == CompType::Potentiometer && c.pinNodes.size() >= 2) {
      // Wiper voltage already captured in nodeVoltages_
    }

    // Advance first-order RC thermal model: dTj/dt = (P - (Tj - Tamb)/RthJA)
    // / Cth
    double rth = std::max(0.5, c.rthJa);
    double cth = std::max(0.05, c.thermalCap);
    double dT =
        ((c.powerWatts - (c.junctionTempC - c.ambientTempC) / rth) / cth) * dt;
    c.junctionTempC = std::clamp(c.junctionTempC + dT, -65.0, 400.0);

    // Comprehensive database-driven SOA & safety checks
    double iAbsA = std::abs(c.lastCurrentMa) * 1e-3;
    double vAbsV = std::abs(c.lastVoltage);
    double iPeakLim = (c.iPeakMaxA > 0.0) ? c.iPeakMaxA : (c.iMaxA * 2.0);
    double vPeakLim = (c.vPeakMaxV > 0.0) ? c.vPeakMaxV : (c.vMaxV * 1.1);
    // Spec §6.1 / Phase 0: Use free-air steady-state allowed power (Tj,max - Tamb) / RthJA
    // unless a heatsink is fitted, so e.g. an unheatsinked IRFZ44N (175 C, 62 K/W -> ~2.42 W)
    // is flagged immediately at 10 W instead of waiting for a 94 W Tc=25C rating.
    double pdLim = std::max(0.05, c.pdMaxW);
    if (c.rthJa > 0.0 && c.tjMaxC > c.ambientTempC) {
      double pFreeAir = (c.tjMaxC - c.ambientTempC) / c.rthJa;
      pdLim = std::min(pdLim, std::max(0.05, pFreeAir));
    }

    c.overTempFault = (c.junctionTempC >= c.tjMaxC);
    c.overPowerFault = (c.powerWatts > pdLim);
    c.overCurrentFault = (iPeakLim > 0.0 && iAbsA > iPeakLim);
    c.overVoltageFault = (vPeakLim > 0.0 && vAbsV > vPeakLim);
    c.underVoltageFault = (c.lastVoltage < c.vMinLimitV);
    c.lastFaultMsg.clear();

    char fbuf[192];
    if (c.fuseBlown) {
      c.lastFaultMsg = "Fuse blown (over-current)";
      recordFault(c.id, c.label, "CRITICAL", c.lastFaultMsg);
    }
    if (c.type == CompType::McuPin) {
      double vddMax = c.mcuVdd + 0.3;
      double pinIMaxA = 0.025; // Default 25mA absolute pin drive check
      double tWarn = c.tThrottleWarnC;
      double tStart = c.tThrottleStartC;
      double tShut = c.tThermalShutdownC;
      for (const auto &mn : mcuNodes_) {
        if (mn.instanceId == c.mcuInstance) {
          DbMcuSpec ms = ComponentDatabase::instance().getMcuSpec(mn.mcuId);
          if (ms.found) {
            vddMax = ms.vddMaxV + 0.3;
            tWarn = ms.tThrottleWarnC;
            tStart = ms.tThrottleStartC;
            tShut = ms.tThermalShutdownC;
          }
          break;
        }
      }
      if (c.lastVoltage > vddMax) {
        c.overVoltageFault = true;
        std::snprintf(fbuf, sizeof(fbuf),
                      "MCU pin over-voltage: %.2fV > max %.2fV", c.lastVoltage,
                      vddMax);
        c.lastFaultMsg = fbuf;
        recordFault(c.id, c.label, "CRITICAL", c.lastFaultMsg);
      } else if (c.lastVoltage < -0.3) {
        c.underVoltageFault = true;
        std::snprintf(fbuf, sizeof(fbuf),
                      "MCU pin negative voltage: %.2fV < -0.30V",
                      c.lastVoltage);
        c.lastFaultMsg = fbuf;
        recordFault(c.id, c.label, "CRITICAL", c.lastFaultMsg);
      }
      if (iAbsA > pinIMaxA) {
        c.overCurrentFault = true;
        std::snprintf(fbuf, sizeof(fbuf),
                      "MCU pin over-current: %.1fmA > %.1fmA limit",
                      iAbsA * 1000.0, pinIMaxA * 1000.0);
        c.lastFaultMsg = fbuf;
        recordFault(c.id, c.label, "ERROR", c.lastFaultMsg);
      }
      c.thermalThrottleWarn = (c.junctionTempC >= tWarn);
      c.thermalThrottleActive = (c.junctionTempC >= tStart);
      c.thermalShutdownFault = (c.junctionTempC >= tShut);
      if (c.thermalShutdownFault) {
        std::snprintf(fbuf, sizeof(fbuf),
                      "MCU thermal shutdown: Tj=%.1fC >= %.1fC",
                      c.junctionTempC, tShut);
        c.lastFaultMsg = fbuf;
        recordFault(c.id, c.label, "CRITICAL", c.lastFaultMsg);
      } else if (c.thermalThrottleActive) {
        std::snprintf(fbuf, sizeof(fbuf),
                      "MCU thermal throttle active: Tj=%.1fC >= %.1fC",
                      c.junctionTempC, tStart);
        c.lastFaultMsg = fbuf;
        recordFault(c.id, c.label, "ERROR", c.lastFaultMsg);
      } else if (c.thermalThrottleWarn) {
        std::snprintf(fbuf, sizeof(fbuf),
                      "MCU thermal warning: Tj=%.1fC >= %.1fC", c.junctionTempC,
                      tWarn);
        c.lastFaultMsg = fbuf;
        recordFault(c.id, c.label, "WARN", c.lastFaultMsg);
      }
    } else {
      if (c.overTempFault) {
        std::snprintf(fbuf, sizeof(fbuf),
                      "Self-heating over max temp: Tj=%.1fC >= %.1fC",
                      c.junctionTempC, c.tjMaxC);
        c.lastFaultMsg = fbuf;
        recordFault(c.id, c.label, "CRITICAL", c.lastFaultMsg);
      }
      if (c.overPowerFault) {
        std::snprintf(fbuf, sizeof(fbuf),
                      "Power rating exceeded: %.3fW > %.3fW max", c.powerWatts,
                      pdLim);
        c.lastFaultMsg = fbuf;
        recordFault(c.id, c.label, "ERROR", c.lastFaultMsg);
      }
      if (c.overCurrentFault) {
        std::snprintf(fbuf, sizeof(fbuf),
                      "Peak current exceeded: %.3fA > %.3fA max", iAbsA,
                      iPeakLim);
        c.lastFaultMsg = fbuf;
        recordFault(c.id, c.label, "ERROR", c.lastFaultMsg);
      }
      if (c.overVoltageFault) {
        std::snprintf(fbuf, sizeof(fbuf),
                      "Peak voltage exceeded: %.2fV > %.2fV max", vAbsV,
                      vPeakLim);
        c.lastFaultMsg = fbuf;
        recordFault(c.id, c.label, "ERROR", c.lastFaultMsg);
      }
    }
  }

  ScopeSample samp;
  samp.t = time_;
  samp.nodeVoltages = nodeVoltages_;
  samp.compVoltages.reserve(comps_.size());
  samp.compCurrentsA.reserve(comps_.size());
  samp.compPowersW.reserve(comps_.size());
  for (const auto &c : comps_) {
    samp.compVoltages.emplace_back(c.id, c.lastVoltage);
    samp.compCurrentsA.emplace_back(c.id, c.lastCurrentMa * 1e-3);
    samp.compPowersW.emplace_back(c.id, c.powerWatts);
  }
  if (scope_.size() >= 2000)
    scope_.erase(scope_.begin());
  scope_.push_back(std::move(samp));
}

double CircuitSimulator::nodeVoltage(int nodeId) const {
  if (nodeId >= 0 && static_cast<size_t>(nodeId) < nodeVoltages_.size()) {
    return nodeVoltages_[nodeId];
  }
  return 0.0;
}

std::vector<std::string> CircuitSimulator::presetNames() {
  return {"1. MCU GPIO0 Blink -> 220 Ohm -> LED -> GND",
          "2. RC Low-Pass Filter & Oscilloscope Step Response",
          "3. Pushbutton Switch + Pull-Down + LED + Buzzer",
          "4. Potentiometer Voltage Divider + Analog Readout",
          "5. NPN Transistor DC Motor Driver Stage",
          "6. Logic Gate Playground (AND / OR / XOR / NOT)",
          "7. RLC Series Resonant / LC Filter Circuit"};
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
    attachDatabaseMetadata(npn, "2N2222");
  } else if (presetIndex == 5) {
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
  } else {
    int gen = addComponent(CompType::FuncGen, "5 Hz Sine", 70, 120, 5.0);
    int res = addComponent(CompType::Resistor, "R1", 210, 120, 47.0);
    int ind = addComponent(CompType::Inductor, "L1", 350, 120, 10e-3);
    int cap = addComponent(CompType::Capacitor, "C1", 490, 160, 100e-6);
    int gnd = addComponent(CompType::Ground, "GND", 490, 270, 0);
    connectPins(gen, 0, res, 0);
    connectPins(res, 1, ind, 0);
    connectPins(ind, 1, cap, 0);
    connectPins(cap, 1, gnd, 0);
  }
  step(0.016, 0xFFu, 2048, nullptr);
}

std::string CircuitSimulator::toJson() const {
  std::ostringstream ss;
  ss << "{\n  \"components\": [\n";
  for (size_t i = 0; i < comps_.size(); ++i) {
    const auto &c = comps_[i];
    ss << "    {\"id\":" << c.id << ",\"type\":" << static_cast<int>(c.type)
       << ",\"label\":\"" << c.label << "\",\"x\":" << c.x << ",\"y\":" << c.y
       << ",\"value\":" << c.value << ",\"mcuPin\":" << c.mcuPinIndex
       << ",\"mcuInst\":" << c.mcuInstance;
    if (!c.dbPartKey.empty()) {
      ss << ",\"dbKey\":\"" << c.dbPartKey << "\"";
    }
    ss << "}";
    if (i + 1 < comps_.size())
      ss << ",";
    ss << "\n";
  }
  ss << "  ],\n  \"mcus\": [\n";
  for (size_t i = 0; i < mcuNodes_.size(); ++i) {
    const auto &m = mcuNodes_[i];
    ss << "    {\"inst\":" << m.instanceId << ",\"mcuId\":\"" << m.mcuId
       << "\",\"label\":\"" << m.label << "\",\"vdd\":" << m.railVoltage
       << ",\"x\":" << m.x << ",\"y\":" << m.y << "}";
    if (i + 1 < mcuNodes_.size())
      ss << ",";
    ss << "\n";
  }
  ss << "  ],\n  \"wires\": [\n";
  for (size_t i = 0; i < wires_.size(); ++i) {
    const auto &w = wires_[i];
    ss << "    {\"a\":" << w.fromCompId << ",\"pa\":" << w.fromPin
       << ",\"b\":" << w.toCompId << ",\"pb\":" << w.toPin << "}";
    if (i + 1 < wires_.size())
      ss << ",";
    ss << "\n";
  }
  ss << "  ]\n}\n";
  return ss.str();
}

bool CircuitSimulator::fromJson(const std::string &json) {
  auto extractInt = [](const std::string &obj, const char *key,
                       int defVal) -> int {
    std::string pat = std::string("\"") + key + "\":";
    size_t p = obj.find(pat);
    if (p == std::string::npos)
      return defVal;
    return std::atoi(obj.c_str() + p + pat.size());
  };
  auto extractDouble = [](const std::string &obj, const char *key,
                          double defVal) -> double {
    std::string pat = std::string("\"") + key + "\":";
    size_t p = obj.find(pat);
    if (p == std::string::npos)
      return defVal;
    return std::atof(obj.c_str() + p + pat.size());
  };
  auto extractStr = [](const std::string &obj, const char *key) -> std::string {
    std::string pat = std::string("\"") + key + "\":\"";
    size_t p = obj.find(pat);
    if (p == std::string::npos)
      return "";
    p += pat.size();
    size_t q = obj.find('"', p);
    return (q == std::string::npos) ? "" : obj.substr(p, q - p);
  };

  size_t cArr = json.find("\"components\"");
  size_t wArr = json.find("\"wires\"");
  if (cArr == std::string::npos || wArr == std::string::npos)
    return false;

  std::vector<CircuitComp> loadedComps;
  std::vector<CircuitWire> loadedWires;
  int maxId = 0;

  std::string cSec = json.substr(cArr, wArr - cArr);
  size_t pos = 0;
  while ((pos = cSec.find('{', pos)) != std::string::npos) {
    size_t end = cSec.find('}', pos);
    if (end == std::string::npos)
      break;
    std::string obj = cSec.substr(pos, end - pos + 1);
    CircuitComp c;
    c.id = extractInt(obj, "id", 0);
    c.type = static_cast<CompType>(extractInt(obj, "type", 0));
    c.label = extractStr(obj, "label");
    c.x = extractInt(obj, "x", 100);
    c.y = extractInt(obj, "y", 100);
    c.value = extractDouble(obj, "value", 1000.0);
    c.mcuPinIndex = extractInt(obj, "mcuPin", 0);
    c.mcuInstance = extractInt(obj, "mcuInst", 0);
    c.dbPartKey = extractStr(obj, "dbKey");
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
    if (end == std::string::npos)
      break;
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

  if (loadedComps.empty())
    return false;
  clear();
  comps_ = std::move(loadedComps);
  wires_ = std::move(loadedWires);
  nextId_ = maxId + 1;
  for (auto &c : comps_) {
    if (!c.dbPartKey.empty())
      attachDatabaseMetadata(c.id, c.dbPartKey);
  }
  step(0.016, 0xFFu, 2048, nullptr);
  return true;
}

} // namespace bopcore
