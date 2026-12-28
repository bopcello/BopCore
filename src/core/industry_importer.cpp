#include "industry_importer.h"
#include "../../third_party/pugixml/pugixml.hpp"
#include "../circuit/circuit_importer.h"
#include "catalog.h"
#include "compiler_runner.h"
#include "pack_manager.h"
#include "pin_database.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

namespace bopcore {

namespace {

std::string toLower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return s;
}

std::string trim(const std::string &s) {
  size_t a = s.find_first_not_of(" \t\r\n");
  if (a == std::string::npos)
    return "";
  size_t b = s.find_last_not_of(" \t\r\n");
  return s.substr(a, b - a + 1);
}

std::string dirOf(const std::string &path) {
  size_t sl = path.find_last_of("\\/");
  return (sl != std::string::npos) ? path.substr(0, sl) : ".";
}

std::string baseNameOf(const std::string &path) {
  size_t sl = path.find_last_of("\\/");
  return (sl != std::string::npos) ? path.substr(sl + 1) : path;
}

std::string readBinStr(const std::string &path) {
  std::ifstream in(path, std::ios::binary);
  if (!in)
    return "";
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

uint8_t hexByte(const char *p) {
  unsigned int v = 0;
  std::sscanf(p, "%2x", &v);
  return static_cast<uint8_t>(v & 0xFFu);
}

std::string langFromExt(const std::string &path) {
  std::string lp = toLower(path);
  if (lp.rfind(".ino") != std::string::npos)
    return "ino";
  if (lp.rfind(".c") != std::string::npos ||
      lp.rfind(".cpp") != std::string::npos)
    return "c";
  if (lp.rfind(".py") != std::string::npos)
    return "py";
  if (lp.rfind(".rs") != std::string::npos)
    return "rs";
  if (lp.rfind(".spin") != std::string::npos)
    return "spin";
  return "asm";
}

} // namespace

std::string IndustryImporter::resolveMcuId(const std::string &hint) {
  std::string h = toLower(hint);
  if (h.empty())
    return "lpc2148";
  if (h.find("uno") != std::string::npos ||
      h.find("nano") != std::string::npos ||
      h.find("328p") != std::string::npos)
    return "atmega328p";
  if (h.find("mega2560") != std::string::npos)
    return "atmega2560";
  if (h.find("leonardo") != std::string::npos ||
      h.find("32u4") != std::string::npos)
    return "atmega32u4";
  if (h.find("bluepill") != std::string::npos ||
      h.find("f103c8") != std::string::npos)
    return "stm32f103c8";
  if (h.find("f407") != std::string::npos)
    return "stm32f407vg";
  if (h.find("pico2") != std::string::npos ||
      h.find("rp2350") != std::string::npos)
    return "rp2350";
  if (h.find("pico") != std::string::npos ||
      h.find("rp2040") != std::string::npos)
    return "rp2040";
  if (h.find("esp32c3") != std::string::npos ||
      h.find("esp32-c3") != std::string::npos)
    return "esp32c3";
  if (h.find("esp32s3") != std::string::npos ||
      h.find("esp32-s3") != std::string::npos)
    return "esp32s3";
  if (h.find("esp32") != std::string::npos)
    return "esp32";
  if (h.find("esp8266") != std::string::npos)
    return "esp8266";
  if (h.find("uno_r4") != std::string::npos ||
      h.find("ra4m1") != std::string::npos)
    return "ra4m1";
  if (h.find("8051") != std::string::npos ||
      h.find("89c51") != std::string::npos)
    return "at89c51";

  for (const auto &m : McuCatalog::all()) {
    if (h.find(toLower(m.id)) != std::string::npos ||
        h.find(toLower(m.name)) != std::string::npos) {
      return m.id;
    }
  }
  return "lpc2148";
}

bool IndustryImporter::parseSrec(const std::string &srecText,
                                 std::vector<uint8_t> &outBin,
                                 uint32_t &outEntry) {
  outBin.clear();
  outEntry = 0;
  std::istringstream ss(srecText);
  std::string line;
  uint32_t maxEnd = 0;
  std::vector<std::pair<uint32_t, std::vector<uint8_t>>> segs;

  while (std::getline(ss, line)) {
    line = trim(line);
    if (line.size() < 8 || line[0] != 'S')
      continue;
    char recType = line[1];
    uint8_t count = hexByte(&line[2]);
    int addrBytes = (recType == '1' || recType == '9')   ? 2
                    : (recType == '2' || recType == '8') ? 3
                    : (recType == '3' || recType == '7') ? 4
                                                         : 0;
    if (addrBytes == 0 || line.size() < static_cast<size_t>(4 + count * 2))
      continue;

    uint32_t addr = 0;
    for (int i = 0; i < addrBytes; ++i)
      addr = (addr << 8) | hexByte(&line[4 + i * 2]);
    if (recType == '7' || recType == '8' || recType == '9') {
      outEntry = addr;
      continue;
    }
    int dataCount = static_cast<int>(count) - addrBytes - 1;
    if (dataCount <= 0)
      continue;
    std::vector<uint8_t> bytes(static_cast<size_t>(dataCount));
    for (int i = 0; i < dataCount; ++i) {
      bytes[static_cast<size_t>(i)] = hexByte(&line[4 + (addrBytes + i) * 2]);
    }
    if (addr + dataCount <= 1024u * 1024u) {
      maxEnd = std::max(maxEnd, addr + static_cast<uint32_t>(dataCount));
      segs.push_back({addr, std::move(bytes)});
    }
  }
  if (maxEnd == 0)
    return false;
  outBin.assign(maxEnd, 0xFFu);
  for (const auto &s : segs) {
    std::copy(s.second.begin(), s.second.end(), outBin.begin() + s.first);
  }
  return true;
}

bool IndustryImporter::parseElf32(const std::vector<uint8_t> &elf,
                                  std::vector<uint8_t> &outFlatBin,
                                  uint32_t &outEntry) {
  if (elf.size() < 52 || elf[0] != 0x7F || elf[1] != 'E' || elf[2] != 'L' ||
      elf[3] != 'F' || elf[4] != 1) {
    return false; // Not ELF32
  }
  auto rd16 = [&](size_t off) -> uint16_t {
    return static_cast<uint16_t>(elf[off]) |
           (static_cast<uint16_t>(elf[off + 1]) << 8);
  };
  auto rd32 = [&](size_t off) -> uint32_t {
    return static_cast<uint32_t>(elf[off]) |
           (static_cast<uint32_t>(elf[off + 1]) << 8) |
           (static_cast<uint32_t>(elf[off + 2]) << 16) |
           (static_cast<uint32_t>(elf[off + 3]) << 24);
  };
  outEntry = rd32(24);
  uint32_t phoff = rd32(28);
  uint16_t phentsize = rd16(42);
  uint16_t phnum = rd16(44);
  if (phoff == 0 || phentsize < 32)
    return false;

  uint32_t minAddr = 0xFFFFFFFFu, maxEnd = 0;
  struct Seg {
    uint32_t addr, off, filesz;
  };
  std::vector<Seg> loadSegs;
  for (uint16_t i = 0; i < phnum; ++i) {
    size_t p = phoff + static_cast<size_t>(i) * phentsize;
    if (p + 32 > elf.size())
      break;
    uint32_t ptype = rd32(p);
    if (ptype == 1) { // PT_LOAD
      uint32_t foff = rd32(p + 4);
      uint32_t paddr = rd32(p + 12);
      uint32_t filesz = rd32(p + 16);
      if (filesz > 0 && foff + filesz <= elf.size() &&
          filesz <= 1024u * 1024u) {
        minAddr = std::min(minAddr, paddr);
        maxEnd = std::max(maxEnd, paddr + filesz);
        loadSegs.push_back({paddr, foff, filesz});
      }
    }
  }
  if (loadSegs.empty() || maxEnd <= minAddr ||
      (maxEnd - minAddr) > 1024u * 1024u)
    return false;
  outFlatBin.assign(maxEnd - minAddr, 0xFFu);
  for (const auto &s : loadSegs) {
    std::copy(elf.begin() + s.off, elf.begin() + s.off + s.filesz,
              outFlatBin.begin() + (s.addr - minAddr));
  }
  if (outEntry >= minAddr)
    outEntry -= minAddr;
  return true;
}

IndustryImportResult
IndustryImporter::importAnyFile(const std::string &filePath) {
  IndustryImportResult res;
  std::string lp = toLower(filePath);
  std::string base = baseNameOf(filePath);
  std::string dir = dirOf(filePath);

  // 1. Native .bopproj
  if (lp.rfind(".bopproj") != std::string::npos) {
    std::string err;
    res.ok = ProjectManager::loadProject(filePath, res.project, err);
    res.detectedTool = "bopproj";
    res.summary =
        res.ok ? ("Opened BopCore project: " + res.project.name) : err;
    return res;
  }

  // 2. Keil uVision (.uvproj / .uvprojx)
  if (lp.rfind(".uvproj") != std::string::npos) {
    std::string xml = readBinStr(filePath);
    pugi::xml_document doc;
    if (doc.load_string(xml.c_str())) {
      pugi::xml_node tgt =
          doc.child("Project").child("Targets").child("Target");
      std::string dev = tgt.child("TargetOption")
                            .child("TargetCommonOption")
                            .child("Device")
                            .text()
                            .as_string("LPC2148");
      std::string tname =
          tgt.child("TargetName").text().as_string(base.c_str());
      std::string mcuId = resolveMcuId(dev);
      res.project = ProjectManager::createDefault(mcuId, tname);
      res.project.originFormat = "keil_uvproj";
      res.project.sources.clear();
      for (pugi::xml_node grp : tgt.child("Groups").children("Group")) {
        for (pugi::xml_node fn : grp.child("Files").children("File")) {
          std::string fpath = fn.child("FilePath").text().as_string();
          std::string full = (fpath.find(':') != std::string::npos)
                                 ? fpath
                                 : (dir + "\\" + fpath);
          std::string content = readBinStr(full);
          if (!content.empty()) {
            ProjectSourceFile sf;
            sf.name = baseNameOf(fpath);
            sf.path = full;
            sf.lang = langFromExt(sf.name);
            sf.content = content;
            sf.sha256 = PackManager::sha256Hex(content);
            res.project.sources.push_back(std::move(sf));
          }
        }
      }
      if (res.project.sources.empty()) {
        res.project = ProjectManager::createDefault(mcuId, tname);
        res.warnings.push_back(
            "Keil source paths not found on disk; loaded MCU template.");
      } else {
        res.project.activeSourceName = res.project.sources[0].name;
      }
      res.ok = true;
      res.detectedTool = "keil";
      res.summary =
          "Imported Keil uVision project (" + dev + " -> " + mcuId + ").";
      return res;
    }
  }

  // 3. STM32CubeMX (.ioc)
  if (lp.rfind(".ioc") != std::string::npos) {
    std::string text = readBinStr(filePath);
    if (!text.empty()) {
      std::istringstream ss(text);
      std::string line, mcuHint = "stm32f103c8";
      uint32_t sysClk = 0;
      std::vector<PinBinding> bindings;
      while (std::getline(ss, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#')
          continue;
        size_t eq = line.find('=');
        if (eq == std::string::npos)
          continue;
        std::string k = trim(line.substr(0, eq));
        std::string v = trim(line.substr(eq + 1));
        if (k == "Mcu.Name" || k == "Mcu.UserName")
          mcuHint = resolveMcuId(v);
        else if (k == "RCC.SYSCLKFreq_VALUE")
          sysClk = static_cast<uint32_t>(std::atof(v.c_str()));
        else if (k.size() > 7 && k.substr(k.size() - 7) == ".Signal") {
          std::string pin = k.substr(0, k.size() - 7);
          PinBinding b;
          b.mcuPin = pin;
          b.netName = "NET_" + pin;
          b.mode = (v.find("ADC") != std::string::npos)     ? "ADC"
                   : (v.find("Input") != std::string::npos) ? "GPIO_IN"
                                                            : "GPIO_OUT";
          b.targetDesc = v;
          bindings.push_back(std::move(b));
        }
      }
      res.project = ProjectManager::createDefault(mcuHint, base);
      res.project.originFormat = "stm32cubemx";
      if (sysClk > 0)
        res.project.clockHz = sysClk;
      res.project.circuit.bindings = std::move(bindings);
      res.ok = true;
      res.detectedTool = "cubemx";
      res.summary = "Imported STM32CubeMX .ioc (" + mcuHint + ", " +
                    std::to_string(res.project.circuit.bindings.size()) +
                    " pin signals).";
      return res;
    }
  }

  // 4. PlatformIO (platformio.ini)
  if (toLower(base) == "platformio.ini") {
    std::string text = readBinStr(filePath);
    if (!text.empty()) {
      std::string board = "uno";
      std::istringstream ss(text);
      std::string line;
      while (std::getline(ss, line)) {
        line = trim(line);
        if (line.rfind("board", 0) == 0) {
          size_t eq = line.find('=');
          if (eq != std::string::npos)
            board = trim(line.substr(eq + 1));
        }
      }
      std::string mcuId = resolveMcuId(board);
      res.project = ProjectManager::createDefault(mcuId, baseNameOf(dir));
      res.project.originFormat = "platformio";
      for (const char *cand :
           {"src\\main.cpp", "src\\main.ino", "src\\main.c"}) {
        std::string c = readBinStr(dir + "\\" + cand);
        if (!c.empty()) {
          ProjectSourceFile sf{baseNameOf(cand),          dir + "\\" + cand,
                               langFromExt(cand),         c,
                               PackManager::sha256Hex(c), true};
          res.project.sources = {sf};
          res.project.activeSourceName = sf.name;
          break;
        }
      }
      res.ok = true;
      res.detectedTool = "platformio";
      res.summary =
          "Imported PlatformIO project (board=" + board + " -> " + mcuId + ").";
      return res;
    }
  }

  // 5. Microchip MPLAB X (configurations.xml)
  if (toLower(base) == "configurations.xml") {
    std::string xml = readBinStr(filePath);
    pugi::xml_document doc;
    if (doc.load_string(xml.c_str())) {
      std::string dev = doc.child("configurationDescriptor")
                            .child("confs")
                            .child("conf")
                            .child("toolsSet")
                            .child("targetDevice")
                            .text()
                            .as_string("PIC16F877A");
      std::string mcuId = resolveMcuId(dev);
      res.project = ProjectManager::createDefault(mcuId, baseNameOf(dir));
      res.project.originFormat = "mplabx";
      res.ok = true;
      res.detectedTool = "mplabx";
      res.summary = "Imported MPLAB X project (" + dev + " -> " + mcuId + ").";
      return res;
    }
  }

  // 6. Zephyr Devicetree (.dts / .overlay)
  if (lp.rfind(".dts") != std::string::npos ||
      lp.rfind(".overlay") != std::string::npos) {
    std::string text = readBinStr(filePath);
    if (!text.empty()) {
      std::string mcuId = resolveMcuId(text);
      res.project = ProjectManager::createDefault(mcuId, base);
      res.project.originFormat = "zephyr_dts";
      res.ok = true;
      res.detectedTool = "zephyr";
      res.summary = "Imported Zephyr Devicetree (" + mcuId + ").";
      return res;
    }
  }

  // 7. Prebuilt Firmware Binaries (.hex, .ihx, .srec, .s19, .elf, .bin)
  if (lp.rfind(".hex") != std::string::npos ||
      lp.rfind(".ihx") != std::string::npos ||
      lp.rfind(".srec") != std::string::npos ||
      lp.rfind(".s19") != std::string::npos ||
      lp.rfind(".elf") != std::string::npos ||
      lp.rfind(".bin") != std::string::npos) {
    std::string raw = readBinStr(filePath);
    if (!raw.empty()) {
      res.project = ProjectManager::createDefault("lpc2148", base);
      res.project.originFormat = "prebuilt_firmware";
      std::vector<uint8_t> bin;
      uint32_t entry = 0;
      if (lp.rfind(".hex") != std::string::npos ||
          lp.rfind(".ihx") != std::string::npos) {
        std::vector<IntelHexRecord> recs;
        if (CompilerRunner::parseIntelHex(raw, recs, bin)) {
          res.project.firmware.intelHex = raw;
          if (!recs.empty())
            entry = recs[0].address;
        }
      } else if (lp.rfind(".srec") != std::string::npos ||
                 lp.rfind(".s19") != std::string::npos) {
        parseSrec(raw, bin, entry);
      } else if (lp.rfind(".elf") != std::string::npos) {
        std::vector<uint8_t> bytes(raw.begin(), raw.end());
        parseElf32(bytes, bin, entry);
      } else {
        bin.assign(raw.begin(), raw.end());
      }
      if (!bin.empty()) {
        res.project.firmware.valid = true;
        res.project.firmware.mcuId = res.project.mcuId;
        res.project.firmware.sourceSha256 = res.project.sources[0].sha256;
        res.project.firmware.compilerUsed = "Prebuilt Firmware (" + base + ")";
        res.project.firmware.entryPoint = entry;
        res.project.firmware.codeSize = static_cast<uint32_t>(bin.size());
        res.project.firmware.flatBinary = std::move(bin);
        res.ok = true;
        res.detectedTool = "firmware";
        res.summary = "Imported prebuilt firmware image (" +
                      std::to_string(res.project.firmware.codeSize) +
                      " bytes, ready to run without rebuild).";
        return res;
      }
    }
  }

  // 8. Standalone Source Code (.ino, .c, .py, .rs, .s, .asm)
  if (lp.rfind(".ino") != std::string::npos ||
      lp.rfind(".c") != std::string::npos ||
      lp.rfind(".py") != std::string::npos ||
      lp.rfind(".rs") != std::string::npos ||
      lp.rfind(".s") != std::string::npos ||
      lp.rfind(".asm") != std::string::npos) {
    std::string code = readBinStr(filePath);
    if (!code.empty()) {
      std::string mcuId =
          (lp.rfind(".ino") != std::string::npos) ? "atmega328p" : "lpc2148";
      res.project = ProjectManager::createDefault(mcuId, base);
      res.project.originFormat = "source_file";
      res.project.sources[0].name = base;
      res.project.sources[0].path = filePath;
      res.project.sources[0].lang = langFromExt(base);
      res.project.sources[0].content = code;
      res.project.sources[0].sha256 = PackManager::sha256Hex(code);
      res.project.activeSourceName = base;
      res.ok = true;
      res.detectedTool = "source";
      res.summary = "Wrapped source file '" + base + "' into .bopproj.";
      return res;
    }
  }

  // 9. Any Industry Circuit / Schematic / EDA File (.circ, .asc, .net, .cir,
  // .kicad_sch, .sch, .dig, .sim1, .fzz, diagram.json, .cjs)
  CircuitSimulator tempSim;
  CircuitImportResult cr = CircuitImporter::importFile(filePath, tempSim);
  if (cr.ok) {
    std::string mcuId =
        cr.suggestedMcuId.empty() ? "lpc2148" : cr.suggestedMcuId;
    res.project = ProjectManager::createDefault(mcuId, base);
    res.project.originFormat = cr.detectedFormat;
    res.project.circuit.format = cr.detectedFormat;
    res.project.circuit.sourceFile = filePath;
    res.project.circuit.bopcktJson = tempSim.toJson();
    res.project.circuit.spiceNetlist = cr.spiceNetlist;
    res.project.circuit.bindings = cr.bindings;
    if (!cr.extractedCode.empty() && !res.project.sources.empty()) {
      res.project.sources[0].name = "sketch.ino";
      res.project.sources[0].lang = "ino";
      res.project.sources[0].content = cr.extractedCode;
      res.project.sources[0].sha256 = PackManager::sha256Hex(cr.extractedCode);
      res.project.activeSourceName = "sketch.ino";
    }
    res.ok = true;
    res.detectedTool = cr.detectedFormat;
    res.summary = cr.summary;
    res.warnings = cr.warnings;
    return res;
  }

  res.summary = "Unsupported or unreadable project/circuit file: " + filePath;
  return res;
}

} // namespace bopcore
