# Component database
Start with components.sqlite (query) or the CSV in each folder (spreadsheet).
Read COVERAGE.md and ALTERNATIVES.md first. Licences are in LICENSES/, origins in SOURCES.csv.
Built 29 December 2026.

Example query:
  select * from stm32_limits where part like 'STM32F103C%';

Examples actually run: 5 ohm resistor (ngspice: 1 A, 5 W), pandapower power flow,
FPGA counter synthesis (Yosys), PLC motor latch compile (matiec).
Provided but NOT run: ESP32 blink.
No examples were run in Logisim, Wokwi, openEMS or FEMM.

## Table row counts
- kicad_symbols: 20724
- kicad_pins: 518400
- spice_models: 4243
- boards: 1291
- stm32_limits: 2282
- svd_devices: 1928
- svd_peripherals: 101799
- esp_soc_caps: 4278
- xilinx7_fabric: 7
- femm_materials: 410
- openplc_boards: 59
- power_std_types: 67
- opendss_properties: 1148
