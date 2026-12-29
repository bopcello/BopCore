#pragma once

struct SampleProg {
    const char* name;
    const char* mcuId;
    int editorLang;   // 0=ASM, 1=C/INO, 2=Python, 3=Rust
    int circuitMode;  // 0=Gpio0Led, 1=Esp32Bridge, 2=Mega1008, 3=Preset4Motor, 4=Matrix4x4, 5=I2cBus, 6=Preset1RC_Gpio0, 7=8051Ports
    const char* code;
};

static const SampleProg SAMPLES[] = {
    {
        "1. ESP32 Omnibridge: Camera, 4-Corner Touch, Mic, DAC, WiFi & BLE",
        "esp32",
        1, // Arduino .ino / C++
        1, // Esp32Bridge circuit (GPIO2 LED + DAC15 Speaker)
        "// BopCore Showcase 1: Full Windows Host Hardware Bridge (ESP32)\r\n"
        "// Open Virtual Sensors (Ctrl+Shift+S) & Circuit Studio (Ctrl+Shift+C)\r\n"
        "void setup() {\r\n"
        "    Serial.begin(115200);\r\n"
        "    pinMode(2, OUTPUT);\r\n"
        "}\r\n\r\n"
        "void loop() {\r\n"
        "    int cam = readCamera();\r\n"
        "    int mic = readMicADC();\r\n"
        "    int touch = readKeyboard();\r\n"
        "    int wf = wifiStatus();\r\n"
        "    int ble = bleStatus();\r\n"
        "    int dacOut = mic + 512;\r\n"
        "    writeDAC(dacOut);\r\n"
        "    digitalWrite(2, HIGH);\r\n"
        "    delay(50);\r\n"
        "    digitalWrite(2, LOW);\r\n"
        "    delay(50);\r\n"
        "    Serial.println(\"ESP32_OMNIBRIDGE_ACTIVE\");\r\n"
        "}\r\n"
    },
    {
        "2. Polyglot Calculator: Identical ASM Across C/Py/Rust/INO (STM32F4)",
        "stm32f407vg",
        2, // MicroPython
        0, // Preset 0 (GPIO0 LED)
        "# BopCore Showcase 2: Standard MicroPython -> ARM Cortex-M4 ASM\r\n"
        "# Try Translate -> To Embedded C / Rust / Arduino .ino and hit F7!\r\n"
        "from machine import Pin\r\n\r\n"
        "a = 15\r\n"
        "b = 27\r\n"
        "total = a + b\r\n"
        "diff = b - a\r\n"
        "prod = a * 2\r\n"
        "Pin(0, Pin.OUT).value(1)\r\n"
        "print(\"CALC_42\")\r\n"
    },
    {
        "3. 1,008-Component Mega-Circuit & Live Oscilloscope (ATmega328P)",
        "atmega328p",
        1, // Arduino .ino
        2, // Mega1008 (1,008-component parallel LED/Resistor/RC array + Scope)
        "// BopCore Showcase 3: 1,008-Component MNA Circuit & Live Oscilloscope\r\n"
        "// Press Ctrl+Shift+C and hit F5 (Run) to see live switching waves!\r\n"
        "void setup() {\r\n"
        "    Serial.begin(115200);\r\n"
        "    pinMode(0, OUTPUT);\r\n"
        "}\r\n\r\n"
        "void loop() {\r\n"
        "    digitalWrite(0, HIGH);\r\n"
        "    delay(40);\r\n"
        "    digitalWrite(0, LOW);\r\n"
        "    delay(40);\r\n"
        "}\r\n"
    },
    {
        "4. PWM Servo & NPN DC Motor Driver Stage (LPC2148)",
        "lpc2148",
        1, // Embedded C
        3, // Preset 4 Motor + McuPin 0
        "// BopCore Showcase 4: PWM Sweep & NPN DC Motor Driver (LPC2148)\r\n"
        "// Press Ctrl+Shift+C and click Gate Switch to spin the DC Fan!\r\n"
        "#include <stdint.h>\r\n\r\n"
        "int main(void) {\r\n"
        "    int duty = 64;\r\n"
        "    while (1) {\r\n"
        "        analogWrite(0, duty);\r\n"
        "        delay(30);\r\n"
        "        duty = duty + 32;\r\n"
        "    }\r\n"
        "    return 0;\r\n"
        "}\r\n"
    },
    {
        "5. 4x4 Hardware Keyboard Matrix Scanner (RP2040)",
        "rp2040",
        2, // MicroPython
        4, // 4x4 Matrix pins
        "# BopCore Showcase 5: Real 4x4 Electrical Row/Col Matrix Scan (RP2040)\r\n"
        "# Open Project Manager (Ctrl+Shift+P) to click keys on the 4x4 Matrix!\r\n"
        "from machine import Pin\r\n\r\n"
        "while True:\r\n"
        "    Pin(0, Pin.OUT).value(0)\r\n"
        "    Pin(1, Pin.OUT).value(1)\r\n"
        "    Pin(2, Pin.OUT).value(1)\r\n"
        "    Pin(3, Pin.OUT).value(1)\r\n"
        "    col = readKeyboard()\r\n"
        "    Pin(0, Pin.OUT).value(1)\r\n"
        "    Pin(1, Pin.OUT).value(0)\r\n"
        "    print(\"MATRIX_SCAN_ACTIVE\")\r\n"
    },
    {
        "6. I2C Bus & Line Capacitance Integrity Lab (ESP32-C3 RISC-V)",
        "esp32c3",
        2, // MicroPython
        5, // I2C Pull-Up + Capacitance Bus
        "# BopCore Showcase 6: Continuous I2C Bus & Line Capacitance Lab (ESP32-C3)\r\n"
        "# Circuit: 3.3V -> 4.7k Pull-Up -> Bus Cap (50pF) -> GND.\r\n"
        "# Open Ctrl+Shift+C to watch live ngspice/MNA rise-time on the Scope!\r\n"
        "from machine import Pin, I2C\r\n\r\n"
        "i2c = I2C(0, freq=400000)\r\n\r\n"
        "while True:\r\n"
        "    i2c.writeto(0x3C, b'\\x00')\r\n"
        "    Pin(4, Pin.OUT).value(1)\r\n"
        "    Pin(4, Pin.OUT).value(0)\r\n"
        "    print(\"I2C_TX_LOOP\")\r\n"
    },
    {
        "7. Real SDCC C -> Intel HEX 8051 Firmware (AT89C51)",
        "at89c51",
        1, // Real 8051 C
        7, // 8051 P0 + P1 LEDs
        "/* BopCore Showcase 7: Genuine SDCC (-mmcs51) C -> Intel HEX */\r\n"
        "/* Compiles directly via bundled sdcc.exe on F7! */\r\n"
        "#include <8051.h>\r\n\r\n"
        "void main(void) {\r\n"
        "    unsigned char a = 20;\r\n"
        "    unsigned char b = 22;\r\n"
        "    P0 = 0x01;\r\n"
        "    P1 = a + b;\r\n"
        "    while (1) {\r\n"
        "        P0 = ~P0;\r\n"
        "    }\r\n"
        "}\r\n"
    },
    {
        "8. Automotive TriCore Sensor Fusion: Temp, ToF, IMU & Pressure (TC397)",
        "tc397",
        3, // Embedded Rust
        6, // Preset 1 RC Scope
        "// BopCore Showcase 8: Embedded Rust Sensor Fusion (Infineon AURIX TC397)\r\n"
        "// Open Virtual Sensors (Ctrl+Shift+S) & set Sine/Triangle waveforms!\r\n"
        "fn main() {\r\n"
        "    loop {\r\n"
        "        let mut temp = readTemp();\r\n"
        "        let mut tof = readToF();\r\n"
        "        let mut imu = readIMU();\r\n"
        "        let mut press = readPressure();\r\n"
        "        let mut pot = readPot();\r\n"
        "        gpio_write(0, 1);\r\n"
        "        gpio_write(0, 0);\r\n"
        "        println!(\"TC397_FUSION_OK\");\r\n"
        "    }\r\n"
        "}\r\n"
    },
    {
        "9. Multi-MCU Mixed-Signal Grid: AC->3 Rails, Level Shifters & 3 MCUs",
        "stm32f407vg",
        1, // Embedded C
        8, // Multi-MCU AC->Transformer->Bridge->3 Rails (5V/3.3V/1.8V) + Level Shifters + 3 MCUs
        "// BopCore Showcase 9: Multi-MCU Mixed-Signal Power Grid (3 MCUs)\r\n"
        "// AC Sine -> Transformer -> Bridge Rectifier -> 3 DC Rails (5V, 3.3V, 1.8V)\r\n"
        "// + Decoupling Caps, MOSFET & Zener Level Shifters, and 3 Live MCUs!\r\n"
        "// Open Circuit Studio (Ctrl+Shift+C) and hit F5 (Run) to watch all 3 MCUs!\r\n"
        "#include <stdint.h>\r\n\r\n"
        "int main(void) {\r\n"
        "    while (1) {\r\n"
        "        digitalWrite(0, 1);  // 3.3V Heartbeat LED\r\n"
        "        digitalWrite(3, 1);  // 3.3V -> 1.8V Zener Level Shifter to ESP32-C3\r\n"
        "        delay(30);\r\n"
        "        digitalWrite(0, 0);\r\n"
        "        digitalWrite(3, 0);\r\n"
        "        delay(30);\r\n"
        "    }\r\n"
        "    return 0;\r\n"
        "}\r\n"
    }
};

static constexpr int NUM_SAMPLES = sizeof(SAMPLES) / sizeof(SAMPLES[0]);
