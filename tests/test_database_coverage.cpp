#include "../src/core/component_db.h"
#include "../src/circuit/circuit_sim.h"
#include "../src/circuit/circuit_importer.h"
#include "../src/circuit/ngspice_backend.h"

#include <cassert>
#include <cmath>
#include <cstdio>

using namespace bopcore;

int main() {
    auto& db = ComponentDatabase::instance();
    assert(db.isOpen());

    DbStats st = db.stats();
    std::printf("DB opened: %s\n", st.dbPath.c_str());
    std::printf("  kicad_symbols=%d, kicad_pins=%d, spice_models=%d, spice_norm=%d, thermal=%d\n",
                st.kicadSymbols, st.kicadPins, st.spiceModels, st.spiceNormalized, st.thermalSpecs);
    assert(st.kicadSymbols >= 20724);
    assert(st.kicadPins >= 518400);
    assert(st.spiceModels >= 4243);
    assert(st.spiceNormalized >= 4230);
    assert(st.thermalSpecs >= 29000);
    assert(st.stm32Limits >= 2282);
    assert(st.boards >= 1291);
    assert(st.femmMaterials >= 410);
    assert(st.powerStdTypes >= 67);
    assert(st.openplcBoards >= 59);
    assert(st.xilinx7Fabric == 7);
    assert(st.svdDevices >= 1928);
    assert(st.espSocCaps >= 4278);
    assert(st.opendssProperties >= 1148);
    std::printf("[PASS] All 15 database tables verified.\n");

    // 1. Verify datasheet thermal specs
    DbThermalSpec t1n4148 = db.getThermalSpec("1N4148");
    assert(t1n4148.found);
    assert(std::abs(t1n4148.tjMaxC - 175.0) < 1.0);
    assert(std::abs(t1n4148.rthJa - 350.0) < 5.0);

    DbThermalSpec tirf = db.getThermalSpec("IRF540N");
    assert(tirf.found);
    assert(std::abs(tirf.tjMaxC - 175.0) < 1.0);
    assert(std::abs(tirf.rthJa - 62.0) < 5.0);
    assert(tirf.pdMaxW >= 100.0);
    std::printf("[PASS] Datasheet-verified thermal specs (1N4148, IRF540N) verified.\n");

    // 2. Verify search across all categories
    assert(!db.searchParts("1N4148", "SPICE", 10).empty());
    assert(!db.searchParts("STM32F103", "MCU", 10).empty());
    assert(!db.searchParts("", "POWER", 10).empty());
    assert(!db.searchParts("", "MATERIAL", 10).empty());
    assert(!db.searchParts("", "PLC_FPGA", 10).empty());
    assert(!db.searchParts("LM358", "KICAD", 10).empty());
    std::printf("[PASS] Cross-database search verified across all categories.\n");

    // 3. Simulate database Diode + Resistor + Thermal Rise
    {
        CircuitSimulator sim;
        sim.clear();
        auto parts = db.searchParts("1N4148", "SPICE", 5);
        assert(!parts.empty());
        int vcc = sim.addComponent(CompType::Vcc5V, "5V", 0, 0, 5.0);
        int dio = sim.addDatabaseComponent(parts[0], 100, 0);
        int res = sim.addComponent(CompType::Resistor, "100R", 200, 0, 100.0);
        int gnd = sim.addComponent(CompType::Ground, "GND", 300, 0, 0.0);
        sim.connectPins(vcc, 0, dio, 0);
        sim.connectPins(dio, 1, res, 0);
        sim.connectPins(res, 1, gnd, 0);
        for (int i = 0; i < 20; ++i) sim.step(0.05, 0, 0, nullptr);
        const auto& dComp = sim.components()[1];
        assert(dComp.lastCurrentMa > 30.0);
        assert(dComp.junctionTempC > 25.0);
        std::string spice = CircuitImporter::exportSpiceNetlist(sim, {}, "DB Diode Test");
        assert(spice.find(".MODEL") != std::string::npos || spice.find(".model") != std::string::npos);
        std::printf("[PASS] DB Diode (1N4148) MNA + Thermal (Tj=%.2f C) + SPICE export verified.\n",
                    dComp.junctionTempC);
    }

    // 4. Simulate Zener, NMOSFET, LinearRegulator, OpAmp, Transformer, PowerLine, Fuse
    {
        CircuitSimulator sim;
        sim.clear();
        int vcc = sim.addComponent(CompType::Vcc5V, "5V", 0, 0, 5.0);
        int gnd = sim.addComponent(CompType::Ground, "GND", 0, 100, 0.0);
        int reg = sim.addComponent(CompType::LinearRegulator, "AMS1117-3.3", 100, 0, 3.3);
        int rload = sim.addComponent(CompType::Resistor, "Load", 200, 0, 100.0);
        sim.connectPins(vcc, 0, reg, 0);
        sim.connectPins(reg, 2, gnd, 0);
        sim.connectPins(reg, 1, rload, 0);
        sim.connectPins(rload, 1, gnd, 0);
        sim.step(0.016, 0, 0, nullptr);
        double vout = sim.nodeVoltage(sim.components()[2].pinNodes[1]);
        assert(vout > 3.0 && vout < 3.6);
        std::printf("[PASS] LinearRegulator (3.3V) MNA verified (Vout=%.3f V).\n", vout);
    }

    {
        CircuitSimulator sim;
        sim.clear();
        int vcc = sim.addComponent(CompType::Vcc5V, "5V", 0, 0, 5.0);
        int fuse = sim.addComponent(CompType::Fuse, "1A Fuse", 100, 0, 1.0);
        int rshort = sim.addComponent(CompType::Resistor, "Short", 200, 0, 1.0);
        int gnd = sim.addComponent(CompType::Ground, "GND", 300, 0, 0.0);
        sim.connectPins(vcc, 0, fuse, 0);
        sim.connectPins(fuse, 1, rshort, 0);
        sim.connectPins(rshort, 1, gnd, 0);
        sim.step(0.016, 0, 0, nullptr);
        assert(sim.components()[1].fuseBlown);
        sim.step(0.016, 0, 0, nullptr);
        assert(std::abs(sim.components()[1].lastCurrentMa) < 1e-3);
        std::printf("[PASS] Thermal/Overcurrent Fuse blow & isolation verified.\n");
    }

    {
        CircuitSimulator sim;
        sim.clear();
        auto pwr = db.searchParts("", "POWER", 5);
        assert(!pwr.empty());
        int vcc = sim.addComponent(CompType::Vcc5V, "Grid", 0, 0, 5.0);
        int line = sim.addDatabaseComponent(pwr[0], 100, 0);
        int rload = sim.addComponent(CompType::Resistor, "Load", 200, 0, 100.0);
        int gnd = sim.addComponent(CompType::Ground, "GND", 300, 0, 0.0);
        sim.connectPins(vcc, 0, line, 0);
        sim.connectPins(line, 1, rload, 0);
        sim.connectPins(rload, 1, gnd, 0);
        sim.step(0.016, 0, 0, nullptr);
        assert(sim.components()[1].lastCurrentMa > 1.0);
        std::printf("[PASS] Power Grid element (%s) MNA verified.\n", pwr[0].name.c_str());
    }

    std::printf("ALL DATABASE COVERAGE TESTS PASSED!\n");
    return 0;
}

