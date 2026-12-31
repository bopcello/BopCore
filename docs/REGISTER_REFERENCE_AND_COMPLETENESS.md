# BopCore Register Architecture Reference & Completeness Report

> **Purpose:** Documents every core CPU register, status register, banked register, saved status register (`SPSR`), and key peripheral register implemented in BopCore's built-in simulation engines, cross-referenced against official manufacturer documentation. Explicitly flags what is **Implemented**, **Partial / Planned**, or **Not Applicable** for each architecture — never assuming registers are universal.

---

## 1. Critical Verification: `IFTM` and `SPSR`

| Name | Official Status | Architecture Applicability | Implementation in BopCore |
|---|---|---|---|
| **IFTM** | **Not a standalone register** on ARM, Cortex-M, AVR, 8051, Z80, or RISC-V. On **ARM7TDMI-S (ARMv4T)** (e.g., NXP LPC2148 / LPC2129), **I, F, T, and M[4:0]** are the control/mode bitfields in bits `[7:0]` of **CPSR** and the five banked **SPSR** registers. | ARM7TDMI-S (LPC2148, LPC2129): **Applicable (bitfield of CPSR/SPSR)**. Cortex-M, AVR, MCS-51, Z80, RISC-V: **Not Applicable**. | **Implemented** in `ArmCpu` / `Arm7Engine`: exposed under expandable `CPSR` as `I (IFTM)` (bit 7, IRQ disable), `F (IFTM)` (bit 6, FIQ disable), `T (IFTM)` (bit 5, Thumb state), and `M (Mode)` (bits 4:0). All are editable when halted/stopped. |
| **SPSR** (`SPSR_fiq`, `SPSR_irq`, `SPSR_svc`, `SPSR_abt`, `SPSR_und`) | Official Saved Program Status Registers per ARMv4T ARM7TDMI-S Technical Reference Manual (ARM DDI 0100I). **There is no SPSR in User (`0x10`) or System (`0x1F`) mode.** | ARM7TDMI-S: **All 5 banked SPSRs required**. Cortex-M: **Not Applicable** (uses `xPSR` stacked automatically on exception entry). AVR, MCS-51, Z80, RISC-V: **Not Applicable** (use stack or `mepc`/`mstatus.MPIE`). | **Implemented** in `ArmCpu` / `Arm7Engine`: all 5 separate banked SPSR registers (`SPSR_fiq`, `SPSR_irq`, `SPSR_svc`, `SPSR_abt`, `SPSR_und`) are stored, exposed in the Registers pane, read/written by `MRS`/`MSR`, and editable when stopped. |

---

## 2. Per-Engine Core Register Inventory & Status

### 2.1 ARM7TDMI-S (`Arm7Engine`: `lpc2148`, `lpc2129`)
- **Reference:** ARM7TDMI-S Technical Reference Manual (ARM DDI 0234A), ARMv4T Architecture Reference Manual (ARM DDI 0100I), NXP LPC214x User Manual (UM10139).
- **Implemented & Editable Core Registers:**
  - `R0`–`R12` (32-bit GPRs; `R8`–`R12` banked between `FIQ` and all other modes).
  - `R13 (SP)` (32-bit Stack Pointer; banked per `USR/SYS`, `FIQ`, `IRQ`, `SVC`, `ABT`, `UND`).
  - `R14 (LR)` (32-bit Link Register; banked per `USR/SYS`, `FIQ`, `IRQ`, `SVC`, `ABT`, `UND`).
  - `R15 (PC)` (32-bit Program Counter).
  - `SPSR_fiq`, `SPSR_irq`, `SPSR_svc`, `SPSR_abt`, `SPSR_und` (32-bit; RW in debugger).
  - `CPSR` (32-bit) with expanded editable fields:
    - `N` (bit 31, Negative)
    - `Z` (bit 30, Zero)
    - `C` (bit 29, Carry)
    - `V` (bit 28, Overflow)
    - `Q` (bit 27, Saturation — architectural note: reserved on pure ARM7TDMI-S, present on ARMv5TE+)
    - `I (IFTM)` (bit 7, IRQ disable)
    - `F (IFTM)` (bit 6, FIQ disable)
    - `T (IFTM)` (bit 5, Thumb state)
    - `M (Mode)` (bits 4:0 — `0x10 USR`, `0x11 FIQ`, `0x12 IRQ`, `0x13 SVC`, `0x17 ABT`, `0x1B UND`, `0x1F SYS`). Switching `M` swaps the banked registers automatically.
- **Exception / SWI Behavior:**
  - `CpuState::haltOnSwi` is configurable (defaults to `true` for compatibility with existing sample programs & unit tests). When `false`, `SWI` executes real ARM7TDMI-S exception entry: `CPSR → SPSR_svc`, `nextPc → LR_svc`, switches to `SVC (0x13)`, sets `I=1`, clears `T=0`, vectors `PC = 0x00000008`.
- **Memory-Mapped Peripherals (UM10139):**
  - **Implemented:** `IOPIN0/1`, `IOSET0/1`, `IODIR0/1`, `IOCLR0/1`, `PINSEL0/1/2`, `U0THR`, `U0LSR`, `AD0CR`, `AD0GDR`, `AD0DR0..AD0DR7`, `DACR`.
  - **Partial / Planned (not yet modeled behaviorally):** `VIC` (`VICIRQStatus`, `VICFIQStatus`, `VICRawIntr`, `VICIntSelect`, `VICIntEnable`, `VICIntEnClr`, `VICSoftInt`, `VICSoftIntClear`, `VICVectAddr`, `VICVectAddr0..15`, `VICVectCntl0..15`), `PLL0/1`, `MAM`, `VPBDIV`, `TIMER0/1`, `PWM`, `WDT`, `RTC`, `SPI/SSP`, `I2C0/1`, `USB`, `EMAC`.

### 2.2 Microchip AVR8 (`Avr8Engine`: `atmega328p`, `atmega2560`, `atmega32u4`, `attiny85`, `attiny13a`, `avr128da48`, `avr64dd32`)
- **Reference:** Microchip ATmega328P Datasheet (DS40002061B).
- **Implemented & Editable Core Registers:**
  - `R0`–`R31` (8-bit GPRs; full 32 registers exposed).
  - `X (R27:R26)`, `Y (R29:R28)`, `Z (R31:R30)` (16-bit pointer register pairs).
  - `SP` (16-bit Stack Pointer, `SPH:SPL`).
  - `PC` (16-bit Program Counter).
  - `SREG` (8-bit Status Register, I/O `0x3F` / data `0x5F`) with all 8 expanded bits: `I` (7), `T` (6), `H` (5), `S` (4), `V` (3), `N` (2), `Z` (1), `C` (0).
- **Not Applicable:** `IFTM`, `SPSR`, processor operating modes / banked registers.
- **Partial / Planned:** Full Timer0/1/2, USART, TWI, SPI, WDT, EICRA/EIMSK/PCICR/PCMSK interrupt controller vectoring, `RAMPZ`/`EIND` on ATmega2560.

### 2.3 Intel MCS-51 / 8051 (`Mcs51Engine`: `i8051`, `at89c51`, `at89s52`, `efm8bb`, `efm8sb`, `n76e003`, `ms51`)
- **Reference:** Intel MCS-51 Microcontroller Family User's Manual (272383-002).
- **Implemented & Editable Core & Key SFR Registers:**
  - `A (ACC)` (`0xE0`), `B` (`0xF0`), active-bank `R0`–`R7` (selected by `PSW[4:3]` `RS1:RS0`), `SP` (`0x81`), `DPTR` (`DPH:DPL`, `0x83:0x82`).
  - Ports: `P0` (`0x80`), `P1` (`0x90`), `P2` (`0xA0`), `P3` (`0xB0`).
  - Interrupt & Peripheral Control SFRs: `IE` (`0xA8`), `IP` (`0xB8`), `TCON` (`0x88`), `TMOD` (`0x89`), `SCON` (`0x98`).
  - `PC` (16-bit).
  - `PSW` (`0xD0`) with all 8 expanded bits: `CY` (7), `AC` (6), `F0` (5), `RS1` (4), `RS0` (3), `OV` (2), `F1` (1), `P` (0).
- **Not Applicable:** `IFTM`, `SPSR`.
- **Partial / Planned:** Full Timer0/1/2 overflow & serial interrupt vectoring, `TH0/TL0/TH1/TL1`, `PCON`, `SBUF` RX, device-specific CIP-51 / N76E003 / MS51 extended SFR pages.

### 2.4 Zilog Z80 (`Z80Engine`: `z80`)
- **Reference:** Zilog Z80 CPU User Manual (UM0080).
- **Implemented & Editable Core Registers:**
  - `A`, `F`, `B`, `C`, `D`, `E`, `H`, `L` (8-bit).
  - `IX`, `IY`, `SP`, `PC` (16-bit).
  - `F` (Status) expanded flags: `S` (7), `Z` (6), `H` (4), `P/V` (2), `N` (1), `C` (0).
- **Not Applicable:** `IFTM`, `SPSR`.
- **Partial / Planned:** Alternate register bank (`AF'`, `BC'`, `DE'`, `HL'`), interrupt vector `I`, refresh `R`, `IFF1`/`IFF2`, Interrupt Mode `IM 0/1/2`.

### 2.5 RISC-V RV32IMAC / RV32EC (`RiscVEngine`: `esp32c3`, `esp32c6`, `esp32h2`, `esp32p4`, `ch32v003`, `ch32v203`, `ch32v307`, `gd32vf103`, `fe310`, `bl602`, `bl616`, `bl808`)
- **Reference:** RISC-V Unprivileged & Privileged ISA Specifications (v20211203).
- **Implemented & Editable Core & Machine CSRs:**
  - `x0(zero)`–`x31(t6)` (32 GPRs for RV32I; `x0`–`x15` for `ch32v003` RV32EC). `x0(zero)` is marked read-only (`editable = false`).
  - `PC` (32-bit).
  - Machine CSRs: `mie` (`0x304`), `mtvec` (`0x305`), `mscratch` (`0x340`), `mepc` (`0x341`), `mcause` (`0x342`), `mip` (`0x344`).
  - `mstatus` (`0x300`) with expanded fields: `MIE` (bit 3), `MPIE` (bit 7), `MPP` (bits 12:11).
- **Not Applicable:** `IFTM`, `SPSR`, ARM-style banked registers.
- **Partial / Planned:** Full trap/CLIC/PLIC interrupt delivery, CSR instruction execution (`CSRRW`, `CSRRS`, `CSRRC`, `MRET`), vendor-specific SoC peripherals (ESP32, CH32V, FE310, BL6xx).

### 2.6 Universal Multi-Architecture Engine (`UniversalEngine`)
- **Implemented:** Architecture-named register set (`regNames_`), `PC`, `SR` with `N`, `Z`, `C` flags, all editable via `setRegister` / `setStatusFlag`.
- **Status:** Tier 2 register lab & instruction-level sandbox. Device-specific SVD peripheral maps, interrupt controllers, and silicon-revision errata are **not yet loaded** into `UniversalEngine`.

---

## 3. Registers Pane Editing & Execution Control

- **Columns:**
  1. `Register` — official register or flag name.
  2. `Value (Hex)` — formatted `0xXX`, `0xXXXX`, or `0xXXXXXXXX`.
  3. `Decimal` — unsigned decimal representation of the current value.
- **Editing when halted, stopped, or not running:**
  - Click any value cell in **Value (Hex)** or **Decimal** while not running (`!g_running`).
  - Type a value in **decimal** (`120`, `-5`), **hex** (`0x78` or `78h`), or **binary** (`0b1111`).
  - Click the **Write** button (or press `Enter`) to forcibly write the value directly into the CPU register/flag. Press `Esc` to cancel.
  - Read-only registers (e.g., RISC-V `x0(zero)`) are shown in gray and reject edits.
- **Continuing execution after editing:**
  - If **stopped** (paused by **Stop (`Esc`)** or a breakpoint): press **Run (`F5`)** to continue running from the current PC, or **Step Into (`F11`)** to execute one instruction with the new register value.
  - If **halted** (e.g., reached end of code or `SWI` with halt-on-SWI enabled): pressing **Run (`F5`)** currently performs a CPU **Reset** before running; use **Stop (`Esc`)** on a running/breakpointed session when you want to edit registers and resume mid-program.

