#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "../../third_party/pugixml/pugixml.hpp"
#include "catalog.h"
#include "compiler_runner.h"
#include "pack_manager.h"
#include "pin_database.h"
#include "project_manager.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <sstream>

namespace bopcore {

namespace {

static const char kB64[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string readWholeText(const std::string &path) {
  std::ifstream in(path, std::ios::binary);
  if (!in)
    return "";
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

bool writeWholeText(const std::string &path, const std::string &content) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out)
    return false;
  out.write(content.data(), static_cast<std::streamsize>(content.size()));
  return out.good();
}

std::string joinCsvList(const std::vector<std::string> &v) {
  std::ostringstream ss;
  for (size_t i = 0; i < v.size(); ++i) {
    if (i > 0)
      ss << ",";
    ss << v[i];
  }
  return ss.str();
}

std::vector<std::string> splitCsvList(const std::string &s) {
  std::vector<std::string> out;
  std::stringstream ss(s);
  std::string item;
  while (std::getline(ss, item, ',')) {
    size_t a = item.find_first_not_of(" \t\r\n");
    if (a == std::string::npos)
      continue;
    size_t b = item.find_last_not_of(" \t\r\n");
    out.push_back(item.substr(a, b - a + 1));
  }
  return out;
}

} // namespace

ProjectSourceFile *BopProject::activeSource() {
  for (auto &s : sources) {
    if (s.name == activeSourceName)
      return &s;
  }
  return sources.empty() ? nullptr : &sources[0];
}

const ProjectSourceFile *BopProject::activeSource() const {
  for (const auto &s : sources) {
    if (s.name == activeSourceName)
      return &s;
  }
  return sources.empty() ? nullptr : &sources[0];
}

std::string ProjectManager::currentIsoUtc() {
  std::time_t now = std::time(nullptr);
  std::tm gmt{};
#if defined(_WIN32)
  gmtime_s(&gmt, &now);
#else
  gmtime_r(&now, &gmt);
#endif
  char buf[32]{};
  std::snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02dZ",
                gmt.tm_year + 1900, gmt.tm_mon + 1, gmt.tm_mday, gmt.tm_hour,
                gmt.tm_min, gmt.tm_sec);
  return buf;
}

std::string ProjectManager::base64Encode(const std::vector<uint8_t> &data) {
  std::string out;
  out.reserve(((data.size() + 2) / 3) * 4);
  for (size_t i = 0; i < data.size(); i += 3) {
    uint32_t b0 = data[i];
    uint32_t b1 = (i + 1 < data.size()) ? data[i + 1] : 0;
    uint32_t b2 = (i + 2 < data.size()) ? data[i + 2] : 0;
    uint32_t triple = (b0 << 16) | (b1 << 8) | b2;
    out.push_back(kB64[(triple >> 18) & 0x3F]);
    out.push_back(kB64[(triple >> 12) & 0x3F]);
    out.push_back((i + 1 < data.size()) ? kB64[(triple >> 6) & 0x3F] : '=');
    out.push_back((i + 2 < data.size()) ? kB64[triple & 0x3F] : '=');
  }
  return out;
}

std::vector<uint8_t> ProjectManager::base64Decode(const std::string &b64) {
  int lut[256];
  std::fill(std::begin(lut), std::end(lut), -1);
  for (int i = 0; i < 64; ++i)
    lut[static_cast<unsigned char>(kB64[i])] = i;

  std::vector<uint8_t> out;
  uint32_t val = 0;
  int valb = -8;
  for (unsigned char c : b64) {
    if (lut[c] == -1) {
      if (c == '=')
        break;
      continue;
    }
    val = (val << 6) + static_cast<uint32_t>(lut[c]);
    valb += 6;
    if (valb >= 0) {
      out.push_back(static_cast<uint8_t>((val >> valb) & 0xFFu));
      valb -= 8;
    }
  }
  return out;
}

BopProject ProjectManager::createDefault(const std::string &mcuId,
                                         const std::string &projectName) {
  BopProject proj;
  proj.name = projectName;
  proj.mcuId = mcuId;
  proj.createdUtc = currentIsoUtc();
  proj.modifiedUtc = proj.createdUtc;

  const McuEntry *m = McuCatalog::findById(mcuId);
  McuDatasheet ds = McuPinDatabase::getDatasheet(mcuId);
  proj.clockHz = ds.nominalClockHz;
  proj.vccMv = ds.vrefMv;
  proj.adcBits = ds.adcResolutionBits;
  proj.datasheetSource = ds.sourceAttribution;
  if (m)
    proj.datasheetUrl = m->svdOrConfigUrl;

  ProjectSourceFile src;
  std::string ext = m ? m->starterExt : ".s";
  src.name = "main" + ext;
  src.lang = m ? m->defaultLang : "asm";
  src.content = m ? McuCatalog::generateStarterTemplate(*m) : "";
  src.sha256 = PackManager::sha256Hex(src.content);
  src.embedded = true;

  proj.activeSourceName = src.name;
  proj.sources.push_back(std::move(src));
  return proj;
}

std::string ProjectManager::toXml(const BopProject &proj) {
  pugi::xml_document doc;
  auto decl = doc.prepend_child(pugi::node_declaration);
  decl.append_attribute("version") = "1.0";
  decl.append_attribute("encoding") = "UTF-8";

  pugi::xml_node root = doc.append_child("bopcore_project");
  root.append_attribute("version") = "1.0";
  root.append_attribute("schemaVersion") = "1";
  root.append_attribute("name") = proj.name.c_str();
  root.append_attribute("origin") = proj.originFormat.c_str();

  pugi::xml_node meta = root.append_child("metadata");
  meta.append_attribute("author") = proj.author.c_str();
  meta.append_attribute("created") = proj.createdUtc.c_str();
  meta.append_attribute("modified") = proj.modifiedUtc.c_str();
  meta.append_attribute("bopcore_version") = "5.0.0";

  pugi::xml_node mcu = root.append_child("mcu");
  mcu.append_attribute("id") = proj.mcuId.c_str();
  mcu.append_attribute("clock_hz") = proj.clockHz;
  mcu.append_attribute("vcc_mv") = proj.vccMv;
  mcu.append_attribute("adc_bits") = proj.adcBits;

  pugi::xml_node ds = root.append_child("datasheet_pack");
  ds.append_attribute("source") = proj.datasheetSource.c_str();
  ds.append_attribute("url") = proj.datasheetUrl.c_str();
  ds.append_attribute("local_file") = proj.datasheetLocalFile.c_str();
  ds.append_attribute("sha256") = proj.datasheetSha256.c_str();

  pugi::xml_node srcs = root.append_child("sources");
  srcs.append_attribute("active") = proj.activeSourceName.c_str();
  for (const auto &s : proj.sources) {
    pugi::xml_node fn = srcs.append_child("file");
    fn.append_attribute("name") = s.name.c_str();
    fn.append_attribute("path") = s.path.c_str();
    fn.append_attribute("lang") = s.lang.c_str();
    fn.append_attribute("sha256") = s.sha256.c_str();
    fn.append_attribute("embedded") = s.embedded ? "true" : "false";
    if (s.embedded) {
      fn.append_child(pugi::node_cdata).set_value(s.content.c_str());
    }
  }

  pugi::xml_node fw = root.append_child("firmware_cache");
  fw.append_attribute("valid") = proj.firmware.valid ? "true" : "false";
  fw.append_attribute("source_sha256") = proj.firmware.sourceSha256.c_str();
  fw.append_attribute("mcu_id") = proj.firmware.mcuId.c_str();
  fw.append_attribute("compiler") = proj.firmware.compilerUsed.c_str();
  char hexEntry[16]{};
  std::snprintf(hexEntry, sizeof(hexEntry), "0x%08X", proj.firmware.entryPoint);
  fw.append_attribute("entry_point") = hexEntry;
  fw.append_attribute("code_size") = proj.firmware.codeSize;
  fw.append_attribute("data_size") = proj.firmware.dataSize;

  if (!proj.firmware.transpiledAsm.empty()) {
    fw.append_child("transpiled_asm")
        .append_child(pugi::node_cdata)
        .set_value(proj.firmware.transpiledAsm.c_str());
  }
  if (!proj.firmware.intelHex.empty()) {
    fw.append_child("intel_hex")
        .append_child(pugi::node_cdata)
        .set_value(proj.firmware.intelHex.c_str());
  }
  if (!proj.firmware.flatBinary.empty()) {
    pugi::xml_node fb = fw.append_child("flat_binary");
    fb.append_attribute("encoding") = "base64";
    fb.text().set(base64Encode(proj.firmware.flatBinary).c_str());
  }
  if (!proj.firmware.lineToAddr.empty() || !proj.firmware.breakpoints.empty()) {
    pugi::xml_node dm = fw.append_child("debug_map");
    for (const auto &kv : proj.firmware.lineToAddr) {
      pugi::xml_node la = dm.append_child("line_addr");
      la.append_attribute("line") = kv.first;
      char abuf[16]{};
      std::snprintf(abuf, sizeof(abuf), "0x%08X", kv.second);
      la.append_attribute("addr") = abuf;
    }
    if (!proj.firmware.breakpoints.empty()) {
      pugi::xml_node bps = dm.append_child("breakpoints");
      for (uint32_t bp : proj.firmware.breakpoints) {
        char abuf[16]{};
        std::snprintf(abuf, sizeof(abuf), "0x%08X", bp);
        bps.append_child("bp").append_attribute("addr") = abuf;
      }
    }
  }

  pugi::xml_node ckt = root.append_child("circuit");
  ckt.append_attribute("format") = proj.circuit.format.c_str();
  ckt.append_attribute("engine") = proj.circuit.engine.c_str();
  ckt.append_attribute("source_file") = proj.circuit.sourceFile.c_str();
  if (!proj.circuit.bopcktJson.empty()) {
    ckt.append_child("bopckt_json")
        .append_child(pugi::node_cdata)
        .set_value(proj.circuit.bopcktJson.c_str());
  }
  if (!proj.circuit.spiceNetlist.empty()) {
    ckt.append_child("spice_netlist")
        .append_child(pugi::node_cdata)
        .set_value(proj.circuit.spiceNetlist.c_str());
  }
  if (!proj.circuit.bindings.empty()) {
    pugi::xml_node pbs = ckt.append_child("pin_bindings");
    for (const auto &b : proj.circuit.bindings) {
      pugi::xml_node bn = pbs.append_child("bind");
      bn.append_attribute("mcu_pin") = b.mcuPin.c_str();
      bn.append_attribute("gpio_index") = b.gpioIndex;
      bn.append_attribute("net") = b.netName.c_str();
      bn.append_attribute("mode") = b.mode.c_str();
      bn.append_attribute("target") = b.targetDesc.c_str();
    }
  }

  pugi::xml_node hm = root.append_child("hid_matrix");
  hm.append_attribute("enabled") = proj.hidMatrix.enabled ? "true" : "false";
  hm.append_attribute("mode") = proj.hidMatrix.mode.c_str();
  hm.append_attribute("preset") = proj.hidMatrix.presetName.c_str();
  hm.append_attribute("midi_dev") = proj.hidMatrix.midiDeviceIdx;
  hm.append_attribute("rows") = proj.hidMatrix.rows;
  hm.append_attribute("cols") = proj.hidMatrix.cols;
  hm.append_attribute("diode") = proj.hidMatrix.diodeDir.c_str();
  hm.append_attribute("active_low") =
      proj.hidMatrix.activeLow ? "true" : "false";
  hm.append_child("row_pins")
      .text()
      .set(joinCsvList(proj.hidMatrix.rowPins).c_str());
  hm.append_child("col_pins")
      .text()
      .set(joinCsvList(proj.hidMatrix.colPins).c_str());
  if (!proj.hidMatrix.keys.empty()) {
    pugi::xml_node ks = hm.append_child("keys");
    for (const auto &k : proj.hidMatrix.keys) {
      pugi::xml_node kn = ks.append_child("key");
      kn.append_attribute("row") = k.row;
      kn.append_attribute("col") = k.col;
      kn.append_attribute("label") = k.label.c_str();
      kn.append_attribute("host_vk") = k.hostVk;
      kn.append_attribute("midi_note") = k.midiNote;
      if (!k.directPin.empty()) {
        kn.append_attribute("direct_pin") = k.directPin.c_str();
      }
    }
  }

  std::ostringstream out;
  doc.save(out, "  ");
  return out.str();
}

bool ProjectManager::fromXml(const std::string &xmlText, BopProject &outProj,
                             std::string &outErr) {
  pugi::xml_document doc;
  pugi::xml_parse_result res = doc.load_string(xmlText.c_str());
  if (!res) {
    outErr = std::string("XML parse error: ") + res.description();
    return false;
  }
  pugi::xml_node root = doc.child("bopcore_project");
  if (!root) {
    outErr = "Missing <bopcore_project> root element.";
    return false;
  }

  BopProject p;
  p.name = root.attribute("name").as_string("Untitled");
  p.originFormat = root.attribute("origin").as_string("bopcore");

  pugi::xml_node meta = root.child("metadata");
  if (meta) {
    p.author = meta.attribute("author").as_string("bopcello");
    p.createdUtc = meta.attribute("created").as_string();
    p.modifiedUtc = meta.attribute("modified").as_string();
  }

  pugi::xml_node mcu = root.child("mcu");
  if (mcu) {
    p.mcuId = mcu.attribute("id").as_string("lpc2148");
    p.clockHz = mcu.attribute("clock_hz").as_uint(60000000u);
    p.vccMv = mcu.attribute("vcc_mv").as_int(3300);
    p.adcBits = mcu.attribute("adc_bits").as_int(10);
  }

  pugi::xml_node ds = root.child("datasheet_pack");
  if (ds) {
    p.datasheetSource = ds.attribute("source").as_string();
    p.datasheetUrl = ds.attribute("url").as_string();
    p.datasheetLocalFile = ds.attribute("local_file").as_string();
    p.datasheetSha256 = ds.attribute("sha256").as_string();
  }

  pugi::xml_node srcs = root.child("sources");
  if (srcs) {
    p.activeSourceName = srcs.attribute("active").as_string();
    for (pugi::xml_node fn : srcs.children("file")) {
      ProjectSourceFile sf;
      sf.name = fn.attribute("name").as_string("main.s");
      sf.path = fn.attribute("path").as_string();
      sf.lang = fn.attribute("lang").as_string("asm");
      sf.sha256 = fn.attribute("sha256").as_string();
      sf.embedded = fn.attribute("embedded").as_bool(true);
      if (sf.embedded) {
        sf.content = fn.text().as_string();
      } else if (!sf.path.empty()) {
        sf.content = readWholeText(sf.path);
      }
      if (sf.sha256.empty() && !sf.content.empty()) {
        sf.sha256 = PackManager::sha256Hex(sf.content);
      }
      p.sources.push_back(std::move(sf));
    }
  }

  pugi::xml_node fw = root.child("firmware_cache");
  if (fw) {
    p.firmware.valid = fw.attribute("valid").as_bool(false);
    p.firmware.sourceSha256 = fw.attribute("source_sha256").as_string();
    p.firmware.mcuId = fw.attribute("mcu_id").as_string();
    p.firmware.compilerUsed = fw.attribute("compiler").as_string();
    p.firmware.entryPoint = static_cast<uint32_t>(
        std::strtoul(fw.attribute("entry_point").as_string("0"), nullptr, 0));
    p.firmware.codeSize = fw.attribute("code_size").as_uint(0);
    p.firmware.dataSize = fw.attribute("data_size").as_uint(0);
    p.firmware.transpiledAsm = fw.child("transpiled_asm").text().as_string();
    p.firmware.intelHex = fw.child("intel_hex").text().as_string();
    std::string b64 = fw.child("flat_binary").text().as_string();
    if (!b64.empty())
      p.firmware.flatBinary = base64Decode(b64);

    pugi::xml_node dm = fw.child("debug_map");
    if (dm) {
      for (pugi::xml_node la : dm.children("line_addr")) {
        int ln = la.attribute("line").as_int(0);
        uint32_t ad = static_cast<uint32_t>(
            std::strtoul(la.attribute("addr").as_string("0"), nullptr, 0));
        if (ln > 0)
          p.firmware.lineToAddr.push_back({ln, ad});
      }
      for (pugi::xml_node bp : dm.child("breakpoints").children("bp")) {
        uint32_t ad = static_cast<uint32_t>(
            std::strtoul(bp.attribute("addr").as_string("0"), nullptr, 0));
        p.firmware.breakpoints.push_back(ad);
      }
    }
  }

  pugi::xml_node ckt = root.child("circuit");
  if (ckt) {
    p.circuit.format = ckt.attribute("format").as_string("bopckt");
    p.circuit.engine = ckt.attribute("engine").as_string("ngspice");
    p.circuit.sourceFile = ckt.attribute("source_file").as_string();
    p.circuit.bopcktJson = ckt.child("bopckt_json").text().as_string();
    p.circuit.spiceNetlist = ckt.child("spice_netlist").text().as_string();
    for (pugi::xml_node bn : ckt.child("pin_bindings").children("bind")) {
      PinBinding b;
      b.mcuPin = bn.attribute("mcu_pin").as_string();
      b.gpioIndex = bn.attribute("gpio_index").as_int(-1);
      b.netName = bn.attribute("net").as_string();
      b.mode = bn.attribute("mode").as_string("GPIO_OUT");
      b.targetDesc = bn.attribute("target").as_string();
      p.circuit.bindings.push_back(std::move(b));
    }
  }

  pugi::xml_node hm = root.child("hid_matrix");
  if (hm) {
    p.hidMatrix.enabled = hm.attribute("enabled").as_bool(false);
    p.hidMatrix.mode = hm.attribute("mode").as_string("direct");
    p.hidMatrix.presetName =
        hm.attribute("preset").as_string("Direct Host Input");
    p.hidMatrix.midiDeviceIdx = hm.attribute("midi_dev").as_int(-1);
    p.hidMatrix.rows = hm.attribute("rows").as_int(1);
    p.hidMatrix.cols = hm.attribute("cols").as_int(1);
    p.hidMatrix.diodeDir = hm.attribute("diode").as_string("COL2ROW");
    p.hidMatrix.activeLow = hm.attribute("active_low").as_bool(true);
    p.hidMatrix.rowPins = splitCsvList(hm.child("row_pins").text().as_string());
    p.hidMatrix.colPins = splitCsvList(hm.child("col_pins").text().as_string());
    for (pugi::xml_node kn : hm.child("keys").children("key")) {
      MatrixKeyMapping km;
      km.row = kn.attribute("row").as_int(0);
      km.col = kn.attribute("col").as_int(0);
      km.label = kn.attribute("label").as_string();
      km.hostVk = kn.attribute("host_vk").as_int(0);
      km.midiNote = kn.attribute("midi_note").as_int(-1);
      km.directPin = kn.attribute("direct_pin").as_string();
      p.hidMatrix.keys.push_back(std::move(km));
    }
  }

  outProj = std::move(p);
  return true;
}

bool ProjectManager::saveProject(BopProject &proj, const std::string &path,
                                 std::string &outErr) {
  proj.modifiedUtc = currentIsoUtc();
  for (auto &s : proj.sources) {
    s.sha256 = PackManager::sha256Hex(s.content);
  }
  std::string xml = toXml(proj);
  if (!writeWholeText(path, xml)) {
    outErr = "Failed to write .bopproj file: " + path;
    return false;
  }
  proj.filePath = path;
  return true;
}

bool ProjectManager::loadProject(const std::string &path, BopProject &outProj,
                                 std::string &outErr) {
  std::string xml = readWholeText(path);
  if (xml.empty()) {
    outErr = "Failed to read .bopproj file: " + path;
    return false;
  }
  if (!fromXml(xml, outProj, outErr))
    return false;
  outProj.filePath = path;
  return true;
}

bool ProjectManager::isFirmwareCacheValid(const BopProject &proj) {
  if (!proj.firmware.valid)
    return false;
  if (proj.firmware.mcuId != proj.mcuId)
    return false;
  const ProjectSourceFile *src = proj.activeSource();
  if (!src)
    return false;
  std::string curSha = PackManager::sha256Hex(src->content);
  if (curSha != proj.firmware.sourceSha256)
    return false;
  return !proj.firmware.flatBinary.empty() ||
         !proj.firmware.transpiledAsm.empty() ||
         !proj.firmware.intelHex.empty();
}

void ProjectManager::updateFirmwareCache(
    BopProject &proj, const std::string &compilerUsed,
    const AssembleOutput &asmOut, const std::string &transpiledAsm,
    const std::string &intelHex, const std::vector<uint8_t> &flatBinary,
    const std::vector<uint32_t> &breakpoints) {
  const ProjectSourceFile *src = proj.activeSource();
  proj.firmware.valid = asmOut.success || !flatBinary.empty();
  proj.firmware.sourceSha256 = src ? PackManager::sha256Hex(src->content) : "";
  proj.firmware.mcuId = proj.mcuId;
  proj.firmware.compilerUsed = compilerUsed;
  proj.firmware.entryPoint = asmOut.entryPoint;
  proj.firmware.codeSize = asmOut.codeSize;
  proj.firmware.dataSize = asmOut.dataSize;
  proj.firmware.transpiledAsm = transpiledAsm;
  proj.firmware.intelHex = intelHex;
  proj.firmware.flatBinary = flatBinary;
  proj.firmware.lineToAddr = asmOut.lineToAddr;
  proj.firmware.breakpoints = breakpoints;
}

bool ProjectManager::loadCachedFirmwareIntoEngine(const BopProject &proj,
                                                  IMcuEngine *engine,
                                                  AssembleOutput &outAsm,
                                                  std::string &outStatus) {
  if (!engine || !isFirmwareCacheValid(proj)) {
    outStatus = "Firmware cache stale or empty; build required.";
    return false;
  }

  // 1. Direct machine binary load (zero-rebuild fast path for ARM7 / HEX
  // images)
  if (!proj.firmware.flatBinary.empty() &&
      engine->loadPrebuiltBinary(proj.firmware.flatBinary,
                                 proj.firmware.entryPoint)) {
    outAsm = AssembleOutput{};
    outAsm.success = true;
    outAsm.entryPoint = proj.firmware.entryPoint;
    outAsm.codeSize = static_cast<uint32_t>(proj.firmware.flatBinary.size());
    outAsm.dataSize = proj.firmware.dataSize;
    outAsm.lineToAddr = proj.firmware.lineToAddr;
    for (const auto &kv : outAsm.lineToAddr) {
      outAsm.addrToLine.push_back({kv.second, kv.first});
    }
    for (uint32_t a = outAsm.entryPoint;
         a < outAsm.entryPoint + outAsm.codeSize; a += 4) {
      outAsm.codeAddrs.push_back(a);
    }
    outStatus = "Loaded prebuilt machine binary from .bopproj cache (" +
                std::to_string(proj.firmware.flatBinary.size()) +
                " bytes, 0ms rebuild skipped).";
    return true;
  }

  // 2. Fallback: load cached Intel HEX into flat binary
  if (!proj.firmware.intelHex.empty()) {
    std::vector<IntelHexRecord> recs;
    std::vector<uint8_t> bin;
    if (CompilerRunner::parseIntelHex(proj.firmware.intelHex, recs, bin) &&
        engine->loadPrebuiltBinary(bin, proj.firmware.entryPoint)) {
      outAsm = AssembleOutput{};
      outAsm.success = true;
      outAsm.entryPoint = proj.firmware.entryPoint;
      outAsm.codeSize = static_cast<uint32_t>(bin.size());
      outStatus = "Loaded prebuilt Intel HEX from .bopproj cache (" +
                  std::to_string(bin.size()) + " bytes, no rebuild needed).";
      return true;
    }
  }

  // 3. Cached transpiled ASM fast-load without external compiler invocation
  if (!proj.firmware.transpiledAsm.empty()) {
    outAsm = engine->assemble(proj.firmware.transpiledAsm);
    outStatus = "Loaded cached transpiled IR/ASM from .bopproj (skipped "
                "external compiler).";
    return outAsm.success;
  }

  outStatus = "No cached executable artifact available in .bopproj.";
  return false;
}

} // namespace bopcore
