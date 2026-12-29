#define WIN32_LEAN_AND_MEAN
#include <shlobj.h>
#include <windows.h>

#include "catalog.h"
#include "compiler_runner.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace bopcore {

namespace {

std::string getExeDir() {
  char buf[MAX_PATH]{};
  GetModuleFileNameA(nullptr, buf, MAX_PATH);
  std::string p(buf);
  size_t sl = p.find_last_of("\\/");
  return (sl != std::string::npos) ? p.substr(0, sl) : ".";
}

bool fileExists(const std::string &path) {
  DWORD a = GetFileAttributesA(path.c_str());
  return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

std::string readWholeFile(const std::string &path) {
  std::ifstream in(path, std::ios::binary);
  if (!in)
    return "";
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

bool writeWholeFile(const std::string &path, const std::string &data) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out)
    return false;
  out.write(data.data(), static_cast<std::streamsize>(data.size()));
  return out.good();
}

std::string getCompileTempDir() {
  char buf[MAX_PATH]{};
  if (SUCCEEDED(
          SHGetFolderPathA(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, buf))) {
    std::string root = std::string(buf) + "\\bopcello\\BopCore";
    CreateDirectoryA((std::string(buf) + "\\bopcello").c_str(), nullptr);
    CreateDirectoryA(root.c_str(), nullptr);
    std::string tmp = root + "\\tmp_build";
    CreateDirectoryA(tmp.c_str(), nullptr);
    return tmp;
  }
  CreateDirectoryA("build", nullptr);
  CreateDirectoryA("build\\tmp_build", nullptr);
  return "build\\tmp_build";
}

uint8_t hexByte(const char *p) {
  unsigned int v = 0;
  std::sscanf(p, "%2x", &v);
  return static_cast<uint8_t>(v & 0xFFu);
}

} // namespace

std::string CompilerRunner::findBundledTool(const std::string &relativeSubpath,
                                            const std::string &exeName) {
  std::string exeDir = getExeDir();
  std::string cand1 = exeDir + "\\Toolchains\\" + relativeSubpath;
  if (fileExists(cand1))
    return cand1;

  std::string cand2 = "build\\toolchains\\" + relativeSubpath;
  if (fileExists(cand2)) {
    char fullBuf[MAX_PATH]{};
    DWORD n = GetFullPathNameA(cand2.c_str(), MAX_PATH, fullBuf, nullptr);
    if (n > 0 && n < MAX_PATH)
      return std::string(fullBuf);
    return cand2;
  }

  char appBuf[MAX_PATH]{};
  if (SUCCEEDED(
          SHGetFolderPathA(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, appBuf))) {
    std::string cand3 = std::string(appBuf) +
                        "\\bopcello\\BopCore\\packs\\toolchains\\" +
                        relativeSubpath;
    if (fileExists(cand3))
      return cand3;
  }

  char pathBuf[MAX_PATH]{};
  DWORD n = SearchPathA(nullptr, exeName.c_str(), nullptr, MAX_PATH, pathBuf,
                        nullptr);
  if (n > 0 && n < MAX_PATH)
    return std::string(pathBuf);
  return "";
}

bool CompilerRunner::parseIntelHex(const std::string &hexText,
                                   std::vector<IntelHexRecord> &outRecords,
                                   std::vector<uint8_t> &outFlatBin) {
  outRecords.clear();
  outFlatBin.clear();
  std::istringstream ss(hexText);
  std::string line;
  uint32_t upperAddr = 0;
  uint32_t maxEnd = 0;
  bool parsedAny = false;

  while (std::getline(ss, line)) {
    while (!line.empty() &&
           (line.back() == '\r' || line.back() == ' ' || line.back() == '\t'))
      line.pop_back();
    if (line.size() < 11 || line[0] != ':')
      continue;

    uint8_t count = hexByte(&line[1]);
    uint16_t addr16 =
        (static_cast<uint16_t>(hexByte(&line[3])) << 8) | hexByte(&line[5]);
    uint8_t recType = hexByte(&line[7]);
    if (line.size() < static_cast<size_t>(11 + count * 2))
      continue;

    std::vector<uint8_t> data;
    data.reserve(count);
    uint8_t sum = count + static_cast<uint8_t>(addr16 >> 8) +
                  static_cast<uint8_t>(addr16 & 0xFF) + recType;
    for (uint8_t i = 0; i < count; ++i) {
      uint8_t b = hexByte(&line[9 + i * 2]);
      data.push_back(b);
      sum += b;
    }
    uint8_t csum = hexByte(&line[9 + count * 2]);
    if (static_cast<uint8_t>(sum + csum) != 0)
      continue;

    parsedAny = true;
    if (recType == 0x00) {
      uint32_t fullAddr = upperAddr | addr16;
      outRecords.push_back({fullAddr, data});
      if (fullAddr + count <= 1024u * 1024u) {
        maxEnd = std::max(maxEnd, fullAddr + count);
      }
    } else if (recType == 0x01) {
      break;
    } else if (recType == 0x02 && count == 2) {
      upperAddr = (static_cast<uint32_t>((data[0] << 8) | data[1])) << 4;
    } else if (recType == 0x04 && count == 2) {
      upperAddr = (static_cast<uint32_t>((data[0] << 8) | data[1])) << 16;
    }
  }

  if (maxEnd > 0) {
    outFlatBin.assign(maxEnd, 0xFF);
    for (const auto &rec : outRecords) {
      if (rec.address + rec.bytes.size() <= outFlatBin.size()) {
        std::copy(rec.bytes.begin(), rec.bytes.end(),
                  outFlatBin.begin() + rec.address);
      }
    }
  }
  return parsedAny;
}

int CompilerRunner::runProcessCapture(const std::string &exePath,
                                      const std::string &args,
                                      const std::string &workDir,
                                      std::string &outOutput,
                                      uint32_t timeoutMs) {
  outOutput.clear();
  SECURITY_ATTRIBUTES sa{};
  sa.nLength = sizeof(sa);
  sa.bInheritHandle = TRUE;

  HANDLE hRead = nullptr, hWrite = nullptr;
  if (!CreatePipe(&hRead, &hWrite, &sa, 0))
    return -1;
  SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);

  STARTUPINFOA si{};
  si.cb = sizeof(si);
  si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
  si.wShowWindow = SW_HIDE;
  si.hStdOutput = hWrite;
  si.hStdError = hWrite;
  si.hStdInput = nullptr;

  PROCESS_INFORMATION pi{};
  std::string cmd = "\"" + exePath + "\" " + args;
  std::vector<char> cmdMut(cmd.begin(), cmd.end());
  cmdMut.push_back('\0');

  // Prepend tool's bin directory to child PATH so companion DLLs/subprocesses
  // (sdcpp, ld, libgmp) resolve cleanly
  std::string oldPath;
  bool pathPatched = false;
  size_t sl = exePath.find_last_of("\\/");
  if (sl != std::string::npos) {
    std::string binDir = exePath.substr(0, sl);
    DWORD plen = GetEnvironmentVariableA("PATH", nullptr, 0);
    if (plen > 0) {
      oldPath.resize(plen);
      DWORD got = GetEnvironmentVariableA("PATH", &oldPath[0], plen);
      oldPath.resize(got);
    }
    std::string newPath = binDir + (oldPath.empty() ? "" : (";" + oldPath));
    SetEnvironmentVariableA("PATH", newPath.c_str());
    pathPatched = true;
  }

  BOOL ok = CreateProcessA(
      nullptr, cmdMut.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
      workDir.empty() ? nullptr : workDir.c_str(), &si, &pi);
  if (pathPatched) {
    SetEnvironmentVariableA("PATH", oldPath.c_str());
  }
  CloseHandle(hWrite);

  if (!ok) {
    CloseHandle(hRead);
    outOutput = "Failed to launch: " + exePath;
    return -1;
  }

  DWORD waitRes = WaitForSingleObject(pi.hProcess, timeoutMs);
  char buf[2048];
  DWORD bytesRead = 0;
  while (PeekNamedPipe(hRead, nullptr, 0, nullptr, &bytesRead, nullptr) &&
         bytesRead > 0) {
    if (!ReadFile(hRead, buf, sizeof(buf) - 1, &bytesRead, nullptr) ||
        bytesRead == 0)
      break;
    buf[bytesRead] = '\0';
    outOutput += buf;
  }
  if (waitRes == WAIT_TIMEOUT) {
    TerminateProcess(pi.hProcess, 1);
    outOutput += "\r\n[Compiler timed out]";
  }
  DWORD exitCode = 1;
  GetExitCodeProcess(pi.hProcess, &exitCode);

  CloseHandle(pi.hProcess);
  CloseHandle(pi.hThread);
  CloseHandle(hRead);
  return static_cast<int>(exitCode);
}

CompileOutput CompilerRunner::compileWithBundledToolchain(
    const std::string &code, SourceLang lang, const std::string &mcuId) {
  CompileOutput out;
  const McuEntry *m = McuCatalog::findById(mcuId);
  std::string tmpDir = getCompileTempDir();

  // 1. Embedded C -> Check SDCC for 8051 / STM8 / Z80 / Padauk / PIC, AVR-GCC
  // for AVR, else TinyCC / GCC
  if (lang == SourceLang::C) {
    std::string sdcc = findBundledTool("sdcc\\bin\\sdcc.exe", "sdcc.exe");
    std::string sdccPort;
    if (m) {
      if (m->family.find("MCS-51") != std::string::npos)
        sdccPort = "-mmcs51";
      else if (m->family == "STM8")
        sdccPort = "-mstm8";
      else if (m->id == "z80")
        sdccPort = "-mz80";
      else if (m->id == "pms150c")
        sdccPort = "-mpdk13";
      else if (m->family.find("PIC (8-bit)") != std::string::npos)
        sdccPort = "-mpic14";
    }

    if (!sdcc.empty() && !sdccPort.empty()) {
      std::string srcPath = tmpDir + "\\main.c";
      std::string ihxPath = tmpDir + "\\main.ihx";
      DeleteFileA(ihxPath.c_str());
      writeWholeFile(srcPath, code);

      std::string extraFlags;
      size_t bpos = sdcc.rfind("\\bin\\");
      if (bpos != std::string::npos) {
        std::string sdccRoot = sdcc.substr(0, bpos);
        std::string incRoot = sdccRoot + "\\share\\sdcc\\include";
        std::string libRoot = sdccRoot + "\\share\\sdcc\\lib";
        if (GetFileAttributesA(incRoot.c_str()) != INVALID_FILE_ATTRIBUTES) {
          extraFlags += " -I\"" + incRoot + "\"";
          if (sdccPort == "-mmcs51")
            extraFlags += " -I\"" + incRoot + "\\mcs51\"";
          else if (sdccPort == "-mpic14")
            extraFlags += " -I\"" + incRoot + "\\pic14\"";
        }
        if (GetFileAttributesA(libRoot.c_str()) != INVALID_FILE_ATTRIBUTES) {
          std::string libSub = "small";
          if (sdccPort == "-mstm8")
            libSub = "stm8";
          else if (sdccPort == "-mz80")
            libSub = "z80";
          else if (sdccPort == "-mpdk13")
            libSub = "pdk13";
          else if (sdccPort == "-mpic14")
            libSub = "pic14";
          extraFlags += " -L\"" + libRoot + "\\" + libSub + "\"";
        }
      }

      std::string args =
          sdccPort + extraFlags + " \"" + srcPath + "\" -o \"" + ihxPath + "\"";
      out.usedExternalCompiler = true;
      out.compilerUsed = "SDCC (" + sdccPort + ")";
      out.commandLine = sdcc + " " + args;
      int rc = runProcessCapture(sdcc, args, tmpDir, out.stdoutLog);
      if (rc == 0 && fileExists(ihxPath)) {
        out.ok = true;
        out.artifactPath = ihxPath;
        parseIntelHex(readWholeFile(ihxPath), out.hexRecords, out.flatBinary);
        return out;
      }
      return out;
    }

    // Check bundled AVR-GCC for AVR MCUs
    if (m && m->family == "AVR") {
      std::string avrgcc =
          findBundledTool("avr\\bin\\avr-gcc.exe", "avr-gcc.exe");
      if (avrgcc.empty())
        avrgcc = findBundledTool("avr-gcc\\bin\\avr-gcc.exe", "avr-gcc.exe");
      std::string objcopy =
          findBundledTool("avr\\bin\\avr-objcopy.exe", "avr-objcopy.exe");
      if (objcopy.empty())
        objcopy =
            findBundledTool("avr-gcc\\bin\\avr-objcopy.exe", "avr-objcopy.exe");
      if (!avrgcc.empty()) {
        std::string mmcu = "atmega328p";
        if (mcuId == "atmega2560" || mcuId == "atmega32u4" ||
            mcuId == "attiny85" || mcuId == "attiny13a") {
          mmcu = mcuId;
        }
        std::string srcPath = tmpDir + "\\main_avr.c";
        std::string elfPath = tmpDir + "\\main_avr.elf";
        std::string hexPath = tmpDir + "\\main_avr.hex";
        DeleteFileA(elfPath.c_str());
        DeleteFileA(hexPath.c_str());
        writeWholeFile(srcPath, code);

        std::string args =
            "-Os -mmcu=" + mmcu + " \"" + srcPath + "\" -o \"" + elfPath + "\"";
        out.usedExternalCompiler = true;
        out.compilerUsed = "AVR-GCC (-mmcu=" + mmcu + ")";
        out.commandLine = avrgcc + " " + args;
        int rc = runProcessCapture(avrgcc, args, tmpDir, out.stdoutLog);
        if (rc == 0 && fileExists(elfPath)) {
          out.ok = true;
          out.artifactPath = elfPath;
          if (!objcopy.empty()) {
            std::string ocLog;
            std::string ocArgs =
                "-O ihex -R .eeprom \"" + elfPath + "\" \"" + hexPath + "\"";
            if (runProcessCapture(objcopy, ocArgs, tmpDir, ocLog) == 0 &&
                fileExists(hexPath)) {
              out.artifactPath = hexPath;
              parseIntelHex(readWholeFile(hexPath), out.hexRecords,
                            out.flatBinary);
            }
          }
          if (out.flatBinary.empty()) {
            std::string bin = readWholeFile(elfPath);
            out.flatBinary.assign(bin.begin(), bin.end());
          }
        }
        return out;
      }
    }

    // Fallback to TinyCC (tcc) for standard C syntax checking & host binary
    std::string tcc = findBundledTool("tcc\\tcc.exe", "tcc.exe");
    if (!tcc.empty()) {
      std::string srcPath = tmpDir + "\\main.c";
      std::string shimPath = tmpDir + "\\bopcore_shim.h";
      std::string exeOut = tmpDir + "\\main_tcc.exe";
      DeleteFileA(exeOut.c_str());
      writeWholeFile(
          shimPath,
          "#ifndef BOPCORE_SHIM_H\n"
          "#define BOPCORE_SHIM_H\n"
          "#ifndef HIGH\n#define HIGH 1\n#endif\n"
          "#ifndef LOW\n#define LOW 0\n#endif\n"
          "#ifndef INPUT\n#define INPUT 0\n#endif\n"
          "#ifndef OUTPUT\n#define OUTPUT 1\n#endif\n"
          "#ifndef INPUT_PULLUP\n#define INPUT_PULLUP 2\n#endif\n"
          "static inline void pinMode(int pin, int mode) { (void)pin; "
          "(void)mode; }\n"
          "static inline void digitalWrite(int pin, int val) { (void)pin; "
          "(void)val; }\n"
          "static inline int digitalRead(int pin) { (void)pin; return 0; }\n"
          "static inline void analogWrite(int pin, int val) { (void)pin; "
          "(void)val; }\n"
          "static inline int analogRead(int pin) { (void)pin; return 0; }\n"
          "static inline void writeDAC(int val) { (void)val; }\n"
          "static inline void gpio_write(int pin, int val) { (void)pin; "
          "(void)val; }\n"
          "static inline int gpio_read(int pin) { (void)pin; return 0; }\n"
          "static inline void delay(unsigned long ms) { (void)ms; }\n"
          "static inline void delayMicroseconds(unsigned int us) { (void)us; "
          "}\n"
          "static inline unsigned long millis(void) { return 0; }\n"
          "static inline unsigned long micros(void) { return 0; }\n"
          "static inline int readTemp(void) { return 0; }\n"
          "static inline int readToF(void) { return 0; }\n"
          "static inline int readIMU(void) { return 0; }\n"
          "static inline int readPressure(void) { return 0; }\n"
          "static inline int readPot(void) { return 0; }\n"
          "static inline int readCamera(void) { return 0; }\n"
          "static inline int readMicADC(void) { return 0; }\n"
          "static inline int readKeyboard(void) { return 0; }\n"
          "static inline int wifiStatus(void) { return 0; }\n"
          "static inline int bleStatus(void) { return 0; }\n"
          "#endif\n");
      writeWholeFile(srcPath, code);
      std::string args = "-include \"" + shimPath + "\" \"" + srcPath +
                         "\" -o \"" + exeOut + "\"";
      out.usedExternalCompiler = true;
      out.compilerUsed = "TinyCC (tcc)";
      out.commandLine = tcc + " " + args;
      int rc = runProcessCapture(tcc, args, tmpDir, out.stdoutLog);
      if (rc == 0 && fileExists(exeOut)) {
        out.ok = true;
        out.artifactPath = exeOut;
        std::string bin = readWholeFile(exeOut);
        out.flatBinary.assign(bin.begin(), bin.end());
      }
      return out;
    }
  }

  // 2. Arduino .ino -> Check Arduino CLI
  if (lang == SourceLang::ArduinoIno) {
    std::string acli =
        findBundledTool("arduino-cli\\arduino-cli.exe", "arduino-cli.exe");
    if (!acli.empty()) {
      std::string sketchDir = tmpDir + "\\bop_sketch";
      CreateDirectoryA(sketchDir.c_str(), nullptr);
      std::string inoPath = sketchDir + "\\bop_sketch.ino";
      writeWholeFile(inoPath, code);

      std::string fqbn = "arduino:avr:uno";
      if (mcuId == "atmega2560")
        fqbn = "arduino:avr:mega";
      else if (mcuId == "atmega32u4")
        fqbn = "arduino:avr:leonardo";
      else if (mcuId == "esp32")
        fqbn = "esp32:esp32:esp32";
      else if (mcuId == "esp32s3")
        fqbn = "esp32:esp32:esp32s3";
      else if (mcuId == "esp32c3")
        fqbn = "esp32:esp32:esp32c3";
      else if (mcuId == "rp2040")
        fqbn = "rp2040:rp2040:rpipico";

      std::string outDir = tmpDir + "\\arduino_out";
      CreateDirectoryA(outDir.c_str(), nullptr);
      std::string args = "compile --fqbn " + fqbn + " --output-dir \"" +
                         outDir + "\" \"" + sketchDir + "\"";
      out.usedExternalCompiler = true;
      out.compilerUsed = "arduino-cli (" + fqbn + ")";
      out.commandLine = acli + " " + args;
      int rc = runProcessCapture(acli, args, tmpDir, out.stdoutLog, 30000);
      if (rc == 0) {
        out.ok = true;
        out.artifactPath = outDir;
        std::string hexPath = outDir + "\\bop_sketch.ino.hex";
        if (fileExists(hexPath)) {
          parseIntelHex(readWholeFile(hexPath), out.hexRecords, out.flatBinary);
        }
      }
      return out;
    }
  }

  // 3. Otherwise use BopCore's built-in universal compiler/transpiler
  out.usedExternalCompiler = false;
  out.compilerUsed = "BopCore Built-In Any-to-Any Engine";
  out.ok = true;
  return out;
}

std::string CompilerRunner::toolchainInventoryReport() {
  struct Entry {
    const char *name;
    const char *sub;
    const char *exe;
    const char *langs;
  };
  static const Entry items[] = {
      {"TinyCC (tcc)", "tcc\\tcc.exe", "tcc.exe", "Embedded C / Host C"},
      {"SDCC", "sdcc\\bin\\sdcc.exe", "sdcc.exe",
       "8051, STM8, Z80, PIC14/16, Padauk C"},
      {"Arduino CLI", "arduino-cli\\arduino-cli.exe", "arduino-cli.exe",
       "Arduino .ino (AVR/ESP32/STM32/RP2040)"},
      {"ARM GCC", "arm-none-eabi\\bin\\arm-none-eabi-gcc.exe",
       "arm-none-eabi-gcc.exe", "ARM Cortex-M C/C++"},
      {"AVR GCC", "avr\\bin\\avr-gcc.exe", "avr-gcc.exe", "AVR C/C++"},
      {"RISC-V GCC", "riscv-gcc\\bin\\riscv32-unknown-elf-gcc.exe",
       "riscv32-unknown-elf-gcc.exe", "RISC-V C/C++"},
      {"Rust (rustc)", "rust\\bin\\rustc.exe", "rustc.exe", "Embedded Rust"},
      {"Python", "python\\python.exe", "python.exe", "MicroPython / Scripting"},
  };
  std::ostringstream ss;
  ss << "=== BopCore Bundled & Detected MCU Compilers ===\r\n";
  for (const auto &it : items) {
    std::string p = findBundledTool(it.sub, it.exe);
    if (!p.empty()) {
      ss << "  [READY]   " << it.name << " (" << it.langs
         << ")\r\n            -> " << p << "\r\n";
    } else {
      ss << "  [PACK]    " << it.name << " (" << it.langs
         << ") - handled via built-in transpiler or on-demand pack\r\n";
    }
  }
  ss << "  [BUILTIN] BopCore Multi-Arch Assembler & Any-to-Any Transpiler "
        "(Always Ready Offline)\r\n";
  return ss.str();
}

} // namespace bopcore
