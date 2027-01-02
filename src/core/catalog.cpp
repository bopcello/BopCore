#include "catalog.h"
#include "component_db.h"
#include <algorithm>
#include <cctype>
#include <sstream>

namespace bopcore {

namespace {

std::string toLower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return s;
}

bool containsCI(const std::string &haystack, const std::string &needleLower) {
  if (needleLower.empty())
    return true;
  return toLower(haystack).find(needleLower) != std::string::npos;
}

const char *SVD_BASE =
    "https://raw.githubusercontent.com/cmsis-svd/cmsis-svd-data/main/data/";

std::vector<McuEntry> buildCatalog() {
  using AG = ArchGroup;
  using T = EmulationTier;
  const std::string svd = SVD_BASE;

  return {
      // =====================================================================
      // 8-Bit Classic & Low-Power Families
      // =====================================================================
      {"i8051", "Intel 8051", "MCS-51 Classic", "Intel", "MCS-51 (8051)",
       "8051", AG::Bit8, 8, 12, 4, 1, T::Tier1Full, "emu8051", "MIT", "asm",
       "GPIO, Timer0/1, UART", "", ".asm",
       "Classic Harvard 8-bit MCU with SFR map"},
      {"at89c51", "AT89C51", "MCS-51 Flash", "Microchip", "MCS-51 (8051)",
       "8051", AG::Bit8, 8, 24, 4, 1, T::Tier1Full, "emu8051", "MIT", "c",
       "GPIO, Timer0/1, UART", "", ".c",
       "4KB Flash 8051 compatible (SDCC / ASM)"},
      {"at89s52", "AT89S52", "ISP 8051", "Microchip", "MCS-51 (8051)", "8052",
       AG::Bit8, 8, 33, 8, 1, T::Tier1Full, "emu8051", "MIT", "c",
       "GPIO, Timer0/1/2, UART, WDT", "", ".c",
       "8KB Flash ISP 8052 microcontroller"},
      {"efm8bb", "EFM8 Busy Bee", "EFM8BB1/BB2", "Silicon Labs",
       "MCS-51 (8051)", "CIP-51", AG::Bit8, 8, 50, 8, 1, T::Tier1Full,
       "emu8051 + BopCore", "MIT", "c", "GPIO, ADC, PWM, SPI, I2C, UART", "",
       ".c", "High-speed pipelined 8051 core"},
      {"efm8sb", "EFM8 Sleepy Bee", "EFM8SB1/SB2", "Silicon Labs",
       "MCS-51 (8051)", "CIP-51", AG::Bit8, 8, 25, 64, 4, T::Tier1Full,
       "emu8051 + BopCore", "MIT", "c", "GPIO, CapSense, ADC, SPI, I2C, RTC",
       "", ".c", "Ultra-low-power 8051 core"},
      {"n76e003", "N76E003", "Nuvoton 8051", "Nuvoton", "MCS-51 (8051)",
       "1T 8051", AG::Bit8, 8, 16, 18, 1, T::Tier1Full, "emu8051 + BopCore",
       "MIT", "c", "GPIO, ADC, PWM, SPI, I2C, UART", "", ".c",
       "Popular low-cost 1T 8051 MCU"},
      {"ms51", "MS51", "MS51FB9AE", "Nuvoton", "MCS-51 (8051)", "1T 8051",
       AG::Bit8, 8, 24, 16, 1, T::Tier1Full, "emu8051 + BopCore", "MIT", "c",
       "GPIO, ADC, PWM, SPI, I2C, UART", "", ".c",
       "Enhanced 1T 8051 replacing N76E003"},

      {"atmega328p", "ATmega328P", "Arduino Uno Nano", "Microchip", "AVR",
       "AVR8", AG::Bit8, 8, 16, 32, 2, T::Tier1Full, "simavr", "GPLv3", "ino",
       "GPIO, ADC, PWM, UART, SPI, I2C, Timers", "", ".ino",
       "Classic Arduino Uno microcontroller"},
      {"atmega2560", "ATmega2560", "Arduino Mega 2560", "Microchip", "AVR",
       "AVR8", AG::Bit8, 8, 16, 256, 8, T::Tier1Full, "simavr", "GPLv3", "ino",
       "GPIO, 16-ch ADC, 4x UART, SPI, I2C", "", ".ino",
       "Flagship 8-bit Arduino Mega MCU"},
      {"atmega32u4", "ATmega32U4", "Arduino Leonardo Pro Micro", "Microchip",
       "AVR", "AVR8", AG::Bit8, 8, 16, 32, 2, T::Tier1Full, "simavr", "GPLv3",
       "ino", "GPIO, USB HID, ADC, UART, SPI, I2C", "", ".ino",
       "Native USB AVR MCU"},
      {"attiny85", "ATtiny85", "Digispark", "Microchip", "AVR", "AVR8",
       AG::Bit8, 8, 20, 8, 1, T::Tier1Full, "simavr", "GPLv3", "ino",
       "GPIO, ADC, PWM, USI (I2C/SPI)", "", ".ino",
       "Compact 8-pin AVR workhorse"},
      {"attiny13a", "ATtiny13A", "Mini AVR", "Microchip", "AVR", "AVR8",
       AG::Bit8, 8, 20, 1, 1, T::Tier1Full, "simavr", "GPLv3", "c",
       "GPIO, ADC, PWM, Timer", "", ".c", "Ultra-tiny 1KB Flash AVR"},
      {"avr128da48", "AVR128DA48", "AVR-DA Curiosity", "Microchip", "AVR",
       "AVR8Dx", AG::Bit8, 8, 24, 128, 16, T::Tier1Full,
       "BopCore AVR8 + simavr", "GPLv3", "c",
       "GPIO, ADC, DAC, PTC, USART, SPI, I2C", "", ".c",
       "Modern AVR-DA family"},
      {"avr64dd32", "AVR64DD32", "AVR-DD", "Microchip", "AVR", "AVR8Dx",
       AG::Bit8, 8, 24, 64, 8, T::Tier1Full, "BopCore AVR8 + simavr", "GPLv3",
       "c", "GPIO, MVIO, ADC, DAC, USART, SPI, I2C", "", ".c",
       "Multi-voltage I/O modern AVR"},

      {"pic16f877a", "PIC16F877A", "Classic PIC", "Microchip", "PIC (8-bit)",
       "PIC16", AG::Bit8, 8, 20, 14, 1, T::Tier1Full, "gpsim", "GPLv2+", "c",
       "GPIO, ADC, PWM, USART, SPI, I2C", "", ".c",
       "Iconic 40-pin educational PIC MCU"},
      {"pic16f84a", "PIC16F84A", "Retro PIC", "Microchip", "PIC (8-bit)",
       "PIC16", AG::Bit8, 8, 20, 2, 1, T::Tier1Full, "gpsim", "GPLv2+", "asm",
       "GPIO, Timer0, EEPROM", "", ".asm", "Classic 18-pin PIC starter chip"},
      {"pic16f18877", "PIC16F18877", "Enhanced Midrange PIC", "Microchip",
       "PIC (8-bit)", "PIC16E", AG::Bit8, 8, 32, 56, 4, T::Tier1Full,
       "BopCore + gpsim", "GPLv2+", "c",
       "GPIO, PPS, ADC, DAC, PWM, EUSART, SPI, I2C", "", ".c",
       "CIP-rich modern 8-bit PIC"},
      {"pic18f4550", "PIC18F4550", "USB PIC18", "Microchip", "PIC (8-bit)",
       "PIC18", AG::Bit8, 8, 48, 32, 2, T::Tier1Full, "gpsim", "GPLv2+", "c",
       "GPIO, USB 2.0, ADC, PWM, EUSART, SPI, I2C", "", ".c",
       "Popular USB-capable PIC18"},
      {"pic18f47q10", "PIC18F47Q10", "PIC18-Q10", "Microchip", "PIC (8-bit)",
       "PIC18", AG::Bit8, 8, 64, 128, 4, T::Tier1Full, "BopCore + gpsim",
       "GPLv2+", "c", "GPIO, PPS, ADC, DAC, CLC, EUSART, SPI, I2C", "", ".c",
       "Modern 128KB PIC18-Q series"},
      {"pic10f200", "PIC10F200", "SOT-23 PIC", "Microchip", "PIC (8-bit)",
       "PIC10", AG::Bit8, 8, 4, 1, 1, T::Tier1Full, "BopCore + gpsim", "GPLv2+",
       "asm", "GPIO, Timer0", "", ".asm", "Tiny 6-pin baseline PIC MCU"},

      {"stm8s003f3", "STM8S003F3", "Value STM8", "STMicroelectronics", "STM8",
       "STM8", AG::Bit8, 8, 16, 8, 1, T::Tier1Full, "BopCore + stm8-emu", "MIT",
       "c", "GPIO, ADC, PWM, UART, SPI, I2C", "", ".c",
       "Ultra-low-cost TSSOP20 STM8"},
      {"stm8s103f3", "STM8S103F3", "STM8 Blue Board", "STMicroelectronics",
       "STM8", "STM8", AG::Bit8, 8, 16, 8, 1, T::Tier1Full,
       "BopCore + stm8-emu", "MIT", "c", "GPIO, ADC, PWM, UART, SPI, I2C", "",
       ".c", "Popular hobbyist STM8 board"},
      {"stm8l152c6", "STM8L152C6", "Ultra-Low-Power STM8", "STMicroelectronics",
       "STM8", "STM8", AG::Bit8, 8, 16, 32, 2, T::Tier1Full,
       "BopCore + stm8-emu", "MIT", "c", "GPIO, LCD, ADC, DAC, DMA, RTC, USART",
       "", ".c", "Low-power STM8L with LCD driver"},

      {"z80", "Zilog Z80", "Z80 CPU", "Zilog", "Legacy & Specialized 8-bit",
       "Z80", AG::Bit8, 8, 20, 64, 64, T::Tier1Full, "z80-core", "LGPLv3",
       "asm", "I/O Ports, INT, NMI, 64KB Bus", "", ".asm",
       "Legendary 8-bit microprocessor"},
      {"z8encore", "Z8 Encore!", "eZ8", "Zilog", "Legacy & Specialized 8-bit",
       "eZ8", AG::Bit8, 8, 20, 64, 4, T::Tier2IsaSvd, "BopCore Universal Core",
       "MIT", "asm", "GPIO, ADC, Timers, UART, I2C, SPI", "", ".asm",
       "Register Lab + ASM templates"},
      {"mc68hc05", "68HC05", "HC05", "Motorola/NXP",
       "Legacy & Specialized 8-bit", "6805", AG::Bit8, 8, 4, 8, 1,
       T::Tier2IsaSvd, "BopCore Universal Core", "MIT", "asm",
       "GPIO, Timer, SCI", "", ".asm", "Classic 8-bit microcontroller"},
      {"mc68hc08", "68HC08", "HC08", "Motorola/NXP",
       "Legacy & Specialized 8-bit", "68HC08", AG::Bit8, 8, 8, 32, 2,
       T::Tier2IsaSvd, "BopCore Universal Core", "MIT", "asm",
       "GPIO, ADC, Timer, SCI, SPI", "", ".asm",
       "Register Lab + ASM templates"},
      {"mc68hc11", "68HC11", "HC11", "Motorola/NXP",
       "Legacy & Specialized 8-bit", "68HC11", AG::Bit8, 8, 4, 12, 1,
       T::Tier2IsaSvd, "hc11-iss", "MIT", "asm", "GPIO, ADC, Timer, SCI, SPI",
       "", ".asm", "Classic robotics/EE lab MCU"},
      {"nxp_s08", "HCS08 / S08", "S08", "NXP", "Legacy & Specialized 8-bit",
       "HCS08", AG::Bit8, 8, 40, 128, 8, T::Tier2IsaSvd,
       "BopCore Universal Core", "MIT", "c", "GPIO, ADC, TPM, SCI, SPI, I2C",
       "", ".c", "Register Lab + C templates"},
      {"pms150c", "Padauk PMS150C", "3-Cent MCU", "Padauk",
       "Legacy & Specialized 8-bit", "PDK13", AG::Bit8, 8, 16, 1, 1,
       T::Tier2IsaSvd, "pdk-sim", "MIT", "c", "GPIO, PWM, Timer, Comparator",
       "", ".c", "Ultra-low-cost OTP MCU"},
      {"psoc1_m8c", "PSoC 1 (M8C)", "CY8C29466", "Infineon/Cypress",
       "Legacy & Specialized 8-bit", "M8C", AG::Bit8, 8, 24, 32, 2,
       T::Tier2IsaSvd, "BopCore Universal Core", "MIT", "c",
       "GPIO, Analog/Digital Blocks, ADC", "", ".c",
       "Register Lab + templates"},

      // =====================================================================
      // 16-Bit & DSP-Oriented Families
      // =====================================================================
      {"msp430g2553", "MSP430G2553", "LaunchPad", "Texas Instruments", "MSP430",
       "MSP430", AG::Bit16, 16, 16, 16, 1, T::Tier1Full, "msp430-emu", "MIT",
       "ino", "GPIO, ADC10, Timer_A, UART, SPI, I2C", "", ".ino",
       "TI LaunchPad classic 16-bit MCU"},
      {"msp430f5529", "MSP430F5529", "USB LaunchPad", "Texas Instruments",
       "MSP430", "MSP430X", AG::Bit16, 16, 25, 128, 8, T::Tier1Full,
       "BopCore + msp430-emu", "MIT", "c",
       "GPIO, USB, ADC12, DMA, UART, SPI, I2C", "", ".c",
       "Extended 20-bit address MSP430X"},
      {"msp430fr5994", "MSP430FR5994", "FRAM Ultra-Low-Power",
       "Texas Instruments", "MSP430", "MSP430X", AG::Bit16, 16, 16, 256, 8,
       T::Tier1Full, "BopCore + msp430-emu", "MIT", "c",
       "FRAM, LEA DSP, ADC12, DMA, eUSCI", "", ".c",
       "Ultra-low-power FRAM MSP430"},

      {"pic24fj128ga010", "PIC24FJ128GA010", "Explorer 16", "Microchip",
       "PIC24 & dsPIC", "PIC24F", AG::Bit16, 16, 32, 128, 8, T::Tier2IsaSvd,
       "BopCore Universal Core", "MIT", "c", "GPIO, ADC, UART, SPI, I2C, PMP",
       "", ".c", "16-bit PIC24 register lab"},
      {"dspic33fj128mc802", "dsPIC33FJ128MC802", "Motor Control dsPIC",
       "Microchip", "PIC24 & dsPIC", "dsPIC33F", AG::Bit16, 16, 40, 128, 16,
       T::Tier2IsaSvd, "BopCore Universal Core", "MIT", "c",
       "DSP, Motor PWM, QEI, ADC, DMA, CAN", "", ".c",
       "16-bit DSP motor control MCU"},
      {"dspic33ck256mp508", "dsPIC33CK256MP508", "Digital Power dsPIC",
       "Microchip", "PIC24 & dsPIC", "dsPIC33CK", AG::Bit16, 16, 100, 256, 24,
       T::Tier2IsaSvd, "BopCore Universal Core", "MIT", "c",
       "DSP, HR-PWM, ADC, CAN-FD, SPI, I2C", "", ".c",
       "Single-core high-speed dsPIC"},

      {"rl78_g13", "RL78/G13", "Renesas RL78", "Renesas", "RL78", "RL78",
       AG::Bit16, 16, 32, 512, 32, T::Tier2IsaSvd, "BopCore Universal Core",
       "MIT", "c", "GPIO, ADC, Timer, UART, CSI, I2C", "", ".c",
       "Appliance control 16-bit MCU"},
      {"rl78_g14", "RL78/G14", "RL78 Timer RD", "Renesas", "RL78", "RL78",
       AG::Bit16, 16, 32, 256, 24, T::Tier2IsaSvd, "BopCore Universal Core",
       "MIT", "c", "GPIO, Motor PWM, DAC, ADC, RTC", "", ".c",
       "Enhanced timer RL78 MCU"},
      {"rl78_g23", "RL78/G23", "Low-Power RL78", "Renesas", "RL78", "RL78",
       AG::Bit16, 16, 32, 768, 48, T::Tier2IsaSvd, "BopCore Universal Core",
       "MIT", "c", "GPIO, CapTouch, SMS, ADC, DAC, UART", "", ".c",
       "Next-gen ultra-low-power RL78"},

      {"i8096", "Intel 8096", "MCS-96", "Intel", "Legacy 16-bit", "MCS-96",
       AG::Bit16, 16, 12, 8, 1, T::Tier2IsaSvd, "BopCore Universal Core", "MIT",
       "asm", "GPIO, HSO/HSI, ADC, UART, PWM", "", ".asm",
       "Classic 16-bit automotive MCU"},
      {"c166", "C166 / XC166", "Infineon C166", "Infineon", "Legacy 16-bit",
       "C166", AG::Bit16, 16, 40, 256, 16, T::Tier2IsaSvd,
       "BopCore Universal Core", "MIT", "c", "GPIO, CAPCOM, ADC, CAN, ASC, SSC",
       "", ".c", "Industrial 16-bit legacy core"},
      {"hcs12", "68HC12 / HCS12 / S12X", "S12", "NXP/Freescale",
       "Legacy 16-bit", "HCS12", AG::Bit16, 16, 50, 512, 32, T::Tier2IsaSvd,
       "BopCore Universal Core", "MIT", "c", "GPIO, PWM, ADC, CAN, SCI, SPI",
       "", ".c", "Automotive 16-bit legacy core"},

      // =====================================================================
      // 32-Bit ARM Cortex-M & Classic ARM Families
      // =====================================================================
      {"lpc2148", "LPC2148", "ARM7 uVision Built-in", "NXP", "Legacy ARM7/ARM9",
       "ARM7TDMI-S", AG::ArmCortexM, 32, 60, 512, 32, T::Tier1Full,
       "Built-in ARM7", "MIT", "asm",
       "GPIO0/1, Flash, SRAM, Timer0, UART, ADC, DAC, USB",
       svd + "NXP/LPC214x.svd", ".s", "Native built-in engine (ready offline)"},
      {"lpc2129", "LPC2129", "ARM7 CAN", "NXP", "Legacy ARM7/ARM9",
       "ARM7TDMI-S", AG::ArmCortexM, 32, 60, 256, 16, T::Tier1Full,
       "Built-in ARM7", "MIT", "asm", "GPIO, CAN, Timer0, UART, ADC, SPI",
       svd + "NXP/LPC21xx.svd", ".s", "Compatible with built-in ARM7 engine"},
      {"lpc1768", "LPC1768", "mbed Cortex-M3", "NXP", "Legacy ARM7/ARM9",
       "Cortex-M3", AG::ArmCortexM, 32, 100, 512, 64, T::Tier1Full, "Renode",
       "BSD-3", "c", "GPIO, Ethernet, USB, CAN, ADC, DAC, PWM",
       svd + "NXP/LPC176x5x.svd", ".c", "Classic mbed NXP LPC1768"},

      {"stm32f030", "STM32F030", "Value Cortex-M0", "STMicroelectronics",
       "STM32 Entry", "Cortex-M0", AG::ArmCortexM, 32, 48, 64, 8, T::Tier1Full,
       "Renode", "BSD-3", "c", "GPIO, ADC, DMA, Timers, USART, SPI, I2C",
       svd + "STMicro/STM32F0x0.svd", ".c", "Entry-level STM32F0"},
      {"stm32f103c8", "STM32F103C8T6", "Blue Pill", "STMicroelectronics",
       "STM32 Entry", "Cortex-M3", AG::ArmCortexM, 32, 72, 64, 20, T::Tier1Full,
       "Renode", "BSD-3", "ino", "GPIO, USB, CAN, ADC, DMA, USART, SPI, I2C",
       svd + "STMicro/STM32F103.svd", ".ino", "Iconic Blue Pill board"},
      {"stm32g071", "STM32G071", "Mainstream M0+", "STMicroelectronics",
       "STM32 Entry", "Cortex-M0+", AG::ArmCortexM, 32, 64, 128, 36,
       T::Tier1Full, "BopCore + Renode", "BSD-3", "c",
       "GPIO, USB-PD, ADC, DAC, DMA, USART, SPI", svd + "STMicro/STM32G071.svd",
       ".c", "Modern STM32G0 mainstream MCU"},
      {"stm32c011", "STM32C011", "Ultra-Low-Cost M0+", "STMicroelectronics",
       "STM32 Entry", "Cortex-M0+", AG::ArmCortexM, 32, 48, 32, 6, T::Tier1Full,
       "BopCore + Renode", "BSD-3", "c", "GPIO, ADC, Timers, USART, SPI, I2C",
       svd + "STMicro/STM32C011.svd", ".c",
       "8-bit price replacement Cortex-M0+"},

      {"stm32f407vg", "STM32F407VG", "Discovery F4", "STMicroelectronics",
       "STM32 High-Perf", "Cortex-M4F", AG::ArmCortexM, 32, 168, 1024, 192,
       T::Tier1Full, "Renode", "BSD-3", "c",
       "FPU, Ethernet, USB OTG, DCMI Camera, Audio I2S, DAC, ADC",
       svd + "STMicro/STM32F407.svd", ".c", "Flagship F4 Discovery MCU"},
      {"stm32f411ce", "STM32F411CE", "Black Pill", "STMicroelectronics",
       "STM32 High-Perf", "Cortex-M4F", AG::ArmCortexM, 32, 100, 512, 128,
       T::Tier1Full, "Renode", "BSD-3", "ino",
       "FPU, USB, I2S Audio, ADC, DMA, SPI, I2C", svd + "STMicro/STM32F411.svd",
       ".ino", "Popular Black Pill dev board"},
      {"stm32f746", "STM32F746", "Discovery F7", "STMicroelectronics",
       "STM32 High-Perf", "Cortex-M7", AG::ArmCortexM, 32, 216, 1024, 320,
       T::Tier1Full, "Renode", "BSD-3", "c",
       "FPU, LCD-TFT, Ethernet, Camera DCMI, Audio, USB",
       svd + "STMicro/STM32F746.svd", ".c", "High-perf Cortex-M7 MCU"},
      {"stm32h743", "STM32H743", "High-Perf H7", "STMicroelectronics",
       "STM32 High-Perf", "Cortex-M7", AG::ArmCortexM, 32, 480, 2048, 1024,
       T::Tier1Full, "Renode", "BSD-3", "c",
       "DP-FPU, 1MB RAM, Ethernet, DCMI, USB, CAN-FD, Audio",
       svd + "STMicro/STM32H743.svd", ".c", "Flagship 480MHz Cortex-M7"},
      {"stm32h750", "STM32H750", "Value H7", "STMicroelectronics",
       "STM32 High-Perf", "Cortex-M7", AG::ArmCortexM, 32, 480, 128, 1024,
       T::Tier1Full, "Renode", "BSD-3", "c",
       "DP-FPU, 1MB RAM, Crypto, DCMI, USB, QSPI",
       svd + "STMicro/STM32H750.svd", ".c", "128KB Flash + 1MB RAM H7"},

      {"stm32l053", "STM32L053", "Ultra-Low-Power L0", "STMicroelectronics",
       "STM32 Low-Power", "Cortex-M0+", AG::ArmCortexM, 32, 32, 64, 8,
       T::Tier1Full, "Renode", "BSD-3", "c", "GPIO, LCD, USB, ADC, DAC, RTC",
       svd + "STMicro/STM32L053.svd", ".c", "Battery-powered Cortex-M0+"},
      {"stm32l476", "STM32L476", "Nucleo L4", "STMicroelectronics",
       "STM32 Low-Power", "Cortex-M4F", AG::ArmCortexM, 32, 80, 1024, 128,
       T::Tier1Full, "Renode", "BSD-3", "c",
       "FPU, USB, LCD, CAN, ADC, DAC, DFSDM Audio",
       svd + "STMicro/STM32L476.svd", ".c", "Low-power Cortex-M4F"},
      {"stm32u575", "STM32U575", "TrustZone U5", "STMicroelectronics",
       "STM32 Low-Power", "Cortex-M33", AG::ArmCortexM, 32, 160, 2048, 786,
       T::Tier1Full, "Renode", "BSD-3", "c",
       "TrustZone, FPU, ADC, DAC, USB, OCTOSPI, Camera",
       svd + "STMicro/STM32U575.svd", ".c", "Next-gen ultra-low-power M33"},

      {"stm32wb55", "STM32WB55", "BLE Zigbee Thread", "STMicroelectronics",
       "STM32 Wireless", "Cortex-M4F+M0+", AG::ArmCortexM, 32, 64, 1024, 256,
       T::Tier1Full, "BopCore + Renode", "BSD-3", "c",
       "BLE 5.3, Zigbee, Thread, USB, ADC, QSPI",
       svd + "STMicro/STM32WB55_CM4.svd", ".c", "Dual-core wireless STM32"},
      {"stm32wl55", "STM32WL55", "LoRa Wireless", "STMicroelectronics",
       "STM32 Wireless", "Cortex-M4+M0+", AG::ArmCortexM, 32, 48, 256, 64,
       T::Tier1Full, "BopCore + Renode", "BSD-3", "c",
       "LoRa Sub-GHz, FSK, ADC, DAC, DMA", svd + "STMicro/STM32WL5x_CM4.svd",
       ".c", "Integrated LoRa SoC"},

      {"lpc55s69", "LPC55S69", "Dual Cortex-M33", "NXP", "Modern Cortex-M",
       "Cortex-M33", AG::ArmCortexM, 32, 150, 640, 320, T::Tier1Full, "Renode",
       "BSD-3", "c", "Dual M33, TrustZone, USB HS, ADC, I2S, Crypto",
       svd + "NXP/LPC55S69_cm33_core0.svd", ".c", "Security-focused dual M33"},
      {"imxrt1062", "i.MX RT1062", "Teensy 4.0 Teensy 4.1", "NXP",
       "Modern Cortex-M", "Cortex-M7", AG::ArmCortexM, 32, 600, 2048, 1024,
       T::Tier1Full, "BopCore + Renode", "BSD-3", "ino",
       "600MHz M7, FPU, Audio I2S, Camera CSI, USB, Ethernet, CAN",
       svd + "NXP/MIMXRT1062.svd", ".ino", "Crossover MCU powering Teensy 4.x"},
      {"k64f", "Kinetis K64F", "FRDM-K64F", "NXP", "Modern Cortex-M",
       "Cortex-M4F", AG::ArmCortexM, 32, 120, 1024, 256, T::Tier1Full, "Renode",
       "BSD-3", "c", "FPU, Ethernet, USB, CAN, SDHC, ADC, DAC",
       svd + "NXP/MK64F12.svd", ".c", "Well-supported Renode/Zephyr MCU"},
      {"kl25z", "Kinetis KL25Z", "FRDM-KL25Z", "NXP", "Modern Cortex-M",
       "Cortex-M0+", AG::ArmCortexM, 32, 48, 128, 16, T::Tier1Full, "Renode",
       "BSD-3", "c", "GPIO, USB, ADC, DAC, TSI Touch, UART",
       svd + "NXP/MKL25Z4.svd", ".c", "Low-cost NXP Cortex-M0+"},
      {"mcxn947", "MCX N947", "FRDM-MCXN947", "NXP", "Modern Cortex-M",
       "Cortex-M33", AG::ArmCortexM, 32, 150, 2048, 512, T::Tier1Full,
       "BopCore + Renode", "BSD-3", "c",
       "Dual M33, NPU, USB, CAN-FD, Ethernet, Camera",
       svd + "NXP/MCXN947_cm33_core0.svd", ".c", "Modern NXP AI-ready M33"},

      {"atsamd21g18", "ATSAMD21G18", "Arduino Zero MKR", "Microchip",
       "SAM Series", "Cortex-M0+", AG::ArmCortexM, 32, 48, 256, 32,
       T::Tier1Full, "Renode", "BSD-3", "ino",
       "GPIO, USB, SERCOM, ADC, DAC, I2S", svd + "Microchip/ATSAMD21G18A.svd",
       ".ino", "Arduino Zero / Feather M0 MCU"},
      {"atsamd51j19", "ATSAMD51J19", "Feather M4 Metro M4", "Microchip",
       "SAM Series", "Cortex-M4F", AG::ArmCortexM, 32, 120, 512, 192,
       T::Tier1Full, "BopCore + Renode", "BSD-3", "ino",
       "FPU, USB, Dual DAC, ADC, QSPI, CAN", svd + "Microchip/ATSAMD51J19A.svd",
       ".ino", "Fast Cortex-M4F Arduino MCU"},
      {"atsam3x8e", "ATSAM3X8E", "Arduino Due", "Microchip", "SAM Series",
       "Cortex-M3", AG::ArmCortexM, 32, 84, 512, 96, T::Tier1Full, "Renode",
       "BSD-3", "ino", "GPIO, USB OTG, CAN, Ethernet, Dual DAC, ADC",
       svd + "Microchip/ATSAM3X8E.svd", ".ino", "Classic 32-bit Arduino Due"},
      {"atsame70", "ATSAME70", "SAM E70", "Microchip", "SAM Series",
       "Cortex-M7", AG::ArmCortexM, 32, 300, 2048, 384, T::Tier1Full, "Renode",
       "BSD-3", "c", "DP-FPU, Ethernet, USB HS, CAN-FD, ISI Camera",
       svd + "Microchip/ATSAME70Q21.svd", ".c", "High-speed Cortex-M7 SAM"},

      {"tm4c123gh6pm", "TM4C123GH6PM", "Tiva C LaunchPad", "Texas Instruments",
       "TI ARM", "Cortex-M4F", AG::ArmCortexM, 32, 80, 256, 32, T::Tier1Full,
       "QEMU", "GPLv2", "c", "FPU, USB, 2x CAN, ADC, PWM, UART, SSI, I2C",
       svd + "TexasInstruments/TM4C123GH6PM.svd", ".c",
       "Beloved EE curriculum MCU"},
      {"mspm0g3507", "MSPM0G3507", "MSPM0 LaunchPad", "Texas Instruments",
       "TI ARM", "Cortex-M0+", AG::ArmCortexM, 32, 80, 128, 32, T::Tier1Full,
       "BopCore + Renode", "BSD-3", "c",
       "ADC, DAC, CAN-FD, MathACL, OpAmp, UART",
       svd + "TexasInstruments/MSPM0G3507.svd", ".c",
       "Modern 80MHz Cortex-M0+"},
      {"cc2652r", "CC2652R", "SimpleLink BLE Zigbee", "Texas Instruments",
       "TI ARM", "Cortex-M4F", AG::ArmCortexM, 32, 48, 352, 80, T::Tier1Full,
       "Renode", "BSD-3", "c", "BLE 5.2, Zigbee, Thread, ADC, I2S, UART",
       svd + "TexasInstruments/CC2652R1F.svd", ".c",
       "Multi-protocol wireless MCU"},
      {"cc1352p", "CC1352P", "SimpleLink Sub-GHz BLE", "Texas Instruments",
       "TI ARM", "Cortex-M4F", AG::ArmCortexM, 32, 48, 352, 80, T::Tier1Full,
       "BopCore + Renode", "BSD-3", "c",
       "Sub-1GHz, +20dBm PA, BLE 5.2, Thread, ADC",
       svd + "TexasInstruments/CC1352P1F3.svd", ".c", "Dual-band wireless MCU"},

      {"rp2040", "RP2040", "Raspberry Pi Pico", "Raspberry Pi", "Raspberry Pi",
       "Dual Cortex-M0+", AG::ArmCortexM, 32, 133, 2048, 264, T::Tier1Full,
       "Renode", "BSD-3", "py",
       "Dual M0+, 8x PIO, USB, ADC, UART, SPI, I2C, PWM",
       svd + "RaspberryPi/RP2040.svd", ".py", "Pico MicroPython/C/Arduino"},
      {"rp2350", "RP2350", "Raspberry Pi Pico 2", "Raspberry Pi",
       "Raspberry Pi", "Dual M33 / Hazard3", AG::ArmCortexM, 32, 150, 4096, 520,
       T::Tier1Full, "BopCore + Renode", "BSD-3", "py",
       "Dual M33/RISC-V, 12x PIO, TrustZone, USB, ADC",
       svd + "RaspberryPi/RP2350.svd", ".py", "Next-gen ARM/RISC-V dual-core"},

      {"nrf52832", "nRF52832", "Nordic BLE", "Nordic", "Nordic nRF",
       "Cortex-M4F", AG::ArmCortexM, 32, 64, 512, 64, T::Tier1Full, "Renode",
       "BSD-3", "c", "BLE 5, NFC, PDM/I2S Audio, ADC, SPI, I2C",
       svd + "Nordic/nrf52.svd", ".c", "Virtual BLE radio in Renode"},
      {"nrf52840", "nRF52840", "Feather nRF52840 Dongle", "Nordic",
       "Nordic nRF", "Cortex-M4F", AG::ArmCortexM, 32, 64, 1024, 256,
       T::Tier1Full, "Renode", "BSD-3", "ino",
       "BLE 5.3, Thread, Zigbee, USB, QSPI, NFC, Audio",
       svd + "Nordic/nrf52840.svd", ".ino", "Flagship BLE/Thread/Zigbee MCU"},
      {"nrf5340", "nRF5340", "Dual M33 BLE", "Nordic", "Nordic nRF",
       "Dual Cortex-M33", AG::ArmCortexM, 32, 128, 1024, 512, T::Tier1Full,
       "BopCore + Renode", "BSD-3", "c",
       "LE Audio, BLE 5.3, NFC, USB, QSPI, TrustZone",
       svd + "Nordic/nrf5340_application.svd", ".c",
       "Dual-core wireless audio MCU"},
      {"nrf9160", "nRF9160", "Cellular IoT SiP", "Nordic", "Nordic nRF",
       "Cortex-M33", AG::ArmCortexM, 32, 64, 1024, 256, T::Tier1Full,
       "BopCore + Renode", "BSD-3", "c",
       "LTE-M, NB-IoT, GPS, TrustZone, ADC, SPI", svd + "Nordic/nrf9160.svd",
       ".c", "Integrated cellular IoT MCU"},

      {"ra2e1", "RA2E1", "Renesas RA2", "Renesas", "Renesas RA", "Cortex-M23",
       AG::ArmCortexM, 32, 48, 128, 16, T::Tier1Full, "BopCore + Renode",
       "BSD-3", "c", "GPIO, CapTouch, ADC, UART, SPI, I2C",
       svd + "Renesas/R7FA2E1A9.svd", ".c", "Entry low-power Renesas RA"},
      {"ra4m1", "RA4M1", "Arduino Uno R4", "Renesas", "Renesas RA",
       "Cortex-M4F", AG::ArmCortexM, 32, 48, 256, 32, T::Tier1Full,
       "BopCore + Renode", "BSD-3", "ino",
       "FPU, USB, CAN, 14-bit ADC, 12-bit DAC, OpAmp",
       svd + "Renesas/R7FA4M1AB.svd", ".ino",
       "Powers Arduino Uno R4 Minima/WiFi"},
      {"ra6m5", "RA6M5", "Renesas RA6", "Renesas", "Renesas RA", "Cortex-M33",
       AG::ArmCortexM, 32, 200, 2048, 512, T::Tier1Full, "BopCore + Renode",
       "BSD-3", "c", "TrustZone, Ethernet, USB HS, CAN-FD, OctaSPI",
       svd + "Renesas/R7FA6M5BH.svd", ".c", "Connected Cortex-M33 MCU"},
      {"ra8m1", "RA8M1", "Cortex-M85 Helium", "Renesas", "Renesas RA",
       "Cortex-M85", AG::ArmCortexM, 32, 480, 2048, 1024, T::Tier1Full,
       "BopCore + Renode", "BSD-3", "c",
       "Helium MVE AI, Ethernet, USB, CAN-FD, CEU Camera",
       svd + "Renesas/R7FA8M1AH.svd", ".c", "World's first Cortex-M85 MCU"},

      {"psoc4", "PSoC 4", "CY8C4245", "Infineon", "Infineon", "Cortex-M0",
       AG::ArmCortexM, 32, 48, 32, 4, T::Tier1Full, "BopCore + Renode", "BSD-3",
       "c", "CapSense, UDB, OpAmp, ADC, SCB", svd + "Infineon/CY8C4245.svd",
       ".c", "Programmable analog/digital M0"},
      {"psoc6", "PSoC 6", "CY8C6247", "Infineon", "Infineon", "Cortex-M4F+M0+",
       AG::ArmCortexM, 32, 150, 1024, 288, T::Tier1Full, "BopCore + Renode",
       "BSD-3", "c", "Dual-core, BLE, CapSense, Audio PDM/I2S, USB",
       svd + "Infineon/CY8C62x7.svd", ".c", "Dual-core IoT security MCU"},
      {"xmc1100", "XMC1100", "Infineon XMC1", "Infineon", "Infineon",
       "Cortex-M0", AG::ArmCortexM, 32, 32, 64, 16, T::Tier1Full,
       "BopCore + Renode", "BSD-3", "c", "GPIO, ADC, CCU4 PWM, USIC",
       svd + "Infineon/XMC1100.svd", ".c", "Industrial Cortex-M0"},
      {"xmc4500", "XMC4500", "Infineon XMC4", "Infineon", "Infineon",
       "Cortex-M4F", AG::ArmCortexM, 32, 120, 1024, 160, T::Tier1Full,
       "BopCore + Renode", "BSD-3", "c",
       "FPU, Ethernet, USB, CAN, ADC, DAC, PWM", svd + "Infineon/XMC4500.svd",
       ".c", "Industrial motor/power MCU"},
      {"traveo_t2g", "TRAVEO T2G", "CYT2B7", "Infineon", "Infineon",
       "Cortex-M4F/M7", AG::ArmCortexM, 32, 160, 1088, 128, T::Tier2IsaSvd,
       "BopCore Universal Core", "MIT", "c",
       "CAN-FD, LIN, Ethernet, Crypto, HSM", "", ".c",
       "Automotive body/cluster MCU"},

      {"efm32_gecko", "EFM32 Gecko", "Giant/Zero Gecko", "Silicon Labs",
       "Silicon Labs", "Cortex-M3/M4F", AG::ArmCortexM, 32, 48, 1024, 128,
       T::Tier1Full, "BopCore + Renode", "BSD-3", "c",
       "Low-Energy UART, ADC, DAC, LCD, Crypto",
       svd + "SiliconLabs/EFM32GG11B820F2048GL192.svd", ".c",
       "Energy-friendly ARM MCU"},
      {"efr32_mg", "EFR32 Mighty/Blue Gecko", "Matter Thread BLE",
       "Silicon Labs", "Silicon Labs", "Cortex-M33", AG::ArmCortexM, 32, 78,
       1536, 256, T::Tier1Full, "BopCore + Renode", "BSD-3", "c",
       "BLE 5.3, Matter, Thread, Zigbee, Sub-GHz",
       svd + "SiliconLabs/EFR32MG24B210F1536IM48.svd", ".c",
       "Multi-protocol wireless Gecko"},

      {"nuvoton_m031", "Nuvoton M031", "NuMaker M031", "Nuvoton",
       "Nuvoton & GigaDevice", "Cortex-M0", AG::ArmCortexM, 32, 48, 64, 8,
       T::Tier1Full, "BopCore + Renode", "BSD-3", "c",
       "GPIO, ADC, PWM, UART, SPI, I2C", svd + "Nuvoton/M031.svd", ".c",
       "Low-voltage 1.8V Cortex-M0"},
      {"nuvoton_m487", "Nuvoton M487", "NuMaker IoT M487", "Nuvoton",
       "Nuvoton & GigaDevice", "Cortex-M4F", AG::ArmCortexM, 32, 192, 512, 160,
       T::Tier1Full, "BopCore + Renode", "BSD-3", "c",
       "FPU, Ethernet, USB HS, CAN, SDIO, Audio", svd + "Nuvoton/M487.svd",
       ".c", "High-perf IoT Cortex-M4F"},
      {"gd32f103", "GD32F103", "STM32F103 Drop-in", "GigaDevice",
       "Nuvoton & GigaDevice", "Cortex-M3", AG::ArmCortexM, 32, 108, 128, 20,
       T::Tier1Full, "Renode", "BSD-3", "c",
       "GPIO, USB, CAN, ADC, DMA, USART, SPI, I2C",
       svd + "GigaDevice/GD32F10x_MD.svd", ".c", "Faster STM32F103 compatible"},
      {"gd32f407", "GD32F407", "GigaDevice F4", "GigaDevice",
       "Nuvoton & GigaDevice", "Cortex-M4F", AG::ArmCortexM, 32, 168, 1024, 192,
       T::Tier1Full, "Renode", "BSD-3", "c",
       "FPU, Ethernet, USB OTG, DCMI Camera, Audio, ADC",
       svd + "GigaDevice/GD32F4xx.svd", ".c", "STM32F407 compatible MCU"},

      // =====================================================================
      // 32-Bit Xtensa & RISC-V Families
      // =====================================================================
      {"esp8266", "ESP8266", "ESP-12E NodeMCU Wemos D1", "Espressif",
       "Espressif Xtensa", "Xtensa LX106", AG::XtensaRiscV, 32, 80, 4096, 80,
       T::Tier1Full, "BopCore + QEMU-Esp", "GPLv2", "ino",
       "Wi-Fi 802.11b/g/n, GPIO, ADC, PWM, SPI, I2C, UART", "", ".ino",
       "Classic Wi-Fi IoT workhorse"},
      {"esp32", "ESP32", "WROOM WROVER DevKit", "Espressif", "Espressif Xtensa",
       "Dual Xtensa LX6", AG::XtensaRiscV, 32, 240, 4096, 520, T::Tier1Full,
       "Renode / QEMU-Esp", "BSD-3 / GPLv2", "ino",
       "Wi-Fi, BLE, Audio I2S, DAC, ADC, Camera, CAN, Touch", "", ".ino",
       "Flagship dual-core Wi-Fi+BLE MCU"},
      {"esp32s2", "ESP32-S2", "USB Wi-Fi", "Espressif", "Espressif Xtensa",
       "Xtensa LX7", AG::XtensaRiscV, 32, 240, 4096, 320, T::Tier1Full,
       "BopCore + QEMU-Esp", "GPLv2", "ino",
       "Wi-Fi, USB OTG, Touch, ADC, DAC, Camera", "", ".ino",
       "Single-core native USB ESP32"},
      {"esp32s3", "ESP32-S3", "AI Vector Camera", "Espressif",
       "Espressif Xtensa", "Dual Xtensa LX7", AG::XtensaRiscV, 32, 240, 8192,
       512, T::Tier1Full, "QEMU-Esp", "GPLv2", "ino",
       "AI Vector, Wi-Fi, BLE 5, Camera, LCD, USB, I2S", "", ".ino",
       "AI/ML & ESP32-S3-CAM powerhouse"},

      {"esp32c3", "ESP32-C3", "RISC-V Wi-Fi BLE", "Espressif",
       "Espressif RISC-V", "RV32IMC", AG::XtensaRiscV, 32, 160, 4096, 400,
       T::Tier1Full, "Renode / QEMU-Esp", "BSD-3 / GPLv2", "ino",
       "Wi-Fi, BLE 5, USB-JTAG, ADC, SPI, I2C, UART", "", ".ino",
       "First-class RISC-V ESP32"},
      {"esp32c6", "ESP32-C6", "Wi-Fi 6 Thread Zigbee", "Espressif",
       "Espressif RISC-V", "RV32IMAC", AG::XtensaRiscV, 32, 160, 4096, 512,
       T::Tier1Full, "BopCore + Renode", "BSD-3", "ino",
       "Wi-Fi 6, BLE 5, 802.15.4 Thread/Zigbee, USB", "", ".ino",
       "Matter-ready Wi-Fi 6 ESP32"},
      {"esp32h2", "ESP32-H2", "BLE Thread Zigbee", "Espressif",
       "Espressif RISC-V", "RV32IMAC", AG::XtensaRiscV, 32, 96, 4096, 320,
       T::Tier1Full, "BopCore + Renode", "BSD-3", "c",
       "BLE 5.3, 802.15.4 Thread/Zigbee, Matter, ADC", "", ".c",
       "Low-power Matter mesh MCU"},
      {"esp32p4", "ESP32-P4", "Dual HP RISC-V", "Espressif", "Espressif RISC-V",
       "Dual RV32IMAFC", AG::XtensaRiscV, 32, 400, 16384, 768, T::Tier1Full,
       "BopCore + QEMU", "GPLv2", "c",
       "MIPI CSI Camera, MIPI DSI Display, H.264, USB HS, I2S", "", ".c",
       "High-performance multimedia MCU"},

      {"ch32v003", "CH32V003", "10-Cent RISC-V", "WCH", "WCH RISC-V",
       "QingKe RV32EC", AG::XtensaRiscV, 32, 48, 16, 2, T::Tier1Full,
       "BopCore + Renode", "BSD-3", "c",
       "GPIO, ADC, DMA, Timers, USART, SPI, I2C", "", ".c",
       "Ultra-popular 10-cent RISC-V MCU"},
      {"ch32v203", "CH32V203", "USB RISC-V", "WCH", "WCH RISC-V",
       "QingKe RV32IMAC", AG::XtensaRiscV, 32, 144, 64, 20, T::Tier1Full,
       "BopCore + Renode", "BSD-3", "c",
       "USB, CAN, BLE (V208), ADC, USART, SPI", "", ".c",
       "High-speed STM32F103-like RV32"},
      {"ch32v307", "CH32V307", "Ethernet RISC-V", "WCH", "WCH RISC-V",
       "QingKe RV32IMACF", AG::XtensaRiscV, 32, 144, 256, 64, T::Tier1Full,
       "BopCore + Renode", "BSD-3", "c",
       "FPU, Ethernet PHY, USB HS, DVP Camera, DAC, CAN", "", ".c",
       "Feature-packed WCH RISC-V"},

      {"gd32vf103", "GD32VF103", "Longan Nano Bumblebee", "GigaDevice",
       "GigaDevice RISC-V", "RV32IMAC", AG::XtensaRiscV, 32, 108, 128, 32,
       T::Tier1Full, "Renode", "BSD-3", "c",
       "USB, CAN, ADC, DAC, I2S Audio, USART, SPI", "", ".c",
       "First-class Bumblebee RV32 core"},
      {"fe310", "SiFive FE310", "HiFive1 Rev B", "SiFive", "SiFive & Bouffalo",
       "E31 RV32IMAC", AG::XtensaRiscV, 32, 320, 4096, 16, T::Tier1Full,
       "Renode", "BSD-3", "c", "GPIO, PWM, SPI, I2C, UART, OTP", "", ".c",
       "Flagship open RISC-V reference"},
      {"bl602", "BL602", "PineCone Wi-Fi BLE", "Bouffalo Lab",
       "SiFive & Bouffalo", "RV32IMAFC", AG::XtensaRiscV, 32, 192, 4096, 276,
       T::Tier1Full, "BopCore + Renode", "BSD-3", "c",
       "Wi-Fi, BLE 5, IR, ADC, DAC, SPI, I2C", "", ".c",
       "Affordable Wi-Fi+BLE RISC-V"},
      {"bl616", "BL616", "Wi-Fi 6 BLE Thread", "Bouffalo Lab",
       "SiFive & Bouffalo", "RV32IMAFC", AG::XtensaRiscV, 32, 320, 4096, 480,
       T::Tier1Full, "BopCore + QEMU", "GPLv2", "c",
       "Wi-Fi 6, BLE 5.2, 802.15.4, DVP Camera, Audio, USB", "", ".c",
       "Next-gen wireless RISC-V"},
      {"bl808", "BL808", "Ox64 Linux AIoT", "Bouffalo Lab", "SiFive & Bouffalo",
       "RV64 + RV32", AG::XtensaRiscV, 32, 480, 16384, 65536, T::Tier1Full,
       "BopCore + QEMU", "GPLv2", "c",
       "64-bit Linux, NPU, MIPI Camera, H.264, Wi-Fi, BLE", "", ".c",
       "Multi-core AIoT SoC"},

      // =====================================================================
      // Automotive, Industrial & Proprietary 32-Bit Families
      // =====================================================================
      {"aurix_tc275", "AURIX TC275", "ShieldBuddy TriCore", "Infineon",
       "Infineon TriCore", "Tri-core TriCore 1.6P", AG::AutoIndustrial, 32, 200,
       4096, 472, T::Tier1Full, "BopCore + QEMU-TriCore", "GPLv2", "c",
       "Lockstep, CAN, FlexRay, Ethernet, EVADC, GTM", "", ".c",
       "Safety-critical EV/ADAS MCU"},
      {"aurix_tc397", "AURIX TC397", "6-Core TriCore", "Infineon",
       "Infineon TriCore", "Hexa-core TriCore 1.6.2", AG::AutoIndustrial, 32,
       300, 16384, 2900, T::Tier1Full, "BopCore + QEMU-TriCore", "GPLv2", "c",
       "6x Cores, CAN-FD, FlexRay, Ethernet, HSM, GTM", "", ".c",
       "Flagship ASIL-D automotive MCU"},
      {"rx65n", "Renesas RX65N", "RXv2", "Renesas", "Renesas RX/RH850", "RXv2",
       AG::AutoIndustrial, 32, 120, 2048, 640, T::Tier1Full, "BopCore + QEMU",
       "GPLv2", "c", "FPU, Ethernet, USB, CAN, TFT LCD, Audio", "", ".c",
       "QEMU rx-softmmu target"},
      {"rx72n", "Renesas RX72N", "RXv3", "Renesas", "Renesas RX/RH850", "RXv3",
       AG::AutoIndustrial, 32, 240, 4096, 1024, T::Tier1Full, "BopCore + QEMU",
       "GPLv2", "c", "DP-FPU, Dual Ethernet, USB, CAN, Audio", "", ".c",
       "High-perf industrial RX core"},
      {"rh850", "Renesas RH850", "Auto Chassis", "Renesas", "Renesas RX/RH850",
       "RH850", AG::AutoIndustrial, 32, 240, 4096, 512, T::Tier2IsaSvd,
       "BopCore Universal Core", "MIT", "c",
       "CAN-FD, FlexRay, LIN, HSM, Lockstep", "", ".c",
       "Automotive register lab"},
      {"mpc5744p", "NXP MPC5744P", "Power Architecture", "NXP",
       "NXP Automotive", "e200z4 PPC", AG::AutoIndustrial, 32, 200, 2560, 384,
       T::Tier2IsaSvd, "BopCore Universal Core", "MIT", "c",
       "Lockstep PPC, FlexRay, CAN, Ethernet, eTPU", "", ".c",
       "Safety PowerPC register lab"},
      {"s32k144", "NXP S32K144", "S32K Auto M4F", "NXP", "NXP Automotive",
       "Cortex-M4F", AG::AutoIndustrial, 32, 112, 512, 64, T::Tier1Full,
       "BopCore + Renode", "BSD-3", "c",
       "CAN-FD, LIN, FlexIO, CSEc Security, ADC", svd + "NXP/S32K144.svd", ".c",
       "Popular automotive Cortex-M4F"},
      {"s32k344", "NXP S32K344", "S32K3 Lockstep M7", "NXP", "NXP Automotive",
       "Dual Cortex-M7", AG::AutoIndustrial, 32, 160, 4096, 512, T::Tier1Full,
       "BopCore + Renode", "BSD-3", "c",
       "Lockstep M7, HSE Security, Ethernet, CAN-FD", svd + "NXP/S32K344.svd",
       ".c", "Modern automotive domain MCU"},
      {"pic32mx795", "PIC32MX795F512L", "chipKIT Max32", "Microchip",
       "PIC32 (MIPS32)", "MIPS32 M4K", AG::AutoIndustrial, 32, 80, 512, 128,
       T::Tier1Full, "BopCore + QEMU", "GPLv2", "c",
       "Ethernet, USB OTG, 2x CAN, ADC, SPI, I2C", "", ".c",
       "QEMU mipsel-softmmu compatible"},
      {"pic32mz2048", "PIC32MZ2048EFH", "MIPS32 EF", "Microchip",
       "PIC32 (MIPS32)", "MIPS32 microAptiv", AG::AutoIndustrial, 32, 200, 2048,
       512, T::Tier1Full, "BopCore + QEMU", "GPLv2", "c",
       "FPU, DSP, Ethernet, USB HS, CAN, Audio I2S", "", ".c",
       "High-speed MIPS32 MCU"},
      {"tms320f28379d", "TMS320F28379D", "C2000 Delfino", "Texas Instruments",
       "TI C2000 DSP", "Dual C28x+CLA", AG::AutoIndustrial, 32, 200, 1024, 204,
       T::Tier2IsaSvd, "BopCore Universal Core", "MIT", "c",
       "Dual C28x, HR-PWM, 16-bit ADC, CAN, QEP", "", ".c",
       "EV motor & digital power DSP"},
      {"tms320f280049c", "TMS320F280049C", "C2000 Piccolo", "Texas Instruments",
       "TI C2000 DSP", "C28x+CLA", AG::AutoIndustrial, 32, 100, 256, 100,
       T::Tier2IsaSvd, "BopCore Universal Core", "MIT", "c",
       "HR-PWM, ADC, PGA, CMPSS, CAN, FSI", "", ".c",
       "Compact real-time digital power"},
      {"p8x32a", "P8X32A", "Propeller 1", "Parallax", "Parallax Propeller",
       "8x Cog 32-bit", AG::AutoIndustrial, 32, 80, 32, 32, T::Tier2IsaSvd,
       "spinsim", "MIT", "asm", "8x Deterministic Cogs, Video, Counters, GPIO",
       "", ".spin", "8-core deterministic Spin/PASM"},
      {"p2x8c4m64p", "P2X8C4M64P", "Propeller 2", "Parallax",
       "Parallax Propeller", "8x Cog 32-bit", AG::AutoIndustrial, 32, 320, 512,
       512, T::Tier2IsaSvd, "BopCore Universal Core", "MIT", "asm",
       "8x Cogs, 64 Smart Pins, CORDIC, Video, Audio", "", ".spin2",
       "Next-gen 8-core deterministic MCU"},
  };
}

} // namespace

const std::vector<McuEntry> &McuCatalog::all() {
  static std::vector<McuEntry> kCatalog;
  static bool loadedFromDb = false;
  if (!loadedFromDb) {
    auto dbSpecs = ComponentDatabase::instance().getAllMcuSpecs();
    if (!dbSpecs.empty()) {
      kCatalog.clear();
      kCatalog.reserve(dbSpecs.size());
      // Keep metadata lookup from compiled seed only for fields not in
      // mcu_specs (e.g. starterExt, defaultLang)
      auto fallback = buildCatalog();
      for (const auto &s : dbSpecs) {
        McuEntry e;
        e.id = s.mcuId;
        e.name = s.name;
        e.aliases = s.aliases;
        e.vendor = s.vendor;
        e.family = s.family;
        e.core = s.core;
        std::string ag = toLower(s.archGroup);
        if (ag.find("8") != std::string::npos &&
            ag.find("16") == std::string::npos)
          e.archGroup = ArchGroup::Bit8;
        else if (ag.find("16") != std::string::npos)
          e.archGroup = ArchGroup::Bit16;
        else if (ag.find("xtensa") != std::string::npos ||
                 ag.find("risc") != std::string::npos)
          e.archGroup = ArchGroup::XtensaRiscV;
        else if (ag.find("auto") != std::string::npos ||
                 ag.find("ind") != std::string::npos)
          e.archGroup = ArchGroup::AutoIndustrial;
        else
          e.archGroup = ArchGroup::ArmCortexM;
        e.bitWidth = s.bitWidth > 0 ? s.bitWidth : 32;
        e.clockMHz = static_cast<int>(s.clockMhz + 0.5);
        e.flashKB = s.flashKb;
        e.sramKB = s.sramKb;
        if (s.emulationTier == 2)
          e.tier = EmulationTier::Tier2IsaSvd;
        else if (s.emulationTier == 3)
          e.tier = EmulationTier::Tier3RegisterLab;
        else
          e.tier = EmulationTier::Tier1Full;
        e.engine = s.engineName;
        e.engineLicense = "DB";
        e.defaultLang = "c";
        e.peripherals = s.peripherals;
        e.svdOrConfigUrl = s.svdUrl;
        e.starterExt = ".c";
        e.notes = s.notes;
        for (const auto &fb : fallback) {
          if (fb.id == e.id) {
            e.engineLicense = fb.engineLicense;
            e.defaultLang = fb.defaultLang;
            e.starterExt = fb.starterExt;
            break;
          }
        }
        kCatalog.push_back(std::move(e));
      }
      loadedFromDb = true;
    } else if (kCatalog.empty()) {
      kCatalog = buildCatalog();
    }
  }
  return kCatalog;
}

const McuEntry *McuCatalog::findById(const std::string &id) {
  for (const auto &entry : all()) {
    if (entry.id == id)
      return &entry;
  }
  return nullptr;
}

std::vector<const McuEntry *> McuCatalog::filter(const std::string &query,
                                                 ArchGroup arch,
                                                 EmulationTier tier) {
  std::string q = toLower(query);
  std::vector<const McuEntry *> out;
  for (const auto &e : all()) {
    if (arch != ArchGroup::All && e.archGroup != arch)
      continue;
    if (tier != EmulationTier::All && e.tier != tier)
      continue;
    if (!q.empty()) {
      bool match = containsCI(e.name, q) || containsCI(e.id, q) ||
                   containsCI(e.aliases, q) || containsCI(e.vendor, q) ||
                   containsCI(e.family, q) || containsCI(e.core, q) ||
                   containsCI(e.engine, q) || containsCI(e.peripherals, q);
      if (!match)
        continue;
    }
    out.push_back(&e);
  }
  return out;
}

const char *McuCatalog::archLabel(ArchGroup g) {
  switch (g) {
  case ArchGroup::Bit8:
    return "8-Bit Classic";
  case ArchGroup::Bit16:
    return "16-Bit & DSP";
  case ArchGroup::ArmCortexM:
    return "32-Bit ARM";
  case ArchGroup::XtensaRiscV:
    return "Xtensa & RISC-V";
  case ArchGroup::AutoIndustrial:
    return "Auto & Industrial";
  default:
    return "All Architectures";
  }
}

const char *McuCatalog::tierLabel(EmulationTier t) {
  switch (t) {
  case EmulationTier::Tier1Full:
    return "Tier 1 - Full Emulation";
  case EmulationTier::Tier2IsaSvd:
    return "Tier 2 - ISA + SVD";
  case EmulationTier::Tier3RegisterLab:
    return "Tier 3 - Register Lab";
  default:
    return "All Tiers";
  }
}

const char *McuCatalog::tierShort(EmulationTier t) {
  switch (t) {
  case EmulationTier::Tier1Full:
    return "Tier 1";
  case EmulationTier::Tier2IsaSvd:
    return "Tier 2";
  case EmulationTier::Tier3RegisterLab:
    return "Tier 3";
  default:
    return "-";
  }
}

std::string McuCatalog::generateStarterTemplate(const McuEntry &mcu) {
  if (mcu.starterExt == ".ino") {
    return "void setup() {\r\n    // YOUR CODE HERE\r\n}\r\n\r\nvoid loop() "
           "{\r\n}\r\n";
  } else if (mcu.starterExt == ".py") {
    return "# YOUR CODE HERE\r\n";
  } else if (mcu.starterExt == ".c") {
    return "int main(void) {\r\n    // YOUR CODE HERE\r\n    return "
           "0;\r\n}\r\n";
  } else if (mcu.starterExt == ".rs") {
    return "fn main() {\r\n    // YOUR CODE HERE\r\n}\r\n";
  } else if (mcu.starterExt == ".spin" || mcu.starterExt == ".spin2") {
    return "PUB main()\r\n  ' YOUR CODE HERE\r\n";
  }
  return "        AREA    RESET, CODE, READONLY\r\n        ENTRY\r\n; YOUR "
         "CODE HERE\r\n        END\r\n";
}

std::string McuCatalog::generateConfigJson(const McuEntry &mcu) {
  auto esc = [](const std::string &s) {
    std::string r;
    for (char c : s) {
      if (c == '"' || c == '\\')
        r.push_back('\\');
      r.push_back(c);
    }
    return r;
  };
  std::ostringstream ss;
  ss << "{\n"
     << "  \"id\": \"" << esc(mcu.id) << "\",\n"
     << "  \"name\": \"" << esc(mcu.name) << "\",\n"
     << "  \"vendor\": \"" << esc(mcu.vendor) << "\",\n"
     << "  \"family\": \"" << esc(mcu.family) << "\",\n"
     << "  \"core\": \"" << esc(mcu.core) << "\",\n"
     << "  \"bits\": " << mcu.bitWidth << ",\n"
     << "  \"clock_mhz\": " << mcu.clockMHz << ",\n"
     << "  \"flash_kb\": " << mcu.flashKB << ",\n"
     << "  \"sram_kb\": " << mcu.sramKB << ",\n"
     << "  \"emulation_tier\": " << static_cast<int>(mcu.tier) << ",\n"
     << "  \"engine\": \"" << esc(mcu.engine) << "\",\n"
     << "  \"engine_license\": \"" << esc(mcu.engineLicense) << "\",\n"
     << "  \"peripherals\": \"" << esc(mcu.peripherals) << "\",\n"
     << "  \"svd_url\": \"" << esc(mcu.svdOrConfigUrl) << "\",\n"
     << "  \"starter_ext\": \"" << esc(mcu.starterExt) << "\",\n"
     << "  \"notes\": \"" << esc(mcu.notes) << "\"\n"
     << "}\n";
  return ss.str();
}

} // namespace bopcore
