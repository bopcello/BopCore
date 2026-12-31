#include "../src/circuit/circuit_sim.h"
#include <cassert>
#include <cstdio>

int main() {
    bopcore::CircuitSimulator sim;
    // 1. Over-power / self-heating resistor check
    int gnd = sim.addComponent(bopcore::CompType::Ground, "GND", 0, 0, 0.0);
    int vcc = sim.addComponent(bopcore::CompType::Vcc5V, "5V", 0, 0, 5.0);
    int r1 = sim.addComponent(bopcore::CompType::Resistor, "R_BURN", 0, 0, 10.0); // 5V/10ohm = 0.5A, 2.5W!
    sim.connectPins(vcc, 0, r1, 0);
    sim.connectPins(r1, 1, gnd, 0);
    for (int i = 0; i < 1200; ++i) {
        sim.step(0.05, 0u, 0u, nullptr);
    }
    bool sawPower = false, sawTemp = false;
    for (const auto& f : sim.faults()) {
        if (f.compId == r1 && f.message.find("Power rating") != std::string::npos) sawPower = true;
        if (f.compId == r1 && f.message.find("Self-heating") != std::string::npos) sawTemp = true;
    }
    assert(sawPower);
    assert(sawTemp);
    std::printf("Resistor over-power & self-heating checks: PASS (%zu faults)\n", sim.faults().size());

    // 2. MCU pin over-voltage check (5V applied to 3.3V LPC2148 pin)
    sim.clear();
    sim.clearFaults();
    sim.addMcuNode("lpc2148", "MCU0", 3.3, 0, 0);
    int v5 = sim.addComponent(bopcore::CompType::Vcc5V, "5V", 0, 0, 5.0);
    int pin = sim.addComponent(bopcore::CompType::McuPin, "P0.0", 0, 0, 3.3, 0, 0);
    sim.connectPins(v5, 0, pin, 0);
    sim.step(0.01, 0u, 0u, nullptr);
    bool sawOv = false;
    for (const auto& f : sim.faults()) {
        if (f.compId == pin && f.message.find("over-voltage") != std::string::npos) sawOv = true;
    }
    assert(sawOv);
    std::printf("MCU pin over-voltage check: PASS\n");
    std::printf("ALL CIRCUIT FAULT CHECKS PASSED!\n");
    return 0;
}
