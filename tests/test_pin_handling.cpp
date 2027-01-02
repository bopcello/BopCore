#include "circuit/circuit_sim.h"
#include "core/lang_handler.h"
#include "core/pin_database.h"
#include "core/pin_router.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>

using namespace bopcore;

static void checkContains(const std::string &haystack,
                          const std::string &needle, const char *label) {
  if (haystack.find(needle) == std::string::npos) {
    std::fprintf(stderr, "FAIL [%s]: expected '%s' in:\n%s\n", label,
                 needle.c_str(), haystack.c_str());
    assert(false);
  }
}

int main() {
  // 1. MicroPython variable binding (exact code from user screenshot)
  {
    std::string py = "from machine import Pin\n"
                     "pin = Pin(7, Pin.OUT)\n"
                     "pin.value(1)\n";
    auto r = LangHandler::prepareForExecution(py, SourceLang::Python, "esp32");
    assert(r.ok);
    checkContains(r.code, "#128", "MicroPython pin=Pin(7); pin.value(1)");
    checkContains(r.code, "GPIO7", "MicroPython GPIO7 comment");
  }

  // 2. MicroPython .on() / .high() / .off() / .low() / .toggle()
  {
    std::string py = "from machine import Pin\n"
                     "led = Pin(7, Pin.OUT)\n"
                     "led.on()\n"
                     "led.off()\n"
                     "led.high()\n"
                     "led.low()\n"
                     "led.toggle()\n";
    auto r = LangHandler::prepareForExecution(py, SourceLang::Python, "esp32");
    assert(r.ok);
    checkContains(r.code, "OUT     PORT0, #128", "MicroPython led.on()/high()");
    checkContains(r.code, "OUT     PORT0, #0", "MicroPython led.off()/low()");
  }

  // 3. MicroPython constructor value=1 and PWM(pin)
  {
    std::string py = "from machine import Pin, PWM\n"
                     "p = Pin('GPIO7', Pin.OUT, value=1)\n"
                     "pwm = PWM(p)\n"
                     "pwm.duty_u16(32768)\n";
    auto r = LangHandler::prepareForExecution(py, SourceLang::Python, "esp32");
    assert(r.ok);
    checkContains(r.code, "OUT     PORT0, #128", "MicroPython value=1");
    checkContains(r.code, "OUT     PWM0, #32768    ; PWM GPIO7",
                  "MicroPython PWM(p).duty_u16");
  }

  // 4. Multi-pin mask preservation on Universal (ESP32)
  {
    std::string py = "from machine import Pin\n"
                     "a = Pin(7, Pin.OUT)\n"
                     "b = Pin(8, Pin.OUT)\n"
                     "a.on()\n"
                     "b.on()\n";
    auto r = LangHandler::prepareForExecution(py, SourceLang::Python, "esp32");
    assert(r.ok);
    // 128 | 256 = 384
    checkContains(r.code, "OUT     PORT0, #384",
                  "Universal preserves pin 7 when pin 8 set");
  }

  // 5. C/Arduino: #define, const int, digitalWrite, gpio_set_level,
  //    HAL_GPIO_WritePin
  {
    std::string c = "#define LED_PIN 7\n"
                    "const int auxPin = 8;\n"
                    "void setup() {\n"
                    "  pinMode(LED_PIN, OUTPUT);\n"
                    "  digitalWrite(LED_PIN, HIGH);\n"
                    "  digitalWrite(auxPin, HIGH);\n"
                    "}\n";
    auto r =
        LangHandler::prepareForExecution(c, SourceLang::ArduinoIno, "esp32");
    assert(r.ok);
    checkContains(r.code, "OUT     PORT0, #128", "Arduino #define LED_PIN 7");
    checkContains(r.code, "OUT     PORT0, #384", "Arduino const int auxPin 8");
  }

  // 6. AVR sets DDR direction register so readGpioDirMask() marks pin as OUTPUT
  {
    std::string c = "const int led = 7;\n"
                    "pinMode(led, OUTPUT);\n"
                    "digitalWrite(led, HIGH);\n";
    auto r = LangHandler::prepareForExecution(c, SourceLang::ArduinoIno,
                                              "atmega328p");
    assert(r.ok);
    checkContains(r.code, "OUT     10, R29     ; AVR DDR for GPIO7",
                  "AVR sets DDRD");
    checkContains(r.code, "OUT     11, R29     ; AVR GPIO7",
                  "AVR sets PORTD bit 7");
  }

  // 7. Rust embedded-hal / esp-idf-hal
  {
    std::string rs = "fn main() {\n"
                     "    let mut led = pins.gpio7.into_push_pull_output();\n"
                     "    led.set_high();\n"
                     "}\n";
    auto r = LangHandler::prepareForExecution(rs, SourceLang::Rust, "esp32");
    assert(r.ok);
    checkContains(r.code, "OUT     PORT0, #128", "Rust led.set_high()");
  }

  // 8. Spin2 variable binding
  {
    std::string sp = "PUB main()\n"
                     "  led = 7\n"
                     "  pinh(led)\n";
    auto r = LangHandler::prepareForExecution(sp, SourceLang::Spin, "esp32");
    assert(r.ok);
    checkContains(r.code, "OUT     PORT0, #128", "Spin2 pinh(led)");
  }

  // 9. CircuitSimulator McuPin branch current & thermal shutdown (built-in MNA)
  {
    CircuitSimulator sim;
    int pinId = sim.addComponent(CompType::McuPin, "GPIO7", 0, 0, 0.0, 7, 0);
    int resId = sim.addComponent(CompType::Resistor, "R1", 100, 0, 0.01, 0, 0);
    int gndId = sim.addComponent(CompType::Ground, "GND", 200, 0, 0.0, 0, 0);
    sim.connectPins(pinId, 0, resId, 0);
    sim.connectPins(resId, 1, gndId, 0);

    std::vector<McuSimState> states(1);
    states[0].gpioDirMask = (1ULL << 7);
    states[0].gpioOutMask = (1ULL << 7);
    states[0].vHigh = 3.3;

    // Step 10 times of 0.05s = 0.5s
    for (int i = 0; i < 10; ++i) {
      sim.step(0.05, states, nullptr);
    }

    const CircuitComp *pinComp = nullptr;
    const CircuitComp *resComp = nullptr;
    for (const auto &c : sim.components()) {
      if (c.id == pinId)
        pinComp = &c;
      if (c.id == resId)
        resComp = &c;
    }
    assert(pinComp && resComp);
    assert(std::abs(pinComp->lastVoltage - 3.3) < 0.05);
    assert(pinComp->lastCurrentMa > 100000.0); // ~330,000 mA
    assert(pinComp->powerWatts > 500.0);       // ~1,089 W
    assert(pinComp->overCurrentFault);
    assert(pinComp->thermalShutdownFault);
    assert(resComp->overPowerFault);
    assert(resComp->overTempFault);
  }

  // 10. CircuitSimulator McuPin fallback current (ngspice external voltages)
  {
    CircuitSimulator sim;
    int pinId = sim.addComponent(CompType::McuPin, "GPIO7", 0, 0, 0.0, 7, 0);
    int resId = sim.addComponent(CompType::Resistor, "R1", 100, 0, 0.01, 0, 0);
    int gndId = sim.addComponent(CompType::Ground, "GND", 200, 0, 0.0, 0, 0);
    sim.connectPins(pinId, 0, resId, 0);
    sim.connectPins(resId, 1, gndId, 0);
    sim.syncNets();

    int pinNode = -1;
    for (const auto &c : sim.components()) {
      if (c.id == pinId)
        pinNode = c.pinNodes[0];
    }
    assert(pinNode > 0);
    std::unordered_map<std::string, double> ext;
    ext["n" + std::to_string(pinNode)] = 3.3;
    sim.applyExternalNodeVoltages(ext, 0.05, nullptr);

    for (const auto &c : sim.components()) {
      if (c.id == pinId) {
        assert(c.lastCurrentMa > 100000.0);
        assert(c.overCurrentFault);
      }
    }
  }

  // 11. PinRouter variable binding analysis
  {
    McuDatasheet ds = McuPinDatabase::getDatasheet("esp32");
    CircuitSimulator sim;
    sim.addComponent(CompType::McuPin, "GPIO7", 0, 0, 0.0, 7, 0);
    std::string py = "from machine import Pin\n"
                     "pin = Pin(7, Pin.OUT)\n"
                     "pin.value(1)\n";
    auto rep = PinRouter::analyzeCodePinUsage(py, ds, sim, {});
    assert(!rep.empty());
    bool found7 = false;
    for (const auto &r : rep) {
      if (r.pinIndex == 7 && r.presentInCircuit)
        found7 = true;
    }
    assert(found7);
  }

  std::printf("ALL PIN HANDLING & THERMAL TESTS PASSED!\n");
  return 0;
}
