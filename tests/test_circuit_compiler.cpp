#include <cassert>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

#include "bridge/bridge_manager.h"
#include "circuit/circuit_sim.h"
#include "core/compiler_runner.h"

int main() {
    using namespace bopcore;

    // 1. Test Intel HEX parser (extended linear address + data + EOF)
    {
        const std::string hex =
            ":020000040001F9\n"
            ":04001000DEADBEEFB4\n"
            ":00000001FF\n";
        std::vector<IntelHexRecord> recs;
        std::vector<uint8_t> bin;
        bool ok = CompilerRunner::parseIntelHex(hex, recs, bin);
        assert(ok);
        assert(recs.size() == 1);
        assert(recs[0].address == 0x00010010u);
        assert(bin.size() == 0x00010014u);
        assert(bin[0x00010010u] == 0xDE);
        assert(bin[0x00010011u] == 0xAD);
        assert(bin[0x00010012u] == 0xBE);
        assert(bin[0x00010013u] == 0xEF);
        std::cout << "[PASS] Intel HEX parser extended linear address & flat binary verified.\n";
    }

    // 2. Test Bundled Toolchain Detection & Real Compilers
    {
        std::string report = CompilerRunner::toolchainInventoryReport();
        assert(report.find("BopCore Bundled & Detected MCU Compilers") != std::string::npos);

        // SDCC 8051 compilation -> Intel HEX
        if (!CompilerRunner::findBundledTool("sdcc\\bin\\sdcc.exe", "sdcc.exe").empty()) {
            std::string c8051 = "#include <8051.h>\nvoid main(void) { P1 = 0x55; while(1); }\n";
            auto res = CompilerRunner::compileWithBundledToolchain(c8051, SourceLang::C, "i8051");
            assert(res.usedExternalCompiler);
            if (!res.ok) {
                std::cerr << "SDCC failed: " << res.commandLine << "\n" << res.stdoutLog << "\n";
            }
            assert(res.ok);
            assert(!res.hexRecords.empty());
            assert(!res.flatBinary.empty());
            std::cout << "[PASS] SDCC (-mmcs51) real C -> Intel HEX compiled (" << res.flatBinary.size() << " bytes).\n";
        }

        // AVR-GCC ATmega328P compilation -> Intel HEX
        if (!CompilerRunner::findBundledTool("avr\\bin\\avr-gcc.exe", "avr-gcc.exe").empty()) {
            std::string cAvr = "#include <avr/io.h>\nint main(void) { DDRB = 0xFF; PORTB = 0x20; return 0; }\n";
            auto res = CompilerRunner::compileWithBundledToolchain(cAvr, SourceLang::C, "atmega328p");
            assert(res.usedExternalCompiler);
            assert(res.ok);
            assert(!res.hexRecords.empty());
            assert(!res.flatBinary.empty());
            std::cout << "[PASS] AVR-GCC (-mmcu=atmega328p) real C -> Intel HEX compiled (" << res.flatBinary.size() << " bytes).\n";
        }

        // TinyCC C compilation -> PE/exe
        if (!CompilerRunner::findBundledTool("tcc\\tcc.exe", "tcc.exe").empty()) {
            std::string cHost = "int main(void) { return 42; }\n";
            auto res = CompilerRunner::compileWithBundledToolchain(cHost, SourceLang::C, "lpc2148");
            assert(res.usedExternalCompiler);
            assert(res.ok);
            assert(!res.flatBinary.empty());
            std::cout << "[PASS] TinyCC (tcc) real C compilation succeeded (" << res.flatBinary.size() << " bytes).\n";
        }
    }

    // 3. Test MNA Circuit Simulator Physics: GPIO LED Circuit
    {
        CircuitSimulator sim;
        sim.loadPreset(0); // MCU P0.4 -> 220 Ohm -> LED -> GND
        sim.step(0.016, 1u << 4, 2048, nullptr);
        double ledMaOn = 0.0;
        for (const auto& c : sim.components()) {
            if (c.type == CompType::Led) ledMaOn = c.lastCurrentMa;
        }
        assert(ledMaOn > 4.0 && ledMaOn < 8.0); // (3.3 - 1.8) / (220 + 25) = ~6.12 mA

        sim.step(0.016, 0u, 2048, nullptr);
        double ledMaOff = 99.0;
        for (const auto& c : sim.components()) {
            if (c.type == CompType::Led) ledMaOff = c.lastCurrentMa;
        }
        assert(ledMaOff < 0.01);
        std::cout << "[PASS] MNA GPIO LED circuit verified (ON=" << ledMaOn << " mA, OFF=" << ledMaOff << " mA).\n";
    }

    // 4. Test MNA RC Transient Charging + Scope History
    {
        CircuitSimulator sim;
        sim.clear();
        int vcc = sim.addComponent(CompType::Vcc5V, "5V", 50, 50, 0);
        int res = sim.addComponent(CompType::Resistor, "1k", 150, 50, 1000.0);
        int cap = sim.addComponent(CompType::Capacitor, "100uF", 250, 50, 100e-6);
        int gnd = sim.addComponent(CompType::Ground, "GND", 250, 150, 0);
        sim.connectPins(vcc, 0, res, 0);
        sim.connectPins(res, 1, cap, 0);
        sim.connectPins(cap, 1, gnd, 0);

        double vPrev = 0.0;
        for (int i = 0; i < 10; ++i) {
            sim.step(0.02, 0, 0, nullptr);
        }
        for (const auto& c : sim.components()) {
            if (c.type == CompType::Capacitor) vPrev = c.capStateV;
        }
        assert(vPrev > 3.5 && vPrev <= 5.01);
        assert(sim.scopeHistory().size() == 10);
        std::cout << "[PASS] MNA RC transient charging verified (Vc after 200ms = " << vPrev << " V).\n";
    }

    // 5. Test Logic Gate Playground (XOR) + PushButtons + JSON Round-trip
    {
        CircuitSimulator sim;
        sim.loadPreset(5); // PushButton A, PushButton B -> 74HC86 XOR -> LED
        int btnA = 0, btnB = 0;
        for (const auto& c : sim.components()) {
            if (c.type == CompType::PushButton) {
                if (btnA == 0) btnA = c.id;
                else btnB = c.id;
            }
        }
        assert(btnA > 0 && btnB > 0);

        auto getLedMa = [&]() {
            for (const auto& c : sim.components()) {
                if (c.type == CompType::Led) return c.lastCurrentMa;
            }
            return -1.0;
        };

        // 0 XOR 0 = 0
        sim.step(0.016, 0, 0, nullptr);
        assert(getLedMa() < 0.1);

        // 1 XOR 0 = 1
        sim.toggleButton(btnA);
        sim.step(0.016, 0, 0, nullptr);
        double xorOnMa = getLedMa();
        assert(xorOnMa > 10.0);

        // 1 XOR 1 = 0
        sim.toggleButton(btnB);
        sim.step(0.016, 0, 0, nullptr);
        assert(getLedMa() < 0.1);

        // JSON export/import round-trip
        std::string json = sim.toJson();
        CircuitSimulator sim2;
        sim2.clear();
        assert(sim2.fromJson(json));
        assert(sim2.components().size() == sim.components().size());
        assert(sim2.wires().size() == sim.wires().size());
        std::cout << "[PASS] MNA XOR gate + pushbuttons (ON=" << xorOnMa << " mA) + .bopckt JSON round-trip verified.\n";
    }

    return 0;
}

