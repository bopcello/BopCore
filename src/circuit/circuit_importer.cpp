#include "circuit_importer.h"
#include "../../third_party/miniz/miniz.h"
#include "../../third_party/pugixml/pugixml.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

namespace bopcore {

namespace {

std::string toLower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return s;
}

std::string toUpper(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
    return static_cast<char>(std::toupper(c));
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

std::string readFileBin(const std::string &path) {
  std::ifstream in(path, std::ios::binary);
  if (!in)
    return "";
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

double parseEngValue(const std::string &raw) {
  std::string s = trim(raw);
  if (s.empty())
    return 1000.0;
  // Strip trailing units like Ohm, F, V, Hz
  char *endp = nullptr;
  double val = std::strtod(s.c_str(), &endp);
  if (!endp || endp == s.c_str())
    return 1000.0;
  std::string suf = toLower(trim(endp));
  if (suf.rfind("meg", 0) == 0)
    return val * 1e6;
  if (suf.rfind("k", 0) == 0)
    return val * 1e3;
  if (suf.rfind("m", 0) == 0)
    return val * 1e-3;
  if (suf.rfind("u", 0) == 0)
    return val * 1e-6;
  if (suf.rfind("n", 0) == 0)
    return val * 1e-9;
  if (suf.rfind("p", 0) == 0)
    return val * 1e-12;
  if (suf.rfind("g", 0) == 0)
    return val * 1e9;
  return val;
}

struct Point2D {
  int x = 0, y = 0;
  bool operator<(const Point2D &o) const {
    return (x != o.x) ? (x < o.x) : (y < o.y);
  }
  bool operator==(const Point2D &o) const { return x == o.x && y == o.y; }
};

bool parseParenPoint(const std::string &s, Point2D &out) {
  size_t l = s.find('('), c = s.find(','), r = s.find(')');
  if (l == std::string::npos || c == std::string::npos ||
      r == std::string::npos)
    return false;
  out.x = std::atoi(s.substr(l + 1, c - l - 1).c_str());
  out.y = std::atoi(s.substr(c + 1, r - c - 1).c_str());
  return true;
}

int extractFirstInt(const std::string &s, int defVal = -1) {
  for (size_t i = 0; i < s.size(); ++i) {
    if (std::isdigit(static_cast<unsigned char>(s[i]))) {
      return std::atoi(s.c_str() + i);
    }
  }
  return defVal;
}

CompType mapNameToCompType(const std::string &rawName, int &outPinIdx) {
  std::string u = toUpper(rawName);
  if (u.find("GND") != std::string::npos ||
      u.find("GROUND") != std::string::npos || u == "0")
    return CompType::Ground;
  if (u.find("3V3") != std::string::npos ||
      u.find("3.3") != std::string::npos || u.find("VDD") != std::string::npos)
    return CompType::Vcc33V;
  if (u.find("VCC") != std::string::npos || u.find("5V") != std::string::npos ||
      u.find("PWR") != std::string::npos ||
      u.find("POWER") != std::string::npos)
    return CompType::Vcc5V;
  if (u.find("LED") != std::string::npos)
    return CompType::Led;
  if (u.find("BUTTON") != std::string::npos ||
      u.find("SWITCH") != std::string::npos ||
      u.find("SW_") != std::string::npos)
    return CompType::PushButton;
  if (u.find("POT") != std::string::npos)
    return CompType::Potentiometer;
  if (u.find("CAP") != std::string::npos)
    return CompType::Capacitor;
  if (u.find("NPN") != std::string::npos ||
      u.find("2N2222") != std::string::npos ||
      u.find("2N3904") != std::string::npos ||
      u.find("BJT") != std::string::npos)
    return CompType::NpnTransistor;
  if (u.find("MOTOR") != std::string::npos)
    return CompType::DcMotor;
  if (u.find("BUZZ") != std::string::npos ||
      u.find("PIEZO") != std::string::npos ||
      u.find("SPEAKER") != std::string::npos)
    return CompType::Buzzer;
  if (u.find("7-SEG") != std::string::npos ||
      u.find("7SEG") != std::string::npos ||
      u.find("SEVEN") != std::string::npos)
    return CompType::SevenSegment;
  if (u.find("XOR") != std::string::npos)
    return CompType::LogicXor;
  if (u.find("AND") != std::string::npos)
    return CompType::LogicAnd;
  if (u.find("OR") != std::string::npos)
    return CompType::LogicOr;
  if (u.find("NOT") != std::string::npos || u.find("INV") != std::string::npos)
    return CompType::LogicNot;
  if (u.find("CLOCK") != std::string::npos ||
      u.find("PULSE") != std::string::npos ||
      u.find("SINE") != std::string::npos)
    return CompType::FuncGen;
  if (u.find("GPIO") != std::string::npos ||
      u.find("MCU") != std::string::npos || u == "PIN") {
    int idx = extractFirstInt(u, 0);
    if (idx >= 0)
      outPinIdx = idx & 31;
    return CompType::McuPin;
  }
  return CompType::Resistor;
}

void ensureNetAnchor(CircuitSimulator &sim, const std::string &netName,
                     std::map<std::string, std::pair<int, int>> &netAnchors,
                     int compId, int pinIdx, int &autoY) {
  std::string u = toUpper(trim(netName));
  if (u.empty())
    return;
  if (u == "0" || u == "GND" || u == "VSS") {
    auto it = netAnchors.find("GND");
    if (it == netAnchors.end()) {
      int gid = sim.addComponent(CompType::Ground, "GND", 640, 290, 0.0);
      netAnchors["GND"] = {gid, 0};
      it = netAnchors.find("GND");
    }
    sim.connectPins(compId, pinIdx, it->second.first, it->second.second);
    return;
  }
  if (u == "VCC" || u == "5V" || u == "+5V") {
    auto it = netAnchors.find("VCC5");
    if (it == netAnchors.end()) {
      int vid = sim.addComponent(CompType::Vcc5V, "5V", 60, 70, 0.0);
      netAnchors["VCC5"] = {vid, 0};
      it = netAnchors.find("VCC5");
    }
    sim.connectPins(compId, pinIdx, it->second.first, it->second.second);
    return;
  }
  if (u == "3V3" || u == "+3V3" || u == "3.3V" || u == "VDD") {
    auto it = netAnchors.find("VCC33");
    if (it == netAnchors.end()) {
      int vid = sim.addComponent(CompType::Vcc33V, "3.3V", 60, 130, 0.0);
      netAnchors["VCC33"] = {vid, 0};
      it = netAnchors.find("VCC33");
    }
    sim.connectPins(compId, pinIdx, it->second.first, it->second.second);
    return;
  }

  auto it = netAnchors.find(u);
  if (it == netAnchors.end()) {
    // Check if net name refers to an MCU pin (e.g. P0.16, GPIO16, PA5, GP4)
    if (u.rfind("P0.", 0) == 0 || u.rfind("GPIO", 0) == 0 ||
        u.rfind("GP", 0) == 0 || u.rfind("PIN", 0) == 0 ||
        (u.size() >= 3 && u[0] == 'P' &&
         std::isdigit(static_cast<unsigned char>(u[2])))) {
      int pinIdxNum =
          extractFirstInt(u.rfind("P0.", 0) == 0 ? u.substr(3) : u, 0);
      int mid = sim.addComponent(CompType::McuPin, netName, 80, autoY, 0.0,
                                 pinIdxNum);
      autoY += 65;
      netAnchors[u] = {mid, 0};
      sim.connectPins(compId, pinIdx, mid, 0);
    } else {
      netAnchors[u] = {compId, pinIdx};
    }
  } else {
    sim.connectPins(compId, pinIdx, it->second.first, it->second.second);
  }
}

bool importLogisimCirc(const std::string &xml, CircuitSimulator &sim,
                       CircuitImportResult &res) {
  pugi::xml_document doc;
  if (!doc.load_string(xml.c_str()))
    return false;
  pugi::xml_node proj = doc.child("project");
  if (!proj)
    return false;
  pugi::xml_node ckt = proj.child("circuit");
  if (!ckt)
    return false;

  sim.clear();
  struct CompItem {
    int id;
    CompType type;
    Point2D loc;
    std::string label;
    int mcuPin;
  };
  std::vector<CompItem> items;
  std::vector<std::pair<Point2D, Point2D>> wireSegs;

  int xOff = 80, yOff = 80;
  for (pugi::xml_node cn : ckt.children("comp")) {
    std::string cname = cn.attribute("name").as_string();
    Point2D pt;
    parseParenPoint(cn.attribute("loc").as_string("(100,100)"), pt);
    std::string lbl = cname;
    bool isOutputPin = false;
    for (pugi::xml_node a : cn.children("a")) {
      std::string aname = a.attribute("name").as_string();
      if (aname == "label")
        lbl = a.attribute("val").as_string(lbl.c_str());
      if (aname == "output" &&
          std::string(a.attribute("val").as_string()) == "true")
        isOutputPin = true;
    }
    int pinIdx = 0;
    CompType ct = mapNameToCompType(cname + " " + lbl, pinIdx);
    if (cname == "Pin" && !isOutputPin)
      ct = CompType::McuPin;
    else if (cname == "Pin" && isOutputPin)
      ct = CompType::Led;

    int sx = std::clamp(pt.x / 2 + xOff, 60, 720);
    int sy = std::clamp(pt.y / 2 + yOff, 60, 310);
    int cid = sim.addComponent(ct, lbl, sx, sy,
                               ct == CompType::FuncGen ? 2.0 : 220.0, pinIdx);
    items.push_back({cid, ct, pt, lbl, pinIdx});
  }

  for (pugi::xml_node wn : ckt.children("wire")) {
    Point2D p1, p2;
    if (parseParenPoint(wn.attribute("from").as_string(), p1) &&
        parseParenPoint(wn.attribute("to").as_string(), p2)) {
      wireSegs.push_back({p1, p2});
    }
  }

  // Build point-to-point connectivity via DSU over quantized coordinates
  std::map<Point2D, int> ptGroup;
  std::vector<int> dsu;
  auto getGroup = [&](const Point2D &p) -> int {
    auto it = ptGroup.find(p);
    if (it != ptGroup.end())
      return it->second;
    int id = static_cast<int>(dsu.size());
    dsu.push_back(id);
    ptGroup[p] = id;
    return id;
  };
  auto findRoot = [&](int x) -> int {
    while (dsu[x] != x) {
      dsu[x] = dsu[dsu[x]];
      x = dsu[x];
    }
    return x;
  };
  auto unite = [&](int a, int b) {
    a = findRoot(a);
    b = findRoot(b);
    if (a != b)
      dsu[b] = a;
  };

  for (const auto &ws : wireSegs) {
    unite(getGroup(ws.first), getGroup(ws.second));
  }

  // Attach component pins within Logisim pin offsets to nearest wire group
  struct PinAttach {
    int compId;
    int pinIdx;
    int root;
  };
  std::map<int, std::vector<std::pair<int, int>>> groupToPins;
  for (const auto &it : items) {
    int npins = CircuitSimulator::pinCount(it.type);
    for (int p = 0; p < npins; ++p) {
      Point2D pinPt = it.loc;
      if (npins == 2 && p == 0)
        pinPt.x -= 50;
      if (npins == 3 && p == 0) {
        pinPt.x -= 50;
        pinPt.y -= 10;
      }
      if (npins == 3 && p == 1) {
        pinPt.x -= 50;
        pinPt.y += 10;
      }
      int bestRoot = -1;
      int bestDist = 35; // Logisim pin grid tolerance
      for (const auto &kv : ptGroup) {
        int d = std::abs(kv.first.x - pinPt.x) + std::abs(kv.first.y - pinPt.y);
        if (d <= bestDist) {
          bestDist = d;
          bestRoot = findRoot(kv.second);
        }
      }
      if (bestRoot < 0 && npins == 1) {
        for (const auto &kv : ptGroup) {
          int d =
              std::abs(kv.first.x - it.loc.x) + std::abs(kv.first.y - it.loc.y);
          if (d <= 25) {
            bestRoot = findRoot(kv.second);
            break;
          }
        }
      }
      if (bestRoot >= 0) {
        groupToPins[bestRoot].push_back({it.id, p});
      }
    }
  }

  for (const auto &kv : groupToPins) {
    const auto &vec = kv.second;
    for (size_t i = 1; i < vec.size(); ++i) {
      sim.connectPins(vec[0].first, vec[0].second, vec[i].first, vec[i].second);
    }
  }

  res.ok = !items.empty();
  res.detectedFormat = "circ";
  res.summary = "Imported Logisim .circ (" + std::to_string(items.size()) +
                " components, " + std::to_string(wireSegs.size()) +
                " wire segments).";
  return res.ok;
}

bool importLtspiceAsc(const std::string &text, CircuitSimulator &sim,
                      CircuitImportResult &res) {
  sim.clear();
  std::istringstream ss(text);
  std::string line;

  struct AscSym {
    std::string symName;
    std::string instName;
    std::string value = "1000";
    int x = 0, y = 0;
    int cid = 0;
    CompType type = CompType::Resistor;
  };
  std::vector<AscSym> syms;
  std::vector<std::pair<Point2D, Point2D>> wires;
  std::vector<std::pair<Point2D, std::string>> flags;
  std::ostringstream spiceExtra;

  AscSym *curSym = nullptr;
  while (std::getline(ss, line)) {
    line = trim(line);
    if (line.empty())
      continue;
    std::istringstream ls(line);
    std::string tok;
    ls >> tok;
    if (tok == "WIRE") {
      int x1, y1, x2, y2;
      if (ls >> x1 >> y1 >> x2 >> y2) {
        wires.push_back({{x1, y1}, {x2, y2}});
      }
    } else if (tok == "FLAG") {
      int x, y;
      std::string name;
      if (ls >> x >> y >> name)
        flags.push_back({{x, y}, name});
    } else if (tok == "SYMBOL") {
      AscSym s;
      ls >> s.symName >> s.x >> s.y;
      syms.push_back(s);
      curSym = &syms.back();
    } else if (tok == "SYMATTR" && curSym) {
      std::string attr, val;
      ls >> attr;
      std::getline(ls, val);
      val = trim(val);
      if (attr == "InstName")
        curSym->instName = val;
      else if (attr == "Value")
        curSym->value = val;
    } else if (tok == "TEXT") {
      size_t bang = line.find('!');
      if (bang != std::string::npos)
        spiceExtra << trim(line.substr(bang + 1)) << "\n";
    }
  }

  if (syms.empty() && wires.empty())
    return false;

  std::map<Point2D, int> ptMap;
  std::vector<int> dsu;
  auto gp = [&](const Point2D &p) -> int {
    auto it = ptMap.find(p);
    if (it != ptMap.end())
      return it->second;
    int id = static_cast<int>(dsu.size());
    dsu.push_back(id);
    ptMap[p] = id;
    return id;
  };
  auto fr = [&](int x) -> int {
    while (dsu[x] != x) {
      dsu[x] = dsu[dsu[x]];
      x = dsu[x];
    }
    return x;
  };
  auto un = [&](int a, int b) {
    a = fr(a);
    b = fr(b);
    if (a != b)
      dsu[b] = a;
  };
  for (const auto &w : wires)
    un(gp(w.first), gp(w.second));

  int idxG = 1;
  std::map<int, std::vector<std::pair<int, int>>> netPins;
  for (const auto &fl : flags) {
    int sx = std::clamp((fl.first.x + 200) / 2, 50, 730);
    int sy = std::clamp((fl.first.y + 200) / 2, 50, 310);
    if (fl.second == "0" || toUpper(fl.second) == "GND") {
      int gid = sim.addComponent(CompType::Ground, "GND", sx, sy, 0.0);
      netPins[fr(gp(fl.first))].push_back({gid, 0});
    } else {
      int pinIdx = extractFirstInt(fl.second, idxG++);
      int mid =
          sim.addComponent(CompType::McuPin, fl.second, sx, sy, 0.0, pinIdx);
      netPins[fr(gp(fl.first))].push_back({mid, 0});
    }
  }

  for (auto &s : syms) {
    int pinIdx = 0;
    std::string combined = s.symName + " " + s.instName;
    s.type = mapNameToCompType(combined, pinIdx);
    if (toLower(s.symName) == "res")
      s.type = CompType::Resistor;
    else if (toLower(s.symName) == "cap")
      s.type = CompType::Capacitor;
    else if (toLower(s.symName) == "ind" || toLower(s.symName) == "ind2")
      s.type = CompType::Inductor;
    else if (toLower(s.symName) == "voltage")
      s.type = CompType::Vcc5V;
    else if (toLower(s.symName) == "npn")
      s.type = CompType::NpnTransistor;
    else if (toLower(s.symName) == "led")
      s.type = CompType::Led;

    std::string lbl =
        s.instName.empty() ? s.symName : (s.instName + " " + s.value);
    int sx = std::clamp((s.x + 200) / 2, 60, 720);
    int sy = std::clamp((s.y + 200) / 2, 60, 300);
    double val = parseEngValue(s.value);
    s.cid = sim.addComponent(s.type, lbl, sx, sy, val, pinIdx);

    // Bind pins to nearest LTspice wire node
    int np = CircuitSimulator::pinCount(s.type);
    for (int p = 0; p < np; ++p) {
      int bestRoot = -1, bestD = 96;
      for (const auto &kv : ptMap) {
        int px = s.x + (p == 0 ? 0 : 16);
        int py = s.y + (p == 0 ? 16 : 96);
        int d = std::abs(kv.first.x - px) + std::abs(kv.first.y - py);
        if (d < bestD) {
          bestD = d;
          bestRoot = fr(kv.second);
        }
      }
      if (bestRoot >= 0)
        netPins[bestRoot].push_back({s.cid, p});
    }
  }

  for (const auto &kv : netPins) {
    for (size_t i = 1; i < kv.second.size(); ++i) {
      sim.connectPins(kv.second[0].first, kv.second[0].second,
                      kv.second[i].first, kv.second[i].second);
    }
  }

  res.ok = !sim.components().empty();
  res.detectedFormat = "asc";
  res.spiceNetlist = CircuitImporter::exportSpiceNetlist(
                         sim, res.bindings, "Imported LTspice .asc") +
                     spiceExtra.str();
  res.summary = "Imported LTspice .asc (" + std::to_string(syms.size()) +
                " symbols, " + std::to_string(wires.size()) + " wires).";
  return res.ok;
}

bool importSpiceNetlist(const std::string &text, CircuitSimulator &sim,
                        CircuitImportResult &res) {
  sim.clear();
  std::istringstream ss(text);
  std::string line;
  std::map<std::string, std::pair<int, int>> netAnchors;
  int x = 180, y = 70, autoPinY = 70;
  int count = 0;

  while (std::getline(ss, line)) {
    line = trim(line);
    if (line.empty() || line[0] == '*' || line[0] == '.')
      continue;
    std::istringstream ls(line);
    std::string name;
    ls >> name;
    char kind =
        static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
    if (kind == 'R' || kind == 'C' || kind == 'D' || kind == 'V' ||
        kind == 'L') {
      std::string n1, n2, valStr;
      if (!(ls >> n1 >> n2))
        continue;
      std::getline(ls, valStr);
      valStr = trim(valStr);

      CompType ct = CompType::Resistor;
      if (kind == 'C')
        ct = CompType::Capacitor;
      else if (kind == 'L')
        ct = CompType::Inductor;
      else if (kind == 'D')
        ct = (toUpper(line).find("LED") != std::string::npos) ? CompType::Led
                                                              : CompType::Led;
      else if (kind == 'V')
        ct = (valStr.find("3.3") != std::string::npos) ? CompType::Vcc33V
                                                       : CompType::Vcc5V;

      double val = parseEngValue(valStr);
      int cid = sim.addComponent(
          ct, name + (valStr.empty() ? "" : (" " + valStr)), x, y, val);
      if (ct == CompType::Vcc5V || ct == CompType::Vcc33V) {
        ensureNetAnchor(sim, n1, netAnchors, cid, 0, autoPinY);
      } else {
        ensureNetAnchor(sim, n1, netAnchors, cid, 0, autoPinY);
        ensureNetAnchor(sim, n2, netAnchors, cid, 1, autoPinY);
      }
      x += 130;
      if (x > 640) {
        x = 180;
        y += 85;
      }
      count++;
    } else if (kind == 'Q') {
      std::string nc, nb, ne;
      if (ls >> nc >> nb >> ne) {
        int cid = sim.addComponent(CompType::NpnTransistor, name, x, y, 0);
        ensureNetAnchor(sim, nb, netAnchors, cid, 0, autoPinY);
        ensureNetAnchor(sim, nc, netAnchors, cid, 1, autoPinY);
        ensureNetAnchor(sim, ne, netAnchors, cid, 2, autoPinY);
        x += 130;
        if (x > 640) {
          x = 180;
          y += 85;
        }
        count++;
      }
    }
  }
  if (count == 0)
    return false;
  res.ok = true;
  res.detectedFormat = "spice";
  res.spiceNetlist = text;
  res.summary =
      "Imported SPICE netlist (" + std::to_string(count) + " elements).";
  return true;
}

bool importKicadNetOrSch(const std::string &text, CircuitSimulator &sim,
                         CircuitImportResult &res) {
  sim.clear();
  std::map<std::string, std::pair<int, int>> compMap; // ref -> (cid, type)
  std::map<int, CompType> cidType;
  int x = 160, y = 80, autoPinY = 70;

  // Parse KiCad .net (comp (ref R1) (value 220)) and (net ... (node (ref R1)
  // (pin 1)))
  size_t pos = 0;
  while ((pos = text.find("(comp ", pos)) != std::string::npos) {
    size_t end = text.find("(tstamp", pos);
    if (end == std::string::npos)
      end = std::min(text.size(), pos + 400);
    std::string blk = text.substr(pos, end - pos);
    auto getTag = [&](const std::string &tag) -> std::string {
      size_t tp = blk.find("(" + tag + " ");
      if (tp == std::string::npos)
        return "";
      tp += tag.size() + 2;
      size_t ep = blk.find(')', tp);
      if (ep == std::string::npos)
        return "";
      std::string v = trim(blk.substr(tp, ep - tp));
      if (v.size() >= 2 && v.front() == '"' && v.back() == '"')
        v = v.substr(1, v.size() - 2);
      return v;
    };
    std::string ref = getTag("ref");
    std::string val = getTag("value");
    if (!ref.empty()) {
      int pIdx = 0;
      CompType ct = mapNameToCompType(ref + " " + val, pIdx);
      if (ref[0] == 'U' || ref[0] == 'J') {
        ct = CompType::McuPin;
        res.suggestedMcuId = val;
      }
      int cid =
          sim.addComponent(ct, ref + " " + val, x, y, parseEngValue(val), pIdx);
      compMap[ref] = {cid, 0};
      cidType[cid] = ct;
      x += 130;
      if (x > 640) {
        x = 160;
        y += 85;
      }
    }
    pos += 6;
  }

  // Parse (symbol (lib_id ...) ... (property "Reference" "R1") ...) in
  // .kicad_sch
  if (compMap.empty() && text.find("(kicad_sch") != std::string::npos) {
    size_t sp = 0;
    while ((sp = text.find("(symbol ", sp)) != std::string::npos) {
      size_t ep = text.find("\n  )", sp);
      if (ep == std::string::npos)
        ep = std::min(text.size(), sp + 600);
      std::string blk = text.substr(sp, ep - sp);
      auto getProp = [&](const std::string &pname) -> std::string {
        std::string pat = "(property \"" + pname + "\" \"";
        size_t p = blk.find(pat);
        if (p == std::string::npos)
          return "";
        p += pat.size();
        size_t q = blk.find('"', p);
        return (q == std::string::npos) ? "" : blk.substr(p, q - p);
      };
      std::string ref = getProp("Reference");
      std::string val = getProp("Value");
      if (!ref.empty() && ref[0] != '#') {
        int pIdx = 0;
        CompType ct = mapNameToCompType(ref + " " + val, pIdx);
        int cid = sim.addComponent(ct, ref + " " + val, x, y,
                                   parseEngValue(val), pIdx);
        compMap[ref] = {cid, 0};
        cidType[cid] = ct;
        x += 130;
        if (x > 640) {
          x = 160;
          y += 85;
        }
      }
      sp += 8;
    }
  }

  if (compMap.empty())
    return false;

  // Connect (net (code ...) (name "...") (node (ref R1) (pin 1)) ...)
  std::map<std::string, std::pair<int, int>> netAnchors;
  size_t np = 0;
  while ((np = text.find("(net ", np)) != std::string::npos) {
    size_t nextNet = text.find("(net ", np + 5);
    std::string blk = (nextNet == std::string::npos)
                          ? text.substr(np)
                          : text.substr(np, nextNet - np);
    std::string netName = "NET";
    size_t nm = blk.find("(name \"");
    if (nm != std::string::npos) {
      nm += 7;
      size_t q = blk.find('"', nm);
      if (q != std::string::npos)
        netName = blk.substr(nm, q - nm);
    }
    size_t nd = 0;
    while ((nd = blk.find("(node ", nd)) != std::string::npos) {
      size_t ep = blk.find(')', nd + 6);
      std::string nblk =
          blk.substr(nd, ep == std::string::npos ? 80 : ep - nd + 10);
      auto exRef = [&](const std::string &k) -> std::string {
        size_t p = nblk.find("(" + k + " ");
        if (p == std::string::npos)
          return "";
        p += k.size() + 2;
        size_t q = nblk.find(')', p);
        std::string v = trim(nblk.substr(p, q - p));
        if (v.size() >= 2 && v.front() == '"')
          v = v.substr(1, v.size() - 2);
        return v;
      };
      std::string r = exRef("ref");
      int pinNum = std::max(0, std::atoi(exRef("pin").c_str()) - 1);
      auto it = compMap.find(r);
      if (it != compMap.end()) {
        int maxP =
            std::max(1, CircuitSimulator::pinCount(cidType[it->second.first]));
        ensureNetAnchor(sim, netName, netAnchors, it->second.first,
                        pinNum % maxP, autoPinY);
      }
      nd += 6;
    }
    np += 5;
  }

  res.ok = true;
  res.detectedFormat = "kicad";
  res.spiceNetlist = CircuitImporter::exportSpiceNetlist(
      sim, res.bindings, "Imported KiCad Schematic");
  res.summary =
      "Imported KiCad design (" + std::to_string(compMap.size()) + " parts).";
  return true;
}

bool importEagleOrSimulIdeOrDigitalXml(const std::string &xml,
                                       CircuitSimulator &sim,
                                       CircuitImportResult &res) {
  pugi::xml_document doc;
  if (!doc.load_string(xml.c_str()))
    return false;

  // 1. Autodesk Eagle .sch XML
  if (pugi::xml_node eagle = doc.child("eagle")) {
    sim.clear();
    pugi::xml_node sch = eagle.child("drawing").child("schematic");
    std::map<std::string, std::pair<int, CompType>> parts;
    int x = 150, y = 80, autoPinY = 70;
    for (pugi::xml_node p : sch.child("parts").children("part")) {
      std::string name = p.attribute("name").as_string();
      std::string dev = p.attribute("deviceset").as_string();
      std::string val = p.attribute("value").as_string();
      int pinIdx = 0;
      CompType ct = mapNameToCompType(name + " " + dev + " " + val, pinIdx);
      int cid = sim.addComponent(ct, name + " " + val, x, y, parseEngValue(val),
                                 pinIdx);
      parts[name] = {cid, ct};
      x += 130;
      if (x > 640) {
        x = 150;
        y += 85;
      }
    }
    std::map<std::string, std::pair<int, int>> netAnchors;
    for (pugi::xml_node sheet : sch.child("sheets").children("sheet")) {
      for (pugi::xml_node net : sheet.child("nets").children("net")) {
        std::string nname = net.attribute("name").as_string();
        for (pugi::xml_node seg : net.children("segment")) {
          for (pugi::xml_node pr : seg.children("pinref")) {
            std::string part = pr.attribute("part").as_string();
            int pin = std::max(
                0, extractFirstInt(pr.attribute("pin").as_string("1"), 1) - 1);
            auto it = parts.find(part);
            if (it != parts.end()) {
              int maxP =
                  std::max(1, CircuitSimulator::pinCount(it->second.second));
              ensureNetAnchor(sim, nname, netAnchors, it->second.first,
                              pin % maxP, autoPinY);
            }
          }
        }
      }
    }
    res.ok = !parts.empty();
    res.detectedFormat = "eagle";
    res.spiceNetlist = CircuitImporter::exportSpiceNetlist(
        sim, res.bindings, "Imported Eagle Schematic");
    res.summary = "Imported Autodesk Eagle .sch (" +
                  std::to_string(parts.size()) + " parts).";
    return res.ok;
  }

  // 2. Digital (HNeemann) .dig XML
  if (pugi::xml_node dig = doc.child("circuit")) {
    if (dig.child("visualElements")) {
      sim.clear();
      int count = 0;
      for (pugi::xml_node ve :
           dig.child("visualElements").children("visualElement")) {
        std::string ename = ve.child("elementName").text().as_string();
        int x =
            std::clamp(ve.child("pos").attribute("x").as_int(100) / 2, 60, 720);
        int y =
            std::clamp(ve.child("pos").attribute("y").as_int(100) / 2, 60, 300);
        int pIdx = 0;
        CompType ct = mapNameToCompType(ename, pIdx);
        sim.addComponent(ct, ename, x, y, 220.0, pIdx);
        count++;
      }
      res.ok = count > 0;
      res.detectedFormat = "dig";
      res.summary = "Imported Digital (.dig) logic circuit (" +
                    std::to_string(count) + " elements).";
      return res.ok;
    }
    // 3. SimulIDE .sim1 / .simu XML
    sim.clear();
    std::map<std::string, int> idMap;
    int count = 0;
    for (pugi::xml_node item : dig.children("item")) {
      std::string itype = item.attribute("itemtype")
                              .as_string(item.attribute("id").as_string());
      std::string label = item.attribute("label").as_string(itype.c_str());
      std::string objId = item.attribute("ObjectName")
                              .as_string(item.attribute("id").as_string());
      int x = std::clamp(
          item.attribute("x").as_int(item.attribute("c_x").as_int(120)), 60,
          720);
      int y = std::clamp(
          item.attribute("y").as_int(item.attribute("c_y").as_int(120)), 60,
          300);
      int pIdx = 0;
      CompType ct = mapNameToCompType(itype + " " + label, pIdx);
      int cid = sim.addComponent(
          ct, label, x, y,
          parseEngValue(item.attribute("Resistance").as_string("220")), pIdx);
      if (!objId.empty())
        idMap[objId] = cid;
      count++;
    }
    for (pugi::xml_node conn : dig.children("connection")) {
      std::string src = conn.attribute("src").as_string();
      std::string dst = conn.attribute("dst").as_string();
      auto sCol = src.find(':'), dCol = dst.find(':');
      if (sCol != std::string::npos && dCol != std::string::npos) {
        auto itA = idMap.find(src.substr(0, sCol));
        auto itB = idMap.find(dst.substr(0, dCol));
        if (itA != idMap.end() && itB != idMap.end()) {
          sim.connectPins(itA->second, 0, itB->second, 0);
        }
      }
    }
    if (count > 0) {
      res.ok = true;
      res.detectedFormat = "sim1";
      res.summary =
          "Imported SimulIDE .sim1 (" + std::to_string(count) + " components).";
      return true;
    }
  }

  // 4. Fritzing .fz XML
  if (pugi::xml_node fz = doc.child("module")) {
    if (fz.child("instances")) {
      sim.clear();
      int x = 100, y = 80, count = 0;
      for (pugi::xml_node inst : fz.child("instances").children("instance")) {
        std::string title = inst.child("title").text().as_string("Part");
        std::string modId = inst.attribute("moduleIdRef").as_string();
        int pIdx = 0;
        CompType ct = mapNameToCompType(title + " " + modId, pIdx);
        sim.addComponent(ct, title, x, y, 220.0, pIdx);
        x += 130;
        if (x > 640) {
          x = 100;
          y += 85;
        }
        count++;
      }
      res.ok = count > 0;
      res.detectedFormat = "fzz";
      res.summary = "Imported Fritzing schematic (" + std::to_string(count) +
                    " instances).";
      return res.ok;
    }
  }

  return false;
}

bool importWokwiOrEasyEdaJson(const std::string &json, CircuitSimulator &sim,
                              CircuitImportResult &res) {
  // 1. Wokwi diagram.json ("parts": [...], "connections": [...])
  if (json.find("\"parts\"") != std::string::npos &&
      json.find("\"connections\"") != std::string::npos) {
    sim.clear();
    std::map<std::string, int> partIdToCid;
    std::map<std::string, CompType> partTypes;
    size_t pPos = json.find("\"parts\"");
    size_t cPos = json.find("\"connections\"");
    std::string pSec = json.substr(pPos, cPos - pPos);
    size_t pos = 0;
    while ((pos = pSec.find('{', pos)) != std::string::npos) {
      size_t end = pSec.find('}', pos);
      if (end == std::string::npos)
        break;
      std::string obj = pSec.substr(pos, end - pos + 1);
      auto exStr = [&](const char *k) -> std::string {
        std::string pat = std::string("\"") + k + "\":";
        size_t p = obj.find(pat);
        if (p == std::string::npos)
          return "";
        size_t q1 = obj.find('"', p + pat.size());
        if (q1 == std::string::npos)
          return "";
        size_t q2 = obj.find('"', q1 + 1);
        return (q2 == std::string::npos) ? "" : obj.substr(q1 + 1, q2 - q1 - 1);
      };
      std::string id = exStr("id");
      std::string type = exStr("type");
      if (!id.empty()) {
        if (type.find("arduino-uno") != std::string::npos ||
            type.find("nano") != std::string::npos) {
          res.suggestedMcuId = "atmega328p";
        } else if (type.find("pico") != std::string::npos) {
          res.suggestedMcuId = "rp2040";
        } else if (type.find("esp32") != std::string::npos) {
          res.suggestedMcuId = "esp32";
        } else {
          int pIdx = 0;
          CompType ct = mapNameToCompType(type + " " + id, pIdx);
          int n = static_cast<int>(partIdToCid.size());
          int cid = sim.addComponent(ct, id, 160 + (n % 4) * 130,
                                     80 + (n / 4) * 85, 220.0, pIdx);
          partIdToCid[id] = cid;
          partTypes[id] = ct;
        }
      }
      pos = end + 1;
    }

    // Parse connections: ["uno:13", "led1:A", "green", []]
    std::string cSec = json.substr(cPos);
    std::map<std::string, std::pair<int, int>> netAnchors;
    int autoPinY = 70;
    pos = 0;
    while ((pos = cSec.find('[', pos)) != std::string::npos) {
      size_t end = cSec.find(']', pos);
      if (end == std::string::npos)
        break;
      std::string arr = cSec.substr(pos + 1, end - pos - 1);
      if (arr.find(':') != std::string::npos) {
        std::vector<std::string> endpoints;
        size_t qp = 0;
        while ((qp = arr.find('"', qp)) != std::string::npos) {
          size_t q2 = arr.find('"', qp + 1);
          if (q2 == std::string::npos)
            break;
          std::string tok = arr.substr(qp + 1, q2 - qp - 1);
          if (tok.find(':') != std::string::npos && endpoints.size() < 2)
            endpoints.push_back(tok);
          qp = q2 + 1;
        }
        if (endpoints.size() == 2) {
          auto resolveEnd = [&](const std::string &ep, int &outCid,
                                int &outPin) -> bool {
            size_t col = ep.find(':');
            std::string pid = ep.substr(0, col);
            std::string pname = ep.substr(col + 1);
            auto it = partIdToCid.find(pid);
            if (it != partIdToCid.end()) {
              outCid = it->second;
              outPin = (pname == "C" || pname == "K" || pname == "GND" ||
                        pname == "2")
                           ? 1
                           : 0;
              return true;
            }
            // MCU pin endpoint (e.g., uno:13 or pico:GP16)
            std::string key = "MCU_" + pname;
            auto mit = netAnchors.find(key);
            if (mit == netAnchors.end()) {
              int pinIdx = extractFirstInt(pname, 0);
              int mid = sim.addComponent(CompType::McuPin, pname, 80, autoPinY,
                                         0.0, pinIdx);
              autoPinY += 65;
              netAnchors[key] = {mid, 0};
              mit = netAnchors.find(key);
            }
            outCid = mit->second.first;
            outPin = mit->second.second;
            return true;
          };
          int c1 = 0, p1 = 0, c2 = 0, p2 = 0;
          if (resolveEnd(endpoints[0], c1, p1) &&
              resolveEnd(endpoints[1], c2, p2)) {
            sim.connectPins(c1, p1, c2, p2);
          }
        }
      }
      pos = end + 1;
    }
    res.ok = !sim.components().empty();
    res.detectedFormat = "wokwi";
    res.spiceNetlist = CircuitImporter::exportSpiceNetlist(
        sim, res.bindings, "Imported Wokwi diagram.json");
    res.summary = "Imported Wokwi diagram.json (" +
                  std::to_string(sim.components().size()) + " nodes).";
    return res.ok;
  }

  // 2. BopCore .bopckt JSON
  if (sim.fromJson(json)) {
    res.ok = true;
    res.detectedFormat = "bopckt";
    res.spiceNetlist = CircuitImporter::exportSpiceNetlist(sim, res.bindings,
                                                           "BopCore Circuit");
    res.summary = "Loaded BopCore .bopckt (" +
                  std::to_string(sim.components().size()) + " components).";
    return true;
  }

  return false;
}

bool importCircuitJsText(const std::string &text, CircuitSimulator &sim,
                         CircuitImportResult &res) {
  sim.clear();
  std::istringstream ss(text);
  std::string line;
  std::map<Point2D, std::pair<int, int>> ptAnchor;
  int count = 0;
  auto bindPt = [&](const Point2D &pt, int cid, int pin) {
    auto it = ptAnchor.find(pt);
    if (it == ptAnchor.end())
      ptAnchor[pt] = {cid, pin};
    else
      sim.connectPins(cid, pin, it->second.first, it->second.second);
  };

  while (std::getline(ss, line)) {
    line = trim(line);
    if (line.empty() || line[0] == '$')
      continue;
    std::istringstream ls(line);
    std::string kind;
    int x1, y1, x2, y2, flags;
    if (!(ls >> kind >> x1 >> y1 >> x2 >> y2 >> flags))
      continue;
    int sx = std::clamp(x1, 60, 720), sy = std::clamp(y1, 60, 300);
    if (kind == "r") {
      double r = 1000.0;
      ls >> r;
      int cid = sim.addComponent(CompType::Resistor, "R", sx, sy, r);
      bindPt({x1, y1}, cid, 0);
      bindPt({x2, y2}, cid, 1);
      count++;
    } else if (kind == "c") {
      double c = 1e-5;
      ls >> c;
      int cid = sim.addComponent(CompType::Capacitor, "C", sx, sy, c);
      bindPt({x1, y1}, cid, 0);
      bindPt({x2, y2}, cid, 1);
      count++;
    } else if (kind == "162") {
      int cid = sim.addComponent(CompType::Led, "LED", sx, sy, 0);
      bindPt({x1, y1}, cid, 0);
      bindPt({x2, y2}, cid, 1);
      count++;
    } else if (kind == "v" || kind == "R") {
      int cid = sim.addComponent(CompType::Vcc5V, "5V", sx, sy, 0);
      bindPt({x1, y1}, cid, 0);
      count++;
    } else if (kind == "g") {
      int cid = sim.addComponent(CompType::Ground, "GND", sx, sy, 0);
      bindPt({x1, y1}, cid, 0);
      count++;
    }
  }
  if (count == 0)
    return false;
  res.ok = true;
  res.detectedFormat = "circuitjs";
  res.summary =
      "Imported CircuitJS1 schematic (" + std::to_string(count) + " parts).";
  return true;
}

bool importFritzingFzzZip(const std::string &zipPath, CircuitSimulator &sim,
                          CircuitImportResult &res) {
  mz_zip_archive zip{};
  if (!mz_zip_reader_init_file(&zip, zipPath.c_str(), 0))
    return false;
  mz_uint n = mz_zip_reader_get_num_files(&zip);
  std::string fzXml, inoCode;
  for (mz_uint i = 0; i < n; ++i) {
    mz_zip_archive_file_stat st{};
    if (!mz_zip_reader_file_stat(&zip, i, &st))
      continue;
    std::string fname = toLower(st.m_filename);
    size_t sz = 0;
    void *buf = mz_zip_reader_extract_to_heap(&zip, i, &sz, 0);
    if (!buf)
      continue;
    std::string data(static_cast<const char *>(buf), sz);
    mz_free(buf);
    if (fname.size() >= 3 && fname.substr(fname.size() - 3) == ".fz")
      fzXml = std::move(data);
    else if (fname.size() >= 4 && fname.substr(fname.size() - 4) == ".ino")
      inoCode = std::move(data);
  }
  mz_zip_reader_end(&zip);

  bool ok = false;
  if (!fzXml.empty()) {
    ok = importEagleOrSimulIdeOrDigitalXml(fzXml, sim, res);
  }
  if (!inoCode.empty()) {
    res.extractedCode = inoCode;
    if (res.suggestedMcuId.empty())
      res.suggestedMcuId = "atmega328p";
    ok = true;
  }
  if (ok)
    res.detectedFormat = "fzz";
  return ok;
}

} // namespace

std::string CircuitImporter::detectFormat(const std::string &filePath,
                                          const std::string &content) {
  std::string lp = toLower(filePath);
  if (lp.rfind(".bopckt") != std::string::npos)
    return "bopckt";
  if (lp.rfind(".circ") != std::string::npos)
    return "circ";
  if (lp.rfind(".asc") != std::string::npos)
    return "asc";
  if (lp.rfind(".dig") != std::string::npos)
    return "dig";
  if (lp.rfind(".sim1") != std::string::npos ||
      lp.rfind(".simu") != std::string::npos)
    return "sim1";
  if (lp.rfind(".fzz") != std::string::npos)
    return "fzz";
  if (lp.rfind(".kicad_sch") != std::string::npos ||
      lp.rfind(".net") != std::string::npos)
    return "kicad";
  if (lp.rfind(".sch") != std::string::npos)
    return content.find("<eagle") != std::string::npos ? "eagle" : "qucs";
  if (lp.rfind(".cir") != std::string::npos ||
      lp.rfind(".sp") != std::string::npos ||
      lp.rfind(".spice") != std::string::npos)
    return "spice";
  if (lp.rfind(".edf") != std::string::npos ||
      lp.rfind(".edif") != std::string::npos)
    return "edif";
  if (lp.rfind(".json") != std::string::npos)
    return "json";
  if (lp.rfind(".cjs") != std::string::npos)
    return "circuitjs";

  if (content.find("<project") != std::string::npos &&
      content.find("<circuit") != std::string::npos)
    return "circ";
  if (content.find("SYMBOL ") != std::string::npos &&
      content.find("WIRE ") != std::string::npos)
    return "asc";
  if (content.find("<eagle") != std::string::npos)
    return "eagle";
  if (content.find("(export") != std::string::npos ||
      content.find("(kicad_sch") != std::string::npos)
    return "kicad";
  if (content.find("\"parts\"") != std::string::npos)
    return "json";
  return "spice";
}

CircuitImportResult CircuitImporter::importFile(const std::string &filePath,
                                                CircuitSimulator &outSim) {
  CircuitImportResult res;
  if (toLower(filePath).rfind(".fzz") != std::string::npos) {
    if (importFritzingFzzZip(filePath, outSim, res))
      return res;
    res.summary = "Failed to open Fritzing .fzz archive.";
    return res;
  }
  std::string content = readFileBin(filePath);
  if (content.empty()) {
    res.summary = "Failed to read file: " + filePath;
    return res;
  }
  return importContent(content, detectFormat(filePath, content), filePath,
                       outSim);
}

CircuitImportResult CircuitImporter::importContent(
    const std::string &content, const std::string &formatHint,
    const std::string &sourceName, CircuitSimulator &outSim) {
  CircuitImportResult res;
  std::string fmt = formatHint.empty() ? detectFormat(sourceName, content)
                                       : toLower(formatHint);

  if (fmt == "circ" && importLogisimCirc(content, outSim, res))
    return res;
  if (fmt == "asc" && importLtspiceAsc(content, outSim, res))
    return res;
  if ((fmt == "kicad" || fmt == "net") &&
      importKicadNetOrSch(content, outSim, res))
    return res;
  if ((fmt == "eagle" || fmt == "dig" || fmt == "sim1") &&
      importEagleOrSimulIdeOrDigitalXml(content, outSim, res))
    return res;
  if ((fmt == "json" || fmt == "bopckt" || fmt == "wokwi") &&
      importWokwiOrEasyEdaJson(content, outSim, res))
    return res;
  if (fmt == "circuitjs" && importCircuitJsText(content, outSim, res))
    return res;

  // Fallback chain: SPICE netlist -> KiCad -> XML -> JSON -> CircuitJS
  if (importSpiceNetlist(content, outSim, res))
    return res;
  if (importKicadNetOrSch(content, outSim, res))
    return res;
  if (importEagleOrSimulIdeOrDigitalXml(content, outSim, res))
    return res;
  if (importWokwiOrEasyEdaJson(content, outSim, res))
    return res;
  if (importCircuitJsText(content, outSim, res))
    return res;

  res.summary = "Could not recognize circuit format for: " + sourceName;
  return res;
}

std::string
CircuitImporter::exportSpiceNetlist(const CircuitSimulator &sim,
                                    const std::vector<PinBinding> &bindings,
                                    const std::string &title) {
  std::ostringstream ss;
  ss << "* " << title << "\n";
  auto netName = [&](int node) -> std::string {
    if (node <= 0)
      return "0";
    return "n" + std::to_string(node);
  };
  int idx = 1;
  bool hasNpn = false, hasPnp = false, hasDiode = false, hasNmos = false, hasPmos = false, hasJfet = false;
  std::unordered_map<std::string, std::string> dbModels;

  auto tryAttachDbSpice = [&](const CircuitComp &c, std::string &outModelName) -> bool {
    if (c.dbLibrary.empty() || c.dbPartName.empty()) return false;
    DbSpiceModel m = ComponentDatabase::instance().getSpiceModel(c.dbLibrary, c.dbPartName);
    if (!m.found || m.ngspiceNetlist.empty()) return false;
    outModelName = m.spiceModelName;
    if (dbModels.find(m.spiceModelName) == dbModels.end()) {
      dbModels[m.spiceModelName] = m.ngspiceNetlist;
    }
    return true;
  };

  for (const auto &c : sim.components()) {
    if (c.pinNodes.empty())
      continue;
    std::string n0 = netName(c.pinNodes[0]);
    std::string n1 = (c.pinNodes.size() >= 2) ? netName(c.pinNodes[1]) : "0";
    std::string n2 = (c.pinNodes.size() >= 3) ? netName(c.pinNodes[2]) : "0";
    std::string n3 = (c.pinNodes.size() >= 4) ? netName(c.pinNodes[3]) : "0";
    std::string dbMod;

    if (c.type == CompType::Resistor) {
      ss << "R" << idx++ << " " << n0 << " " << n1 << " "
         << std::max(1e-6, c.value) << "\n";
    } else if (c.type == CompType::PowerLine) {
      ss << "RPL" << idx++ << " " << n0 << " " << n1 << " "
         << std::max(0.01, c.value) << "\n";
    } else if (c.type == CompType::Fuse) {
      ss << "RFUSE" << idx++ << " " << n0 << " " << n1 << " "
         << (c.fuseBlown ? "1e9" : "0.05") << "\n";
    } else if (c.type == CompType::Capacitor) {
      ss << "C" << idx++ << " " << n0 << " " << n1 << " "
         << std::max(1e-15, c.value) << "\n";
    } else if (c.type == CompType::Inductor || c.type == CompType::Crystal) {
      ss << "L" << idx++ << " " << n0 << " " << n1 << " "
         << ((c.type == CompType::Crystal) ? 10e-3 : std::max(1e-12, c.value)) << "\n";
    } else if (c.type == CompType::Potentiometer && c.pinNodes.size() >= 3) {
      double w = std::clamp(c.value, 0.02, 0.98);
      double rTotal = (c.param2 > 1.0) ? c.param2 : 10000.0;
      ss << "R" << idx << "A " << n0 << " " << n1 << " " << (rTotal * (1.0 - w))
         << "\n";
      ss << "R" << idx++ << "B " << n1 << " " << n2 << " " << (rTotal * w)
         << "\n";
    } else if (c.type == CompType::Vcc5V) {
      ss << "V" << idx++ << " " << n0 << " 0 DC 5\n";
    } else if (c.type == CompType::Vcc33V) {
      ss << "V" << idx++ << " " << n0 << " 0 DC 3.3\n";
    } else if (c.type == CompType::FuncGen) {
      ss << "V" << idx++ << " " << n0 << " 0 DC 2.5 SIN(2.5 2.5 "
         << std::max(0.01, c.value) << ")\n";
    } else if (c.type == CompType::McuPin) {
      std::string bName = (c.mcuInstance > 0)
                              ? ("VMCU" + std::to_string(c.mcuInstance) + "_" + std::to_string(c.mcuPinIndex))
                              : ("VMCU_" + std::to_string(c.mcuPinIndex));
      if (c.mcuInstance == 0) {
        for (const auto &b : bindings) {
          if (b.gpioIndex == c.mcuPinIndex) {
            bName = "V_" + b.mcuPin;
            break;
          }
        }
      }
      ss << bName << " " << n0 << " 0 DC 0\n";
    } else if (c.type == CompType::Led) {
      ss << "DLED" << idx++ << " " << n0 << " " << n1 << " BOPC_LED\n";
    } else if (c.type == CompType::Diode || c.type == CompType::ZenerDiode) {
      if (tryAttachDbSpice(c, dbMod)) {
        ss << "D" << idx++ << " " << n0 << " " << n1 << " " << dbMod << "\n";
      } else {
        ss << "D" << idx++ << " " << n0 << " " << n1 << " BOPC_DIODE\n";
        hasDiode = true;
      }
    } else if (c.type == CompType::NpnTransistor && c.pinNodes.size() >= 3) {
      if (tryAttachDbSpice(c, dbMod)) {
        ss << "Q" << idx++ << " " << n1 << " " << n0 << " " << n2 << " " << dbMod << "\n";
      } else {
        ss << "Q" << idx++ << " " << n1 << " " << n0 << " " << n2 << " BOPC_NPN\n";
        hasNpn = true;
      }
    } else if (c.type == CompType::PnpTransistor && c.pinNodes.size() >= 3) {
      if (tryAttachDbSpice(c, dbMod)) {
        ss << "Q" << idx++ << " " << n1 << " " << n0 << " " << n2 << " " << dbMod << "\n";
      } else {
        ss << "Q" << idx++ << " " << n1 << " " << n0 << " " << n2 << " BOPC_PNP\n";
        hasPnp = true;
      }
    } else if (c.type == CompType::NmosFet && c.pinNodes.size() >= 3) {
      if (tryAttachDbSpice(c, dbMod)) {
        ss << "M" << idx++ << " " << n1 << " " << n0 << " " << n2 << " " << n2 << " " << dbMod << "\n";
      } else {
        ss << "M" << idx++ << " " << n1 << " " << n0 << " " << n2 << " " << n2 << " BOPC_NMOS\n";
        hasNmos = true;
      }
    } else if (c.type == CompType::PmosFet && c.pinNodes.size() >= 3) {
      if (tryAttachDbSpice(c, dbMod)) {
        ss << "M" << idx++ << " " << n1 << " " << n0 << " " << n2 << " " << n2 << " " << dbMod << "\n";
      } else {
        ss << "M" << idx++ << " " << n1 << " " << n0 << " " << n2 << " " << n2 << " BOPC_PMOS\n";
        hasPmos = true;
      }
    } else if (c.type == CompType::Jfet && c.pinNodes.size() >= 3) {
      if (tryAttachDbSpice(c, dbMod)) {
        ss << "J" << idx++ << " " << n1 << " " << n0 << " " << n2 << " " << dbMod << "\n";
      } else {
        ss << "J" << idx++ << " " << n1 << " " << n0 << " " << n2 << " BOPC_NJF\n";
        hasJfet = true;
      }
    } else if (c.type == CompType::LinearRegulator && c.pinNodes.size() >= 3) {
      ss << "E_REG" << idx << " " << n1 << " " << n2 << " VALUE={MIN(" << std::max(1.2, c.value)
         << ", MAX(0, V(" << n0 << "," << n2 << ")-1.2))}\n";
      idx++;
    } else if (c.type == CompType::OpAmp && c.pinNodes.size() >= 4) {
      ss << "E_OP" << idx++ << " " << n2 << " " << n3 << " " << n0 << " " << n1 << " 1000\n";
    } else if (c.type == CompType::Comparator && c.pinNodes.size() >= 4) {
      ss << "E_CMP" << idx++ << " " << n2 << " " << n3 << " VALUE={V(" << n0 << ")>V(" << n1 << ") ? 5 : 0}\n";
    } else if (c.type == CompType::Transformer && c.pinNodes.size() >= 4) {
      double ratio = (c.value > 0.0) ? c.value : 0.1;
      ss << "E_XF" << idx++ << " " << n2 << " " << n3 << " " << n0 << " " << n1 << " " << ratio << "\n";
    } else if (c.type == CompType::PushButton) {
      ss << "RSW" << idx++ << " " << n0 << " " << n1 << " "
         << (c.closed ? "0.01" : "1e9") << "\n";
    } else if (c.type == CompType::RelaySwitch && c.pinNodes.size() >= 4) {
      ss << "RCOIL" << idx << " " << n0 << " " << n1 << " 120\n";
      ss << "RCONT" << idx++ << " " << n2 << " " << n3 << " " << (c.closed ? "0.05" : "1e9") << "\n";
    } else if (c.type == CompType::DcMotor || c.type == CompType::Buzzer) {
      ss << "RLOAD" << idx++ << " " << n0 << " " << n1 << " 32\n";
    } else if (c.type == CompType::DiodeBridge && c.pinNodes.size() >= 4) {
      ss << "DBR" << idx << "A " << n0 << " " << n2 << " BOPC_DIODE\n";
      ss << "DBR" << idx << "B " << n1 << " " << n2 << " BOPC_DIODE\n";
      ss << "DBR" << idx << "C " << n3 << " " << n0 << " BOPC_DIODE\n";
      ss << "DBR" << idx++ << "D " << n3 << " " << n1 << " BOPC_DIODE\n";
      hasDiode = true;
    } else if (c.type == CompType::Varistor) {
      ss << "RVAR" << idx++ << " " << n0 << " " << n1 << " 1e6\n";
    } else if (c.type == CompType::Optocoupler && c.pinNodes.size() >= 4) {
      ss << "DOPTO" << idx << " " << n0 << " " << n1 << " BOPC_DIODE\n";
      ss << "ROPTO" << idx++ << " " << n2 << " " << n3 << " 100\n";
      hasDiode = true;
    } else if (c.type == CompType::DatabaseIc) {
      if (tryAttachDbSpice(c, dbMod) && dbModels[dbMod].find(".SUBCKT") != std::string::npos) {
        ss << "X" << idx++;
        for (int pn : c.pinNodes) ss << " " << netName(pn);
        ss << " " << dbMod << "\n";
      } else {
        ss << "RDB" << idx++ << " " << n0 << " " << n1 << " " << std::max(10.0, c.value) << "\n";
      }
    }
  }
  ss << ".model BOPC_LED D(IS=1e-14 N=1.8 RS=25)\n";
  if (hasDiode) ss << ".model BOPC_DIODE D(IS=1e-14 N=1.2 RS=0.5)\n";
  if (hasNpn) ss << ".model BOPC_NPN NPN(IS=1e-14 BF=150)\n";
  if (hasPnp) ss << ".model BOPC_PNP PNP(IS=1e-14 BF=150)\n";
  if (hasNmos) ss << ".model BOPC_NMOS NMOS(LEVEL=1 VTO=2.0 KP=1.0)\n";
  if (hasPmos) ss << ".model BOPC_PMOS PMOS(LEVEL=1 VTO=-2.0 KP=1.0)\n";
  if (hasJfet) ss << ".model BOPC_NJF NJF(VTO=-2.0 BETA=1m)\n";
  for (const auto &kv : dbModels) {
    ss << kv.second << "\n";
  }
  ss << ".end\n";
  return ss.str();
}

std::string CircuitImporter::exportKicadNetlist(const CircuitSimulator &sim,
                                                const std::string &title) {
  std::ostringstream ss;
  ss << "(export (version \"E\")\n  (design (source \"" << title
     << "\"))\n  (components\n";
  for (const auto &c : sim.components()) {
    ss << "    (comp (ref \"C" << c.id << "\") (value \"" << c.label
       << "\"))\n";
  }
  ss << "  )\n  (nets\n";
  std::map<int, std::vector<std::pair<int, int>>> byNet;
  for (const auto &c : sim.components()) {
    for (size_t p = 0; p < c.pinNodes.size(); ++p) {
      byNet[c.pinNodes[p]].push_back({c.id, static_cast<int>(p + 1)});
    }
  }
  for (const auto &kv : byNet) {
    ss << "    (net (code \"" << kv.first << "\") (name \""
       << (kv.first == 0 ? "GND" : ("Net-" + std::to_string(kv.first)))
       << "\")\n";
    for (const auto &pr : kv.second) {
      ss << "      (node (ref \"C" << pr.first << "\") (pin \"" << pr.second
         << "\"))\n";
    }
    ss << "    )\n";
  }
  ss << "  )\n)\n";
  return ss.str();
}

std::string CircuitImporter::exportWokwiDiagramJson(const CircuitSimulator &sim,
                                                    const std::string &mcuId) {
  std::ostringstream ss;
  ss << "{\n  \"version\": 1,\n  \"author\": \"BopCore\",\n  \"editor\": "
        "\"bopcore\",\n  \"parts\": [\n";
  ss << "    { \"type\": \"bopcore-" << mcuId
     << "\", \"id\": \"mcu\", \"top\": 0, \"left\": 0 }";
  for (const auto &c : sim.components()) {
    ss << ",\n    { \"type\": \"bopcore-"
       << CircuitSimulator::compTypeName(c.type) << "\", \"id\": \"c" << c.id
       << "\", \"top\": " << c.y << ", \"left\": " << c.x << " }";
  }
  ss << "\n  ],\n  \"connections\": [\n";
  for (size_t i = 0; i < sim.wires().size(); ++i) {
    const auto &w = sim.wires()[i];
    ss << "    [ \"c" << w.fromCompId << ":" << (w.fromPin + 1) << "\", \"c"
       << w.toCompId << ":" << (w.toPin + 1) << "\", \"green\", [] ]";
    if (i + 1 < sim.wires().size())
      ss << ",";
    ss << "\n";
  }
  ss << "  ]\n}\n";
  return ss.str();
}

} // namespace bopcore
