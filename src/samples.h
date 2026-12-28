#pragma once

struct SampleProg {
    const char* name;
    const char* mcuId;
    int editorLang;   // 0=ASM, 1=C/INO, 2=Python, 3=Rust
    int circuitMode;  // 0=Preset0, 1=Esp32Bridge, 2=Mega1008, 3=Preset4Motor, 4=Matrix4x4, 5=I2cBus, 6=Preset1RC
    const char* code;
};

static const SampleProg SAMPLES[] = {
    {
        "1. ESP32 Omnibridge: Camera, 4-Corner Touch, Mic, DAC, WiFi & BLE",
        "esp32",
        1, // C / Arduino .ino
        1, // Esp32Bridge circuit (GPIO2 LED + DAC15 Buzzer + Touch/Button)
        "// BopCore Showcase 1: Full Windows Host Hardware Bridge on ESP32\r\n"
        "// Open Virtual Sensors (Ctrl+Shift+S) & Circuit Studio (Ctrl+Shift+C)!\r\n"
        "//   - Webcam Luma -> readCamera()\r\n"
        "//   - PC Microphone -> readMicADC()\r\n"
        "//   - PC Speakers <- writeDAC(sample)\r\n"
        "//   - 4-Corner Touchpad / Keys -> readKeyboard() (bits 0..3 = Touch0..3)\r\n"
        "//   - PC Wi-Fi & Bluetooth -> wifiStatus() / bleStatus()\r\n"
        "\r\n"
        "cam = readCamera()\r\n"
        "mic = readMicADC()\r\n"
        "touch = readKeyboard()\r\n"
        "wf = wifiStatus()\r\n"
        "ble = bleStatus()\r\n"
        "dac_out = mic + 512\r\n"
        "writeDAC(2048)\r\n"
        "gpio 2 = HIGH\r\n"
        "Serial.println(\"ESP32_OMNIBRIDGE_READY\")\r\n"
    },
    {
        "2. Polyglot Calculator: Identical ASM Across C/Py/Rust/INO (STM32F4)",
        "stm32f407vg",
        2, // Python
        0, // Preset 0 (GPIO0 LED)
        "# BopCore Showcase 2: Any-Language to Identical Target ASM (STM32F407VG)\r\n"
        "# Try Translate -> To Embedded C / Rust / Arduino .ino / Spin2 and hit F7!\r\n"
        "# Every language lowers to identical ARM Cortex-M4 arithmetic & GPIO code.\r\n"
        "\r\n"
        "a = 15\r\n"
        "b = 27\r\n"
        "sum = a + b\r\n"
        "diff = b - a\r\n"
        "prod = a * 2\r\n"
        "gpio 0 = HIGH\r\n"
        "print(\"CALC_42\")\r\n"
    },
    {
        "3. 1,008-Component Mega-Circuit & Live Oscilloscope (ATmega328P)",
        "atmega328p",
        1, // C / Arduino .ino
        2, // Mega1008 (1,008-component parallel LED/Resistor/RC array + Scope)
        "// BopCore Showcase 3: 1,008-Component MNA Circuit & Live Oscilloscope\r\n"
        "// Press Ctrl+Shift+C to inspect 1,008 live parts + 2-channel Scope!\r\n"
        "\r\n"
        "digitalWrite(0, HIGH)\r\n"
        "Serial.println(\"MEGA_1008_ACTIVE\")\r\n"
    },
    {
        "4. PWM Servo & NPN DC Motor Driver Stage (LPC2148)",
        "lpc2148",
        1, // C / Arduino .ino
        3, // Preset 4 Motor + McuPin 0
        "// BopCore Showcase 4: PWM Duty Control & NPN DC Motor Driver (LPC2148)\r\n"
        "// Press Ctrl+Shift+C and click the Gate Switch to spin the DC Fan!\r\n"
        "\r\n"
        "analogWrite(0, 192)\r\n"
        "gpio 0 = HIGH\r\n"
    },
    {
        "5. 4x4 Hardware Keyboard Matrix Scanner (RP2040)",
        "rp2040",
        2, // Python
        4, // 4x4 Matrix pins
        "# BopCore Showcase 5: 4x4 Electrical Keyboard Matrix Scan (RP2040)\r\n"
        "# Open Project Manager (Ctrl+Shift+P) to click the 4x4 Virtual Keypad!\r\n"
        "\r\n"
        "gpio 0 = LOW\r\n"
        "kbd = readKeyboard()\r\n"
        "print(\"MATRIX_SCAN_READY\")\r\n"
    },
    {
        "6. I2C Bus & Line Capacitance Integrity Lab (ESP32-C3 RISC-V)",
        "esp32c3",
        2, // Python
        5, // I2C Pull-Up + Capacitance Bus
        "# BopCore Showcase 6: I2C Bus & Line Capacitance Rise-Time Lab (ESP32-C3)\r\n"
        "# Circuit has 3.3V -> 4.7k Pull-Up -> I2C Bus Cap (50pF) -> GND.\r\n"
        "# Open Ctrl+Shift+C to watch ngspice/MNA rise-time vs bus capacitance!\r\n"
        "\r\n"
        "i2c.writeto(0x3C, b'\\x00')\r\n"
        "gpio 4 = HIGH\r\n"
        "print(\"I2C_BUS_OK\")\r\n"
    },
    {
        "7. Real SDCC C -> Intel HEX 8051 Firmware (AT89C51)",
        "at89c51",
        1, // C
        0, // Preset 0
        "/* BopCore Showcase 7: Real Bundled SDCC (-mmcs51) -> Intel HEX */\r\n"
        "/* Hit F7 to compile with bundled sdcc.exe and run on Intel 8051! */\r\n"
        "\r\n"
        "gpio 0 = HIGH\r\n"
        "a = 20\r\n"
        "b = 22\r\n"
        "res = a + b\r\n"
    },
    {
        "8. Automotive TriCore Sensor Fusion: Temp, ToF, IMU & Pressure (TC397)",
        "tc397",
        3, // Rust
        6, // Preset 1 RC Scope
        "// BopCore Showcase 8: Embedded Rust Sensor Fusion on Infineon AURIX TC397\r\n"
        "// Open Virtual Sensors (Ctrl+Shift+S) & set Sine/Triangle waveforms!\r\n"
        "\r\n"
        "fn main() {\r\n"
        "    let mut temp = readTemp();\r\n"
        "    let mut tof = readToF();\r\n"
        "    let mut imu = readIMU();\r\n"
        "    let mut press = readPressure();\r\n"
        "    let mut pot = readPot();\r\n"
        "    gpio 0 = HIGH\r\n"
        "    println!(\"TC397_FUSION_OK\");\r\n"
        "}\r\n"
    }
};

static constexpr int NUM_SAMPLES = sizeof(SAMPLES) / sizeof(SAMPLES[0]);
