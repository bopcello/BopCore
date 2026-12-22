<div align="center">

<img src="assets/app_icon.png" alt="LPC2148 uVision Simulator Logo" width="128" height="128" />

# LPC2148 uVision Simulator

**A lightweight, single-screen ARM7TDMI-S (ARMv4T) assembler, emulator, and debugger for Windows — inspired by Keil uVision.**

[![Platform](https://img.shields.io/badge/platform-Windows%20x64-0078D6?style=flat-square&logo=windows)](https://github.com/bopcello/LPC2148-uVision-Simulator/releases/latest)
[![Release](https://img.shields.io/github/v/release/bopcello/LPC2148-uVision-Simulator?style=flat-square&color=38BDF8)](https://github.com/bopcello/LPC2148-uVision-Simulator/releases/latest)
[![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C?style=flat-square&logo=cplusplus)](src/main.cpp)
[![Installer](https://img.shields.io/badge/installer-WiX%20MSI%20x64-0F172A?style=flat-square)](scripts/build_msi.ps1)
[![License: MIT](https://img.shields.io/badge/license-MIT-22C55E?style=flat-square)](LICENSE)

[Download Latest MSI](https://github.com/bopcello/LPC2148-uVision-Simulator/releases/latest) · [Features](#-features) · [Keyboard Shortcuts](#-keyboard-shortcuts) · [Build from Source](#-build-from-source) · [MSI Installer](#-msi-installer-architecture)

</div>

---

## ✨ Features

- **Integrated Scintilla Editor + Lexilla Highlighting** — Fast, native Win32 code editor with syntax highlighting for **ARM Assembly (`.s`)**, **C**, **Makefile**, and **Plain Text**, plus breakpoint gutter and live PC arrow highlighting.
- **Built-in ARM7TDMI-S (ARMv4T) Assembler** — Assembles ARM instructions, directives (`AREA`, `ENTRY`, `END`), labels, literal pools (`LDR Rn, =imm`), and LPC2148 peripheral symbols directly in memory — zero external toolchain required.
- **Cycle-by-Cycle Execution & Debugging** — Full Run, Stop, Reset, Step Into, Step Over, Step Out, Run to Cursor, and toggleable breakpoints.
- **Live Register & Flag Inspector** — Real-time view of `R0`–`R15` (`SP`, `LR`, `PC`) and expandable `CPSR` flags (`N`, `Z`, `C`, `V`, mode bits).
- **Disassembly & Memory Viewer** — Live disassembly synchronized with the program counter, plus an interactive hex memory viewer with one-click jumps to:
  - **Flash**: `0x00000000`
  - **SRAM**: `0x40000000`
  - **GPIO0**: `0xE0028000` (`IOPIN0`, `IO0SET`, `IO0DIR`, `IO0CLR`)
  - **Timer0**: `0xE0004000`
- **Ready-to-Run Sample Programs** — Built-in dropdown with 4 classic lab programs:
  1. Factorial & Arithmetic (`5! = 120` stored in SRAM)
  2. Array Sum in SRAM (`0x40000000`)
  3. LPC2148 GPIO0 Blink (`IOPIN0` / `IO0SET` / `IO0CLR`)
  4. Subroutine Call & Stack (`BL` / `PUSH` / `POP`)
- **Per-Monitor DPI Aware** — Crisp native Win32 rendering across high-DPI displays.
- **Self-Contained x64 MSI Installer** — Built with WiX Toolset v3.11 featuring a modern DPI-aware folder picker, instant displayed path refresh, custom branding, shortcut checkboxes, launch-on-exit, and clean uninstall.

---

## ⌨️ Keyboard Shortcuts

| Shortcut | Action |
| :--- | :--- |
| `F7` | Build / Assemble |
| `F5` | Run |
| `Esc` | Stop Execution |
| `Ctrl+F5` | Reset CPU |
| `F11` | Step Into |
| `F10` | Step Over |
| `Ctrl+F11` | Step Out |
| `Ctrl+F10` | Run to Cursor |
| `F9` | Toggle Breakpoint |
| `Ctrl+N` / `Ctrl+O` / `Ctrl+S` | New / Open / Save File |

---

## 📦 Installation (Recommended)

1. Download **`LPC2148_uVision_v1.0.0_Setup.msi`** from the [Releases page](https://github.com/bopcello/LPC2148-uVision-Simulator/releases/latest).
2. Double-click the `.msi` to launch the setup wizard.
3. Choose your install directory using the **Browse** button (uses the modern Windows Explorer folder picker and updates the displayed path immediately).
4. Optionally toggle **Start Menu** and **Desktop** shortcuts.
5. Click **Install** and leave **Launch LPC2148 uVision Simulator** checked to start right away!

### What the MSI Installer Includes

| Feature | Details |
| :--- | :--- |
| **Custom Branding** | Generated multi-resolution `.ico` (`256/64/48/32/16`), dark-navy welcome sidebar (`dlgbmp.bmp`), header banner (`bannrbmp.bmp`), and Add/Remove Programs icon (`ARPPRODUCTICON`) |
| **Modern Folder Picker** | Custom C# DTF action (`BrowseFolderCA.cs`) invoking COM `IFileOpenDialog` (`FOS_PICKFOLDERS \| FOS_FORCEFILESYSTEM`) with Per-Monitor V2 DPI awareness and `FolderBrowserDialog` fallback |
| **Instant Path Refresh** | Republishes `INSTALLFOLDER` via `INSTALLFOLDER_REFRESH` + `SetTargetPath` so `PathEdit` updates immediately after picking a folder |
| **Custom Ready Screen** | `CustomVerifyReadyDlg` exposes Start Menu & Desktop shortcut checkboxes on fresh installs while preserving stock `VerifyReadyDlg` for repair/uninstall |
| **Launch on Exit** | `WixShellExec` launches `LPC2148_uVision.exe` directly from the Finish screen when checked |
| **Clean Uninstall** | Removes empty install folder, registry keys, shortcuts, and AppData (`%APPDATA%\bopcello\LPC2148_uVision` & `%LOCALAPPDATA%\bopcello\LPC2148_uVision`) while preserving unrelated user files |
| **Major Upgrades** | Configured with `MajorUpgrade` and downgrade protection |

---

## 🛠️ Build from Source

### Prerequisites

- **Windows 10/11 (x64)**
- **MinGW-w64** (`g++`, `windres`) on `PATH`
- **PowerShell 5.1+**
- **.NET Framework 4.x `csc.exe`** (pre-installed on Windows at `C:\Windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe`)
- **WiX Toolset v3.11** (automatically downloaded by `scripts/build_msi.ps1` if not already cached)

### 1. Build the Application

```bat
build.bat
```

This compiles `src/app.rc` (embeds the custom app icon into the executable) and statically links `src/main.cpp`, `src/arm_cpu.cpp`, and `src/arm_asm.cpp` into `LPC2148_uVision.exe`.

> **Note:** Keep `Scintilla.dll` and `Lexilla.dll` in the same folder as `LPC2148_uVision.exe` when running outside the installer.

### 2. Build the MSI Installer

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\build_msi.ps1
```

The script automatically:
1. Reads the version from `VERSION`
2. Generates `app_icon.ico`, `dlgbmp.bmp`, and `bannrbmp.bmp` from `assets/app_icon.png`
3. Stages `LPC2148_uVision.exe`, `Scintilla.dll`, and `Lexilla.dll` into `build\release`
4. Harvests files with `heat.exe`, compiles `BrowseFolderCA.cs`, and wraps it with `MakeSfxCA.exe`
5. Compiles & links the MSI with `candle.exe` and `light.exe`
6. Post-processes the MSI `ControlEvent` table to wire the modern folder picker and custom shortcut ready screen
7. Outputs the final installer to `build\dist\LPC2148_uVision_v<version>_Setup.msi`

---

## 📁 Project Structure

```text
LPC2148-uVision-Simulator/
├── assets/
│   └── app_icon.png                    # Custom logo source (512x512 style)
├── scripts/
│   ├── build_msi.ps1                   # End-to-end WiX MSI builder
│   └── generate_installer_graphics.ps1 # Generates .ico, dlgbmp.bmp, bannrbmp.bmp
├── src/
│   ├── app.rc                          # Windows icon resource embedded in EXE
│   ├── arm_asm.cpp / arm_asm.h         # ARMv4T assembler
│   ├── arm_cpu.cpp / arm_cpu.h         # ARM7TDMI-S CPU & LPC2148 memory/peripherals
│   ├── main.cpp                        # Win32 + Scintilla IDE & debugger UI
│   └── samples.h                       # Built-in LPC2148 lab programs
├── tests/
│   └── test_cpu.cpp                    # CPU unit tests
├── third_party/include/                # Scintilla & Lexilla headers
├── windows/installer/
│   ├── BrowseFolderCA.cs               # Modern IFileOpenDialog + uninstall cleanup CA
│   ├── CustomAction.config             # .NET runtime activation config for DTF CA
│   ├── License.rtf                     # Installer EULA (MIT)
│   ├── Product.wxs                     # WiX product & custom UI definition
│   └── WixUI_en-us.wxl                 # Localization overrides ("Browse" label)
├── build.bat                           # MinGW-w64 application build script
├── LICENSE                             # MIT License
└── VERSION                             # Single source of truth for app & MSI version
```

---

## 📜 License

Licensed under the [MIT License](LICENSE). Includes Scintilla and Lexilla editing components under their respective permissive open-source licenses.

<div align="center">
  <sub>Built with care by <a href="https://github.com/bopcello">bopcello</a></sub>
</div>

