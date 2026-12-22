#include <cassert>
#include <iostream>
#include <string>
#include "core/catalog.h"
#include "core/pack_manager.h"

int main() {
    using namespace bopcore;

    const auto& all = McuCatalog::all();
    assert(all.size() >= 90);
    std::cout << "[PASS] Catalog size: " << all.size() << " MCUs\n";

    // Key families must be present
    const char* mustExist[] = {
        "i8051", "at89c51", "n76e003", "atmega328p", "atmega2560", "attiny85",
        "pic16f877a", "pic18f4550", "stm8s103f3", "z80", "pms150c",
        "msp430g2553", "dspic33ck256mp508", "rl78_g23",
        "lpc2148", "stm32f103c8", "stm32f407vg", "stm32h743", "stm32wb55",
        "imxrt1062", "atsamd21g18", "tm4c123gh6pm", "rp2040", "rp2350",
        "nrf52840", "ra4m1", "psoc6", "gd32f103",
        "esp8266", "esp32", "esp32s3", "esp32c3", "esp32c6", "esp32p4",
        "ch32v003", "gd32vf103", "fe310", "bl808",
        "aurix_tc275", "aurix_tc397", "rx65n", "s32k344", "pic32mz2048",
        "tms320f28379d", "p8x32a", "p2x8c4m64p"
    };
    for (const char* id : mustExist) {
        assert(McuCatalog::findById(id) != nullptr);
    }
    std::cout << "[PASS] All representative MCUs verified across every requested family.\n";

    // Alias search
    auto bluePill = McuCatalog::filter("blue pill");
    assert(!bluePill.empty() && bluePill[0]->id == "stm32f103c8");
    auto teensy = McuCatalog::filter("teensy");
    assert(!teensy.empty() && teensy[0]->id == "imxrt1062");
    auto riscv = McuCatalog::filter("", ArchGroup::XtensaRiscV, EmulationTier::All);
    assert(riscv.size() >= 14);
    std::cout << "[PASS] Search & filtering verified.\n";

    // Template & JSON generation
    const McuEntry* esp = McuCatalog::findById("esp32s3");
    assert(esp != nullptr);
    std::string tmpl = McuCatalog::generateStarterTemplate(*esp);
    assert(tmpl.find("void setup()") != std::string::npos);
    std::string cfg = McuCatalog::generateConfigJson(*esp);
    assert(cfg.find("\"id\": \"esp32s3\"") != std::string::npos);

    // SHA-256 test ("abc" standard vector)
    std::string hash = PackManager::sha256Hex("abc");
    assert(hash == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    std::cout << "[PASS] Template, JSON config, and SHA-256 verified.\n";

    return 0;
}

