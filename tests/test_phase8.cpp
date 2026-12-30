#include <cassert>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

#include "bridge/bridge_manager.h"
#include "bridge/keyboard_matrix.h"
#include "circuit/circuit_importer.h"
#include "circuit/circuit_sim.h"
#include "circuit/ngspice_backend.h"
#include "core/industry_importer.h"
#include "core/lang_handler.h"
#include "core/pack_manager.h"
#include "core/pin_database.h"
#include "core/pin_router.h"
#include "core/project_manager.h"
#include "engines/universal_engine.h"

int main() {
    using namespace bopcore;

    // 1. MCU Pinout & Datasheet Database + Custom File Import
    {
        McuDatasheet lpc = McuPinDatabase::getDatasheet("lpc2148");
        assert(lpc.nominalClockHz == 60000000u);
        assert(lpc.adcResolutionBits == 10);
        assert(lpc.adcMaxSampleRateHz == 400000u);
        const PinSpec* p16 = lpc.findPinByName("P0.16");
        assert(p16 != nullptr && p16->gpioIndex == 16);
        const PinSpec* p25 = lpc.findPinByName("P0.25");
        assert(p25 != nullptr && p25->hasCap(PIN_CAP_ADC) && p25->hasCap(PIN_CAP_DAC));

        // Import custom CSV pinout for test_custom_mcu
        std::string csv =
            "Pin,Name,Caps,ADC_Ch,ADC_Bits,ADC_kSPS,DAC_Ch,5V_Tol,Alts\n"
            "1,PA0,GPIO_IN|GPIO_OUT|ADC,0,14,1000,-,1,PA0;AIN0\n"
            "2,PA1,GPIO_OUT|PWM,-,-,-,0,0,PA1;TIM2\n";
        std::string pinoutPath = PackManager::packDirFor("stm32f407vg") + "\\pinout.json";
        std::string msg;
        assert(McuPinDatabase::importFromContent("stm32f407vg", csv, "csv", "UnitTest CSV", msg));
        McuDatasheet custom = McuPinDatabase::getDatasheet("stm32f407vg");
        assert(custom.name == "STM32F407VG");
        assert(custom.pins.size() == 2);
        assert(custom.pins[0].adcBits == 14);
        assert(custom.pins[0].adcMaxSampleRateHz == 1000000u);
        assert(custom.pins[0].is5VTolerant == true);
        std::remove(pinoutPath.c_str());
        std::cout << "[PASS] MCU PinDatabase & custom CSV/datasheet import verified.\n";
    }

    // 2. .bopproj XML Wrapper + Zero-Rebuild Firmware Cache
    {
        BopProject proj = ProjectManager::createDefault("lpc2148", "LedBlinkTest");
        proj.sources[0].content = "digitalWrite(16, HIGH);\n";
        proj.sources[0].lang = "c";

        auto tx = LangHandler::prepareForExecution(proj.sources[0].content, SourceLang::C, "lpc2148");
        auto eng = createEngineForMcu("lpc2148");
        AssembleOutput asmOut = eng->assemble(tx.code);
        assert(asmOut.success);
        std::vector<uint8_t> bin = eng->dumpProgramBinary();
        assert(!bin.empty());

        ProjectManager::updateFirmwareCache(proj, "BopCore Built-In", asmOut, tx.code, "", bin, {0x00000004u});
        assert(ProjectManager::isFirmwareCacheValid(proj));

        std::string xml = ProjectManager::toXml(proj);
        assert(xml.find("<bopcore_project") != std::string::npos);
        assert(xml.find("schemaVersion=\"1\"") != std::string::npos);
        assert(xml.find("<firmware_cache") != std::string::npos);
        assert(xml.find("<flat_binary") != std::string::npos);

        BopProject loaded;
        std::string err;
        assert(ProjectManager::fromXml(xml, loaded, err));
        assert(loaded.name == "LedBlinkTest");
        assert(ProjectManager::isFirmwareCacheValid(loaded));

        auto eng2 = createEngineForMcu("lpc2148");
        AssembleOutput cachedAsm;
        std::string status;
        assert(ProjectManager::loadCachedFirmwareIntoEngine(loaded, eng2.get(), cachedAsm, status));
        assert(cachedAsm.success);
        // Step cached firmware and verify GPIO16 is driven HIGH without rebuilding
        for (int i = 0; i < 20 && !eng2->isHalted(); ++i) eng2->step();
        assert((eng2->readGpioOutputMask() & (1ULL << 16)) != 0);

        // Editing source invalidates cache
        loaded.sources[0].content += "// edited\n";
        assert(!ProjectManager::isFirmwareCacheValid(loaded));
        std::cout << "[PASS] .bopproj XML round-trip & zero-rebuild firmware cache verified.\n";
    }

    // 3. Industry-Wide Circuit & Project Importers (.circ, .asc, .cir, .kicad_sch, .sch Eagle, Wokwi)
    {
        CircuitSimulator sim;

        // 3a. Logisim .circ
        std::string circXml =
            "<project source=\"2.7.1\" version=\"1.0\"><circuit name=\"main\">"
            "<comp lib=\"0\" loc=\"(100,100)\" name=\"Pin\"><a name=\"label\" val=\"GPIO16\"/></comp>"
            "<comp lib=\"1\" loc=\"(200,100)\" name=\"NOT Gate\"/>"
            "<comp lib=\"5\" loc=\"(300,100)\" name=\"LED\"/>"
            "<wire from=\"(100,100)\" to=\"(150,100)\"/>"
            "<wire from=\"(200,100)\" to=\"(250,100)\"/>"
            "</circuit></project>";
        auto rCirc = CircuitImporter::importContent(circXml, "circ", "test.circ", sim);
        assert(rCirc.ok && rCirc.detectedFormat == "circ");
        assert(sim.components().size() == 3);

        // 3b. LTspice .asc
        std::string ascText =
            "Version 4\n"
            "WIRE 100 100 200 100\n"
            "WIRE 200 100 200 200\n"
            "FLAG 200 200 0\n"
            "SYMBOL voltage 100 100 R0\nSYMATTR InstName V1\nSYMATTR Value 5\n"
            "SYMBOL res 184 100 R0\nSYMATTR InstName R1\nSYMATTR Value 1k\n";
        auto rAsc = CircuitImporter::importContent(ascText, "asc", "test.asc", sim);
        assert(rAsc.ok && rAsc.detectedFormat == "asc");

        // 3c. SPICE netlist .cir
        std::string spiceText =
            "* Voltage divider\n"
            "V1 in 0 DC 5\n"
            "R1 in out 1k\n"
            "R2 out 0 1k\n"
            ".end\n";
        auto rSpice = CircuitImporter::importContent(spiceText, "spice", "div.cir", sim);
        assert(rSpice.ok && rSpice.detectedFormat == "spice");

        // 3d. Wokwi diagram.json
        std::string wokwi =
            "{\"version\":1,\"parts\":[{\"type\":\"wokwi-arduino-uno\",\"id\":\"uno\"},"
            "{\"type\":\"wokwi-led\",\"id\":\"led1\"}],\"connections\":[[\"uno:13\",\"led1:A\",\"green\",[]]]}";
        auto rWok = CircuitImporter::importContent(wokwi, "wokwi", "diagram.json", sim);
        assert(rWok.ok && rWok.detectedFormat == "wokwi" && rWok.suggestedMcuId == "atmega328p");

        // 3e. Eagle .sch XML
        std::string eagle =
            "<eagle version=\"9.6\"><drawing><schematic><parts>"
            "<part name=\"R1\" deviceset=\"R\" value=\"220\"/>"
            "<part name=\"LED1\" deviceset=\"LED\" value=\"RED\"/>"
            "</parts><sheets><sheet><nets><net name=\"P0.16\"><segment><pinref part=\"R1\" pin=\"1\"/></segment></net>"
            "<net name=\"N1\"><segment><pinref part=\"R1\" pin=\"2\"/><pinref part=\"LED1\" pin=\"1\"/></segment></net>"
            "<net name=\"GND\"><segment><pinref part=\"LED1\" pin=\"2\"/></segment></net>"
            "</nets></sheet></sheets></schematic></drawing></eagle>";
        auto rEag = CircuitImporter::importContent(eagle, "eagle", "board.sch", sim);
        assert(rEag.ok && rEag.detectedFormat == "eagle");

        std::cout << "[PASS] Industry importers (.circ, .asc, .cir, Wokwi, Eagle .sch) verified.\n";
    }

    // 4. Ngspice Backend + Smart Code ("gpio 16 = HIGH") -> PinRouter -> LED ON
    {
        NgspiceBackend ng;
        std::cout << "[INFO] " << NgspiceBackend::probeStatus() << "\n";
        if (ng.init()) {
            std::string net = "* Divider\nV1 in 0 DC 5\nR1 in mid 1k\nR2 mid 0 1k\n.end\n";
            assert(ng.loadNetlist(net));
            std::unordered_map<std::string, double> nodes;
            assert(ng.solveStep(0.01, nodes));
            double vmid = nodes["v(mid)"];
            assert(std::abs(vmid - 2.5) < 0.05);
            std::cout << "[PASS] Real ngspice.dll DC/OP solve verified (V(mid) = " << vmid << " V).\n";
        }

        // Smart code -> PinRouter -> Circuit LED on GPIO 16
        CircuitSimulator sim;
        sim.clear();
        int p16 = sim.addComponent(CompType::McuPin, "P0.16", 80, 120, 0, 16);
        int res = sim.addComponent(CompType::Resistor, "220", 200, 120, 220.0);
        int led = sim.addComponent(CompType::Led, "StatusLED", 320, 120, 0);
        int gnd = sim.addComponent(CompType::Ground, "GND", 440, 120, 0);
        sim.connectPins(p16, 0, res, 0);
        sim.connectPins(res, 1, led, 0);
        sim.connectPins(led, 1, gnd, 0);

        McuDatasheet ds = McuPinDatabase::getDatasheet("lpc2148");
        std::string code = "digitalWrite(16, HIGH);\n";
        auto reports = PinRouter::analyzeCodePinUsage(code, ds, sim, {});
        assert(reports.size() == 1 && reports[0].pinIndex == 16);
        assert(reports[0].connectedTarget.find("StatusLED") != std::string::npos);

        auto eng = createEngineForMcu("lpc2148");
        auto tx = LangHandler::prepareForExecution(code, SourceLang::C, "lpc2148");
        auto aout = eng->assemble(tx.code);
        assert(aout.success);
        for (int i = 0; i < 20 && !eng->isHalted(); ++i) eng->step();

        PinRouter::syncStep(eng.get(), ds, sim, ng.isAvailable() ? &ng : nullptr, nullptr, 0.016, {});
        double ledMa = 0.0;
        for (const auto& c : sim.components()) if (c.type == CompType::Led) ledMa = c.lastCurrentMa;
        assert(ledMa > 4.0 && ledMa < 8.0);
        std::cout << "[PASS] Smart code 'gpio 16 = HIGH' -> PinRouter -> LED ON (" << ledMa << " mA) verified.\n";
    }

    // 5. Keyboard Matrix Electrical Signal Synthesis (4x4 scan)
    {
        McuDatasheet ds = McuPinDatabase::getDatasheet("lpc2148");
        ProjectHidMatrix cfg = KeyboardMatrix::createDefault4x4Preset("lpc2148");
        cfg.enabled = true;
        KeyboardMatrix km;
        km.configure(cfg, ds);

        auto eng = createEngineForMcu("lpc2148");
        // Configure P0.0..P0.3 as outputs (rows) and P0.4..P0.7 as inputs (cols), drive Row 0 LOW
        eng->writeMem32(0xE0028008u, 0x0Fu); // IODIR0 = 0x0F (rows output, cols input)
        eng->writeMem32(0xE0028004u, 0x0Eu); // IOSET0 = 0x0E (rows 1..3 HIGH)
        eng->writeMem32(0xE002800Cu, 0x01u); // IOCLR0 = 0x01 (row 0 LOW)

        // Press key at (row=0, col=2) -> should pull P0.6 (bit 6) LOW while P0.4,5,7 stay HIGH!
        km.setKeyPressed(0, 2, true);
        km.applyMatrixSignalsToMcu(eng.get());
        uint32_t iopin = eng->readMem32(0xE0028000u);
        assert((iopin & (1u << 6)) == 0);
        assert((iopin & (1u << 4)) != 0);
        assert((iopin & (1u << 5)) != 0);
        assert((iopin & (1u << 7)) != 0);
        std::cout << "[PASS] 4x4 KeyboardMatrix electrical row->col signal verified (IOPIN0=0x"
                  << std::hex << iopin << std::dec << ").\n";
    }

    // 6. Missing Circuit Pin Error Enforcement + PWM/I2C/SPI Multi-Chip Translation
    {
        CircuitSimulator sim;
        sim.clear();
        // Only add GPIO 16 to the circuit, NOT GPIO 17 or I2C
        sim.addComponent(CompType::McuPin, "P0.16", 80, 120, 0, 16);
        McuDatasheet ds = McuPinDatabase::getDatasheet("lpc2148");

        auto okRep = PinRouter::analyzeCodePinUsage("digitalWrite(16, HIGH);\n", ds, sim, {});
        assert(okRep.size() == 1 && okRep[0].presentInCircuit && okRep[0].errors.empty());

        auto badPinRep = PinRouter::analyzeCodePinUsage("digitalWrite(17, HIGH)\n", ds, sim, {});
        assert(badPinRep.size() == 1 && !badPinRep[0].presentInCircuit && !badPinRep[0].errors.empty());

        auto badI2cRep = PinRouter::analyzeCodePinUsage("i2c.writeto(0x3C, b'\\x00')\n", ds, sim, {});
        assert(!badI2cRep.empty() && !badI2cRep[0].errors.empty());

        auto txArm = LangHandler::prepareForExecution("analogWrite(16, 128)\ni2c.writeto(0x3C, b'\\x00')\n",
                                                      SourceLang::Python, "lpc2148");
        assert(txArm.ok && txArm.code.find("0xE0014000") != std::string::npos &&
               txArm.code.find("0xE001C008") != std::string::npos);

        auto txAvr = LangHandler::prepareForExecution("analogWrite(13, 200)\nWire.beginTransmission(0x3C)\n",
                                                      SourceLang::ArduinoIno, "atmega328p");
        assert(txAvr.ok && txAvr.code.find("OCR0A") != std::string::npos &&
               txAvr.code.find("TWDR") != std::string::npos);

        std::cout << "[PASS] Circuit pin validation errors & PWM/I2C/SPI lowering verified.\n";
    }

    return 0;
}

