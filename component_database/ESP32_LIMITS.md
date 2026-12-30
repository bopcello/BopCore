# ESP32-WROOM-32 electrical limits (worked example)
Secondhand: taken from bildr.org's summary of Espressif's datasheet (https://bildr.org/part/esp32wroom32).
Check against the datasheet before designing hardware:
https://www.espressif.com/sites/default/files/documentation/esp32-wroom-32_datasheet_en.pdf

| Parameter | Value |
|---|---|
| Supply, absolute maximum | 3.6 V |
| All output pins together, absolute maximum | 1100 mA |
| Input high voltage VIH | 0.75 x VDD to VDD + 0.3 V |
| Source current per pin, strongest drive (typical) | 40 mA (GPIO16/17: 20 mA) |
| Sink current per pin at 0.495 V (typical) | 28 mA |

The "typical" currents are not safe design targets.
