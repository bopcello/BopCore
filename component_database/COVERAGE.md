# What is and is not covered
This is NOT 99.99% of the data needed to emulate these parts, and no one can measure such a figure.

Present: symbols and pinouts (KiCad), SPICE model parameters (Qucs-S), board flash/RAM/clock (PlatformIO),
STM32 supply and temperature ranges, register block maps (CMSIS-SVD), ESP32 capability flags,
Xilinx 7-series fabric counts, magnetic/thermal materials (FEMM), line and transformer types (pandapower).

Gaps:
- Absolute maximum ratings, timing and thermal limits for most parts live in manufacturer datasheets (not included).
- KiCad symbols carry no ratings or simulation behaviour; most have a datasheet link.
- Raw SVD register files are indexed, not shipped (several GB). See SOURCES.csv for the commit.
- FPGA timing data and UltraScale/Intel devices are largely missing.
- Proprietary vendor models and industrial PLC modules are excluded.
- RF antennas: openEMS example scripts and docs, not a catalogue of antennas.
- OpenDSS LoadShape and LineGeometry properties could not be extracted (see OpenDSS docs).
- xilinx7_fabric counts describe the die; a smaller part number can share a larger die and expose fewer resources.
