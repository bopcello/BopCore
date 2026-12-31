#include "../src/circuit/circuit_sim.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char *name, const char *detail = "") {
  if (cond) {
    ++g_passed;
    std::printf("[PASS] %s\n", name);
  } else {
    ++g_failed;
    if (detail && detail[0])
      std::printf("[FAIL] %s -- %s\n", name, detail);
    else
      std::printf("[FAIL] %s\n", name);
  }
}

const bopcore::CircuitComp *findComp(const bopcore::CircuitSimulator &sim,
                                     int id) {
  for (const auto &c : sim.components()) {
    if (c.id == id)
      return &c;
  }
  return nullptr;
}

bool hasFault(const bopcore::CircuitSimulator &sim, int compId,
              const char *substr, const char *severity = nullptr) {
  for (const auto &f : sim.faults()) {
    if (f.compId != compId)
      continue;
    if (f.message.find(substr) == std::string::npos)
      continue;
    if (severity && f.severity != severity)
      continue;
    return true;
  }
  return false;
}

bool hasAnyFaultForComp(const bopcore::CircuitSimulator &sim, int compId) {
  for (const auto &f : sim.faults()) {
    if (f.compId == compId)
      return true;
  }
  return false;
}

void stepMany(bopcore::CircuitSimulator &sim, int steps, double dt) {
  for (int i = 0; i < steps; ++i) {
    sim.step(dt, 0u, 0u, nullptr);
  }
}

// 1. Verify RC thermal ODE formula, ambient temp, and reset
void testThermalOdeAndReset() {
  bopcore::CircuitSimulator sim;
  sim.setAmbientTemp(25.0);
  int gnd = sim.addComponent(bopcore::CompType::Ground, "GND", 0, 0, 0.0);
  int vcc = sim.addComponent(bopcore::CompType::Vcc5V, "5V", 0, 0, 5.0);
  int r = sim.addComponent(bopcore::CompType::Resistor, "R_ODE", 0, 0, 10.0);
  sim.connectPins(vcc, 0, r, 0);
  sim.connectPins(r, 1, gnd, 0);

  // One step: P = 5^2 / 10 = 2.5 W, dT = ((P - 0) / Cth) * dt = (2.5 / 0.5) * 0.05 = 0.25 C
  const double dt = 0.05;
  sim.step(dt, 0u, 0u, nullptr);
  const auto *rc = findComp(sim, r);
  check(rc && std::abs(rc->powerWatts - 2.5) < 0.01,
        "Thermal ODE: resistor power is 2.5 W (5V / 10 Ohm)");
  double expectedTj = 25.0 + (2.5 / rc->thermalCap) * dt;
  check(rc && std::abs(rc->junctionTempC - expectedTj) < 0.02,
        "Thermal ODE: single-step Tj matches dTj/dt = (P - (Tj-Tamb)/Rth)/Cth");

  // Run to self-heating fault
  stepMany(sim, 1200, 0.05);
  rc = findComp(sim, r);
  check(rc && rc->overTempFault && rc->junctionTempC >= rc->tjMaxC,
        "Thermal ODE: sustained 2.5 W heats resistor past TjMax");
  check(hasFault(sim, r, "Power rating", "ERROR"),
        "Thermal ODE: emits ERROR 'Power rating exceeded'");
  check(hasFault(sim, r, "Self-heating", "CRITICAL"),
        "Thermal ODE: emits CRITICAL 'Self-heating over max temp'");

  // Reset check
  sim.resetThermalAndFaults();
  rc = findComp(sim, r);
  check(rc && std::abs(rc->junctionTempC - 25.0) < 1e-6 &&
            rc->powerWatts == 0.0 && !rc->overTempFault &&
            !rc->overPowerFault && sim.faults().empty(),
        "resetThermalAndFaults clears faults and restores ambient Tj");
}

// 2. Resistor: safe vs overloaded
void testResistor() {
  bopcore::CircuitSimulator sim;
  int gnd = sim.addComponent(bopcore::CompType::Ground, "GND", 0, 0, 0.0);
  int vcc = sim.addComponent(bopcore::CompType::Vcc5V, "5V", 0, 0, 5.0);
  int rSafe = sim.addComponent(bopcore::CompType::Resistor, "R_SAFE", 0, 0, 1000.0);
  int rBurn = sim.addComponent(bopcore::CompType::Resistor, "R_BURN", 0, 0, 10.0);
  sim.connectPins(vcc, 0, rSafe, 0);
  sim.connectPins(rSafe, 1, gnd, 0);
  sim.connectPins(vcc, 0, rBurn, 0);
  sim.connectPins(rBurn, 1, gnd, 0);

  stepMany(sim, 1200, 0.05);

  const auto *safe = findComp(sim, rSafe);
  const auto *burn = findComp(sim, rBurn);
  check(safe && !safe->overPowerFault && !safe->overTempFault &&
            !hasAnyFaultForComp(sim, rSafe),
        "Resistor 1kOhm @ 5V stays safe with zero faults");
  check(burn && burn->overPowerFault && burn->overTempFault &&
            hasFault(sim, rBurn, "Self-heating", "CRITICAL"),
        "Resistor 10Ohm @ 5V blows due to self-heating");
}

// 3. Diode (forward overloaded vs reverse safe) & Zener breakdown
void testDiodeAndZener() {
  bopcore::CircuitSimulator sim;
  int gnd = sim.addComponent(bopcore::CompType::Ground, "GND", 0, 0, 0.0);
  int vcc = sim.addComponent(bopcore::CompType::Vcc5V, "5V", 0, 0, 5.0);
  int dFwd = sim.addComponent(bopcore::CompType::Diode, "D_FWD", 0, 0, 0.7);
  int dRev = sim.addComponent(bopcore::CompType::Diode, "D_REV", 0, 0, 0.7);
  int dZener = sim.addComponent(bopcore::CompType::ZenerDiode, "DZ_3V3", 0, 0, 3.3);
  sim.connectPins(vcc, 0, dFwd, 0);
  sim.connectPins(dFwd, 1, gnd, 0);
  sim.connectPins(gnd, 0, dRev, 0);
  sim.connectPins(dRev, 1, vcc, 0);
  // Reverse-bias 3.3V Zener across 5V (anode=GND, cathode=5V -> dv = -5V)
  sim.connectPins(gnd, 0, dZener, 0);
  sim.connectPins(dZener, 1, vcc, 0);

  stepMany(sim, 1200, 0.05);

  const auto *fwd = findComp(sim, dFwd);
  const auto *rev = findComp(sim, dRev);
  const auto *zen = findComp(sim, dZener);
  check(fwd && fwd->powerWatts > 3.0 && fwd->overPowerFault && fwd->overTempFault &&
            hasFault(sim, dFwd, "Self-heating", "CRITICAL"),
        "Diode forward-biased directly across 5V blows due to self-heating");
  check(rev && rev->powerWatts == 0.0 && !rev->overTempFault &&
            !hasAnyFaultForComp(sim, dRev),
        "Diode reverse-biased across 5V stays cool with zero faults");
  check(zen && zen->powerWatts > 0.5 && zen->overPowerFault &&
            hasFault(sim, dZener, "Power rating", "ERROR"),
        "Zener 3.3V in reverse breakdown across 5V triggers over-power fault");
}

// 4. Optocoupler: overdriven vs unlit
void testOptocoupler() {
  bopcore::CircuitSimulator sim;
  int gnd = sim.addComponent(bopcore::CompType::Ground, "GND", 0, 0, 0.0);
  int vcc = sim.addComponent(bopcore::CompType::Vcc5V, "5V", 0, 0, 5.0);

  // Overdriven optocoupler: 5V across LED and 5V across COL-EMIT
  int optoBurn = sim.addComponent(bopcore::CompType::Optocoupler, "U_OPTO_BURN", 0, 0, 0.0);
  sim.connectPins(vcc, 0, optoBurn, 0); // LED+
  sim.connectPins(optoBurn, 1, gnd, 0); // LED-
  sim.connectPins(vcc, 0, optoBurn, 2); // COL
  sim.connectPins(optoBurn, 3, gnd, 0); // EMIT

  // Unlit optocoupler: LED off, 5V across COL-EMIT
  int optoOff = sim.addComponent(bopcore::CompType::Optocoupler, "U_OPTO_OFF", 0, 0, 0.0);
  sim.connectPins(gnd, 0, optoOff, 0); // LED+
  sim.connectPins(optoOff, 1, gnd, 0); // LED-
  sim.connectPins(vcc, 0, optoOff, 2); // COL
  sim.connectPins(optoOff, 3, gnd, 0); // EMIT

  stepMany(sim, 1200, 0.05);

  const auto *burn = findComp(sim, optoBurn);
  const auto *off = findComp(sim, optoOff);
  check(burn && burn->powerWatts > 2.0 && burn->overPowerFault && burn->overTempFault &&
            hasFault(sim, optoBurn, "Self-heating", "CRITICAL"),
        "Optocoupler overdriven @ 5V self-heats and blows (CRITICAL)");
  check(off && off->powerWatts == 0.0 && std::abs(off->junctionTempC - 25.0) < 1e-3 &&
            !hasAnyFaultForComp(sim, optoOff),
        "Optocoupler with LED OFF stays cool with zero faults");
}

// 5. NMOSFET & PMOSFET: ON overloaded vs OFF cool
void testMosfets() {
  bopcore::CircuitSimulator sim;
  int gnd = sim.addComponent(bopcore::CompType::Ground, "GND", 0, 0, 0.0);
  int vcc = sim.addComponent(bopcore::CompType::Vcc5V, "5V", 0, 0, 5.0);

  // NMOSFET ON: G=5V, D=5V, S=GND (Vgs=5V > Vth=2V, Rds_on=0.2 Ohm -> 25A, 125W)
  int nOn = sim.addComponent(bopcore::CompType::NmosFet, "Q_NMOS_ON", 0, 0, 2.0);
  sim.connectPins(vcc, 0, nOn, 0); // G
  sim.connectPins(vcc, 0, nOn, 1); // D
  sim.connectPins(nOn, 2, gnd, 0); // S

  // NMOSFET OFF: G=0V, D=5V, S=GND
  int nOff = sim.addComponent(bopcore::CompType::NmosFet, "Q_NMOS_OFF", 0, 0, 2.0);
  sim.connectPins(gnd, 0, nOff, 0); // G
  sim.connectPins(vcc, 0, nOff, 1); // D
  sim.connectPins(nOff, 2, gnd, 0); // S

  // PMOSFET ON: G=0V, D=0V, S=5V (Vsg=5V > Vth=2V)
  int pOn = sim.addComponent(bopcore::CompType::PmosFet, "Q_PMOS_ON", 0, 0, 2.0);
  sim.connectPins(gnd, 0, pOn, 0); // G
  sim.connectPins(gnd, 0, pOn, 1); // D
  sim.connectPins(pOn, 2, vcc, 0); // S

  // PMOSFET OFF: G=5V, D=0V, S=5V (Vsg=0V)
  int pOff = sim.addComponent(bopcore::CompType::PmosFet, "Q_PMOS_OFF", 0, 0, 2.0);
  sim.connectPins(vcc, 0, pOff, 0); // G
  sim.connectPins(gnd, 0, pOff, 1); // D
  sim.connectPins(pOff, 2, vcc, 0); // S

  stepMany(sim, 200, 0.05);

  const auto *cNOn = findComp(sim, nOn);
  const auto *cNOff = findComp(sim, nOff);
  const auto *cPOn = findComp(sim, pOn);
  const auto *cPOff = findComp(sim, pOff);

  check(cNOn && cNOn->powerWatts > 100.0 && cNOn->overCurrentFault &&
            cNOn->overPowerFault && cNOn->overTempFault &&
            hasFault(sim, nOn, "Peak current", "ERROR") &&
            hasFault(sim, nOn, "Self-heating", "CRITICAL"),
        "NMOSFET ON (shorted D-S @ 5V) triggers over-current, over-power, over-temp");
  check(cNOff && cNOff->powerWatts == 0.0 &&
            std::abs(cNOff->junctionTempC - 25.0) < 1e-3 &&
            !hasAnyFaultForComp(sim, nOff),
        "NMOSFET OFF (Vgs=0, Vds=5V) stays cool with no phantom heating");
  check(cPOn && cPOn->powerWatts > 100.0 && cPOn->overTempFault &&
            hasFault(sim, pOn, "Self-heating", "CRITICAL"),
        "PMOSFET ON (shorted S-D @ 5V) triggers self-heating CRITICAL fault");
  check(cPOff && cPOff->powerWatts == 0.0 &&
            std::abs(cPOff->junctionTempC - 25.0) < 1e-3 &&
            !hasAnyFaultForComp(sim, pOff),
        "PMOSFET OFF (Vsg=0, Vsd=5V) stays cool with no phantom heating");
}

// 6. NPN / PNP BJT ON vs OFF
void testBjts() {
  bopcore::CircuitSimulator sim;
  int gnd = sim.addComponent(bopcore::CompType::Ground, "GND", 0, 0, 0.0);
  int vcc = sim.addComponent(bopcore::CompType::Vcc5V, "5V", 0, 0, 5.0);

  int npnOn = sim.addComponent(bopcore::CompType::NpnTransistor, "Q_NPN_ON", 0, 0, 0.0);
  sim.connectPins(vcc, 0, npnOn, 0); // B
  sim.connectPins(vcc, 0, npnOn, 1); // C
  sim.connectPins(npnOn, 2, gnd, 0); // E

  int npnOff = sim.addComponent(bopcore::CompType::NpnTransistor, "Q_NPN_OFF", 0, 0, 0.0);
  sim.connectPins(gnd, 0, npnOff, 0); // B
  sim.connectPins(vcc, 0, npnOff, 1); // C
  sim.connectPins(npnOff, 2, gnd, 0); // E

  stepMany(sim, 1200, 0.05);

  const auto *cOn = findComp(sim, npnOn);
  const auto *cOff = findComp(sim, npnOff);
  check(cOn && cOn->powerWatts > 4.0 && cOn->overTempFault &&
            hasFault(sim, npnOn, "Self-heating", "CRITICAL"),
        "NPN BJT ON overloaded @ 5V blows due to self-heating");
  check(cOff && cOff->powerWatts == 0.0 && !hasAnyFaultForComp(sim, npnOff),
        "NPN BJT OFF stays cool with zero faults");
}

// 7. LED, Diode Bridge, Varistor, and Fuse
void testLedBridgeVaristorFuse() {
  bopcore::CircuitSimulator sim;
  int gnd = sim.addComponent(bopcore::CompType::Ground, "GND", 0, 0, 0.0);
  int vcc = sim.addComponent(bopcore::CompType::Vcc5V, "5V", 0, 0, 5.0);

  int led = sim.addComponent(bopcore::CompType::Led, "D_LED_DIRECT", 0, 0, 0.0);
  sim.connectPins(vcc, 0, led, 0);
  sim.connectPins(led, 1, gnd, 0);

  int br = sim.addComponent(bopcore::CompType::DiodeBridge, "BR_OVERLOAD", 0, 0, 0.0);
  sim.connectPins(vcc, 0, br, 0); // AC1
  sim.connectPins(gnd, 0, br, 1); // AC2
  sim.connectPins(br, 2, gnd, 0); // DC+ shorted to GND
  sim.connectPins(br, 3, gnd, 0); // DC-

  int mov = sim.addComponent(bopcore::CompType::Varistor, "MOV_3V3", 0, 0, 3.3);
  sim.connectPins(vcc, 0, mov, 0);
  sim.connectPins(mov, 1, gnd, 0);

  int fuse = sim.addComponent(bopcore::CompType::Fuse, "F_1A", 0, 0, 1.0);
  sim.connectPins(vcc, 0, fuse, 0);
  sim.connectPins(fuse, 1, gnd, 0);

  stepMany(sim, 600, 0.05);

  const auto *cLed = findComp(sim, led);
  const auto *cBr = findComp(sim, br);
  const auto *cMov = findComp(sim, mov);
  const auto *cFuse = findComp(sim, fuse);

  check(cLed && cLed->powerWatts > 0.5 && cLed->overPowerFault &&
            hasFault(sim, led, "Power rating", "ERROR"),
        "LED across 5V without resistor exceeds power rating");
  check(cBr && cBr->powerWatts > 2.0 && cBr->overTempFault &&
            hasFault(sim, br, "Self-heating", "CRITICAL"),
        "Diode bridge shorted across 5V self-heats and blows");
  check(cMov && cMov->powerWatts > 2.0 && cMov->overTempFault &&
            hasFault(sim, mov, "Self-heating", "CRITICAL"),
        "Varistor clamped at 3.3V across 5V self-heats and blows");
  check(cFuse && cFuse->fuseBlown && cFuse->lastCurrentMa == 0.0 &&
            hasFault(sim, fuse, "Fuse blown", "CRITICAL"),
        "Fuse 1A trips immediately on over-current and opens circuit");
}

// 8. MCU Thermal Throttling stages & pin voltage safety
void testMcuThermalThrottles() {
  bopcore::CircuitSimulator sim;
  sim.addMcuNode("lpc2148", "MCU0", 3.3, 0, 0);
  int pin = sim.addComponent(bopcore::CompType::McuPin, "P0.0", 0, 0, 3.3, 0, 0);

  // Stage A: Warning (85C <= Tj < 95C)
  for (auto &c : sim.componentsMut()) {
    if (c.id == pin) {
      c.junctionTempC = 88.0;
      c.ambientTempC = 88.0;
    }
  }
  sim.step(0.01, 0u, 0u, nullptr);
  const auto *p = findComp(sim, pin);
  check(p && p->thermalThrottleWarn && !p->thermalThrottleActive &&
            !p->thermalShutdownFault &&
            hasFault(sim, pin, "MCU thermal warning", "WARN"),
        "MCU throttle WARN triggers at 88C (>= 85C, < 95C)");

  // Stage B: Active throttle (95C <= Tj < 125C)
  sim.clearFaults();
  for (auto &c : sim.componentsMut()) {
    if (c.id == pin) {
      c.junctionTempC = 105.0;
      c.ambientTempC = 105.0;
    }
  }
  sim.step(0.01, 0u, 0u, nullptr);
  p = findComp(sim, pin);
  check(p && p->thermalThrottleWarn && p->thermalThrottleActive &&
            !p->thermalShutdownFault &&
            hasFault(sim, pin, "MCU thermal throttle active", "ERROR"),
        "MCU throttle ACTIVE triggers at 105C (>= 95C, < 125C)");

  // Stage C: Thermal shutdown (Tj >= 125C)
  sim.clearFaults();
  for (auto &c : sim.componentsMut()) {
    if (c.id == pin) {
      c.junctionTempC = 130.0;
      c.ambientTempC = 130.0;
    }
  }
  sim.step(0.01, 0u, 0u, nullptr);
  p = findComp(sim, pin);
  check(p && p->thermalShutdownFault &&
            hasFault(sim, pin, "MCU thermal shutdown", "CRITICAL"),
        "MCU thermal SHUTDOWN triggers at 130C (>= 125C)");

  // Stage D: Pin over-voltage (5V on 3.3V rail)
  sim.clear();
  sim.clearFaults();
  sim.addMcuNode("lpc2148", "MCU0", 3.3, 0, 0);
  int v5 = sim.addComponent(bopcore::CompType::Vcc5V, "5V", 0, 0, 5.0);
  int pOv = sim.addComponent(bopcore::CompType::McuPin, "P0.1", 0, 0, 3.3, 1, 0);
  sim.connectPins(v5, 0, pOv, 0);
  sim.step(0.01, 0u, 0u, nullptr);
  check(hasFault(sim, pOv, "MCU pin over-voltage", "CRITICAL"),
        "MCU pin over-voltage (5V on 3.3V rail) triggers CRITICAL fault");
}

// 9. Verify the showcase sample loads and triggers faults cleanly
void testShowcaseSample() {
  std::ifstream f("samples/Thermal_Stress_Faults_Showcase.bopproj");
  if (!f.is_open()) {
    check(false, "Showcase sample file exists", "samples/Thermal_Stress_Faults_Showcase.bopproj");
    return;
  }
  std::ostringstream ss;
  ss << f.rdbuf();
  std::string xml = ss.str();
  const std::string marker = "<bopckt_json><![CDATA[";
  size_t s = xml.find(marker);
  size_t e = (s == std::string::npos) ? std::string::npos : xml.find("]]></bopckt_json>", s);
  if (s == std::string::npos || e == std::string::npos) {
    check(false, "Showcase sample contains valid bopckt_json CDATA");
    return;
  }
  std::string json = xml.substr(s + marker.size(), e - (s + marker.size()));

  bopcore::CircuitSimulator sim;
  bool loaded = sim.fromJson(json);
  check(loaded, "Showcase sample loads via CircuitSimulator::fromJson");
  if (!loaded)
    return;

  stepMany(sim, 1200, 0.05);

  bool rBurn = false, dBurn = false, optoBurn = false, nmosBurn = false,
       fuseBlown = false, rSafeCool = false;
  for (const auto &c : sim.components()) {
    if (c.label.find("R_BURN") != std::string::npos && c.overTempFault)
      rBurn = true;
    if (c.label.find("D_BURN") != std::string::npos && c.overTempFault)
      dBurn = true;
    if (c.label.find("U_OPTO") != std::string::npos && c.overTempFault)
      optoBurn = true;
    if (c.label.find("Q_NMOS") != std::string::npos && c.overTempFault)
      nmosBurn = true;
    if (c.label.find("F_BLOW") != std::string::npos && c.fuseBlown)
      fuseBlown = true;
    if (c.label.find("R_SAFE") != std::string::npos && !c.overTempFault &&
        !c.overPowerFault)
      rSafeCool = true;
  }
  check(rBurn, "Showcase sample: R_BURN hits over-temp fault");
  check(dBurn, "Showcase sample: D_BURN hits over-temp fault");
  check(optoBurn, "Showcase sample: U_OPTO hits over-temp fault");
  check(nmosBurn, "Showcase sample: Q_NMOS hits over-temp fault");
  check(fuseBlown, "Showcase sample: F_BLOW trips");
  check(rSafeCool, "Showcase sample: R_SAFE stays cool with no fault");
}

} // namespace

int main() {
  std::printf("=== BopCore Thermal & SOA Fault Test Suite ===\n");
  testThermalOdeAndReset();
  testResistor();
  testDiodeAndZener();
  testOptocoupler();
  testMosfets();
  testBjts();
  testLedBridgeVaristorFuse();
  testMcuThermalThrottles();
  testShowcaseSample();

  std::printf("\nSummary: %d passed, %d failed\n", g_passed, g_failed);
  return g_failed == 0 ? 0 : 1;
}

