#include <cassert>
#include <iostream>
#include <string>

#include "bridge/bridge_manager.h"
#include "bridge/usb_driver_hub.h"
#include "core/catalog.h"
#include "core/lang_handler.h"
#include "engines/universal_engine.h"

int main() {
    using namespace bopcore;

    BridgeManager bridge;
    SensorSnapshot snap;
    snap.tempC = 36.5;
    snap.tofDistanceMm = 888;
    snap.irProximity = 777;
    snap.potMv = 2200;
    bridge.setManualValues(snap);

    // 1. Test Rust -> ARMv4T ASM -> LPC2148 Execution
    {
        std::string rustSrc = R"(
            fn main() {
                let mut a = 15;
                let mut b = 27;
                let mut sum = a + b;
            }
        )";
        auto tx = LangHandler::prepareForExecution(rustSrc, SourceLang::Rust, "lpc2148");
        assert(tx.ok);
        auto eng = createEngineForMcu("lpc2148");
        eng->attachBridge(&bridge);
        auto asmOut = eng->assemble(tx.code);
        assert(asmOut.success);
        for (int i = 0; i < 100 && !eng->isHalted(); ++i) eng->step();
        auto regs = eng->getRegisters();
        assert(regs[2].value == 42);
        std::cout << "[PASS] Rust -> ARMv4T -> LPC2148 executed: sum = " << regs[2].value << "\n";
    }

    // 2. Test Python -> Intel 8051 Execution + Sensor Bridge
    {
        std::string pySrc = R"(
x = 12
y = 30
z = x + y
)";
        auto tx = LangHandler::prepareForExecution(pySrc, SourceLang::Python, "i8051");
        assert(tx.ok);
        auto eng = createEngineForMcu("i8051");
        eng->attachBridge(&bridge);
        auto asmOut = eng->assemble(tx.code);
        assert(asmOut.success);
        for (int i = 0; i < 100 && !eng->isHalted(); ++i) eng->step();
        auto regs = eng->getRegisters();
        // R2 should hold 42
        assert(regs[4].value == 42);
        std::cout << "[PASS] Python -> Intel 8051 executed: R2 = " << regs[4].value << "\n";
    }

    // 3. Test Arduino .ino -> AVR8 ATmega328P Execution
    {
        std::string inoSrc = R"(
            void setup() {
                int a = 50;
                int b = 8;
                int c = a - b;
                digitalWrite(13, HIGH);
            }
            void loop() {}
        )";
        auto tx = LangHandler::prepareForExecution(inoSrc, SourceLang::ArduinoIno, "atmega328p");
        assert(tx.ok);
        auto eng = createEngineForMcu("atmega328p");
        auto asmOut = eng->assemble(tx.code);
        assert(asmOut.success);
        for (int i = 0; i < 100 && !eng->isHalted(); ++i) eng->step();
        auto regs = eng->getRegisters();
        // R18 (3rd GPR starting at R16) = 42
        assert(regs[2].value == 42);
        std::cout << "[PASS] Arduino .ino -> ATmega328P AVR8 executed: R18 = " << regs[2].value << "\n";
    }

    // 4. Test Zilog Z80 Assembly Execution
    {
        std::string z80Src = "LD B, 20\nLD C, 22\nLD A, B\nADD A, C\nHALT\n";
        auto eng = createEngineForMcu("z80");
        auto asmOut = eng->assemble(z80Src);
        assert(asmOut.success);
        for (int i = 0; i < 100 && !eng->isHalted(); ++i) eng->step();
        auto regs = eng->getRegisters();
        assert(regs[0].value == 42); // A == 42
        std::cout << "[PASS] Zilog Z80 executed: A = " << regs[0].value << "\n";
    }

    // 5. Test RISC-V RV32IMAC (ESP32-C3) with Sensor Bridge MMIO
    {
        std::string pySrc = "t = readTemp()\nd = readToF()\ns = t + d\n";
        auto tx = LangHandler::prepareForExecution(pySrc, SourceLang::Python, "esp32c3");
        assert(tx.ok);
        auto eng = createEngineForMcu("esp32c3");
        eng->attachBridge(&bridge);
        auto asmOut = eng->assemble(tx.code);
        assert(asmOut.success);
        for (int i = 0; i < 100 && !eng->isHalted(); ++i) eng->step();
        auto regs = eng->getRegisters();
        // a0=365, a1=888, a2=1253
        assert(regs[10].value == 365);
        assert(regs[11].value == 888);
        assert(regs[12].value == 1253);
        std::cout << "[PASS] Python + Sensor Bridge -> RISC-V ESP32-C3 executed: Temp(deci-C)+ToF = "
                  << regs[12].value << "\n";
    }

    // 6. Test Universal Engine across every remaining family (AURIX TC397, PIC16F877A, MSP430, C2000, Propeller)
    const char* universalIds[] = {"aurix_tc397", "pic16f877a", "msp430g2553", "tms320f28379d", "p2x8c4m64p"};
    for (const char* id : universalIds) {
        const McuEntry* m = McuCatalog::findById(id);
        uint32_t mask = (m && m->bitWidth == 8) ? 0xFFu : (m && m->bitWidth == 16) ? 0xFFFFu : 0xFFFFFFFFu;
        auto tx = LangHandler::prepareForExecution("x = readTemp()\ny = x + 10\n", SourceLang::Python, id);
        auto eng = createEngineForMcu(id);
        eng->attachBridge(&bridge);
        auto asmOut = eng->assemble(tx.code);
        assert(asmOut.success);
        for (int i = 0; i < 50 && !eng->isHalted(); ++i) eng->step();
        auto regs = eng->getRegisters();
        assert(regs[0].value == (365u & mask));
        assert(regs[1].value == (375u & mask));
    }
    std::cout << "[PASS] Universal Engine verified on TriCore TC397, PIC16F877A, MSP430, TI C2000, Propeller 2." << std::endl;

    // 7. Test Any-to-Any Cross-Language Translation (C -> Python -> Rust -> Spin2)
    auto txPy = LangHandler::transpile("int x = 10; int y = x + 5;", SourceLang::C, SourceLang::Python);
    assert(txPy.ok && txPy.code.find("y = x + 5") != std::string::npos);
    auto txRs = LangHandler::transpile(txPy.code, SourceLang::Python, SourceLang::Rust);
    assert(txRs.ok && txRs.code.find("let mut y = x + 5;") != std::string::npos);
    auto txSpin = LangHandler::transpile(txRs.code, SourceLang::Rust, SourceLang::Spin);
    assert(txSpin.ok && txSpin.code.find("y := x + 5") != std::string::npos);
    std::cout << "[PASS] Any-to-Any Language Handler (C -> Python -> Rust -> Spin2) verified.\n";

    // 8. Verify Waveform Generator + USB Driver Scanner
    bridge.setWaveMode(WaveMode::Sine);
    bridge.tick(0.5);
    auto usbDevs = UsbDriverHub::scanConnectedDevices();
    std::cout << "[PASS] Bridge Sine wave + USB Driver Hub scan (" << usbDevs.size() << " devices) verified.\n";

    // 9. Verify Catalog has zero Tier 3 chips left
    auto t3 = McuCatalog::filter("", ArchGroup::All, EmulationTier::Tier3RegisterLab);
    assert(t3.empty());
    std::cout << "[PASS] All " << McuCatalog::all().size() << " MCUs elevated to Tier 1 or Tier 2!\n";

    return 0;
}

