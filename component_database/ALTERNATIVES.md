# Closed or restricted tools and what stands in for them
"Partial" means the replacement does NOT match the original's hardware coverage.

| Tool | Status | Included here | Same or better coverage? |
|---|---|---|---|
| LTspice | closed freeware | ngspice + Qucs-S | Partial: no Analog Devices macromodels |
| Logisim-evolution | open (GPL) | itself | yes |
| Tinkercad Circuits | closed | Wokwi docs (platform only partly open) + SimulIDE data (GPL) | Partial: more MCU types in places, different part set |
| KiCad | open | itself (7.0.11 libraries and manuals, not the newest release) | yes |
| Keil uVision | closed | PlatformIO/GCC + CMSIS-SVD + ST pin data | Partial: no Arm Compiler, weaker vendor-specific debug support |
| PlatformIO | core open | itself; use VSCodium for an open editor | yes |
| Vivado / Quartus | closed | Yosys, nextpnr ecosystem, Project X-Ray, Apicula, IceStorm | No: 7-series subset, iCE40, Gowin. No UltraScale/Versal; Intel largely uncovered |
| FEMM | free, Aladdin licence (not OSI open source) | FEMM materials and manual source; consider Elmer FEM | yes for FEMM itself |
| openEMS | open (GPL) | itself | yes |
| OpenPLC / CODESYS | open / closed | OpenPLC | No: far less industrial hardware than CODESYS |
| OpenDSS / pandapower | open (BSD) | both | yes |
