#define WIN32_LEAN_AND_MEAN
#include <shlobj.h>
#include <windows.h>

#include "catalog.h"
#include "lang_handler.h"
#include "pin_database.h"
#include "pin_router.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <map>
#include <sstream>
#include <vector>

namespace bopcore {

namespace {

std::string trim(const std::string &s) {
  size_t a = s.find_first_not_of(" \t\r\n");
  if (a == std::string::npos)
    return "";
  size_t b = s.find_last_not_of(" \t\r\n");
  return s.substr(a, b - a + 1);
}

std::string toLower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return s;
}

std::string stripComment(const std::string &line, SourceLang lang) {
  if (lang == SourceLang::Python) {
    size_t p = line.find('#');
    return p == std::string::npos ? line : line.substr(0, p);
  }
  if (lang == SourceLang::Spin) {
    size_t p = line.find('\'');
    return p == std::string::npos ? line : line.substr(0, p);
  }
  if (lang == SourceLang::Asm) {
    size_t p = line.find(';');
    return p == std::string::npos ? line : line.substr(0, p);
  }
  size_t p = line.find("//");
  return p == std::string::npos ? line : line.substr(0, p);
}

std::vector<std::string> splitLines(const std::string &text, SourceLang from) {
  std::vector<std::string> lines;
  std::istringstream ss(text);
  std::string line;
  bool splitSemi = (from == SourceLang::C || from == SourceLang::ArduinoIno ||
                    from == SourceLang::Rust);
  while (std::getline(ss, line)) {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    if (!splitSemi) {
      lines.push_back(line);
      continue;
    }
    std::string cleaned = stripComment(line, from);
    std::stringstream ls(cleaned);
    std::string part;
    while (std::getline(ls, part, ';')) {
      std::string t = trim(part);
      if (!t.empty())
        lines.push_back(t);
    }
  }
  return lines;
}

bool isNumber(const std::string &s) {
  if (s.empty())
    return false;
  size_t i = 0;
  if (s[0] == '-' || s[0] == '+')
    i = 1;
  if (i >= s.size())
    return false;
  if (s.size() > i + 2 && s[i] == '0' && (s[i + 1] == 'x' || s[i + 1] == 'X')) {
    for (size_t k = i + 2; k < s.size(); ++k) {
      if (!std::isxdigit(static_cast<unsigned char>(s[k])))
        return false;
    }
    return true;
  }
  for (size_t k = i; k < s.size(); ++k) {
    if (!std::isdigit(static_cast<unsigned char>(s[k])))
      return false;
  }
  return true;
}

std::string stripParensAndQuotes(const std::string &call) {
  size_t a = call.find('(');
  size_t b = call.rfind(')');
  if (a == std::string::npos || b == std::string::npos || b <= a)
    return "";
  std::string inner = trim(call.substr(a + 1, b - a - 1));
  if (inner.size() >= 2 && inner.front() == '"' && inner.back() == '"') {
    return inner.substr(1, inner.size() - 2);
  }
  return inner;
}

struct IrStmt {
  enum Kind {
    AssignConst,
    AssignBinOp,
    AssignVar,
    AssignSensor,
    GpioWrite,
    PwmWrite,
    I2cWrite,
    SpiWrite,
    DacWrite,
    Print,
    DelayMs,
    WhileBegin,
    WhileEnd,
    IfBegin,
    IfEnd,
    Return
  } kind = Print;

  std::string dst;
  std::string lhs;
  std::string op; // "+", "-", "*", "&", "|", "^", "<", ">", "=="
  std::string rhs;
  std::string text;
  uint32_t sensorOffset = 0;
  int pinIndex = 0;
  int auxVal = 0;
};

bool matchSensorCall(const std::string &expr, uint32_t &outOffset,
                     std::string &outName) {
  struct MapEntry {
    const char *fn;
    uint32_t off;
    const char *name;
  };
  static const MapEntry table[] = {
      {"readTemp", 0x00, "TEMP"},         {"readHumidity", 0x04, "HUMIDITY"},
      {"readIR", 0x08, "IR_PROX"},        {"readToF", 0x10, "TOF_MM"},
      {"readIMU", 0x14, "IMU_X"},         {"readLight", 0x20, "LIGHT_LUX"},
      {"readPressure", 0x24, "PRESSURE"}, {"readPot", 0x28, "POT_MV"},
      {"analogRead", 0x28, "ADC"},        {"readMicADC", 0x2C, "MIC_ADC"},
      {"readCamera", 0x34, "CAM_LUMA"},   {"readKeyboard", 0x38, "KEY_MASK"},
      {"wifiStatus", 0x3C, "WIFI_STAT"},  {"bleStatus", 0x40, "BLE_STAT"},
  };
  for (const auto &m : table) {
    if (expr.find(m.fn) != std::string::npos) {
      outOffset = m.off;
      outName = m.name;
      return true;
    }
  }
  return false;
}

static std::string stripQuotes(std::string s) {
  s = trim(s);
  if (s.size() >= 2 &&
      ((s.front() == '"' && s.back() == '"') ||
       (s.front() == '\'' && s.back() == '\''))) {
    return trim(s.substr(1, s.size() - 2));
  }
  return s;
}

static std::string extractIdentifierBeforeDot(const std::string &line,
                                              size_t dotPos) {
  if (dotPos == std::string::npos || dotPos == 0)
    return "";
  size_t end = dotPos;
  while (end > 0 && std::isspace(static_cast<unsigned char>(line[end - 1])))
    end--;
  size_t start = end;
  while (start > 0 &&
         (std::isalnum(static_cast<unsigned char>(line[start - 1])) ||
          line[start - 1] == '_')) {
    start--;
  }
  return line.substr(start, end - start);
}

static std::string extractCallArgs(const std::string &line, size_t lpPos) {
  if (lpPos == std::string::npos)
    return "";
  int depth = 0;
  for (size_t i = lpPos; i < line.size(); ++i) {
    if (line[i] == '(')
      depth++;
    else if (line[i] == ')') {
      depth--;
      if (depth == 0)
        return line.substr(lpPos + 1, i - lpPos - 1);
    }
  }
  return line.substr(lpPos + 1);
}

static std::vector<std::string> splitTopLevelArgs(const std::string &args) {
  std::vector<std::string> out;
  std::string cur;
  int depth = 0;
  for (char c : args) {
    if (c == '(' || c == '[' || c == '{')
      depth++;
    else if (c == ')' || c == ']' || c == '}')
      depth = std::max(0, depth - 1);
    if (c == ',' && depth == 0) {
      std::string t = trim(cur);
      if (!t.empty())
        out.push_back(t);
      cur.clear();
    } else {
      cur.push_back(c);
    }
  }
  std::string t = trim(cur);
  if (!t.empty())
    out.push_back(t);
  return out;
}

static bool resolvePinArg(const std::string &rawTok, const McuDatasheet *ds,
                          const std::map<std::string, int> &pinVars,
                          const std::map<std::string, int> &intVars,
                          int &outPin) {
  std::string tok = stripQuotes(rawTok);
  if (tok.empty())
    return false;

  // Unwrap inline Pin(x, ...) / Output::new(x, ...)
  std::string low = toLower(tok);
  size_t pinCall = low.find("pin(");
  if (pinCall != std::string::npos) {
    auto inner = splitTopLevelArgs(extractCallArgs(tok, pinCall + 3));
    if (!inner.empty())
      return resolvePinArg(inner[0], ds, pinVars, intVars, outPin);
  }

  // Strip common qualifiers / enum prefixes (p.PA5, pins.gpio7,
  // peripherals.pins.gpio7, GPIO_NUM_7, GPIO_PIN_5, machine.Pin.OUT)
  auto itVar = pinVars.find(tok);
  if (itVar != pinVars.end()) {
    outPin = std::clamp(itVar->second, 0, 63);
    return true;
  }
  auto itLow = pinVars.find(low);
  if (itLow != pinVars.end()) {
    outPin = std::clamp(itLow->second, 0, 63);
    return true;
  }
  auto itInt = intVars.find(tok);
  if (itInt != intVars.end()) {
    outPin = std::clamp(itInt->second, 0, 63);
    return true;
  }
  auto itIntLow = intVars.find(low);
  if (itIntLow != intVars.end()) {
    outPin = std::clamp(itIntLow->second, 0, 63);
    return true;
  }

  // Strip trailing method/builder calls like `pins.gpio7.into_push_pull_output()`
  size_t intoPos = low.find(".into_");
  if (intoPos != std::string::npos) {
    tok = trim(tok.substr(0, intoPos));
    low = toLower(tok);
  }
  // Keep last segment after `::` or `.` (except numeric port.pin like `P0.4`)
  size_t colons = tok.rfind("::");
  if (colons != std::string::npos) {
    tok = trim(tok.substr(colons + 2));
    low = toLower(tok);
  }
  size_t dot = tok.rfind('.');
  if (dot != std::string::npos && dot > 0) {
    bool isPortDotPin = (low.size() >= 3 && low[0] == 'p' &&
                         std::isdigit(static_cast<unsigned char>(low[1])) &&
                         dot == 2);
    if (!isPortDotPin) {
      tok = trim(tok.substr(dot + 1));
      low = toLower(tok);
    }
  }
  if (low.rfind("gpio_num_", 0) == 0) {
    tok = tok.substr(9);
    low = toLower(tok);
  } else if (low.rfind("gpio_pin_", 0) == 0) {
    tok = tok.substr(9);
    low = toLower(tok);
  } else if (low.rfind("pin_", 0) == 0) {
    tok = tok.substr(4);
    low = toLower(tok);
  }

  // Re-check variable maps after stripping prefixes
  if ((itVar = pinVars.find(tok)) != pinVars.end()) {
    outPin = std::clamp(itVar->second, 0, 63);
    return true;
  }
  if ((itInt = intVars.find(tok)) != intVars.end()) {
    outPin = std::clamp(itInt->second, 0, 63);
    return true;
  }

  // Built-in LED alias
  if (low == "led_builtin" || low == "builtin_led" || low == "led") {
    if (ds && !ds->mcuId.empty()) {
      const PinSpec *spec = ds->findPinByName("LED_BUILTIN");
      if (spec && spec->gpioIndex >= 0) {
        outPin = std::clamp(spec->gpioIndex, 0, 63);
        return true;
      }
      std::string mid = toLower(ds->mcuId);
      if (mid.find("rp2040") != std::string::npos ||
          mid.find("pico") != std::string::npos) {
        outPin = 25;
        return true;
      }
      if (mid.find("esp32") != std::string::npos) {
        outPin = 2;
        return true;
      }
      if (mid.find("atmega") != std::string::npos ||
          mid.find("uno") != std::string::npos ||
          mid.find("nano") != std::string::npos ||
          mid.find("avr") != std::string::npos) {
        outPin = 13;
        return true;
      }
    }
    outPin = 13;
    return true;
  }

  // Plain integer literal (including hex like 0x07)
  if (isNumber(tok)) {
    outPin = std::clamp(static_cast<int>(std::strtol(tok.c_str(), nullptr, 0)),
                        0, 63);
    return true;
  }

  // Datasheet-aware pin lookup (handles PA5, PB0, PC13, P0.4, GP7, D7, A0,
  // GPIO7, etc. for every MCU)
  if (ds && !ds->mcuId.empty()) {
    int resolved = PinRouter::resolvePinToken(tok, *ds);
    if (resolved >= 0) {
      outPin = std::clamp(resolved, 0, 63);
      return true;
    }
  }

  // Fallback pattern parsing when no datasheet is supplied
  if (low.rfind("p0.", 0) == 0 && low.size() > 3) {
    outPin = std::clamp(std::atoi(low.c_str() + 3), 0, 63);
    return true;
  }
  if (low.rfind("p", 0) == 0 && low.size() >= 4 &&
      std::isdigit(static_cast<unsigned char>(low[1])) && low[2] == '.') {
    int port = low[1] - '0';
    int bit = std::atoi(low.c_str() + 3);
    outPin = std::clamp(port * 8 + bit, 0, 63);
    return true;
  }
  if (low.rfind("gpio", 0) == 0 && low.size() > 4 &&
      std::isdigit(static_cast<unsigned char>(low[4]))) {
    outPin = std::clamp(std::atoi(low.c_str() + 4), 0, 63);
    return true;
  }
  if (low.rfind("gp", 0) == 0 && low.size() > 2 &&
      std::isdigit(static_cast<unsigned char>(low[2]))) {
    outPin = std::clamp(std::atoi(low.c_str() + 2), 0, 63);
    return true;
  }
  if (low.rfind("d", 0) == 0 && low.size() > 1 &&
      std::isdigit(static_cast<unsigned char>(low[1]))) {
    outPin = std::clamp(std::atoi(low.c_str() + 1), 0, 63);
    return true;
  }
  return false;
}

static int parseGpioLevel(const std::string &valTok) {
  std::string low = toLower(trim(valTok));
  if (low.empty())
    return 1;
  if (low == "0" || low == "low" || low == "false" || low == "off" ||
      low.find("pin_reset") != std::string::npos ||
      low.find("level::low") != std::string::npos) {
    return 0;
  }
  if (low == "1" || low == "high" || low == "true" || low == "on" ||
      low.find("pin_set") != std::string::npos ||
      low.find("level::high") != std::string::npos) {
    return 1;
  }
  if (isNumber(low))
    return std::strtol(low.c_str(), nullptr, 0) != 0 ? 1 : 0;
  return 1;
}

std::vector<IrStmt> parseToIr(const std::string &code, SourceLang from,
                              std::vector<std::string> &notes,
                              const std::string &mcuId = "") {
  std::vector<IrStmt> ir;
  auto lines = splitLines(code, from);
  std::vector<int> pyIndents;
  std::vector<std::string> braceStack;
  std::map<std::string, int> pinVars;
  std::map<std::string, int> intVars;
  std::map<int, int> pinState;

  McuDatasheet ds;
  const McuDatasheet *dsPtr = nullptr;
  if (!mcuId.empty()) {
    ds = McuPinDatabase::getDatasheet(mcuId);
    if (!ds.mcuId.empty())
      dsPtr = &ds;
  }

  // Special case: ASM -> IR extraction so ASM can be translated to
  // C/Python/Rust!
  if (from == SourceLang::Asm) {
    for (const auto &raw : lines) {
      std::string line = trim(stripComment(raw, from));
      if (line.empty())
        continue;
      std::string up = line;
      std::transform(up.begin(), up.end(), up.begin(), ::toupper);
      if (up.rfind("AREA", 0) == 0 || up == "ENTRY" || up == "END" ||
          up.rfind("SWI", 0) == 0 || up == "HALT" || up == "BREAK")
        continue;

      // Strip optional label
      std::istringstream ls(line);
      std::string tok;
      ls >> tok;
      std::string upTok = tok;
      std::transform(upTok.begin(), upTok.end(), upTok.begin(), ::toupper);
      static const char *mnems[] = {"MOV", "LDI", "ADD", "SUB", "MUL",
                                    "LDR", "STR", "OUT", "IN"};
      bool isMnem = false;
      for (const char *m : mnems)
        if (upTok == m) {
          isMnem = true;
          break;
        }
      if (!isMnem && ls >> tok) {
        upTok = tok;
        std::transform(upTok.begin(), upTok.end(), upTok.begin(), ::toupper);
      }
      std::string rest;
      std::getline(ls, rest);
      std::vector<std::string> ops;
      std::stringstream rs(rest);
      std::string op;
      while (std::getline(rs, op, ',')) {
        op = trim(op);
        if (!op.empty() && (op[0] == '#' || op[0] == '='))
          op = op.substr(1);
        if (!op.empty())
          ops.push_back(toLower(op));
      }
      if ((upTok == "MOV" || upTok == "LDI" || upTok == "LDR") &&
          ops.size() >= 2) {
        if (isNumber(ops[1])) {
          IrStmt st;
          st.kind = IrStmt::AssignConst;
          st.dst = ops[0];
          st.rhs = ops[1];
          ir.push_back(st);
        } else if (ops[1].find('[') == std::string::npos) {
          IrStmt st;
          st.kind = IrStmt::AssignVar;
          st.dst = ops[0];
          st.rhs = ops[1];
          ir.push_back(st);
        }
      } else if ((upTok == "ADD" || upTok == "SUB" || upTok == "MUL") &&
                 ops.size() >= 2) {
        IrStmt st;
        st.kind = IrStmt::AssignBinOp;
        st.dst = ops[0];
        st.lhs = (ops.size() >= 3) ? ops[1] : ops[0];
        st.rhs = (ops.size() >= 3) ? ops[2] : ops[1];
        st.op = (upTok == "ADD") ? "+" : (upTok == "SUB") ? "-" : "*";
        ir.push_back(st);
      }
    }
    if (ir.empty())
      notes.push_back("ASM parsed as minimal runnable stub.");
    return ir;
  }

  for (const auto &raw : lines) {
    size_t indent = 0;
    while (indent < raw.size() && (raw[indent] == ' ' || raw[indent] == '\t'))
      indent++;

    std::string line = trim(stripComment(raw, from));
    if (line.empty())
      continue;

    if (from == SourceLang::Python) {
      while (!pyIndents.empty() &&
             static_cast<int>(indent) <= pyIndents.back()) {
        pyIndents.pop_back();
        IrStmt endSt;
        endSt.kind = IrStmt::WhileEnd;
        ir.push_back(endSt);
      }
    }

    if (line == "}") {
      if (!braceStack.empty()) {
        std::string k = braceStack.back();
        braceStack.pop_back();
        if (k == "while" || k == "if") {
          IrStmt endSt;
          endSt.kind = (k == "while") ? IrStmt::WhileEnd : IrStmt::IfEnd;
          ir.push_back(endSt);
        }
      }
      continue;
    }

    // Capture #define constants (e.g. #define LED_PIN 7 or #define LED PA5)
    if (line.rfind("#define ", 0) == 0) {
      std::istringstream dsStream(line.substr(8));
      std::string name, val;
      if (dsStream >> name >> val) {
        int p = -1;
        if (resolvePinArg(val, dsPtr, pinVars, intVars, p)) {
          intVars[name] = p;
          intVars[toLower(name)] = p;
        }
      }
      continue;
    }

    if (line == "{" || line == "};" || line.rfind("#include", 0) == 0 ||
        line.rfind("from ", 0) == 0 || line.rfind("import ", 0) == 0 ||
        line.rfind("use ", 0) == 0 || line.rfind("fn ", 0) == 0 ||
        line.rfind("def ", 0) == 0 || line.rfind("void setup", 0) == 0 ||
        line.rfind("void loop", 0) == 0 || line.rfind("int main", 0) == 0 ||
        line == "CON" || line.rfind("PUB ", 0) == 0) {
      if (line.find('{') != std::string::npos)
        braceStack.push_back("fn");
      continue;
    }

    if (!line.empty() && line.back() == ';')
      line.pop_back();
    line = trim(line);

    // Bounded loop detection ("while (cond) {" / "while True:")
    if (line.rfind("while", 0) == 0 || line == "loop {" || line == "repeat") {
      if (line.find('{') != std::string::npos)
        braceStack.push_back("while");
      if (from == SourceLang::Python)
        pyIndents.push_back(static_cast<int>(indent));
      IrStmt st;
      st.kind = IrStmt::WhileBegin;
      st.text = line;
      ir.push_back(st);
      continue;
    }

    // Delay
    if (line.rfind("delay(", 0) == 0 || line.rfind("utime.sleep_ms(", 0) == 0 ||
        line.rfind("waitms(", 0) == 0) {
      IrStmt st;
      st.kind = IrStmt::DelayMs;
      st.rhs = stripParensAndQuotes(line);
      if (st.rhs.empty())
        st.rhs = "100";
      ir.push_back(st);
      continue;
    }

    // Print
    if (line.rfind("print(", 0) == 0 || line.rfind("println!(", 0) == 0 ||
        line.rfind("Serial.println(", 0) == 0 ||
        line.rfind("Serial.print(", 0) == 0) {
      IrStmt st;
      st.kind = IrStmt::Print;
      st.text = stripParensAndQuotes(line);
      if (st.text.empty())
        st.text = "BopCore";
      ir.push_back(st);
      continue;
    }

    // PWM ("analogWrite(pin, duty)", "pwm(pin, duty)", "PWM(Pin(pin), ...)",
    // "ledcWrite(pin, duty)", "pwm_obj.duty(512)", "pwm_obj.duty_u16(32768)")
    {
      std::string lowLine = toLower(line);
      bool isDutyMethod = (lowLine.find(".duty(") != std::string::npos ||
                           lowLine.find(".duty_u16(") != std::string::npos);
      bool isPwmCall = (lowLine.find("analogwrite(") != std::string::npos ||
                        lowLine.find("pwm(") != std::string::npos ||
                        lowLine.find("ledcwrite(") != std::string::npos ||
                        lowLine.find("pwm_set_duty(") != std::string::npos ||
                        isDutyMethod);
      if (isPwmCall) {
        // Handle `pwm = PWM(pin)` / `pwm = PWM(Pin(7), freq=1000, duty=512)`
        size_t eqPos = line.find('=');
        size_t pwmPos = lowLine.find("pwm(");
        if (eqPos != std::string::npos && pwmPos != std::string::npos &&
            eqPos < pwmPos && !isDutyMethod) {
          std::string lhsVar = trim(line.substr(0, eqPos));
          auto args = splitTopLevelArgs(extractCallArgs(line, pwmPos + 3));
          int pinIdx = 0;
          if (!args.empty() &&
              resolvePinArg(args[0], dsPtr, pinVars, intVars, pinIdx)) {
            pinVars[lhsVar] = pinIdx;
            pinVars[toLower(lhsVar)] = pinIdx;
          }
          // If duty=... or duty_u16=... was passed in constructor, emit it
          for (const auto &a : args) {
            std::string la = toLower(a);
            size_t deq = la.find("duty");
            if (deq != std::string::npos) {
              size_t e = a.find('=', deq);
              if (e != std::string::npos) {
                IrStmt st;
                st.kind = IrStmt::PwmWrite;
                st.text = line;
                st.pinIndex = std::clamp(pinIdx, 0, 63);
                st.auxVal = std::clamp(
                    std::atoi(trim(a.substr(e + 1)).c_str()), 0, 65535);
                ir.push_back(st);
              }
            }
          }
          continue;
        }

        IrStmt st;
        st.kind = IrStmt::PwmWrite;
        st.text = line;
        int pinIdx = 0;
        int duty = 128;
        if (isDutyMethod) {
          size_t dotPos = lowLine.find(".duty");
          std::string varName = extractIdentifierBeforeDot(line, dotPos);
          if (!varName.empty())
            resolvePinArg(varName, dsPtr, pinVars, intVars, pinIdx);
          else
            resolvePinArg(line.substr(0, dotPos), dsPtr, pinVars, intVars,
                          pinIdx);
          size_t lp = line.find('(', dotPos);
          auto args = splitTopLevelArgs(extractCallArgs(line, lp));
          if (!args.empty())
            duty = std::atoi(args[0].c_str());
        } else {
          size_t lp = line.find('(');
          auto args = splitTopLevelArgs(extractCallArgs(line, lp));
          if (!args.empty())
            resolvePinArg(args[0], dsPtr, pinVars, intVars, pinIdx);
          if (args.size() >= 2)
            duty = std::atoi(args[1].c_str());
        }
        st.pinIndex = std::clamp(pinIdx, 0, 63);
        st.auxVal = std::clamp(duty, 0, 65535);
        ir.push_back(st);
        continue;
      }
    }

    // I2C ("Wire.beginTransmission", "Wire.write", "i2c.writeto", "i2c_write", "HAL_I2C")
    {
      std::string lowLine = toLower(line);
      if (lowLine.find("wire.") != std::string::npos ||
          lowLine.find("i2c.") != std::string::npos ||
          lowLine.find("i2c_write") != std::string::npos ||
          lowLine.find("hal_i2c") != std::string::npos) {
        IrStmt st;
        st.kind = IrStmt::I2cWrite;
        st.text = line;
        int addr = 0x3C;
        size_t lp = line.find('(');
        if (lp != std::string::npos) {
          std::string args = line.substr(lp + 1);
          for (size_t k = 0; k < args.size(); ++k) {
            if (std::isdigit(static_cast<unsigned char>(args[k]))) {
              addr = static_cast<int>(std::strtol(args.c_str() + k, nullptr, 0));
              break;
            }
          }
        }
        st.auxVal = addr & 0xFF;
        ir.push_back(st);
        continue;
      }
    }

    // SPI ("SPI.transfer", "spi.write", "spi_write")
    {
      std::string lowLine = toLower(line);
      if (lowLine.find("spi.") != std::string::npos ||
          lowLine.find("spi_write") != std::string::npos ||
          lowLine.find("hal_spi") != std::string::npos) {
        IrStmt st;
        st.kind = IrStmt::SpiWrite;
        st.text = line;
        int val = 0xAA;
        size_t lp = line.find('(');
        if (lp != std::string::npos) {
          std::string args = line.substr(lp + 1);
          for (size_t k = 0; k < args.size(); ++k) {
            if (std::isdigit(static_cast<unsigned char>(args[k]))) {
              val = static_cast<int>(std::strtol(args.c_str() + k, nullptr, 0));
              break;
            }
          }
        }
        st.auxVal = val & 0xFF;
        ir.push_back(st);
        continue;
      }
    }

    // DAC write
    if (line.rfind("writeDAC(", 0) == 0) {
      IrStmt st;
      st.kind = IrStmt::DacWrite;
      st.rhs = stripParensAndQuotes(line);
      if (st.rhs.empty())
        st.rhs = "2048";
      ir.push_back(st);
      continue;
    }

    // Pin object construction / variable binding across languages:
    // - MicroPython: pin = Pin(7, Pin.OUT) / led = machine.Pin("GPIO7", Pin.OUT, value=1)
    // - Rust: let mut led = pins.gpio7.into_push_pull_output()
    //         let led = Output::new(p.PA5, Level::Low)
    //         let led = PinDriver::output(peripherals.pins.gpio7)
    {
      std::string lowLine = toLower(line);
      size_t eqPos = line.find('=');
      if (eqPos != std::string::npos &&
          (eqPos == 0 || (line[eqPos - 1] != '!' && line[eqPos - 1] != '=' &&
                          line[eqPos - 1] != '<' && line[eqPos - 1] != '>'))) {
        if (eqPos + 1 < line.size() && line[eqPos + 1] != '=') {
          std::string lhsRaw = trim(line.substr(0, eqPos));
          // Strip Rust/C declarations on LHS
          static const char *declPrefixes[] = {"let mut ", "let ", "const int ",
                                               "const uint8_t ", "uint8_t ",
                                               "int ", "const "};
          for (const char *dp : declPrefixes) {
            size_t len = std::strlen(dp);
            if (lhsRaw.rfind(dp, 0) == 0) {
              lhsRaw = trim(lhsRaw.substr(len));
              break;
            }
          }
          size_t colonPos = lhsRaw.find(':');
          if (colonPos != std::string::npos)
            lhsRaw = trim(lhsRaw.substr(0, colonPos));
          std::string rhsRaw = trim(line.substr(eqPos + 1));
          std::string lowRhs = toLower(rhsRaw);

          // MicroPython: Pin(7, Pin.OUT [, value=1]) (not chained with .value(...))
          size_t pinCtor = lowRhs.find("pin(");
          if (pinCtor != std::string::npos &&
              lowRhs.find(".value(") == std::string::npos &&
              lowRhs.find(".on(") == std::string::npos &&
              lowRhs.find(".off(") == std::string::npos &&
              lowRhs.find(".high(") == std::string::npos &&
              lowRhs.find(".low(") == std::string::npos &&
              lowRhs.find(".toggle(") == std::string::npos) {
            auto args =
                splitTopLevelArgs(extractCallArgs(rhsRaw, pinCtor + 3));
            int pinIdx = -1;
            if (!args.empty() &&
                resolvePinArg(args[0], dsPtr, pinVars, intVars, pinIdx)) {
              pinVars[lhsRaw] = pinIdx;
              pinVars[toLower(lhsRaw)] = pinIdx;
              for (const auto &a : args) {
                std::string la = toLower(a);
                if (la.rfind("value=", 0) == 0 || la.rfind("value =", 0) == 0) {
                  size_t veq = a.find('=');
                  int lvl = parseGpioLevel(a.substr(veq + 1));
                  pinState[pinIdx] = lvl;
                  IrStmt st;
                  st.kind = IrStmt::GpioWrite;
                  st.text = line;
                  st.pinIndex = pinIdx;
                  st.rhs = lvl ? "1" : "0";
                  ir.push_back(st);
                }
              }
              continue;
            }
          }

          // Rust Output::new / PinDriver::output / pins.gpioX.into_...
          if (lowRhs.find("into_push_pull_output") != std::string::npos ||
              lowRhs.find("into_open_drain_output") != std::string::npos ||
              lowRhs.find("into_output") != std::string::npos ||
              lowRhs.find("output::new(") != std::string::npos ||
              lowRhs.find("pindriver::output(") != std::string::npos) {
            std::string pinTok = rhsRaw;
            int initLvl = -1;
            size_t lp = rhsRaw.find('(');
            if (lp != std::string::npos &&
                (lowRhs.find("output::new(") != std::string::npos ||
                 lowRhs.find("pindriver::output(") != std::string::npos)) {
              auto args = splitTopLevelArgs(extractCallArgs(rhsRaw, lp));
              if (!args.empty())
                pinTok = args[0];
              if (args.size() >= 2)
                initLvl = parseGpioLevel(args[1]);
            }
            int pinIdx = -1;
            if (resolvePinArg(pinTok, dsPtr, pinVars, intVars, pinIdx)) {
              pinVars[lhsRaw] = pinIdx;
              pinVars[toLower(lhsRaw)] = pinIdx;
              if (initLvl >= 0) {
                pinState[pinIdx] = initLvl;
                IrStmt st;
                st.kind = IrStmt::GpioWrite;
                st.text = line;
                st.pinIndex = pinIdx;
                st.rhs = initLvl ? "1" : "0";
                ir.push_back(st);
              }
              continue;
            }
          }
        }
      }
    }

    // GPIO in standard language syntax:
    // - C / Arduino / ESP-IDF / Pico / STM32:
    //     digitalWrite(pin, HIGH/LOW), digitalToggle(pin),
    //     gpio_write(pin, 1/0), gpio_set_level(GPIO_NUM_7, 1),
    //     gpio_put(7, 1), HAL_GPIO_WritePin(GPIOA, GPIO_PIN_5, GPIO_PIN_SET)
    // - MicroPython:
    //     Pin(7, Pin.OUT).value(1/0), pin.value(1/0),
    //     pin.on(), pin.high(), pin.off(), pin.low(), pin.toggle()
    // - Rust:
    //     gpio_write(pin, 1/0), led.set_high(), led.set_low(), led.toggle(),
    //     set_high(pin), set_low(pin)
    // - Spin2:
    //     pinh(pin), pinl(pin), pint(pin), pinw(pin, 1/0)
    {
      std::string lowLine = toLower(line);
      bool isValMethod = (lowLine.find(".value(") != std::string::npos);
      bool isOnMethod = (lowLine.find(".on(") != std::string::npos ||
                         lowLine.find(".high(") != std::string::npos);
      bool isOffMethod = (lowLine.find(".off(") != std::string::npos ||
                          lowLine.find(".low(") != std::string::npos);
      bool isToggleMethod = (lowLine.find(".toggle(") != std::string::npos ||
                             lowLine.find("digitaltoggle(") != std::string::npos ||
                             lowLine.find("pint(") != std::string::npos);
      bool isSetHighFn = (lowLine.find("set_high(") != std::string::npos ||
                          lowLine.find("pinh(") != std::string::npos);
      bool isSetLowFn = (lowLine.find("set_low(") != std::string::npos ||
                         lowLine.find("pinl(") != std::string::npos);
      bool isHalWrite = (lowLine.find("hal_gpio_writepin(") != std::string::npos);
      bool isTwoArgWrite =
          (lowLine.find("digitalwrite(") != std::string::npos ||
           lowLine.find("gpio_write(") != std::string::npos ||
           lowLine.find("gpio_set_level(") != std::string::npos ||
           lowLine.find("gpio_put(") != std::string::npos ||
           lowLine.find("pinw(") != std::string::npos || isHalWrite);

      if (isValMethod || isOnMethod || isOffMethod || isToggleMethod ||
          isSetHighFn || isSetLowFn || isTwoArgWrite) {
        int pinIdx = 0;
        int lvl = 1;
        bool resolved = false;

        if (isValMethod || isOnMethod || isOffMethod ||
            (lowLine.find(".toggle(") != std::string::npos) ||
            (lowLine.find(".set_high(") != std::string::npos) ||
            (lowLine.find(".set_low(") != std::string::npos)) {
          const char *mTok = isValMethod   ? ".value("
                             : lowLine.find(".on(") != std::string::npos
                                 ? ".on("
                             : lowLine.find(".high(") != std::string::npos
                                 ? ".high("
                             : lowLine.find(".off(") != std::string::npos
                                 ? ".off("
                             : lowLine.find(".low(") != std::string::npos
                                 ? ".low("
                             : lowLine.find(".toggle(") != std::string::npos
                                 ? ".toggle("
                             : lowLine.find(".set_high(") != std::string::npos
                                 ? ".set_high("
                                 : ".set_low(";
          size_t dotPos = lowLine.find(mTok);
          std::string target = trim(line.substr(0, dotPos));
          resolved = resolvePinArg(target, dsPtr, pinVars, intVars, pinIdx);
          if (!resolved) {
            std::string id = extractIdentifierBeforeDot(line, dotPos);
            resolved = resolvePinArg(id, dsPtr, pinVars, intVars, pinIdx);
          }

          if (isValMethod) {
            size_t lp = line.find('(', dotPos);
            auto args = splitTopLevelArgs(extractCallArgs(line, lp));
            lvl = args.empty() ? 1 : parseGpioLevel(args[0]);
          } else if (isOffMethod ||
                     lowLine.find(".set_low(") != std::string::npos) {
            lvl = 0;
          } else if (isOnMethod ||
                     lowLine.find(".set_high(") != std::string::npos) {
            lvl = 1;
          } else if (isToggleMethod) {
            int prev = pinState.count(pinIdx) ? pinState[pinIdx] : 0;
            lvl = prev ? 0 : 1;
          }
        } else if (isTwoArgWrite) {
          size_t lp = line.find('(');
          auto args = splitTopLevelArgs(extractCallArgs(line, lp));
          if (isHalWrite && args.size() >= 3) {
            resolved = resolvePinArg(args[1], dsPtr, pinVars, intVars, pinIdx);
            lvl = parseGpioLevel(args[2]);
          } else if (args.size() >= 2) {
            resolved = resolvePinArg(args[0], dsPtr, pinVars, intVars, pinIdx);
            lvl = parseGpioLevel(args[1]);
          } else if (args.size() == 1) {
            resolved = resolvePinArg(args[0], dsPtr, pinVars, intVars, pinIdx);
          }
        } else if (isSetHighFn || isSetLowFn || isToggleMethod) {
          size_t lp = line.find('(');
          auto args = splitTopLevelArgs(extractCallArgs(line, lp));
          if (!args.empty())
            resolved = resolvePinArg(args[0], dsPtr, pinVars, intVars, pinIdx);
          if (isSetLowFn)
            lvl = 0;
          else if (isSetHighFn)
            lvl = 1;
          else if (isToggleMethod) {
            int prev = pinState.count(pinIdx) ? pinState[pinIdx] : 0;
            lvl = prev ? 0 : 1;
          }
        }

        if (resolved) {
          pinIdx = std::clamp(pinIdx, 0, 63);
          pinState[pinIdx] = lvl;
          IrStmt st;
          st.kind = IrStmt::GpioWrite;
          st.text = line;
          st.pinIndex = pinIdx;
          st.rhs = lvl ? "1" : "0";
          ir.push_back(st);
          continue;
        }
      }
    }

    if (line.rfind("pinMode(", 0) == 0 ||
        line.rfind("gpio_set_direction(", 0) == 0 ||
        line.rfind("gpio_init(", 0) == 0 ||
        line.rfind("gpio_set_dir(", 0) == 0 ||
        line.rfind("Serial.begin(", 0) == 0)
      continue;

    if (line.rfind("return", 0) == 0) {
      IrStmt st;
      st.kind = IrStmt::Return;
      st.lhs = trim(line.substr(6));
      ir.push_back(st);
      continue;
    }

    static const char *prefixes[] = {"static volatile uint32_t ",
                                     "volatile uint32_t ",
                                     "const uint32_t ",
                                     "const int ",
                                     "unsigned int ",
                                     "let mut ",
                                     "let ",
                                     "const ",
                                     "uint32_t ",
                                     "uint16_t ",
                                     "uint8_t ",
                                     "int32_t ",
                                     "int ",
                                     "i32 ",
                                     "u32 "};
    for (const char *p : prefixes) {
      size_t len = std::strlen(p);
      if (line.rfind(p, 0) == 0) {
        line = trim(line.substr(len));
        break;
      }
    }

    // Handle x += 1 / x++ / x--
    if (line.size() > 2 && line.substr(line.size() - 2) == "++") {
      std::string v = trim(line.substr(0, line.size() - 2));
      IrStmt st;
      st.kind = IrStmt::AssignBinOp;
      st.dst = v;
      st.lhs = v;
      st.op = "+";
      st.rhs = "1";
      ir.push_back(st);
      continue;
    }
    if (line.size() > 2 && line.substr(line.size() - 2) == "--") {
      std::string v = trim(line.substr(0, line.size() - 2));
      IrStmt st;
      st.kind = IrStmt::AssignBinOp;
      st.dst = v;
      st.lhs = v;
      st.op = "-";
      st.rhs = "1";
      ir.push_back(st);
      continue;
    }

    size_t eq = line.find('=');
    if (eq != std::string::npos &&
        (eq == 0 || (line[eq - 1] != '!' && line[eq - 1] != '=' &&
                     line[eq - 1] != '<' && line[eq - 1] != '>'))) {
      if (eq + 1 < line.size() && line[eq + 1] == '=')
        continue;
      std::string dst = trim(line.substr(0, eq));
      size_t colon = dst.find(':');
      if (colon != std::string::npos)
        dst = trim(dst.substr(0, colon));
      std::string rhs = trim(line.substr(eq + 1));

      uint32_t sOff = 0;
      std::string sName;
      if (matchSensorCall(rhs, sOff, sName)) {
        IrStmt st;
        st.kind = IrStmt::AssignSensor;
        st.dst = dst;
        st.sensorOffset = sOff;
        st.text = sName;
        ir.push_back(st);
        continue;
      }

      size_t opPos = std::string::npos;
      char opChar = 0;
      for (char c : {'+', '-', '*', '&', '|', '^'}) {
        size_t p = rhs.find(c, 1);
        if (p != std::string::npos) {
          opPos = p;
          opChar = c;
          break;
        }
      }
      if (opPos != std::string::npos) {
        IrStmt st;
        st.kind = IrStmt::AssignBinOp;
        st.dst = dst;
        st.lhs = trim(rhs.substr(0, opPos));
        st.op = std::string(1, opChar);
        st.rhs = trim(rhs.substr(opPos + 1));
        ir.push_back(st);
      } else if (isNumber(rhs)) {
        int val = static_cast<int>(std::strtol(rhs.c_str(), nullptr, 0));
        if (val >= 0 && val <= 63) {
          intVars[dst] = val;
          intVars[toLower(dst)] = val;
        }
        IrStmt st;
        st.kind = IrStmt::AssignConst;
        st.dst = dst;
        st.rhs = rhs;
        ir.push_back(st);
      } else if (!dst.empty() && !rhs.empty()) {
        int p = -1;
        if (resolvePinArg(rhs, dsPtr, pinVars, intVars, p)) {
          intVars[dst] = p;
          intVars[toLower(dst)] = p;
        }
        IrStmt st;
        st.kind = IrStmt::AssignVar;
        st.dst = dst;
        st.rhs = rhs;
        ir.push_back(st);
      }
    }
  }

  while (!pyIndents.empty()) {
    pyIndents.pop_back();
    IrStmt endSt;
    endSt.kind = IrStmt::WhileEnd;
    ir.push_back(endSt);
  }

  if (ir.empty()) {
    notes.push_back("No direct arithmetic/GPIO statements extracted; generated "
                    "runnable stub.");
  }
  return ir;
}

std::string emitArmAsm(const std::vector<IrStmt> &ir, SourceLang from) {
  std::map<std::string, int> regMap;
  int nextReg = 0;
  auto regFor = [&](const std::string &name) -> std::string {
    auto it = regMap.find(name);
    if (it != regMap.end())
      return "R" + std::to_string(it->second);
    int r = nextReg;
    if (nextReg < 9)
      nextReg++;
    regMap[name] = r;
    return "R" + std::to_string(r);
  };

  std::ostringstream ss;
  ss << "; BopCore Transpiler (" << LangHandler::langName(from)
     << " -> ARMv4T ASM)\r\n"
     << "        AREA    BOPCORE_TX, CODE, READONLY\r\n"
     << "        ENTRY\r\n\r\n";

  int loopId = 0;
  std::vector<int> loopStack;
  for (const auto &st : ir) {
    if (st.kind == IrStmt::WhileBegin) {
      int id = ++loopId;
      loopStack.push_back(id);
      ss << "        MOV     R10, #4             ; bounded demo loop\r\n"
         << "LOOP_" << id << "\r\n";
    } else if (st.kind == IrStmt::WhileEnd) {
      if (!loopStack.empty()) {
        int id = loopStack.back();
        loopStack.pop_back();
        ss << "        SUBS    R10, R10, #1\r\n"
           << "        BGT     LOOP_" << id << "\r\n";
      }
    } else if (st.kind == IrStmt::AssignConst) {
      ss << "        LDR     " << regFor(st.dst) << ", =" << st.rhs << "    ; "
         << st.dst << " = " << st.rhs << "\r\n";
    } else if (st.kind == IrStmt::AssignVar) {
      ss << "        MOV     " << regFor(st.dst) << ", " << regFor(st.rhs)
         << "    ; " << st.dst << " = " << st.rhs << "\r\n";
    } else if (st.kind == IrStmt::AssignSensor) {
      std::string rd = regFor(st.dst);
      ss << "        LDR     R12, =0xE01000" << std::hex;
      ss.width(2);
      ss.fill('0');
      ss << st.sensorOffset << std::dec << "  ; Bridge: " << st.text << "\r\n"
         << "        LDR     " << rd << ", [R12]         ; " << st.dst << " = "
         << st.text << "\r\n";
    } else if (st.kind == IrStmt::AssignBinOp) {
      std::string rd = regFor(st.dst);
      std::string rl = regFor(st.lhs);
      std::string opIns = (st.op == "+")   ? "ADD"
                          : (st.op == "-") ? "SUB"
                          : (st.op == "*") ? "MUL"
                          : (st.op == "&") ? "AND"
                          : (st.op == "|") ? "ORR"
                                           : "EOR";
      if (isNumber(st.rhs) && st.op != "*") {
        ss << "        " << opIns << "     " << rd << ", " << rl << ", #"
           << st.rhs << "\r\n";
      } else {
        std::string rr = isNumber(st.rhs) ? "R11" : regFor(st.rhs);
        if (isNumber(st.rhs))
          ss << "        LDR     R11, =" << st.rhs << "\r\n";
        ss << "        " << opIns << "     " << rd << ", " << rl << ", " << rr
           << "\r\n";
      }
    } else if (st.kind == IrStmt::GpioWrite) {
      uint32_t mask = 1u << (st.pinIndex & 31);
      ss << "        LDR     R11, =" << mask << "         ; pin " << st.pinIndex
         << " mask\r\n"
         << "        LDR     R12, =0xE0028008    ; IODIR0\r\n"
         << "        LDR     R10, [R12]\r\n"
         << "        ORR     R10, R10, R11\r\n"
         << "        STR     R10, [R12]\r\n"
         << "        LDR     R12, ="
         << (st.rhs == "1" ? "0xE0028004    ; IOSET0"
                           : "0xE002800C    ; IOCLR0")
         << "\r\n"
         << "        STR     R11, [R12]\r\n";
    } else if (st.kind == IrStmt::PwmWrite) {
      ss << "        LDR     R11, =" << st.auxVal << "       ; PWM duty on GPIO" << st.pinIndex << "\r\n"
         << "        LDR     R12, =0xE0014000    ; PWM0 MR0\r\n"
         << "        STR     R11, [R12]\r\n";
    } else if (st.kind == IrStmt::I2cWrite) {
      ss << "        LDR     R11, =" << st.auxVal << "       ; I2C data/addr\r\n"
         << "        LDR     R12, =0xE001C008    ; I2C0 DAT\r\n"
         << "        STR     R11, [R12]\r\n";
    } else if (st.kind == IrStmt::SpiWrite) {
      ss << "        LDR     R11, =" << st.auxVal << "       ; SPI byte\r\n"
         << "        LDR     R12, =0xE0020008    ; SPI0 DR\r\n"
         << "        STR     R11, [R12]\r\n";
    } else if (st.kind == IrStmt::DacWrite) {
      ss << "        LDR     R12, =0xE0100030    ; Bridge DAC_OUT\r\n";
      if (isNumber(st.rhs)) {
        ss << "        LDR     R11, =" << st.rhs << "\r\n"
           << "        STR     R11, [R12]\r\n";
      } else {
        ss << "        STR     " << regFor(st.rhs) << ", [R12]\r\n";
      }
    } else if (st.kind == IrStmt::Print) {
      ss << "        LDR     R12, =0xE000C000    ; UART0 THR\r\n";
      for (char c : st.text) {
        ss << "        MOV     R11, #"
           << static_cast<int>(static_cast<unsigned char>(c)) << "\r\n"
           << "        STR     R11, [R12]\r\n";
      }
      ss << "        MOV     R11, #10\r\n        STR     R11, [R12]\r\n";
    } else if (st.kind == IrStmt::Return && !st.lhs.empty()) {
      if (isNumber(st.lhs))
        ss << "        LDR     R0, =" << st.lhs << "\r\n";
      else
        ss << "        MOV     R0, " << regFor(st.lhs) << "\r\n";
    }
  }
  if (ir.empty())
    ss << "START   MOV     R0, #0\r\n";
  ss << "        SWI     0x11                ; Halt\r\n"
     << "        END\r\n";
  return ss.str();
}

std::string emitMcs51Asm(const std::vector<IrStmt> &ir, SourceLang from) {
  std::map<std::string, int> regMap;
  int nextReg = 0;
  auto regFor = [&](const std::string &name) -> std::string {
    auto it = regMap.find(name);
    if (it != regMap.end())
      return "R" + std::to_string(it->second);
    int r = nextReg;
    if (nextReg < 7)
      nextReg++;
    regMap[name] = r;
    return "R" + std::to_string(r);
  };

  std::ostringstream ss;
  uint8_t portMask[4] = {0, 0, 0, 0};
  ss << "; BopCore Transpiler (" << LangHandler::langName(from)
     << " -> Intel 8051 ASM)\r\n"
     << "        ORG     0000H\r\n";
  for (const auto &st : ir) {
    if (st.kind == IrStmt::AssignConst) {
      ss << "        MOV     " << regFor(st.dst) << ", #" << st.rhs << "    ; "
         << st.dst << " = " << st.rhs << "\r\n";
    } else if (st.kind == IrStmt::AssignVar) {
      ss << "        MOV     A, " << regFor(st.rhs) << "\r\n"
         << "        MOV     " << regFor(st.dst) << ", A\r\n";
    } else if (st.kind == IrStmt::AssignBinOp) {
      ss << "        MOV     A, " << regFor(st.lhs) << "\r\n";
      std::string op = (st.op == "-")   ? "SUBB"
                       : (st.op == "&") ? "ANL"
                       : (st.op == "|") ? "ORL"
                       : (st.op == "^") ? "XRL"
                                        : "ADD";
      if (isNumber(st.rhs))
        ss << "        " << op << "     A, #" << st.rhs << "\r\n";
      else
        ss << "        " << op << "     A, " << regFor(st.rhs) << "\r\n";
      ss << "        MOV     " << regFor(st.dst) << ", A\r\n";
    } else if (st.kind == IrStmt::GpioWrite) {
      int port = (st.pinIndex / 8) & 3;
      int bit = st.pinIndex & 7;
      const char *pnames[] = {"P0", "P1", "P2", "P3"};
      if (st.rhs == "1")
        portMask[port] |= static_cast<uint8_t>(1u << bit);
      else
        portMask[port] &= static_cast<uint8_t>(~(1u << bit));
      ss << "        MOV     " << pnames[port] << ", #"
         << static_cast<int>(portMask[port]) << "    ; GPIO" << st.pinIndex
         << "\r\n";
    } else if (st.kind == IrStmt::PwmWrite) {
      ss << "        MOV     TH0, #" << (st.auxVal & 0xFF) << "    ; PWM GPIO" << st.pinIndex << "\r\n";
    } else if (st.kind == IrStmt::I2cWrite) {
      ss << "        MOV     SBUF, #" << (st.auxVal & 0xFF) << "    ; I2C TX\r\n";
    } else if (st.kind == IrStmt::SpiWrite) {
      ss << "        MOV     A, #" << (st.auxVal & 0xFF) << "    ; SPI TX\r\n"
         << "        MOV     P1, A\r\n";
    } else if (st.kind == IrStmt::Print) {
      for (char c : st.text) {
        ss << "        MOV     SBUF, #"
           << static_cast<int>(static_cast<unsigned char>(c)) << "\r\n";
      }
      ss << "        MOV     SBUF, #10\r\n";
    }
  }
  ss << "HALT:   SJMP    HALT\r\n        END\r\n";
  return ss.str();
}

std::string emitAvrAsm(const std::vector<IrStmt> &ir, SourceLang from) {
  std::map<std::string, int> regMap;
  int nextReg = 16;
  auto regFor = [&](const std::string &name) -> std::string {
    auto it = regMap.find(name);
    if (it != regMap.end())
      return "R" + std::to_string(it->second);
    int r = nextReg;
    if (nextReg < 28)
      nextReg++;
    regMap[name] = r;
    return "R" + std::to_string(r);
  };

  std::ostringstream ss;
  uint8_t avrPortMask[3] = {0, 0, 0}; // PORTD, PORTB, PORTC
  uint8_t avrDdrMask[3] = {0, 0, 0};  // DDRD, DDRB, DDRC
  ss << "; BopCore Transpiler (" << LangHandler::langName(from)
     << " -> AVR8 ASM)\r\n"
     << "        .ORG    0x0000\r\n";
  for (const auto &st : ir) {
    if (st.kind == IrStmt::AssignConst) {
      ss << "        LDI     " << regFor(st.dst) << ", " << st.rhs << "    ; "
         << st.dst << " = " << st.rhs << "\r\n";
    } else if (st.kind == IrStmt::AssignVar) {
      ss << "        MOV     " << regFor(st.dst) << ", " << regFor(st.rhs)
         << "\r\n";
    } else if (st.kind == IrStmt::AssignBinOp) {
      std::string rd = regFor(st.dst);
      std::string rl = regFor(st.lhs);
      if (rd != rl)
        ss << "        MOV     " << rd << ", " << rl << "\r\n";
      if (isNumber(st.rhs)) {
        ss << "        LDI     R29, " << st.rhs << "\r\n";
        std::string op = (st.op == "-")   ? "SUB"
                         : (st.op == "&") ? "AND"
                         : (st.op == "|") ? "OR"
                         : (st.op == "^") ? "EOR"
                                          : "ADD";
        ss << "        " << op << "     " << rd << ", R29\r\n";
      } else {
        std::string op = (st.op == "-")   ? "SUB"
                         : (st.op == "&") ? "AND"
                         : (st.op == "|") ? "OR"
                         : (st.op == "^") ? "EOR"
                                          : "ADD";
        ss << "        " << op << "     " << rd << ", " << regFor(st.rhs)
           << "\r\n";
      }
    } else if (st.kind == IrStmt::GpioWrite) {
      int grp = (st.pinIndex < 8) ? 0 : (st.pinIndex < 14) ? 1 : 2;
      int ioPort = (grp == 0) ? 0x0B : (grp == 1) ? 0x05 : 0x08;
      int ddrPort = (grp == 0) ? 0x0A : (grp == 1) ? 0x04 : 0x07;
      int bit = (grp == 0)   ? st.pinIndex
                : (grp == 1) ? (st.pinIndex - 8)
                             : (st.pinIndex - 14);
      uint8_t bitMask = static_cast<uint8_t>(1u << (bit & 7));
      avrDdrMask[grp] |= bitMask;
      if (st.rhs == "1")
        avrPortMask[grp] |= bitMask;
      else
        avrPortMask[grp] &= static_cast<uint8_t>(~bitMask);
      ss << "        LDI     R29, " << static_cast<int>(avrDdrMask[grp])
         << "\r\n"
         << "        OUT     " << ddrPort << ", R29     ; AVR DDR for GPIO"
         << st.pinIndex << "\r\n"
         << "        LDI     R29, " << static_cast<int>(avrPortMask[grp])
         << "\r\n"
         << "        OUT     " << ioPort << ", R29     ; AVR GPIO"
         << st.pinIndex << "\r\n";
    } else if (st.kind == IrStmt::PwmWrite) {
      ss << "        LDI     R29, " << (st.auxVal & 0xFF) << "\r\n"
         << "        OUT     0x27, R29     ; OCR0A PWM GPIO" << st.pinIndex << "\r\n";
    } else if (st.kind == IrStmt::I2cWrite) {
      ss << "        LDI     R29, " << (st.auxVal & 0xFF) << "\r\n"
         << "        STS     0x00BB, R29   ; TWDR I2C TX\r\n";
    } else if (st.kind == IrStmt::SpiWrite) {
      ss << "        LDI     R29, " << (st.auxVal & 0xFF) << "\r\n"
         << "        OUT     0x2E, R29     ; SPDR SPI TX\r\n";
    } else if (st.kind == IrStmt::Print) {
      for (char c : st.text) {
        ss << "        LDI     R29, "
           << static_cast<int>(static_cast<unsigned char>(c)) << "\r\n"
           << "        STS     0x00C6, R29   ; UDR0\r\n";
      }
      ss << "        LDI     R29, 10\r\n        STS     0x00C6, R29\r\n";
    }
  }
  ss << "        BREAK\r\n";
  return ss.str();
}

std::string emitZ80Asm(const std::vector<IrStmt> &ir, SourceLang from) {
  std::map<std::string, std::string> regMap;
  const char *regs[] = {"B", "C", "D", "E", "H", "L"};
  int nextReg = 0;
  auto regFor = [&](const std::string &name) -> std::string {
    auto it = regMap.find(name);
    if (it != regMap.end())
      return it->second;
    std::string r = regs[nextReg < 6 ? nextReg++ : 5];
    regMap[name] = r;
    return r;
  };

  std::ostringstream ss;
  ss << "; BopCore Transpiler (" << LangHandler::langName(from)
     << " -> Zilog Z80 ASM)\r\n"
     << "        ORG     0000H\r\n";
  for (const auto &st : ir) {
    if (st.kind == IrStmt::AssignConst) {
      ss << "        LD      " << regFor(st.dst) << ", " << st.rhs << "\r\n";
    } else if (st.kind == IrStmt::AssignVar) {
      ss << "        LD      " << regFor(st.dst) << ", " << regFor(st.rhs)
         << "\r\n";
    } else if (st.kind == IrStmt::AssignBinOp) {
      ss << "        LD      A, " << regFor(st.lhs) << "\r\n";
      std::string op = (st.op == "-")   ? "SUB"
                       : (st.op == "&") ? "AND"
                       : (st.op == "|") ? "OR"
                       : (st.op == "^") ? "XOR"
                                        : "ADD A,";
      if (isNumber(st.rhs))
        ss << "        " << op << " " << st.rhs << "\r\n";
      else
        ss << "        " << op << " " << regFor(st.rhs) << "\r\n";
      ss << "        LD      " << regFor(st.dst) << ", A\r\n";
    } else if (st.kind == IrStmt::GpioWrite) {
      ss << "        LD      A, " << st.rhs
         << "\r\n        OUT     (01H), A\r\n";
    } else if (st.kind == IrStmt::PwmWrite) {
      ss << "        LD      A, " << (st.auxVal & 0xFF)
         << "\r\n        OUT     (02H), A    ; PWM GPIO" << st.pinIndex << "\r\n";
    } else if (st.kind == IrStmt::I2cWrite) {
      ss << "        LD      A, " << (st.auxVal & 0xFF)
         << "\r\n        OUT     (03H), A    ; I2C TX\r\n";
    } else if (st.kind == IrStmt::SpiWrite) {
      ss << "        LD      A, " << (st.auxVal & 0xFF)
         << "\r\n        OUT     (04H), A    ; SPI TX\r\n";
    } else if (st.kind == IrStmt::Print) {
      for (char c : st.text) {
        ss << "        LD      A, "
           << static_cast<int>(static_cast<unsigned char>(c))
           << "\r\n        OUT     (00H), A\r\n";
      }
      ss << "        LD      A, 10\r\n        OUT     (00H), A\r\n";
    }
  }
  ss << "        HALT\r\n";
  return ss.str();
}

std::string emitRiscVAsm(const std::vector<IrStmt> &ir, SourceLang from) {
  std::map<std::string, int> regMap;
  int nextReg = 10; // a0..a7, t0..t6
  auto regFor = [&](const std::string &name) -> std::string {
    auto it = regMap.find(name);
    if (it != regMap.end())
      return "x" + std::to_string(it->second);
    int r = nextReg;
    if (nextReg < 28)
      nextReg++;
    regMap[name] = r;
    return "x" + std::to_string(r);
  };

  std::ostringstream ss;
  uint32_t rvOutMask = 0;
  uint32_t rvDirMask = 0;
  ss << "; BopCore Transpiler (" << LangHandler::langName(from)
     << " -> RISC-V RV32IMAC ASM)\r\n"
     << "        .text\r\n";
  for (const auto &st : ir) {
    if (st.kind == IrStmt::AssignConst) {
      ss << "        LI      " << regFor(st.dst) << ", " << st.rhs << "    ; "
         << st.dst << " = " << st.rhs << "\r\n";
    } else if (st.kind == IrStmt::AssignVar) {
      ss << "        MV      " << regFor(st.dst) << ", " << regFor(st.rhs)
         << "\r\n";
    } else if (st.kind == IrStmt::AssignSensor) {
      ss << "        LI      x29, 0xE01000" << std::hex;
      ss.width(2);
      ss.fill('0');
      ss << st.sensorOffset << std::dec << "\r\n"
         << "        LW      " << regFor(st.dst) << ", 0(x29)\r\n";
    } else if (st.kind == IrStmt::AssignBinOp) {
      std::string rd = regFor(st.dst), rl = regFor(st.lhs);
      std::string op = (st.op == "-")   ? "SUB"
                       : (st.op == "*") ? "MUL"
                       : (st.op == "&") ? "AND"
                       : (st.op == "|") ? "OR"
                       : (st.op == "^") ? "XOR"
                                        : "ADD";
      if (isNumber(st.rhs)) {
        ss << "        LI      x28, " << st.rhs << "\r\n"
           << "        " << op << "     " << rd << ", " << rl << ", x28\r\n";
      } else {
        ss << "        " << op << "     " << rd << ", " << rl << ", "
           << regFor(st.rhs) << "\r\n";
      }
    } else if (st.kind == IrStmt::GpioWrite) {
      uint32_t bit = 1u << (st.pinIndex & 31);
      rvDirMask |= bit;
      if (st.rhs == "1")
        rvOutMask |= bit;
      else
        rvOutMask &= ~bit;
      ss << "        LI      x29, 0xE0028008\r\n        LI      x28, " << rvDirMask
         << "\r\n        SW      x28, 0(x29)    ; DIR\r\n"
         << "        LI      x29, 0xE0028000\r\n        LI      x28, " << rvOutMask
         << "\r\n        SW      x28, 0(x29)    ; GPIO" << st.pinIndex << "\r\n";
    } else if (st.kind == IrStmt::PwmWrite) {
      ss << "        LI      x29, 0xE0014000\r\n        LI      x28, " << st.auxVal
         << "\r\n        SW      x28, 0(x29)    ; PWM GPIO" << st.pinIndex << "\r\n";
    } else if (st.kind == IrStmt::I2cWrite) {
      ss << "        LI      x29, 0xE001C008\r\n        LI      x28, " << st.auxVal
         << "\r\n        SW      x28, 0(x29)    ; I2C TX\r\n";
    } else if (st.kind == IrStmt::SpiWrite) {
      ss << "        LI      x29, 0xE0020008\r\n        LI      x28, " << st.auxVal
         << "\r\n        SW      x28, 0(x29)    ; SPI TX\r\n";
    } else if (st.kind == IrStmt::Print) {
      ss << "        LI      x29, 0xE000C000\r\n";
      for (char c : st.text) {
        ss << "        LI      x28, "
           << static_cast<int>(static_cast<unsigned char>(c))
           << "\r\n        SW      x28, 0(x29)\r\n";
      }
      ss << "        LI      x28, 10\r\n        SW      x28, 0(x29)\r\n";
    }
  }
  ss << "        EBREAK\r\n";
  return ss.str();
}

std::string emitUniversalAsm(const std::vector<IrStmt> &ir, SourceLang from) {
  std::map<std::string, int> regMap;
  int nextReg = 0;
  auto regFor = [&](const std::string &name) -> std::string {
    auto it = regMap.find(name);
    if (it != regMap.end())
      return "R" + std::to_string(it->second);
    int r = nextReg;
    if (nextReg < 11)
      nextReg++;
    regMap[name] = r;
    return "R" + std::to_string(r);
  };

  std::ostringstream ss;
  uint32_t univPortMask = 0;
  ss << "; BopCore Universal Transpiler (" << LangHandler::langName(from)
     << " -> Target ASM)\r\n";
  for (const auto &st : ir) {
    if (st.kind == IrStmt::AssignConst) {
      ss << "        MOV     " << regFor(st.dst) << ", #" << st.rhs << "\r\n";
    } else if (st.kind == IrStmt::AssignVar) {
      ss << "        MOV     " << regFor(st.dst) << ", " << regFor(st.rhs)
         << "\r\n";
    } else if (st.kind == IrStmt::AssignSensor) {
      ss << "        SENS    " << regFor(st.dst) << ", #" << st.sensorOffset
         << "    ; " << st.text << "\r\n";
    } else if (st.kind == IrStmt::AssignBinOp) {
      std::string op = (st.op == "+")   ? "ADD"
                       : (st.op == "-") ? "SUB"
                       : (st.op == "*") ? "MUL"
                       : (st.op == "&") ? "AND"
                       : (st.op == "|") ? "OR"
                                        : "XOR";
      if (isNumber(st.rhs))
        ss << "        " << op << "     " << regFor(st.dst) << ", "
           << regFor(st.lhs) << ", #" << st.rhs << "\r\n";
      else
        ss << "        " << op << "     " << regFor(st.dst) << ", "
           << regFor(st.lhs) << ", " << regFor(st.rhs) << "\r\n";
    } else if (st.kind == IrStmt::GpioWrite) {
      uint32_t bit = 1u << (st.pinIndex & 31);
      if (st.rhs == "1")
        univPortMask |= bit;
      else
        univPortMask &= ~bit;
      ss << "        OUT     PORT0, #" << univPortMask << "    ; GPIO"
         << st.pinIndex << "\r\n";
    } else if (st.kind == IrStmt::PwmWrite) {
      ss << "        OUT     PWM0, #" << st.auxVal << "    ; PWM GPIO" << st.pinIndex << "\r\n";
    } else if (st.kind == IrStmt::I2cWrite) {
      ss << "        OUT     I2C0, #" << st.auxVal << "    ; I2C TX\r\n";
    } else if (st.kind == IrStmt::SpiWrite) {
      ss << "        OUT     SPI0, #" << st.auxVal << "    ; SPI TX\r\n";
    } else if (st.kind == IrStmt::DacWrite) {
      ss << "        DAC     #" << (isNumber(st.rhs) ? st.rhs : "2048")
         << "\r\n";
    } else if (st.kind == IrStmt::Print) {
      ss << "        PRINT   \"" << st.text << "\"\r\n";
    }
  }
  ss << "        HALT\r\n";
  return ss.str();
}

std::string emitC(const std::vector<IrStmt> &ir, SourceLang from,
                  bool arduino) {
  std::map<std::string, bool> declared;
  std::ostringstream ss;
  ss << "/* Transpiled by BopCore LangHandler (" << LangHandler::langName(from)
     << " -> " << (arduino ? "Arduino .ino" : "Embedded C") << ") */\r\n";
  if (!arduino) {
    ss << "#include <stdint.h>\r\n\r\nint main(void) {\r\n";
  } else {
    ss << "void setup() {\r\n    Serial.begin(115200);\r\n";
  }

  for (const auto &st : ir) {
    if (st.kind == IrStmt::AssignConst || st.kind == IrStmt::AssignVar ||
        st.kind == IrStmt::AssignBinOp) {
      std::string type = declared[st.dst] ? "" : "int32_t ";
      declared[st.dst] = true;
      if (st.kind == IrStmt::AssignBinOp) {
        ss << "    " << type << st.dst << " = " << st.lhs << " " << st.op << " "
           << st.rhs << ";\r\n";
      } else {
        ss << "    " << type << st.dst << " = " << st.rhs << ";\r\n";
      }
    } else if (st.kind == IrStmt::AssignSensor) {
      std::string type = declared[st.dst] ? "" : "int32_t ";
      declared[st.dst] = true;
      ss << "    " << type << st.dst << " = *(volatile uint32_t*)(0xE01000"
         << std::hex;
      ss.width(2);
      ss.fill('0');
      ss << st.sensorOffset << std::dec << "); /* " << st.text << " */\r\n";
    } else if (st.kind == IrStmt::GpioWrite) {
      if (arduino)
        ss << "    digitalWrite(" << st.pinIndex << ", "
           << (st.rhs == "0" ? "LOW" : "HIGH") << ");\r\n";
      else
        ss << "    gpio_write(" << st.pinIndex << ", " << st.rhs << ");\r\n";
    } else if (st.kind == IrStmt::PwmWrite) {
      if (arduino)
        ss << "    analogWrite(" << st.pinIndex << ", " << st.auxVal << ");\r\n";
      else
        ss << "    pwm_set_duty(" << st.pinIndex << ", " << st.auxVal << ");\r\n";
    } else if (st.kind == IrStmt::I2cWrite) {
      if (arduino)
        ss << "    Wire.beginTransmission(" << st.auxVal << ");\r\n";
      else
        ss << "    i2c_write(" << st.auxVal << ");\r\n";
    } else if (st.kind == IrStmt::SpiWrite) {
      if (arduino)
        ss << "    SPI.transfer(" << st.auxVal << ");\r\n";
      else
        ss << "    spi_write(" << st.auxVal << ");\r\n";
    } else if (st.kind == IrStmt::Print) {
      if (arduino)
        ss << "    Serial.println(\"" << st.text << "\");\r\n";
      else
        ss << "    /* print: " << st.text << " */\r\n";
    }
  }

  if (arduino) {
    ss << "}\r\n\r\nvoid loop() {\r\n    delay(500);\r\n}\r\n";
  } else {
    ss << "    return 0;\r\n}\r\n";
  }
  return ss.str();
}

std::string emitPython(const std::vector<IrStmt> &ir, SourceLang from) {
  std::ostringstream ss;
  ss << "# Transpiled by BopCore LangHandler (" << LangHandler::langName(from)
     << " -> MicroPython)\r\n"
     << "from machine import Pin\r\n"
     << "import utime\r\n\r\n";
  for (const auto &st : ir) {
    if (st.kind == IrStmt::AssignBinOp) {
      ss << st.dst << " = " << st.lhs << " " << st.op << " " << st.rhs
         << "\r\n";
    } else if (st.kind == IrStmt::AssignConst || st.kind == IrStmt::AssignVar) {
      ss << st.dst << " = " << st.rhs << "\r\n";
    } else if (st.kind == IrStmt::AssignSensor) {
      ss << st.dst << " = read" << st.text << "()\r\n";
    } else if (st.kind == IrStmt::GpioWrite) {
      ss << "Pin(" << st.pinIndex << ", Pin.OUT).value(" << st.rhs << ")\r\n";
    } else if (st.kind == IrStmt::PwmWrite) {
      ss << "PWM(Pin(" << st.pinIndex << ")).duty_u16(" << st.auxVal << ")\r\n";
    } else if (st.kind == IrStmt::I2cWrite) {
      ss << "i2c.writeto(" << st.auxVal << ", b'\\x00')\r\n";
    } else if (st.kind == IrStmt::SpiWrite) {
      ss << "spi.write(bytes([" << st.auxVal << "]))\r\n";
    } else if (st.kind == IrStmt::Print) {
      ss << "print(\"" << st.text << "\")\r\n";
    }
  }
  if (ir.empty())
    ss << "x = 0\r\n";
  return ss.str();
}

std::string emitRust(const std::vector<IrStmt> &ir, SourceLang from) {
  std::map<std::string, bool> declared;
  std::ostringstream ss;
  ss << "// Transpiled by BopCore LangHandler (" << LangHandler::langName(from)
     << " -> Embedded Rust)\r\n"
     << "fn main() {\r\n";
  for (const auto &st : ir) {
    if (st.kind == IrStmt::AssignBinOp || st.kind == IrStmt::AssignConst ||
        st.kind == IrStmt::AssignVar) {
      std::string kw = declared[st.dst] ? "" : "let mut ";
      declared[st.dst] = true;
      if (st.kind == IrStmt::AssignBinOp) {
        ss << "    " << kw << st.dst << " = " << st.lhs << " " << st.op << " "
           << st.rhs << ";\r\n";
      } else {
        ss << "    " << kw << st.dst << " = " << st.rhs << ";\r\n";
      }
    } else if (st.kind == IrStmt::AssignSensor) {
      std::string kw = declared[st.dst] ? "" : "let mut ";
      declared[st.dst] = true;
      ss << "    " << kw << st.dst << " = read_" << toLower(st.text)
         << "();\r\n";
    } else if (st.kind == IrStmt::GpioWrite) {
      ss << "    gpio_write(" << st.pinIndex << ", " << st.rhs << ");\r\n";
    } else if (st.kind == IrStmt::PwmWrite) {
      ss << "    pwm_set_duty(" << st.pinIndex << ", " << st.auxVal << ");\r\n";
    } else if (st.kind == IrStmt::I2cWrite) {
      ss << "    i2c_write(" << st.auxVal << ");\r\n";
    } else if (st.kind == IrStmt::SpiWrite) {
      ss << "    spi_write(" << st.auxVal << ");\r\n";
    } else if (st.kind == IrStmt::Print) {
      ss << "    println!(\"" << st.text << "\");\r\n";
    }
  }
  ss << "}\r\n";
  return ss.str();
}

std::string emitSpin(const std::vector<IrStmt> &ir, SourceLang from) {
  std::ostringstream ss;
  ss << "' Transpiled by BopCore LangHandler (" << LangHandler::langName(from)
     << " -> Propeller Spin2)\r\n"
     << "PUB main() | a, b, c\r\n";
  for (const auto &st : ir) {
    if (st.kind == IrStmt::AssignBinOp) {
      ss << "  " << st.dst << " := " << st.lhs << " " << st.op << " " << st.rhs
         << "\r\n";
    } else if (st.kind == IrStmt::AssignConst || st.kind == IrStmt::AssignVar) {
      ss << "  " << st.dst << " := " << st.rhs << "\r\n";
    } else if (st.kind == IrStmt::GpioWrite) {
      ss << (st.rhs == "0" ? "  pinl(" : "  pinh(") << st.pinIndex << ")\r\n";
    } else if (st.kind == IrStmt::PwmWrite) {
      ss << "  pinstart(" << st.pinIndex << ", P_PWM_SAWTOOTH, 255, " << st.auxVal << ")\r\n";
    }
  }
  return ss.str();
}

bool findExeOnPath(const char *exe, std::string &outPath) {
  char buf[MAX_PATH]{};
  DWORD n = SearchPathA(nullptr, exe, nullptr, MAX_PATH, buf, nullptr);
  if (n > 0 && n < MAX_PATH) {
    outPath = buf;
    return true;
  }
  return false;
}

} // namespace

SourceLang LangHandler::detectLanguage(const std::string &code,
                                       const std::string &filename) {
  std::string fn = toLower(filename);
  if (fn.size() >= 4 && fn.substr(fn.size() - 4) == ".ino")
    return SourceLang::ArduinoIno;
  if (fn.size() >= 3 && fn.substr(fn.size() - 3) == ".py")
    return SourceLang::Python;
  if (fn.size() >= 3 && fn.substr(fn.size() - 3) == ".rs")
    return SourceLang::Rust;
  if (fn.size() >= 5 && (fn.substr(fn.size() - 5) == ".spin" ||
                         fn.substr(fn.size() - 6) == ".spin2"))
    return SourceLang::Spin;
  if (fn.size() >= 2 &&
      (fn.substr(fn.size() - 2) == ".c" || fn.substr(fn.size() - 2) == ".h"))
    return SourceLang::C;
  if (fn.size() >= 4 && fn.substr(fn.size() - 4) == ".cpp")
    return SourceLang::C;
  if (fn.size() >= 2 && fn.substr(fn.size() - 2) == ".s")
    return SourceLang::Asm;
  if (fn.size() >= 4 && fn.substr(fn.size() - 4) == ".asm")
    return SourceLang::Asm;

  if (code.find("fn main(") != std::string::npos ||
      code.find("let mut ") != std::string::npos ||
      code.find("println!(") != std::string::npos)
    return SourceLang::Rust;
  if (code.find("from machine import") != std::string::npos ||
      (code.find("def ") != std::string::npos &&
       code.find(":") != std::string::npos) ||
      code.find("import utime") != std::string::npos)
    return SourceLang::Python;
  if (code.find("PUB main") != std::string::npos ||
      code.find("pinh(") != std::string::npos)
    return SourceLang::Spin;
  if (code.find("void setup(") != std::string::npos &&
      code.find("void loop(") != std::string::npos)
    return SourceLang::ArduinoIno;
  if (code.find("#include") != std::string::npos ||
      code.find("int main(") != std::string::npos)
    return SourceLang::C;
  return SourceLang::Asm;
}

const char *LangHandler::langName(SourceLang lang) {
  switch (lang) {
  case SourceLang::Asm:
    return "Assembly";
  case SourceLang::C:
    return "Embedded C";
  case SourceLang::ArduinoIno:
    return "Arduino (.ino)";
  case SourceLang::Python:
    return "MicroPython";
  case SourceLang::Rust:
    return "Rust";
  case SourceLang::Spin:
    return "Spin/PASM";
  default:
    return "Unknown";
  }
}

TargetArch LangHandler::archForMcuId(const std::string &mcuId) {
  const McuEntry *m = McuCatalog::findById(mcuId);
  if (!m)
    return TargetArch::Arm;
  if (m->family.find("MCS-51") != std::string::npos)
    return TargetArch::Mcs51;
  if (m->family == "AVR")
    return TargetArch::Avr;
  if (m->id == "z80")
    return TargetArch::Z80;
  if (m->core.find("RV32") != std::string::npos ||
      m->core.find("RV64") != std::string::npos)
    return TargetArch::RiscV;
  if (m->archGroup == ArchGroup::ArmCortexM)
    return TargetArch::Arm;
  return TargetArch::Universal;
}

const char *LangHandler::archName(TargetArch arch) {
  switch (arch) {
  case TargetArch::Arm:
    return "ARM / Cortex-M";
  case TargetArch::Mcs51:
    return "Intel 8051 (MCS-51)";
  case TargetArch::Avr:
    return "Microchip AVR8";
  case TargetArch::Z80:
    return "Zilog Z80";
  case TargetArch::RiscV:
    return "RISC-V RV32";
  default:
    return "Universal Multi-Arch";
  }
}

TranspileResult LangHandler::transpile(const std::string &code, SourceLang from,
                                       SourceLang to, TargetArch targetArch,
                                       const std::string &mcuId) {
  TranspileResult res;
  res.fromLang = from;
  res.toLang = to;
  res.targetArch = targetArch;
  if (from == to && to != SourceLang::Asm) {
    res.ok = true;
    res.code = code;
    return res;
  }

  auto ir = parseToIr(code, from, res.notes, mcuId);
  switch (to) {
  case SourceLang::Asm:
    if (targetArch == TargetArch::Mcs51)
      res.code = emitMcs51Asm(ir, from);
    else if (targetArch == TargetArch::Avr)
      res.code = emitAvrAsm(ir, from);
    else if (targetArch == TargetArch::Z80)
      res.code = emitZ80Asm(ir, from);
    else if (targetArch == TargetArch::RiscV)
      res.code = emitRiscVAsm(ir, from);
    else if (targetArch == TargetArch::Universal)
      res.code = emitUniversalAsm(ir, from);
    else
      res.code = emitArmAsm(ir, from);
    res.ok = true;
    break;
  case SourceLang::C:
    res.code = emitC(ir, from, false);
    res.ok = true;
    break;
  case SourceLang::ArduinoIno:
    res.code = emitC(ir, from, true);
    res.ok = true;
    break;
  case SourceLang::Python:
    res.code = emitPython(ir, from);
    res.ok = true;
    break;
  case SourceLang::Rust:
    res.code = emitRust(ir, from);
    res.ok = true;
    break;
  case SourceLang::Spin:
    res.code = emitSpin(ir, from);
    res.ok = true;
    break;
  default:
    res.code = code;
    res.ok = true;
    break;
  }
  return res;
}

TranspileResult LangHandler::prepareForExecution(const std::string &code,
                                                 SourceLang from,
                                                 const std::string &mcuId) {
  TargetArch arch = archForMcuId(mcuId);
  if (from == SourceLang::Asm) {
    TranspileResult r;
    r.ok = true;
    r.fromLang = SourceLang::Asm;
    r.toLang = SourceLang::Asm;
    r.targetArch = arch;
    r.code = code;
    return r;
  }
  return transpile(code, from, SourceLang::Asm, arch, mcuId);
}

std::vector<ToolchainStatus> LangHandler::detectToolchains() {
  struct Probe {
    const char *name;
    const char *kind;
    const char *exe;
  };
  static const Probe probes[] = {
      {"MinGW g++", "Compiler", "g++.exe"},
      {"ARM GCC", "Compiler", "arm-none-eabi-gcc.exe"},
      {"AVR GCC", "Compiler", "avr-gcc.exe"},
      {"SDCC (8051/STM8/PIC)", "Compiler", "sdcc.exe"},
      {"RISC-V GCC", "Compiler", "riscv32-unknown-elf-gcc.exe"},
      {"Rust Compiler", "Compiler", "rustc.exe"},
      {"Arduino CLI", "CLI", "arduino-cli.exe"},
      {"Renode", "Emulator", "renode.exe"},
      {"QEMU ARM", "Emulator", "qemu-system-arm.exe"},
      {"QEMU RISC-V32", "Emulator", "qemu-system-riscv32.exe"},
      {"QEMU TriCore", "Emulator", "qemu-system-tricore.exe"},
      {"QEMU RX", "Emulator", "qemu-system-rx.exe"},
      {"QEMU MIPS32EL", "Emulator", "qemu-system-mipsel.exe"},
      {"simavr", "Emulator", "simavr.exe"},
      {"gpsim", "Emulator", "gpsim.exe"},
  };
  std::vector<ToolchainStatus> out;
  for (const auto &p : probes) {
    ToolchainStatus st;
    st.name = p.name;
    st.kind = p.kind;
    st.found = findExeOnPath(p.exe, st.path);
    out.push_back(st);
  }
  return out;
}

std::string
LangHandler::formatToolchainReport(const std::vector<ToolchainStatus> &list) {
  std::ostringstream ss;
  ss << "=== BopCore Toolchain & Emulator Probe ===\r\n";
  int foundCount = 0;
  for (const auto &t : list) {
    if (t.found) {
      foundCount++;
      ss << "  [FOUND]   " << t.name << " (" << t.kind << ") -> " << t.path
         << "\r\n";
    } else {
      ss << "  [MISSING] " << t.name << " (" << t.kind << ")\r\n";
    }
  }
  ss << "Summary: " << foundCount << "/" << list.size()
     << " external tools detected on PATH.\r\n"
     << "Built-in engines always ready offline: ARM7/Cortex-M, Intel 8051, "
        "AVR8, Zilog Z80, RISC-V RV32IMAC, and Universal Multi-Arch VM.\r\n";
  return ss.str();
}

} // namespace bopcore
