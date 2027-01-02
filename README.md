<div align="center">

<img src="assets/app_icon.png" alt="BopCore Logo" width="128" height="128" />

# BopCore

**Universal Microcontroller Emulator, Bundled Compiler Suite, ngspice/MNA Circuit Studio & Windows Hardware Bridge**

[![Platform](https://img.shields.io/badge/platform-Windows%20x64-0078D6?style=flat-square&logo=windows)](https://github.com/bopcello/BopCore/releases/latest)
[![Release](https://img.shields.io/github/v/release/bopcello/BopCore?style=flat-square&color=38BDF8)](https://github.com/bopcello/BopCore/releases/latest)
[![Components](https://img.shields.io/badge/Components-29%2C104%2B%20Unified%20DB-22C55E?style=flat-square)](#-tinkercad-style-circuit--ngspice-studio)
[![MCUs](https://img.shields.io/badge/MCUs-124%20Devices%20(Multi--MCU)-22C55E?style=flat-square)](#-supported-microcontroller-families)
[![Circuit Sim](https://img.shields.io/badge/Circuit-ngspice%20%2B%20MNA%20%2B%20DX11%20ImGui-38BDF8?style=flat-square)](#-tinkercad-style-circuit--ngspice-studio)
[![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C?style=flat-square&logo=cplusplus)](src/main.cpp)
[![Installer](https://img.shields.io/badge/installer-WiX%20MSI%20x64-0F172A?style=flat-square)](scripts/build_msi.ps1)
[![License: MIT](https://img.shields.io/badge/license-MIT-22C55E?style=flat-square)](LICENSE)

[Download Latest MSI](https://github.com/bopcello/BopCore/releases/latest) · [Website](https://bopcello.github.io/BopCore/) · [Circuit & ngspice Studio](#-tinkercad-style-circuit--ngspice-studio) · [Project Manager & PinRouter](#-project-manager-pin-database--importers) · [Bundled Compilers](#-bundled-compilers--any-to-any-language-handler) · [MCU Catalog](#-supported-microcontroller-families)

</div>

---

## 📦 Component Database Setup & Contributor Workflow

BopCore's active simulation database (`component_database/components.sqlite`) contains **only simulation-ready, verified components** (schema `v2.2.0`, 2.29 MB — 37 core generic simulation models, 26 backed generic templates, 36 datasheet-verified exact MPN/package variants, and 41 verified physical catalog entries). To keep the repository GitHub-compatible, the SQLite file is ignored by Git and distributed as deterministic raw binary chunks with SHA-256 verification in `component_database/chunks/`.

### Initial setup (Windows, macOS, Linux)

```bash
# Reconstruct and verify component_database/components.sqlite from chunks
python scripts/db/assemble_database.py

# Verify chunks and existing database without rewriting
python scripts/db/assemble_database.py --verify

# Reconstruct to a custom output path
python scripts/db/assemble_database.py --output path/to/components.sqlite
```

`build.bat` automatically runs `python scripts/db/assemble_database.py --if-missing` before compiling `BopCore.exe` when `component_database/components.sqlite` is absent.

### Updating & releasing database changes

Make changes through versioned migration or ingestion scripts (never hand-edit the binary SQLite file), then run:

```bash
python scripts/db/prepare_database_release.py
```

This runs quality gates (SQLite integrity, foreign keys, zero unverified catalog entries, variant provenance), splits into raw binary chunks (`<= 90,000,000` bytes each), updates `component_database/chunks/manifest.json`, reassembles to a temporary file, and verifies byte-for-byte SHA-256 identity. See [SIMULATION_READINESS_PRUNING_REPORT.md](docs/SIMULATION_READINESS_PRUNING_REPORT.md) for full before/after pruning details.

---

## 🎬 Live Circuit & Multi-MCU Co-Simulation

<div align="center">
  <img src="docs/assets/circuit_flow.gif" alt="BopCore v5.5.0 Circuit Studio Current Flow" width="88%" />
  <p><em>Sample 9: AC Sine → Transformer → Bridge Rectifier → 3 DC Rails (5V, 3.3V, 1.8V) → 3 Live MCUs + MOSFET &amp; Zener Level Shifters with real-time current flow &amp; thermal telemetry.</em></p>
</div>

---

## ✨ What Makes BopCore Unique

Most embedded tools force you to choose between vendor-locked IDEs (Keil, MPLAB X), standalone schematic/SPICE tools (KiCad, LTspice, PSpice), or logic-only sandboxes (Logisim). **BopCore v6.0.0** unites firmware, analog/power/digital circuits, thermal physics, live **Debug Mode**, a **DB-driven v2 Component & Board Library** (1,291+ boards, 124 MCUs, 36 verified variants with evidence tiers), and real PC hardware inside one native Win32 + DirectX 11 desktop workspace:

- **Debug Mode (`Ctrl+Shift+D`) — Zero-Cost When Off** — Tabbed **`Registers` | `Trace` | `Explorer`** pane backed by `DebugController` (`IDebugHook` fast path detached when OFF):
  - **Live Register Trace** with change-only history during both single-step and `Run`, register filter, `Clear`, and `Copy CSV`.
  - **MCU Explorer** backed by `components.sqlite`: real Flash storage usage check (`OK` / `OVERFLOW`), full Memory Map, project Source Group (double-click to open), and real **Startup / Boot Code** viewer for all 124 MCUs.
  - **Conditional Breakpoints, Hit Counts & `MemSpace`-Aware Watchpoints** (`Unified`, `Code`, `IRAM`, `XRAM`, `SFR`, `IO` for Harvard cores like 8051; `Write` / `Read` / `Read/Write` / `Change`).
  - **Circuit-Aware Breakpoints** — halt every MCU and the circuit solver together when a node crosses a voltage threshold, a component exceeds current/`Tj`, or an SOA fault trips.
  - **Peripheral Bitfields, Execution Trace, Fault Checks, Coverage & Profiler (`Exact` vs. `Est.`), IRQ Monitor, and State Snapshots & Diff** (using side-effect-free `peekMem*`).

- **29,104+ Unified Component Database (`component_database/components.sqlite`)** — Every core primitive and 29k+ real-world **SPICE models, KiCad symbols (with 518k+ pins), STM32 MCUs, PlatformIO boards, pandapower grid elements, FEMM magnetic cores, OpenPLC targets, and Xilinx 7 FPGAs** are unified into a single SQLite `component_catalog` organized into **8 clean category tabs** (`All`, `Passives`, `Power & Sources`, `Semiconductors`, `Analog ICs`, `Digital Logic`, `Actuators & I/O`, `Power Grid`, `MCU Interface`). Update the database alone to ship new parts without recompiling!
- **Multi-MCU Co-Simulation & Sample 9** — Run **multiple MCUs simultaneously** on different voltage rails (`5V`, `3.3V`, `1.8V`) in the same circuit! Sample 9 demonstrates an AC sine source, step-down transformer, diode bridge rectifier, 1000µF bulk filter, 3 regulated DC rails with decoupling capacitors, **3 live MCUs** (`STM32F407VG`, `ATmega328P`, `ESP32-C3`), a BSS138 MOSFET bidirectional level shifter, a 1.8V Zener clamp level shifter, and an NPN motor/buzzer stage.
- **Live Thermal & Safe Operating Area (SOA) Physics** — Real-time junction temperature (`Tj`), `RthJA`, `PdMax`, and thermal/overpower fault detection across 29,098+ thermal specs — including `Optocoupler`, `DiodeBridge`, `Varistor`, `RelaySwitch`, `Transformer`, MOSFET/JFET/BJT conduction physics, and MCU active thermal throttling (`WARN` / `ACTIVE` / `SHUTDOWN`).
- **124+ Microcontrollers Across Every Major Architecture** — Searchable Library Explorer (`Ctrl+Shift+L`) covering 8-bit, 16-bit, 32-bit ARM Cortex-M, Xtensa, RISC-V, Automotive TriCore/RX/RH850/PowerPC, MIPS32 PIC32, TI C2000 DSP, and Parallax Propeller — **every device elevated to Tier 1 or Tier 2 live execution**.
- **Tinkercad-Style Circuit & ngspice Mixed-Signal Studio (`Ctrl+Shift+C`)** — Hardware-accelerated **DirectX 11 + Dear ImGui + `imgui-node-editor`** schematic canvas coupled to **bundled `ngspice.dll` + XSPICE** mixed-signal simulation (with built-in MNA fallback), animated LED/motor/buzzer visuals, **unlimited-channel LTspice-style oscilloscope** (`V`, `I`, `P` click-to-probe), **high-resolution offline transient runs (`1ps` to `1Ts`)** with **CSV/SVG graph export**, 6+ instant presets, and `.bopckt` persistence.
- **MCU Pinout & Datasheet Database + Bidirectional `PinRouter`** — Real electrical specifications (`VCC`, `VREF`, `VIL`/`VIH`, ADC resolution & kSPS, DAC bits, 5V tolerance, port registers) with custom `.csv`/`.json`/`.svd`/`.xml`/`.atdf` import and live pin-to-circuit coupling.
- **`.bopproj` XML Project Wrapper & Zero-Rebuild Firmware Cache** — Self-contained `.bopproj` project files (with Windows Explorer file association) that store sources, circuit netlists, pin bindings, HID matrix configs, and SHA-256-verified compiled binaries for instant zero-rebuild execution.
- **Industry-Wide Project & Schematic Importers** — Open or import **Keil, STM32CubeMX, PlatformIO, Arduino, MPLAB X, Zephyr, Fritzing (`.fzz`), Wokwi (`diagram.json`), Logisim (`.circ`), LTspice (`.asc`), SPICE (`.cir`), KiCad (`.kicad_sch`), Eagle (`.sch`), S-Record (`.srec`/`.s19`), and ELF32 (`.elf`)**, plus export to SPICE, KiCad, and Wokwi.
- **Direct Host Keyboard, MIDI & Custom `R×C` Matrix Input (`Ctrl+Shift+P`)** — Enumerate WinMM MIDI devices, capture keys live (`Capture Key`), simulate custom `R×C` matrices (`COL2ROW` / `ROW2COL` / `NONE`) with built-in PCB presets (`Satisfaction75 Rev2`, `Broccoli Board`, `SKYWAY-96`), or bind directly to MCU GPIO pins.
- **Bundled Native MCU Compilers + Intel HEX Pipeline** — Ships with portable **TinyCC (`tcc`)**, **SDCC (`8051`, `STM8`, `Z80`, `PIC14`, `Padauk`)**, **Arduino CLI (`arduino-cli`)**, and **`ngspice.dll` + XSPICE** right inside the installer, plus automatic probing of `arm-none-eabi-gcc`, `avr-gcc`, `riscv32-unknown-elf-gcc`, `rustc`, `python`, `Renode`, and `QEMU`.
- **Any-Language to Any-Language Handler** — Write firmware in **Rust**, **MicroPython**, **Arduino (`.ino`)**, **Embedded C**, **Propeller Spin2**, or **Assembly**, translate between any of them on the fly, or hit **Build (`F7`)** to compile & execute on the active MCU.
- **Host Hardware Bridging & Virtual Sensor Studio (`Ctrl+Shift+S`)** — Bridge emulated MCU peripherals directly to your PC's **Microphone (ADC)**, **Speakers (DAC)**, **Webcam (CSI Luma)**, **Wi-Fi (Sandboxed WinSock2)**, **Bluetooth/BLE**, **Keyboard**, and **USB / COM Ports**, or inject live **Temperature, Humidity, IR/NEC, ToF, 3-Axis IMU, Lux, Pressure, and Potentiometer** waveforms.
- **Offline User Manual (`F1`), Persistent Views & Expanded Help** — Bundled offline HTML User Manual (`docs/USER_MANUAL.html`), **View** dropdown with Registry-backed Save/Restore/Reset layouts, expanded **About** catalog statistics, and flicker-free atomic window/splitter resizing.
- **USB & Serial Driver Hub (`Ctrl+Shift+U`)** — Hot-plug USB VID:PID detection (`FTDI`, `CP210x`, `CH340/341`, `ST-Link`, `RP2040`, `ESP32`, `Arduino`, `J-Link`, `Microchip`) with bundled Microsoft-signed inbox `WinUSB.sys` INF template and PowerShell driver helper.

---

## 🗄️ Database v2 & Library Browser (v6.0.0)

<div align="center">
  <img src="docs/assets/v6_demo.gif" alt="BopCore v6.0.0 Database v2 & Library Browser Demo" width="88%" />
  <p><em>Live capture of BopCore v6.0.0: full IDE workspace, DB-backed MCU Library (124 MCUs loaded directly from SQLite), and Circuit Studio with <code>Library Explorer (Ctrl+K)</code>.</em></p>
</div>

<p align="center">
  <img src="docs/assets/v6_ide_main.png" alt="BopCore v6.0.0 Main Workspace" width="54%" />
  <img src="docs/assets/v6_library_browser.png" alt="BopCore v6.0.0 DB-Backed MCU Library" width="44%" />
</p>

- **Single Source of Truth**: Updating `source/` and rebuilding (`scripts/db/build_v2.py`) updates the whole app — `core.sqlite`, `models-audit-pending.sqlite`, `mcu.sqlite` (with all **1,291 platform boards** + **59 OpenPLC boards**), and `manifest.json` with deterministic `logical_content_hash`.
- **Evidence-Tiered Facts**: `STRICT` SQLite schema (`PRAGMA user_version = 2`), derived `conflict` view, static SPICE `safe` gate, exact-MPN look-alike isolation (`1N4148W` ≠ `1N4148`, `IRFZ44NS` ≠ `IRFZ44NPbF`), and three-state `DbResolver::check` (`Ok` / `Violated` / `NotChecked`).

---

## 🐞 Debug Mode (v5.5.0)

<div align="center">
  <img src="docs/assets/debug_mode_demo.gif" alt="BopCore v5.5 Debug Mode Demo" width="88%" />
  <p><em>Live capture of Debug Mode running at 8 Hz on LPC2148 across Registers, Trace, and Explorer tabs.</em></p>
</div>

<p align="center">
  <img src="docs/assets/debug_mode_registers.png" alt="Debug Mode Registers Tab" width="32%" />
  <img src="docs/assets/debug_mode_trace.png" alt="Debug Mode Trace Tab" width="32%" />
  <img src="docs/assets/debug_mode_explorer.png" alt="Debug Mode Explorer Tab" width="32%" />
</p>

---

## ⚡ Tinkercad-Style Circuit & ngspice Studio

Press **`Ctrl+Shift+C`** (or **Peripherals → Interactive Circuit & MNA Simulator...**) to open BopCore's DirectX 11 + Dear ImGui node-editor studio:

- **Dual Physics Backends (`ngspice` + MNA)**: Runs real **`ngspice.dll` + XSPICE** mixed-signal netlist solves alongside BopCore's fast MNA DC + Backward-Euler transient & digital logic solver.
- **Live MCU ↔ Circuit Coupling via `PinRouter`**: Connect **MCU GPIO / ADC / DAC pins** directly to resistors, LEDs, transistors, motors, buzzers, and potentiometers; wires and nodes color-code dynamically by voltage (`5V`, `3.3V`, intermediate, `0V`), and circuit voltages feed back into MCU digital inputs and datasheet-quantized ADC channels.
- **Unlimited-Channel LTspice-Style Oscilloscope & High-Res Graph (`1ps`–`1Ts`)**:
  - **Probe Anything**: Toggle **Probe Mode** (or right-click any wire, pin, or component) to plot unlimited **Voltage `V`**, **Current `I`** (`Shift+Click`), or **Power `P`** (`Alt+Click`) channels with auto-assigned high-contrast colors, visibility toggles, mouse-wheel X-zoom, drag pan, and hover crosshair readouts.
  - **High-Res Offline Transient**: Run isolated `ngspice` or MNA transient sweeps from **`1ps` to `1Ts`** (`Start`, `Stop`, `Step`) without disturbing the live real-time simulation, then export publication-ready **vector `.svg` graphs** or **`.csv` data**.
- **6 Instant Presets + `.bopckt` Persistence**:
  1. `MCU GPIO0 Blink -> 220 Ohm -> LED -> GND`
  2. `RC Low-Pass Filter & Oscilloscope Step Response`
  3. `Pushbutton Switch + Pull-Down + LED + Buzzer`
  4. `Potentiometer Voltage Divider + Analog Readout`
  5. `NPN Transistor DC Motor Driver Stage`
  6. `Logic Gate Playground (AND / OR / XOR / NOT)`

---

## 📦 Project Manager, Pin Database & Importers

Press **`Ctrl+Shift+P`** (or **Project → Project Manager, Datasheet & Matrix...**) to manage self-contained projects, datasheets, and HID matrices:

- **`.bopproj` XML Project Format**: Packages firmware sources, target MCU/clock/VCC settings, circuit schematics, pin bindings, keyboard matrix layout, and a **SHA-256-verified firmware cache** (`<firmware_cache>` + `<flat_binary>`) so reopening a project runs immediately without rebuilding until source code changes. Double-click `.bopproj` files in Windows Explorer to open them directly in BopCore.
- **MCU Datasheet & Pin Database**: Inspect package pinouts, alternate functions, ADC bit depth/sample rate, DAC channels, `VIL`/`VIH` thresholds, and 5V tolerance, or import custom datasheets (`.csv`, `.json`, `.svd`, `.xml`, `.atdf`).
- **Industry Importers & Exporters**:
  - **Projects & Firmware**: Keil, STM32CubeMX, PlatformIO, Arduino, MPLAB X, Zephyr, Motorola S-Record (`.srec`/`.s19`), ELF32 (`.elf`).
  - **Schematics & Netlists**: Fritzing (`.fzz`, including embedded `.ino`), Wokwi (`diagram.json`), Logisim (`.circ`), LTspice (`.asc`), SPICE (`.cir`), KiCad (`.kicad_sch`), Eagle (`.sch`).
  - **Exports**: SPICE netlists (`.cir`), KiCad netlists, and Wokwi `diagram.json`.
- **Direct Host / MIDI / Custom `R×C` Keyboard Matrix Studio**: Configure custom row/column pins, diode direction (`COL2ROW`/`ROW2COL`/`NONE`), WinMM MIDI input devices, live `Capture Key` mapping, and standardized PCB presets (`Satisfaction75 Rev2` `5×15`, `Broccoli Board` `9×10`, `SKYWAY-96` `6×19`).

---

## 🛠️ Bundled Compilers & Any-to-Any Language Handler

Use the **Translate** menu or write directly in your favorite language and press **`F7` (Build / Compile / Assemble)**:

1. **Bundled Out-of-the-Box Toolchains (`Toolchains\`)**:
   - **SDCC (`sdcc`)**: Compiles C firmware to Intel HEX (`.ihx`) for Intel MCS-51 (`8051`/`AT89C51`/`EFM8`/`N76E003`), `STM8`, `Z80`, `PIC14`, and `Padauk`.
   - **TinyCC (`tcc`)**: Instant C compiler for syntax validation and host builds.
   - **Arduino CLI (`arduino-cli`)**: Compiles `.ino` sketches for AVR, ESP32, RP2040, STM32, SAMD, and RA4M1 boards.
   - **ngspice (`ngspice.dll` + XSPICE)**: Bundled Windows x64 shared library and mixed-signal code models for SPICE simulation.
2. **Auto-Detection + Scintilla/Lexilla Syntax Highlighting**: `ASM (.s/.asm)`, `C / C++ / Arduino (.ino)`, `MicroPython (.py)`, `Rust (.rs)`, `Linker / Make`, `SVD / XML`, `JSON`, and `Plain Text`.
3. **Cross-Language Transpiler**: Convert any source snippet cleanly between **ARMv4T ASM**, **8051 ASM**, **AVR8 ASM**, **Z80 ASM**, **RISC-V RV32 ASM**, **Embedded C**, **Arduino `.ino`**, **MicroPython**, **Embedded Rust**, and **Propeller Spin2**.
4. **Hardware & Sensor Bridge Built-ins**: Calls like `readTemp()`, `readToF()`, `readIR()`, `readMicADC()`, `writeDAC(...)`, `digitalWrite(...)`, and `Serial.println(...)` automatically lower to the active MCU's registers or BopBridge MMIO (`0xE0100000`).
5. **Toolchain Probe**: `Translate → Probe Installed Toolchains...` reports bundled compilers (`Toolchains\`), cached packs (`%LOCALAPPDATA%\bopcello\BopCore\packs\`), and system `PATH` tools.

---

## 🧩 Supported Microcontroller Families

| Category | Families & Representative Parts | Built-In / Companion Engine |
| :--- | :--- | :--- |
| **8-Bit Classic & Low-Power** | **Intel MCS-51**: `8051`, `AT89C51`, `AT89S52`, `EFM8 Busy/Sleepy Bee`, `N76E003`, `MS51`<br>**Microchip AVR**: `ATmega328P`, `ATmega2560`, `ATmega32U4`, `ATtiny85`, `ATtiny13A`, `AVR128DA48`, `AVR64DD32`<br>**Microchip PIC**: `PIC16F877A`, `PIC16F84A`, `PIC16F18877`, `PIC18F4550`, `PIC18F47Q10`, `PIC10F200`<br>**STMicro STM8**: `STM8S003F3`, `STM8S103F3`, `STM8L152C6`<br>**Specialized**: `Zilog Z80`, `Z8 Encore!`, `68HC05/08/11/S08`, `Padauk PMS150C`, `PSoC 1 (M8C)` | `Mcs51Engine`, `Avr8Engine` (+ `simavr`), `Z80Engine`, `UniversalEngine` (+ `gpsim`, `stm8-emu`, `sdcc`) |
| **16-Bit & DSP** | **TI MSP430**: `MSP430G2553`, `MSP430F5529`, `MSP430FR5994`<br>**Microchip PIC24/dsPIC**: `PIC24FJ128GA010`, `dsPIC33FJ128MC802`, `dsPIC33CK256MP508`<br>**Renesas RL78**: `RL78/G13`, `RL78/G14`, `RL78/G23`<br>**Legacy 16-bit**: `Intel 8096 / MCS-96`, `Infineon C166 / XC166`, `68HC12 / HCS12 / S12X` | `UniversalEngine` (+ `msp430-emu`) |
| **32-Bit ARM & Cortex-M** | **NXP**: `LPC2148`, `LPC2129`, `LPC1768`, `LPC55S69`, `i.MX RT1062 (Teensy 4.x)`, `K64F`, `KL25Z`, `MCX N947`<br>**STMicro STM32**: `F030`, `F103C8T6 (Blue Pill)`, `G071`, `C011`, `F407VG`, `F411CE (Black Pill)`, `F746`, `H743`, `H750`, `L053`, `L476`, `U575`, `WB55`, `WL55`<br>**Microchip SAM**: `ATSAMD21G18`, `ATSAMD51J19`, `ATSAM3X8E`, `ATSAME70`<br>**TI ARM**: `TM4C123GH6PM`, `MSPM0G3507`, `CC2652R`, `CC1352P`<br>**Raspberry Pi**: `RP2040`, `RP2350`<br>**Nordic**: `nRF52832`, `nRF52840`, `nRF5340`, `nRF9160`<br>**Renesas RA**: `RA2E1`, `RA4M1 (Uno R4)`, `RA6M5`, `RA8M1`<br>**Infineon / SiLabs / Nuvoton / GD**: `PSoC 4/6`, `XMC1100/4500`, `TRAVEO T2G`, `EFM32`, `EFR32`, `M031/M487`, `GD32F103/F407` | `Arm7Engine` (+ `Renode` / `QEMU` + `cmsis-svd-data`) |
| **32-Bit Xtensa & RISC-V** | **Espressif Xtensa**: `ESP8266`, `ESP32`, `ESP32-S2`, `ESP32-S3`<br>**Espressif RISC-V**: `ESP32-C3`, `ESP32-C6`, `ESP32-H2`, `ESP32-P4`<br>**WCH / GD / SiFive / Bouffalo**: `CH32V003`, `CH32V203`, `CH32V307`, `GD32VF103`, `SiFive FE310`, `BL602`, `BL616`, `BL808` | `RiscVEngine`, `UniversalEngine` (+ `Renode` / `QEMU`) |
| **Automotive, Industrial & Proprietary** | **Infineon TriCore**: `AURIX TC275`, `TC397`<br>**Renesas**: `RX65N`, `RX72N`, `RH850`<br>**NXP Auto**: `MPC5744P`, `S32K144`, `S32K344`<br>**Microchip PIC32**: `PIC32MX795F512L`, `PIC32MZ2048EFH`<br>**TI C2000**: `TMS320F28379D`, `TMS320F280049C`<br>**Parallax**: `P8X32A (Propeller 1)`, `P2X8C4M64P (Propeller 2)` | `UniversalEngine` (+ `QEMU-TriCore` / `QEMU` / `Renode`) |

### Emulation Tiers

Every device in the MCU Library Explorer (`Ctrl+Shift+L`) is classified into one of three emulation tiers:

| Tier | Label | What It Provides |
| :--- | :--- | :--- |
| **Tier 1** | **Full Emulation** | Native CPU core with full peripheral simulation (GPIO, timers, UART/SPI/I2C, ADC/DAC, PWM, interrupts) and direct `PinRouter` + `ngspice`/MNA circuit coupling out of the box. |
| **Tier 2** | **ISA + SVD** | Real instruction-set execution (via built-in ISA cores or companion engines such as `Renode`, `QEMU`, `simavr`, and `gpsim`) paired with CMSIS-SVD register inspection and `PinRouter` I/O hooks. |
| **Tier 3** | **Register Lab** | Register/SVD map browser, starter firmware templates, and behavioral peripheral stubs for quick bring-up and register-level exploration *(all 124+ built-in catalog devices are elevated to Tier 1 or Tier 2 live execution)*. |

---

## 🌡️ Virtual Sensors & Host Hardware Bridge

All sensors and host hardware bridges are mapped into **BopBridge MMIO (`0xE0100000`)** (and SFR/port hooks on 8/16-bit cores):

| Offset | Signal | Source |
| :--- | :--- | :--- |
| `0x00` | Temperature (deci-°C) | Virtual Sensor / Waveform Generator |
| `0x04` | Humidity (deci-%) | Virtual Sensor / Waveform Generator |
| `0x08` / `0x0C` | IR Proximity / NEC Remote Code | Virtual Sensor + IR Remote Keypad |
| `0x10` | ToF Distance (mm) | Virtual VL53L0X / HC-SR04 |
| `0x14`–`0x1C` | IMU Accel X / Y / Z (milli-g) | Virtual MPU6050 |
| `0x20` / `0x24` | Ambient Light (Lux) / Pressure (hPa) | Virtual BH1750 / BMP280 |
| `0x28` | Analog Potentiometer (0–3300 mV) | Slider / Waveform Generator |
| `0x2C` | **Microphone → ADC** (12-bit PCM/RMS) | Live Windows Audio Input (`winmm`) |
| `0x30` | **DAC Output → Speakers** (12-bit) | Live Windows Audio Playback (`winmm`) |
| `0x34` | **Camera Luma** (0–255) | Windows Webcam (`vfw32`) or Synthetic Pattern |
| `0x38` | **Keyboard Live Bitmask** | `WASD` + Arrows + `Space` |
| `0x3C` / `0x40` | **Wi-Fi / Bluetooth Status** | Sandboxed `WinSock2` + `BluetoothApis` |

---

## 📦 Installation (Recommended)

1. Download **`BopCore_v6.0.0_Setup.msi`** (or the latest installer) from the [Releases page](https://github.com/bopcello/BopCore/releases/latest).
2. Run the MSI installer — select any folder using the DPI-aware Windows Explorer picker (updates the displayed path immediately).
3. Choose **Start Menu** / **Desktop** shortcuts and click **Install**.
4. Bundled portable toolchains (`Toolchains\`: TinyCC, SDCC, Arduino CLI, `ngspice` + XSPICE), USB sensor driver helpers (`Drivers\`: `bopcore_winusb.inf` + `install_usb_drivers.ps1`), and `.bopproj` file association are automatically configured alongside `BopCore.exe`.

---

## 🏗️ Build from Source

```bat
:: 1. (Optional) Stage portable toolchains (tcc, sdcc, arduino-cli, ngspice) into build\toolchains\
powershell -ExecutionPolicy Bypass -File .\scripts\fetch_toolchains.ps1

:: 2. Build BopCore.exe (MinGW-w64 g++ + windres, links DX11, Dear ImGui, imgui-node-editor, pugixml, miniz)
build.bat

:: 3. Run all unit & integration tests
tests\test_cpu.exe
tests\test_catalog.exe
tests\test_engines.exe
tests\test_circuit_compiler.exe
tests\test_phase8.exe

:: 4. Build the WiX x64 MSI Installer (bundles BopCore.exe, Drivers\, and Toolchains\)
powershell -ExecutionPolicy Bypass -File .\scripts\build_msi.ps1
```

---

## 📜 License

Licensed under the [MIT License](LICENSE). Includes Scintilla, Lexilla, Dear ImGui, `imgui-node-editor`, `pugixml`, and `miniz` under their permissive open-source licenses. Bundled toolchains (`tcc`, `sdcc`, `arduino-cli`, `ngspice` under Modified BSD) and downloaded upstream SVD files remain governed by their respective open-source/vendor licenses.

<div align="center">
  <sub>Built by <a href="https://github.com/bopcello">bopcello</a></sub>
</div>
