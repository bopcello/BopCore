# BopCore Strict Simulation-Readiness Pruning Report

- **Schema Version:** `2.2.0`
- **Generated:** `2027-01-02T07:56:28.726274+00:00`
- **Database Size:** `446.36 MB` -> **`2.29 MB`**
- **SQLite Integrity Check:** `ok`
- **Foreign Key Issues:** `0`
- **Electrothermal-Ready Verified Variants (with Rθ or RC network):** `31` / `36`

## Before / Deleted / Retained Counts

| Table | Before | Deleted | Retained |
| --- | ---: | ---: | ---: |
| `component_catalog` | 29,249 | 29,171 | 78 |
| `generic_component_templates` | 48 | 22 | 26 |
| `component_parameter_definitions` | 65 | 0 | 65 |
| `component_variants` | 36 | 0 | 36 |
| `component_specifications` | 285 | 0 | 285 |
| `component_package_pins` | 306 | 0 | 306 |
| `component_pin_limits` | 189 | 0 | 189 |
| `component_constraint_groups` | 11 | 0 | 11 |
| `component_thermal_networks` | 14 | 0 | 14 |
| `component_thermal_transient_points` | 972 | 0 | 972 |
| `component_derating_points` | 55 | 0 | 55 |
| `component_soa_points` | 57 | 0 | 57 |
| `component_curves` | 25 | 0 | 25 |
| `component_curve_conditions` | 26 | 0 | 26 |
| `component_curve_points` | 114 | 0 | 114 |
| `component_model_bindings` | 4,243 | 4,220 | 23 |
| `component_aliases` | 30,309 | 30,192 | 117 |
| `component_footprints` | 16,083 | 16,073 | 10 |
| `component_supplier_offers` | 1,564 | 1,563 | 1 |
| `component_source_documents` | 270 | 270 | 0 |
| `component_source_provenance` | 1,834 | 1,823 | 11 |
| `component_librepcb_assets` | 2,617 | 2,617 | 0 |
| `spice_models` | 71,009 | 70,986 | 23 |
| `component_spice_normalized` | 4,230 | 4,208 | 22 |
| `component_spice_metadata` | 62,928 | 62,906 | 22 |
| `kicad_symbols` | 20,724 | 20,711 | 13 |
| `kicad_pins` | 518,400 | 518,349 | 51 |
| `svd_devices` | 3,338 | 3,338 | 0 |
| `svd_peripherals` | 109,148 | 109,148 | 0 |
| `svd_registers` | 159,616 | 159,616 | 0 |
| `svd_bitfields` | 732,110 | 732,110 | 0 |
| `transformer_specifications` | 625 | 625 | 0 |
| `stm32_limits` | 2,282 | 2,282 | 0 |
| `esp_soc_caps` | 4,278 | 4,278 | 0 |
| `boards` | 1,291 | 1,290 | 1 |
| `openplc_boards` | 59 | 59 | 0 |
| `xilinx7_fabric` | 7 | 7 | 0 |
| `femm_materials` | 410 | 410 | 0 |
| `power_std_types` | 67 | 51 | 16 |
| `opendss_properties` | 1,148 | 1,148 | 0 |
| `component_coverage_matrix` | 208 | 208 | 0 |

## Retained Generic Templates by Category

| Category | Retained Templates |
| --- | ---: |
| Actuators & I/O | 2 |
| Analog ICs | 3 |
| Digital Logic | 1 |
| Passives | 7 |
| Power & Sources | 1 |
| Power Grid | 1 |
| Protection | 2 |
| Semiconductors | 9 |

## Deleted Metadata-Only Generic Templates (No Implemented MNA Solver)

`GEN:Thermistor`, `GEN:FerriteBead`, `GEN:TransmissionLine`, `GEN:Schottky`, `GEN:TVS`, `GEN:Photodiode`, `GEN:Darlington`, `GEN:IGBT`, `GEN:InstAmp`, `GEN:VRef`, `GEN:BuckConverter`, `GEN:AnalogSwitch`, `GEN:FlipFlop`, `GEN:LevelShifter`, `GEN:GateDriver`, `GEN:Switch`, `GEN:Speaker`, `GEN:VoltageSource`, `GEN:CurrentSource`, `GEN:Battery`, `GEN:SolarCell`, `GEN:CurrentSensor`

## Backup

A verified pre-pruning SQLite backup is stored outside the active database directory and excluded from Git at `D:/experiments/bopcore_backups/components_pre_prune_v2_1.sqlite`.
