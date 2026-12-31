# Changelog

All notable changes to BopCore are documented in this file.

## [5.4.0] - 2026-12-31

### Added
- Thermal & SOA self-heating telemetry for `Optocoupler`, `DiodeBridge`, `Varistor`, `RelaySwitch`, and `Transformer` in `CircuitSimulator::updateTelemetryAndScope()`.
- Thermal & SOA fault test suite (`tests/test_thermal_suite.cpp`) covering RC thermal ODE math, `resetThermalAndFaults()`, resistor, diode, Zener, optocoupler, NMOSFET/PMOSFET, NPN BJT, LED, diode bridge, varistor, fuse, MCU thermal throttle stages (`WARN` / `ACTIVE` / `SHUTDOWN`), pin over-voltage, and showcase sample checks (34/34 passing).
- Showcase sample project `samples/Thermal_Stress_Faults_Showcase.bopproj` demonstrating safe vs. overloaded resistor, diode, optocoupler, NMOSFET, LED, fuse, and MCU pin over-voltage faults.
- Full electrical/thermal rating enrichment script (`scripts/enrich_full_specs.py`) and expanded `DbFullRatings` / `DbThermalSpec` loading in `component_db`.
- Expanded CPU register/flag inspection across ARM7, AVR8, MCS-51, RISC-V, Z80, and Universal engines, plus `docs/REGISTER_REFERENCE_AND_COMPLETENESS.md`, `tests/test_registers.cpp`, and `tests/test_circuit_faults.cpp`.

### Fixed
- `NmosFet`, `PmosFet`, `Jfet`, `NpnTransistor`, and `PnpTransistor` power/current telemetry now matches MNA gate/base conduction thresholds and on-resistances (no phantom heating when OFF; `0.2 Ω` `Rds_on` when ON).
- Missing `c.lastFaultMsg = fbuf;` assignment in the MCU active thermal throttling branch (`thermalThrottleActive`).
- Win32 `<windows.h>` include ordering in `project_panel.cpp`, `circuit_panel.cpp`, `library_dialog.cpp`, and `sensor_panel.cpp`.

### Changed
- Bumped version to `5.4.0` in `VERSION`, `CMakeLists.txt`, and `README.md`.
- Rebuilt `BopCore.exe` and `BopCore_v5.4.0_Setup.msi`.

## [5.3.1] - 2026-12-31

### Added
- Offline HTML User Manual (`docs/USER_MANUAL.html`), accessible via **Help -> User Manual (F1)** and bundled in the MSI installer.
- Local `AI_AGENT_MANUAL.md` support (ignored via `.gitignore`).
- **View** dropdown menu with single-slot persistent Registry storage (`HKCU\Software\bopcello\BopCore\SavedView`) for saving, restoring, and resetting layout views.
- Expanded **Help** menu with User Manual (F1), Keyboard Shortcuts, What's New (v5.3.1), Probe Installed Toolchains, GitHub, Report an Issue / Feedback, License (MIT), and updated About dialog.

### Changed
- Updated About dialog database counts (124 MCU architecture families, 2,282 STM32 variants, 1,928 CMSIS-SVD devices, 1,291 PlatformIO boards, 29,104 unified components).
- Bumped version to `5.3.1` and rebuilt `BopCore.exe` and `BopCore_v5.3.1_Setup.msi`.

## [5.2.1]

### Added
- Scrollable registers pane and fast per-machine MSI updater.
- Component database enrichment, licenses, ngspice manual, and sample projects.

## [5.2.0]

### Added
- Unlimited-channel LTspice-style oscilloscope (V/I/P probing).
- High-resolution offline transient runs (`1ps`–`1Ts`) with CSV and SVG export.

## [5.1.0]

### Added
- 29,104+ unified SQLite component database (`component_database/components.sqlite`) with live thermal/SOA physics.
- Multi-MCU co-simulation across multiple voltage rails and Sample 9.
- Updated interactive `docs/index.html` page and screenshots.
