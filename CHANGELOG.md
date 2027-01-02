# Changelog

All notable changes to BopCore are documented in this file.
The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

## [6.0.0] - 2027-01-02

### Added
- **Component & Electrothermal Database v2 Architecture (`source/`, `dist/`, `scripts/db/`)**:
  - Strict SQLite v2 schemas (`PRAGMA user_version = 2`, `STRICT` tables, `PRAGMA foreign_keys = ON`): `source/schema/v2_core.sql`, `source/schema/v2_models.sql`, and `source/schema/v2_mcu.sql`.
  - Evidence-tiered `fact`/`fact_applies` model (tiers 0–4) with enforced provenance (`document_id` + `page` required for tier ≥ 2, `reviewed_by` required for tier ≥ 3, `assumed_default` locked to tier 0) and a derived `conflict` view.
  - Text-in-Git source-of-truth pipeline (`source/*.json` exported by `scripts/db/export_v2_sources.py`) and deterministic reproducible builder (`scripts/db/build_v2.py`) producing `dist/core.sqlite`, `dist/models-audit-pending.sqlite`, `dist/mcu.sqlite`, and `dist/manifest.json` with SHA-256 and `logical_content_hash`.
  - Static model `safe` gate scanning SPICE netlists for `.control`, absolute paths, and `..` traversal before pack inclusion.
  - **All 1,291 platform boards + 59 OpenPLC boards** restored and exported into both `source/boards.json` / `dist/mcu.sqlite` and `component_database/components.sqlite` (with chunk manifest synced).
  - C++ single-owner v2 resolver API (`src/core/db_resolver.h/.cpp`): `DbResolver::findVariantByMpn`, `resolve`, `check` (three-state `Ok` / `Violated` / `NotChecked`; tier 0/1 never return `Ok`), `allowedPowerFreeAir`, `allowedPowerHeatsink`, and `steadyJunctionTemp`.
  - Comprehensive verification suites: `tests/test_db_v2.py` (all 15 CHECK/UNIQUE constraints, conflict view & supersession, model `safe` gate, look-alike isolation, coverage-by-tier report, reproducible rebuild) and `tests/test_db_resolver.cpp`.
- **DB-Backed MCU & Component Library**:
  - Added `ComponentDatabase::getAllMcuSpecs()` and wired `McuCatalog::all()` to read directly from the SQLite database so updating the database updates the entire app.
  - Added the new **Component Library Explorer** (`src/ui/component_explorer.cpp/.h`) with verified variants, electrical/thermal/pinout/SOA/models/sources tabs, and interactive datasheet inspection.

### Fixed
- **Look-alike package contamination**: Removed prefix `LIKE` matching from `ComponentDatabase::getVariantsForPart` so `1N4148W` never inherits `1N4148` DO-35 ratings and `IRFZ44NS` never inherits `IRFZ44NPbF` TO-220AB ratings.
- **Unheatsinked free-air power limit**: Capped steady-state over-power threshold in `CircuitSimulator::step` by `(Tj,max − Tamb) / RthJA`, so an unheatsinked IRFZ44N (~2.42 W) flags immediately at 10 W instead of waiting for a 94 W case-referenced rating.
- **Duplicate family MPNs**: Preserved distinct package-scoped MPNs for `74HC00-SO14` and `74HC00-TSSOP14` in v2 exports.

### Changed
- Bumped version to `6.0.0` in `VERSION`, `CMakeLists.txt`, and `README.md`.
- Updated `README.md` with v6.0.0 Library Browser & DB v2 live captures (`v6_library_browser.png`, `v6_component_explorer.png`, `v6_demo.gif`, `v6_demo.mp4`).

## [5.5.0] - 2026-12-31

### Added
- **Debug Mode (`Ctrl+Shift+D`) & `DebugController` (Phases 1–4)**:
  - Null-checked `IDebugHook` fast path on `IMcuEngine` (zero overhead when Debug Mode is OFF), `MemSpace` (`Unified`, `Code`, `IRAM`, `XRAM`, `SFR`, `IO`), `DebugCap` capability flags, side-effect-free `peekMem8`/`peekMem32`, `readStackPointer`, and `getLinkRegister`.
  - Conditional breakpoints with hit counters (`Always`, `>=`, `==`, `%`), `MemSpace`-aware watchpoints (`Write`/`Read`/`Read/Write`/`Change`), expression evaluator, and `GdbRspClient` breakpoint sync helper.
  - **Circuit-aware breakpoints** evaluated after `PinRouter::syncStepMulti(...)` to pause all MCUs when a node voltage, branch current, `Tj`, or SOA fault threshold trips.
  - **Tabbed Left Pane (`Registers` | `Trace` | `Explorer`)**: live change-only register trace during both stepping and `Run` (filter, Clear, Copy CSV), plus real MCU Explorer showing Flash storage usage vs. actual device capacity, Memory Map, Source Group, and startup/boot code viewer.
  - **`mcu_startup_code` SQLite table** covering all 124 MCUs; cleaned `component_database/` to ship only `components.sqlite`.
  - **Debug menu views**: `Breakpoints & Watchpoints...`, `Peripheral Bitfields...`, `Execution Trace & Faults...` (ring buffer, stack watermark, unaligned fault check, pin timeline), `Coverage & Profiler...` (labeled `Exact` vs. `Est.`, IRQ monitor), and `State Snapshots...` (capture/diff with non-rewindable host I/O warning).
  - Unit tests in `tests/test_debug_controller.cpp`.

### Fixed
- **Window drag & splitter resize flickering**: switched `layoutChildren()` to atomic `BeginDeferWindowPos`/`DeferWindowPos`/`EndDeferWindowPos` with `SWP_NOCOPYBITS`, added `WM_ERASEBKGND` + `WM_SIZE` handling on custom panes, and added `WS_CLIPSIBLINGS`.
- **Register trace updates during `Run`**: recorded register deltas in `TIMER_RUN` and fixed `SendMessageA` → `PostMessageA` for trace refresh.
- **Shortcut conflict**: moved **USB Drivers** from `Ctrl+Shift+D` to `Ctrl+Shift+U` so **Debug Mode** owns `Ctrl+Shift+D`.

### Changed
- Bumped version to `5.5.0` in `VERSION`, `CMakeLists.txt`, and `README.md`.
- Updated `docs/index.html` and `README.md` with the new **Debug Mode** section and live captures (`debug_mode_demo.gif`, `debug_mode_registers.png`, `debug_mode_trace.png`, `debug_mode_explorer.png`).
- Added `docs/assets/launch/` to `.gitignore`.
- Synced `README.md` with v5.3.1–v5.5.0 features (User Manual, persistent View layouts, expanded thermal/SOA physics, Direct Host/MIDI/custom `R×C` keyboard matrix presets, and `BopCore_v5.5.0_Setup.msi`).

## [5.4.1] - 2026-12-31

### Added
- **Dedicated Debug Mode** (`Debug -> Dedicated Debug Mode`, `Ctrl+Shift+D`) with lightweight change-only register tracing (`RegTraceStore`, capped at 4,096 entries/register) recording `(step, line, PC, prev, new)` only when a register changes.
- **Register Trace History dialog** (`Debug -> Register Trace History...`) with register filter, Clear Trace, and Copy CSV export.
- **Direct Host Keyboard / MIDI / Keystroke Input** replacing the hardcoded 4×4 matrix keypad in Project Manager, with WinMM MIDI input device enumeration/listening, live key/MIDI capture (`Capture Key`), custom `R×C` matrix sizing and diode direction (`COL2ROW`/`ROW2COL`/`NONE`), and standardized PCB presets:
  - `Satisfaction75 Rev2` (QMK standard `5×15 COL2ROW`)
  - `Broccoli Board` (`9×10 COL2ROW`, 84-key)
  - `SKYWAY-96` (`6×19 COL2ROW`, 99-key)
- Backward-compatible `.bopproj` XML serialization for `mode`, `preset`, `midi_dev`, `midi_note`, and `direct_pin`.

### Fixed
- **Disassembly column alignment**: split mnemonic and operands into separate fixed-width monospace columns in `DisasmViewProc` so the rightmost column is uniformly aligned across all MCU architectures.

### Changed
- Bumped version to `5.4.1` in `VERSION`, `CMakeLists.txt`, and `README.md`.

## [5.4.0] - 2026-12-31

### Added
- Thermal & SOA self-heating telemetry for `Optocoupler`, `DiodeBridge`, `Varistor`, `RelaySwitch`, and `Transformer` in `CircuitSimulator::updateTelemetryAndScope()`.
- Thermal & SOA fault test suite (`tests/test_thermal_suite.cpp`) covering RC thermal ODE math, `resetThermalAndFaults()`, resistor, diode, Zener, optocoupler, NMOSFET/PMOSFET, NPN BJT, LED, diode bridge, varistor, fuse, MCU thermal throttle stages (`WARN` / `ACTIVE` / `SHUTDOWN`), pin over-voltage, and showcase sample checks (34/34 passing).
- Showcase sample project `samples/Thermal_Stress_Faults_Showcase.bopproj` demonstrating safe vs. overloaded resistor, diode, optocoupler, NMOSFET, LED, fuse, and MCU pin over-voltage faults.
- Full electrical/thermal rating enrichment script (`scripts/enrich_full_specs.py`) and expanded `DbFullRatings` / `DbThermalSpec` loading in `component_db`.
- Expanded CPU register and flag inspection across ARM7, AVR8, MCS-51, RISC-V, Z80, and Universal engines, with `docs/REGISTER_REFERENCE_AND_COMPLETENESS.md`, `tests/test_registers.cpp`, and `tests/test_circuit_faults.cpp`.

### Fixed
- `NmosFet`, `PmosFet`, `Jfet`, `NpnTransistor`, and `PnpTransistor` power/current telemetry now matches MNA gate/base conduction thresholds and on-resistances (no phantom heating when OFF; `0.2 Ω` `Rds_on` when ON).
- Missing `c.lastFaultMsg = fbuf;` assignment in the MCU active thermal throttling branch (`thermalThrottleActive`).
- Win32 `<windows.h>` include ordering in `project_panel.cpp`, `circuit_panel.cpp`, `library_dialog.cpp`, and `sensor_panel.cpp`.

### Changed
- Bumped version to `5.4.0` in `VERSION`, `CMakeLists.txt`, and `README.md`.
- Rebuilt `BopCore.exe` and `BopCore_v5.4.0_Setup.msi`.

## [5.3.1] - 2026-12-31 (`db37b4f`)

### Added
- Offline HTML User Manual (`docs/USER_MANUAL.html`), accessible via **Help -> User Manual (F1)** and bundled in the MSI installer.
- Local `AI_AGENT_MANUAL.md` support (ignored via `.gitignore`).
- **View** dropdown menu replacing top-level Reset View, with single-slot persistent Registry storage (`HKCU\Software\bopcello\BopCore\SavedView`) for Save Current View, Restore Saved View, and Restore Default View.
- Expanded **Help** menu with User Manual (F1), Keyboard Shortcuts, What's New (v5.3.1), Probe Installed Toolchains, GitHub, Report an Issue / Feedback, License (MIT), and updated About dialog.

### Changed
- Updated About dialog with accurate database counts: 124 built-in MCU architecture families, 2,282 STM32 variants, 1,928 CMSIS-SVD devices (101,799 peripherals), 1,291 PlatformIO boards, and 29,104 unified components (20,724 KiCad symbols / 518,400 pins, 4,243 SPICE models, 29,098 thermal specs, 410 magnetic cores, 59 OpenPLC targets, 67 power grid types, 1,148 OpenDSS properties).
- Bumped version to `5.3.1` in `VERSION`, `CMakeLists.txt`, and `README.md`, and rebuilt `BopCore.exe` and `BopCore_v5.3.1_Setup.msi`.

## [5.2.1] - 2026-12-30 (`1f044e0`)

### Added
- Scrollable registers pane in the IDE.
- Fast per-machine MSI updater improvements (`windows/installer/Product.wxs`, `BrowseFolderCA.cs`).
- Component database enrichment, ngspice manual & Qucs-S libraries, licenses, and 9 `.bopproj` sample projects in `samples/`.
- Database coverage test suite (`tests/test_database_coverage.cpp`).

### Changed
- Updated `docs/index.html`, UI dialogs, and `pin_database.cpp`.

## [5.2.0] - 2026-12-29 (`ea0d983`, `d4fe40d`)

### Added
- Unlimited-channel LTspice-style oscilloscope with voltage, current, and power (V/I/P) probing (`src/circuit/scope_engine.*`).
- High-resolution offline transient simulation (`1ps`–`1Ts`) with CSV and SVG export.

### Changed
- Major refactor of `circuit_sim.*`, `circuit_panel.cpp`, and `ngspice_backend.*` for high-resolution transient analysis and probing.
- Updated `README.md` version references for v5.2.0 (`d4fe40d`).

## [5.1.0] - 2026-12-29 (`b4673dd`)

### Added
- 29,104+ unified SQLite component database (`component_database/components.sqlite`) with enrichment script (`scripts/enrich_component_database.py`) and live thermal/SOA physics.
- Multi-MCU co-simulation across multiple voltage rails (`5V`, `3.3V`, `1.8V`) and Sample 9 (`MultiMCU_MixedSignal_Grid`).
- Interactive 3D GitHub Pages documentation (`docs/index.html`) and updated screenshots/GIF assets.

## [5.0.0] - 2026-12-29 (`1bf79d9`, `1f964f0`, `c6ca85b`, `7ac4f25`)

### Added
- Ultra-comprehensive stress test suite (`tests/test_comprehensive.cpp`) (`1bf79d9`).
- 8 showcase sample projects across 8 MCUs with auto-wired circuits (`1f964f0`).
- `.bopproj` project format and README emulation tiers (`7ac4f25`).

### Fixed
- Nanosecond / picofarad MNA solver precision (`1bf79d9`).

### Changed
- **Breaking:** Removed DSL shorthands and switched all 8 sample projects to pure standard language syntax with live loops (`c6ca85b`).

## [4.0.0] - 2026-12-29 (`bceb294`)

### Added
- **Breaking:** `ngspice` + DirectX 11 ImGui Circuit Studio with node-editor schematic canvas.
- `.bcproj` Project Manager (`src/core/project_manager.*`, `src/ui/project_panel.*`).
- `PinRouter` and circuit pin validation (`src/core/pin_router.*`).
- Industry importers (`src/core/industry_importer.*`, `src/circuit/circuit_importer.*`).
- 4×4 HID keyboard matrix simulation (`src/bridge/keyboard_matrix.*`).

## [3.0.0] - 2026-12-23 (`fb66bd3`)

### Added
- Bundled portable compiler toolchains and runner (`src/core/compiler_runner.*`).
- Modified Nodal Analysis (MNA) circuit simulator (`src/circuit/circuit_sim.*`).
- Quick compile/circuit shortcut (`Ctrl+Shift+C`).

## [2.0.0] - 2026-12-23 (`1aca27b`)

### Added
- **Breaking:** Full revamp into BopCore v2.0.0.
- Support for 124 MCU architecture families with multi-architecture engines (`arm7`, `mcs51`, `avr8`, `z80`, `riscv`, `universal`).
- Any-to-any language handler/transpiler (`src/core/lang_handler.*`).
- Sensor & host hardware bridge (`src/bridge/bridge_manager.*`, `src/ui/sensor_panel.*`).
- USB driver hub (`src/bridge/usb_driver_hub.*`).

## [1.0.0] - 2026-12-23 (`68b1d2f`)

### Added
- Initial release of BopCore with core ARM simulator, Win32/Scintilla IDE, custom WiX MSI installer, and branding.
