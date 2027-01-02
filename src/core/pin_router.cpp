#include "pin_router.h"
#include "../circuit/circuit_importer.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <set>
#include <sstream>
#include <unordered_map>

namespace bopcore {

namespace {

std::string toLowerR(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return s;
}

std::string describeComponentChain(const CircuitSimulator &sim, int mcuCompId) {
  std::set<int> visited;
  std::vector<int> q = {mcuCompId};
  visited.insert(mcuCompId);
  std::vector<std::string> parts;

  while (!q.empty()) {
    int cur = q.back();
    q.pop_back();
    for (const auto &w : sim.wires()) {
      int other = 0;
      if (w.fromCompId == cur)
        other = w.toCompId;
      else if (w.toCompId == cur)
        other = w.fromCompId;
      if (other > 0 && !visited.count(other)) {
        visited.insert(other);
        q.push_back(other);
        for (const auto &c : sim.components()) {
          if (c.id == other) {
            parts.push_back(c.label.empty()
                                ? CircuitSimulator::compTypeName(c.type)
                                : c.label);
            break;
          }
        }
      }
    }
  }
  if (parts.empty())
    return "Unwired";
  std::ostringstream ss;
  for (size_t i = 0; i < parts.size(); ++i) {
    if (i > 0)
      ss << " -> ";
    ss << parts[i];
  }
  return ss.str();
}

} // namespace

int PinRouter::resolvePinToken(const std::string &token,
                               const McuDatasheet &ds) {
  const PinSpec *p = ds.findPinByName(token);
  if (p && p->gpioIndex >= 0)
    return p->gpioIndex;

  std::string low = toLowerR(token);
  // Trim whitespace and quotes
  size_t a = low.find_first_not_of(" \t\r\n\"'");
  if (a == std::string::npos)
    return -1;
  size_t b = low.find_last_not_of(" \t\r\n\"'");
  low = low.substr(a, b - a + 1);
  if (low.rfind("gpio_num_", 0) == 0)
    low = low.substr(9);
  else if (low.rfind("gpio_pin_", 0) == 0)
    low = low.substr(9);
  if (low == "led_builtin" || low == "builtin_led") {
    const PinSpec *lb = ds.findPinByName("LED_BUILTIN");
    if (lb && lb->gpioIndex >= 0)
      return lb->gpioIndex;
    std::string mid = toLowerR(ds.mcuId);
    if (mid.find("rp2040") != std::string::npos ||
        mid.find("pico") != std::string::npos)
      return 25;
    if (mid.find("esp32") != std::string::npos)
      return 2;
    return 13;
  }
  if (low.rfind("p0.", 0) == 0)
    return std::atoi(low.c_str() + 3);
  if (low.size() >= 4 && low[0] == 'p' &&
      std::isdigit(static_cast<unsigned char>(low[1])) && low[2] == '.') {
    return (low[1] - '0') * 8 + std::atoi(low.c_str() + 3);
  }
  if (low.rfind("gpio", 0) == 0)
    return std::atoi(low.c_str() + 4);
  if (low.rfind("gp", 0) == 0)
    return std::atoi(low.c_str() + 2);
  if (low.rfind("d", 0) == 0 && low.size() > 1 &&
      std::isdigit(static_cast<unsigned char>(low[1]))) {
    return std::atoi(low.c_str() + 1);
  }
  for (size_t i = 0; i < low.size(); ++i) {
    if (std::isdigit(static_cast<unsigned char>(low[i])))
      return std::atoi(low.c_str() + i);
  }
  return -1;
}

namespace {

struct DetectedPinRef {
  int pinIndex = -1;
  int lineNumber = 0;
  bool wantsAdc = false;
  bool wantsPwm = false;
  bool wantsDac = false;
};

struct DetectedBusRef {
  PinCapability cap = PIN_CAP_NONE;
  const char *name = "";
  int lineNumber = 0;
};

void scanCodePinRefs(const std::string &code, const McuDatasheet &ds,
                     std::vector<DetectedPinRef> &outPins,
                     std::vector<DetectedBusRef> &outBuses) {
  std::set<int> seenPins;
  auto pushPin = [&](int pinIdx, int lineNum, bool wantsAdc, bool wantsPwm,
                     bool wantsDac) {
    if (pinIdx < 0 || seenPins.count(pinIdx))
      return;
    seenPins.insert(pinIdx);
    outPins.push_back({pinIdx, lineNum, wantsAdc, wantsPwm, wantsDac});
  };

  std::istringstream ss(code);
  std::string line;
  int lineNum = 0;
  bool checkedI2c = false;
  bool checkedSpi = false;
  std::unordered_map<std::string, int> varPins;
  auto resolveWithVars = [&](const std::string &rawTok) -> int {
    std::string tok = toLowerR(rawTok);
    size_t a = tok.find_first_not_of(" \t\r\n\"'");
    if (a == std::string::npos)
      return -1;
    size_t b = tok.find_last_not_of(" \t\r\n\"'");
    tok = tok.substr(a, b - a + 1);
    auto it = varPins.find(tok);
    if (it != varPins.end())
      return it->second;
    return PinRouter::resolvePinToken(tok, ds);
  };
  while (std::getline(ss, line)) {
    lineNum++;
    std::string low = toLowerR(line);
    std::string trimmed = low;
    size_t firstNonWs = trimmed.find_first_not_of(" \t\r");
    if (firstNonWs == std::string::npos)
      continue;
    trimmed = trimmed.substr(firstNonWs);
    // Track #define LED_PIN 7 before skipping preprocessor lines
    if (trimmed.rfind("#define ", 0) == 0) {
      std::istringstream dsStream(trimmed.substr(8));
      std::string name, val;
      if (dsStream >> name >> val) {
        int idx = resolveWithVars(val);
        if (idx >= 0)
          varPins[name] = idx;
      }
      continue;
    }
    if (trimmed.rfind("//", 0) == 0 || trimmed.rfind("#", 0) == 0 ||
        trimmed.rfind(";", 0) == 0) {
      continue;
    }

    // Track variable-to-pin bindings:
    //   pin = Pin(7, Pin.OUT)
    //   const int ledPin = 7;
    //   let mut led = pins.gpio7.into_push_pull_output();
    //   let led = Output::new(p.PA5, Level::Low);
    {
      size_t eq = trimmed.find('=');
      if (eq != std::string::npos && eq + 1 < trimmed.size() &&
          trimmed[eq + 1] != '=' && (eq == 0 || trimmed[eq - 1] != '!')) {
        std::string lhs = trimmed.substr(0, eq);
        size_t lb = lhs.find_last_not_of(" \t;");
        if (lb != std::string::npos)
          lhs = lhs.substr(0, lb + 1);
        for (const char *pfx : {"let mut ", "let ", "const int ",
                                "const uint8_t ", "uint8_t ", "int ",
                                "const "}) {
          if (lhs.rfind(pfx, 0) == 0) {
            lhs = lhs.substr(std::strlen(pfx));
            break;
          }
        }
        std::string rhs = trimmed.substr(eq + 1);
        size_t pc = rhs.find("pin(");
        if (pc != std::string::npos) {
          size_t start = pc + 4;
          size_t end = rhs.find_first_of(",)", start);
          if (end != std::string::npos) {
            int idx = resolveWithVars(rhs.substr(start, end - start));
            if (idx >= 0)
              varPins[lhs] = idx;
          }
        } else if (rhs.find("into_push_pull_output") != std::string::npos ||
                   rhs.find("into_output") != std::string::npos ||
                   rhs.find("output::new(") != std::string::npos ||
                   rhs.find("pindriver::output(") != std::string::npos) {
          std::string tok = rhs;
          size_t lp = rhs.find('(');
          if (lp != std::string::npos &&
              (rhs.find("output::new(") != std::string::npos ||
               rhs.find("pindriver::output(") != std::string::npos)) {
            size_t end = rhs.find_first_of(",)", lp + 1);
            if (end != std::string::npos)
              tok = rhs.substr(lp + 1, end - lp - 1);
          }
          size_t dot = tok.rfind('.');
          if (dot != std::string::npos)
            tok = tok.substr(dot + 1);
          int idx = resolveWithVars(tok);
          if (idx >= 0)
            varPins[lhs] = idx;
        } else {
          size_t semi = rhs.find(';');
          if (semi != std::string::npos)
            rhs = rhs.substr(0, semi);
          size_t ra = rhs.find_first_not_of(" \t");
          size_t rb = rhs.find_last_not_of(" \t");
          if (ra != std::string::npos && rb != std::string::npos) {
            std::string val = rhs.substr(ra, rb - ra + 1);
            if (!val.empty() &&
                std::isdigit(static_cast<unsigned char>(val[0]))) {
              int v = std::atoi(val.c_str());
              if (v >= 0 && v <= 63)
                varPins[lhs] = v;
            }
          }
        }
      }
    }

    // Match standard language GPIO/peripheral calls:
    // C/Arduino/ESP-IDF/Pico: digitalWrite, digitalRead, pinMode, gpio_write,
    //                         gpio_set_level, gpio_put
    // MicroPython: Pin(...)
    // Rust: gpio_write, set_high, set_low
    // Spin2: pinh, pinl, pint, pinw
    for (const char *fn : {"digitalwrite(", "digitalread(", "digitaltoggle(",
                           "pinmode(", "gpio_write(", "gpio_set_level(",
                           "gpio_put(", "pin(", "pinh(", "pinl(", "pint(",
                           "pinw("}) {
      size_t fp = low.find(fn);
      if (fp != std::string::npos) {
        size_t start = fp + std::strlen(fn);
        size_t comma = low.find_first_of(",)", start);
        if (comma != std::string::npos) {
          int idx = resolveWithVars(low.substr(start, comma - start));
          if (idx >= 0)
            pushPin(idx, lineNum, false, false, false);
        }
      }
    }
    // Match 8051/AVR SFR port writes (P0 = ..., P1 = ..., P2 = ..., P3 = ...)
    if (trimmed.size() >= 3 && trimmed[0] == 'p' &&
        (trimmed[1] >= '0' && trimmed[1] <= '3') &&
        (trimmed[2] == ' ' || trimmed[2] == '=')) {
      int portBase = (trimmed[1] - '0') * 8;
      pushPin(portBase, lineNum, false, false, false);
    }
    // Match "analogWrite(16, ...)" / "pwm(16, ...)" / "ledcWrite(16, ...)" /
    // "pwm_set_duty(16, ...)"
    for (const char *fn :
         {"analogwrite(", "pwm(", "ledcwrite(", "pwm_set_duty("}) {
      size_t fp = low.find(fn);
      if (fp != std::string::npos) {
        size_t start = fp + std::strlen(fn);
        size_t comma = low.find_first_of(",)", start);
        if (comma != std::string::npos) {
          int idx =
              PinRouter::resolvePinToken(low.substr(start, comma - start), ds);
          if (idx >= 0)
            pushPin(idx, lineNum, false, true, false);
        }
      }
    }
    // Match "writeDAC(15, ...)"
    {
      size_t dp = low.find("writedac(");
      if (dp != std::string::npos) {
        int dacPin = 15;
        for (const auto &p : ds.pins) {
          if (p.hasCap(PIN_CAP_DAC) && p.gpioIndex >= 0) {
            dacPin = p.gpioIndex;
            break;
          }
        }
        pushPin(dacPin, lineNum, false, false, true);
      }
    }
    // Match "analogRead(A0)"
    size_t ap = low.find("analogread(");
    if (ap != std::string::npos) {
      size_t start = ap + 11;
      size_t end = low.find(')', start);
      if (end != std::string::npos) {
        int idx =
            PinRouter::resolvePinToken(low.substr(start, end - start), ds);
        if (idx >= 0)
          pushPin(idx, lineNum, true, false, false);
      }
    }
    // Match I2C / SPI bus usage
    if (!checkedI2c && (low.find("wire.") != std::string::npos ||
                        low.find("i2c.") != std::string::npos ||
                        low.find("i2c_write") != std::string::npos ||
                        low.find("hal_i2c") != std::string::npos)) {
      checkedI2c = true;
      outBuses.push_back({PIN_CAP_I2C, "I2C", lineNum});
    }
    if (!checkedSpi && (low.find("spi.") != std::string::npos ||
                        low.find("spi_write") != std::string::npos ||
                        low.find("hal_spi") != std::string::npos)) {
      checkedSpi = true;
      outBuses.push_back({PIN_CAP_SPI, "SPI", lineNum});
    }
  }
}

} // namespace

std::vector<std::string>
PinRouter::autoAddMissingPins(const std::string &code, const McuDatasheet &ds,
                              CircuitSimulator &sim,
                              const std::vector<PinBinding> &bindings) {
  std::vector<std::string> added;
  if (ds.mcuId.empty())
    return added;

  std::vector<DetectedPinRef> pinRefs;
  std::vector<DetectedBusRef> busRefs;
  scanCodePinRefs(code, ds, pinRefs, busRefs);

  auto isPinPresent = [&](int pinIdx, const std::string &pinName) -> bool {
    for (const auto &c : sim.components()) {
      if (c.type == CompType::McuPin && c.mcuPinIndex == pinIdx) {
        return true;
      }
    }
    for (const auto &b : bindings) {
      if (b.gpioIndex == pinIdx || toLowerR(b.mcuPin) == toLowerR(pinName)) {
        return true;
      }
    }
    return false;
  };

  int existingPinCount = 0;
  for (const auto &c : sim.components()) {
    if (c.type == CompType::McuPin)
      existingPinCount++;
  }
  double vdd = (ds.vrefMv > 500) ? (ds.vrefMv / 1000.0) : 3.3;

  auto addPinComp = [&](int pinIdx, const std::string &lbl) {
    int x = 40;
    int y = 80 + (existingPinCount % 8) * 55;
    sim.addComponent(CompType::McuPin, lbl, x, y, 0.0, pinIdx, 0);
    sim.componentsMut().back().mcuVdd = vdd;
    existingPinCount++;
    added.push_back(lbl);
  };

  for (const auto &pr : pinRefs) {
    const PinSpec *spec = ds.findPinByGpioIndex(pr.pinIndex);
    if (!spec)
      continue;
    if (!isPinPresent(pr.pinIndex, spec->name)) {
      addPinComp(pr.pinIndex, spec->name);
    }
  }

  for (const auto &br : busRefs) {
    bool anyInCircuit = false;
    for (const auto &c : sim.components()) {
      if (c.type == CompType::McuPin) {
        const PinSpec *ps = ds.findPinByGpioIndex(c.mcuPinIndex);
        if (ps && ps->hasCap(br.cap)) {
          anyInCircuit = true;
          break;
        }
      }
    }
    if (!anyInCircuit) {
      for (const auto &p : ds.pins) {
        if (p.hasCap(br.cap) && p.gpioIndex >= 0) {
          if (!isPinPresent(p.gpioIndex, p.name)) {
            addPinComp(p.gpioIndex, p.name);
          }
          break;
        }
      }
    }
  }

  if (!added.empty()) {
    sim.syncNets();
  }
  return added;
}

std::vector<PinUsageReport>
PinRouter::analyzeCodePinUsage(const std::string &code, const McuDatasheet &ds,
                               const CircuitSimulator &sim,
                               const std::vector<PinBinding> &bindings) {
  std::vector<PinUsageReport> reports;
  std::vector<DetectedPinRef> pinRefs;
  std::vector<DetectedBusRef> busRefs;
  scanCodePinRefs(code, ds, pinRefs, busRefs);

  for (const auto &pr : pinRefs) {
    PinUsageReport r;
    r.pinIndex = pr.pinIndex;
    r.lineNumber = pr.lineNumber;
    const PinSpec *spec = ds.findPinByGpioIndex(pr.pinIndex);
    r.pinName = spec ? spec->name : ("GPIO" + std::to_string(pr.pinIndex));

    if (!spec) {
      r.errors.push_back("Pin index " + std::to_string(pr.pinIndex) +
                         " is not mapped on " + ds.name);
    } else {
      if (pr.wantsAdc && !spec->hasCap(PIN_CAP_ADC)) {
        r.errors.push_back(spec->name + " does not have ADC capability on " +
                           ds.name);
      }
      if (pr.wantsPwm && !spec->hasCap(PIN_CAP_PWM)) {
        r.warnings.push_back(spec->name +
                             " does not have hardware PWM capability on " +
                             ds.name + " (using software/timer fallback)");
      }
      if (pr.wantsDac && !spec->hasCap(PIN_CAP_DAC)) {
        r.warnings.push_back(spec->name +
                             " does not have hardware DAC capability on " +
                             ds.name);
      }
    }

    // Locate connected circuit components
    for (const auto &c : sim.components()) {
      if (c.type == CompType::McuPin && c.mcuPinIndex == pr.pinIndex) {
        r.presentInCircuit = true;
        r.connectedTarget = describeComponentChain(sim, c.id);
        break;
      }
    }
    if (!r.presentInCircuit) {
      for (const auto &b : bindings) {
        if (b.gpioIndex == pr.pinIndex ||
            toLowerR(b.mcuPin) == toLowerR(r.pinName)) {
          r.presentInCircuit = true;
          r.connectedTarget = b.targetDesc.empty() ? b.netName : b.targetDesc;
          break;
        }
      }
    }
    if (!r.presentInCircuit) {
      r.connectedTarget = "NOT IN CIRCUIT";
      r.errors.push_back(
          "Pin " + r.pinName + " (GPIO" + std::to_string(pr.pinIndex) +
          ") is referenced in code but is NOT added to the active circuit. "
          "Add " +
          r.pinName +
          " in Circuit Studio (Ctrl+Shift+C) or import a circuit containing "
          "it.");
    }
    reports.push_back(std::move(r));
  }

  for (const auto &br : busRefs) {
    bool anyInCircuit = false;
    for (const auto &c : sim.components()) {
      if (c.type == CompType::McuPin) {
        const PinSpec *ps = ds.findPinByGpioIndex(c.mcuPinIndex);
        if (ps && ps->hasCap(br.cap)) {
          anyInCircuit = true;
          break;
        }
      }
    }
    if (!anyInCircuit) {
      PinUsageReport r;
      r.pinIndex = -1;
      r.lineNumber = br.lineNumber;
      r.presentInCircuit = false;
      r.pinName = br.name;
      r.connectedTarget = "NOT IN CIRCUIT";
      r.errors.push_back(std::string(br.name) +
                         " peripheral is used in code (line " +
                         std::to_string(br.lineNumber) + ") but no " + br.name +
                         "-capable MCU pin is added in the active circuit.");
      reports.push_back(std::move(r));
    }
  }

  return reports;
}

std::string
PinRouter::formatAnalysisSummary(const std::vector<PinUsageReport> &reports) {
  if (reports.empty())
    return "";
  std::ostringstream ss;
  for (const auto &r : reports) {
    ss << "[PinRouter] " << r.pinName;
    if (r.pinIndex >= 0)
      ss << " (GPIO" << r.pinIndex << ")";
    ss << " -> " << r.connectedTarget << "\r\n";
    for (const auto &e : r.errors) {
      ss << "  [Error] " << e << "\r\n";
    }
    for (const auto &w : r.warnings) {
      ss << "  [Warning] " << w << "\r\n";
    }
  }
  return ss.str();
}

void PinRouter::syncStep(IMcuEngine *engine, const McuDatasheet &ds,
                         CircuitSimulator &sim, NgspiceBackend *ngspice,
                         BridgeManager *bridge, double dtSeconds,
                         const std::vector<PinBinding> &bindings) {
  syncStepMulti({engine}, {ds}, sim, ngspice, bridge, dtSeconds, bindings);
}

void PinRouter::syncStepMulti(const std::vector<IMcuEngine *> &engines,
                              const std::vector<McuDatasheet> &datasheets,
                              CircuitSimulator &sim, NgspiceBackend *ngspice,
                              BridgeManager *bridge, double dtSeconds,
                              const std::vector<PinBinding> &bindings) {
  if (engines.empty() || datasheets.empty())
    return;

  std::vector<McuSimState> mcuStates(engines.size());
  for (size_t i = 0; i < engines.size(); ++i) {
    IMcuEngine *eng = engines[i];
    const McuDatasheet &ds =
        (i < datasheets.size()) ? datasheets[i] : datasheets[0];
    McuSimState &ms = mcuStates[i];
    ms.gpioOutMask = eng ? eng->readGpioOutputMask() : 0ULL;
    ms.gpioDirMask = eng ? eng->readGpioDirMask() : 0xFFFFFFFFULL;
    ms.dac12Bit = eng ? eng->readDac12Bit() : 2048u;
    if (i == 0 && bridge) {
      uint32_t bDac = bridge->readBridgeReg(0x30);
      if (bDac != 0)
        ms.dac12Bit = bDac;
    }
    double vHigh = static_cast<double>(ds.vrefMv) / 1000.0;
    if (i < sim.mcuNodes().size() && sim.mcuNodes()[i].railVoltage > 0.5) {
      vHigh = sim.mcuNodes()[i].railVoltage;
    } else if (vHigh < 1.2) {
      vHigh = 3.3;
    }
    ms.vHigh = vHigh;
  }

  // 1. Step ngspice if available & netlist active (single-MCU or primary
  // netlist)
  bool solvedByNgspice = false;
  bool hasReactive = false;
  for (const auto &c : sim.components()) {
    if (c.type == CompType::Capacitor || c.type == CompType::Inductor ||
        c.type == CompType::FuncGen) {
      hasReactive = true;
      break;
    }
  }

  bool hasLoadElement = false;
  for (const auto &c : sim.components()) {
    if (c.type != CompType::Ground && c.type != CompType::McuPin &&
        c.type != CompType::Vcc5V && c.type != CompType::Vcc33V) {
      hasLoadElement = true;
      break;
    }
  }

  if (ngspice && ngspice->isAvailable() && engines.size() <= 1 &&
      hasLoadElement && !sim.wires().empty()) {
    sim.syncNets();
    std::string spice = CircuitImporter::exportSpiceNetlist(sim, bindings);
    if (ngspice->ensureNetlistLoaded(spice)) {
      const McuSimState &ms = mcuStates[0];
      const McuDatasheet &ds = datasheets[0];
      for (const auto &c : sim.components()) {
        if (c.type == CompType::McuPin) {
          int pIdx = c.mcuPinIndex & 63;
          double v = ((ms.gpioOutMask >> pIdx) & 1ULL) ? ms.vHigh : 0.0;
          if (pIdx == 15 && ds.dacResolutionBits > 0) {
            v = ms.vHigh * (static_cast<double>(ms.dac12Bit & 0xFFFu) / 4095.0);
          }
          std::string srcName = "VMCU_" + std::to_string(c.mcuPinIndex);
          for (const auto &b : bindings) {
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

  // 2. Step MNA / behavioral circuit solver for reactive / multi-MCU / fallback
  // circuits
  if (!solvedByNgspice) {
    sim.step(dtSeconds, mcuStates, bridge);
  }

  // 3. Feed solved circuit node voltages back into each MCU's input pins & ADC
  // channels
  std::vector<uint64_t> extHighMasks(engines.size(), 0ULL);
  std::vector<uint64_t> drivenMasks(engines.size(), 0ULL);

  for (const auto &c : sim.components()) {
    if (c.type != CompType::McuPin || c.pinNodes.empty())
      continue;
    size_t inst = (c.mcuInstance >= 0 &&
                   static_cast<size_t>(c.mcuInstance) < engines.size())
                      ? static_cast<size_t>(c.mcuInstance)
                      : 0;
    IMcuEngine *eng = engines[inst];
    if (!eng)
      continue;
    const McuDatasheet &ds =
        (inst < datasheets.size()) ? datasheets[inst] : datasheets[0];
    int pIdx = c.mcuPinIndex;
    if (pIdx < 0 || pIdx >= 64)
      continue;

    bool isOutput = ((mcuStates[inst].gpioDirMask >> pIdx) & 1ULL) != 0;
    double nodeV = sim.nodeVoltage(c.pinNodes[0]);
    double vih = (c.mcuVdd > 0.5) ? (c.mcuVdd * 0.55)
                                  : (static_cast<double>(ds.vihMinMv) / 1000.0);

    if (!isOutput) {
      drivenMasks[inst] |= (1ULL << pIdx);
      if (nodeV >= vih)
        extHighMasks[inst] |= (1ULL << pIdx);
    }

    const PinSpec *spec = ds.findPinByGpioIndex(pIdx);
    if (spec && spec->hasCap(PIN_CAP_ADC) && spec->adcChannel >= 0) {
      uint32_t mv = static_cast<uint32_t>(
          std::clamp(nodeV * 1000.0, 0.0, static_cast<double>(ds.vrefMv)));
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
