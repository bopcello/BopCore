#define WIN32_LEAN_AND_MEAN
#include <shlobj.h>
#include <windows.h>
#include <winhttp.h>

#include "../../third_party/pugixml/pugixml.hpp"
#include "pack_manager.h"
#include "pin_database.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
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

std::string readWholeFile(const std::string &path) {
  std::ifstream in(path, std::ios::binary);
  if (!in)
    return "";
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

void ensureDirRecursive(const std::string &path) {
  if (path.empty())
    return;
  DWORD attrs = GetFileAttributesA(path.c_str());
  if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY))
    return;
  size_t pos = path.find_last_of("\\/");
  if (pos != std::string::npos && pos > 2)
    ensureDirRecursive(path.substr(0, pos));
  CreateDirectoryA(path.c_str(), nullptr);
}

bool writeWholeFile(const std::string &path, const std::string &data) {
  size_t sl = path.find_last_of("\\/");
  if (sl != std::string::npos)
    ensureDirRecursive(path.substr(0, sl));
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out)
    return false;
  out.write(data.data(), static_cast<std::streamsize>(data.size()));
  return out.good();
}

std::wstring utf8ToWide(const std::string &s) {
  if (s.empty())
    return L"";
  int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()),
                              nullptr, 0);
  std::wstring w(n, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &w[0],
                      n);
  return w;
}

bool httpDownloadUrl(const std::string &url, std::string &outBody,
                     std::string &outErr) {
  std::wstring wurl = utf8ToWide(url);
  URL_COMPONENTS uc{};
  uc.dwStructSize = sizeof(uc);
  wchar_t hostBuf[256]{}, pathBuf[2048]{};
  uc.lpszHostName = hostBuf;
  uc.dwHostNameLength = 256;
  uc.lpszUrlPath = pathBuf;
  uc.dwUrlPathLength = 2048;
  if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) {
    outErr = "Invalid URL.";
    return false;
  }
  HINTERNET hSession =
      WinHttpOpen(L"BopCore/4.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                  WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!hSession) {
    outErr = "WinHttpOpen failed.";
    return false;
  }
  WinHttpSetTimeouts(hSession, 5000, 5000, 10000, 20000);
  HINTERNET hConn = WinHttpConnect(hSession, hostBuf, uc.nPort, 0);
  if (!hConn) {
    WinHttpCloseHandle(hSession);
    outErr = "Connection failed.";
    return false;
  }
  DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
  HINTERNET hReq =
      WinHttpOpenRequest(hConn, L"GET", pathBuf, nullptr, WINHTTP_NO_REFERER,
                         WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
  bool ok = false;
  if (hReq &&
      WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                         WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
      WinHttpReceiveResponse(hReq, nullptr)) {
    DWORD status = 0, sz = sizeof(status);
    WinHttpQueryHeaders(
        hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz, WINHTTP_NO_HEADER_INDEX);
    if (status == 200) {
      outBody.clear();
      DWORD avail = 0;
      while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
        std::vector<char> buf(avail);
        DWORD rd = 0;
        if (!WinHttpReadData(hReq, buf.data(), avail, &rd))
          break;
        outBody.append(buf.data(), rd);
        if (outBody.size() > 32 * 1024 * 1024)
          break;
      }
      ok = !outBody.empty();
    } else {
      outErr = "HTTP " + std::to_string(status);
    }
  } else {
    outErr = "Network offline or request timed out.";
  }
  if (hReq)
    WinHttpCloseHandle(hReq);
  WinHttpCloseHandle(hConn);
  WinHttpCloseHandle(hSession);
  return ok;
}

std::string jsonEscape(const std::string &s) {
  std::string r;
  r.reserve(s.size() + 8);
  for (char c : s) {
    if (c == '"' || c == '\\')
      r.push_back('\\');
    if (c == '\n') {
      r += "\\n";
      continue;
    }
    if (c == '\r')
      continue;
    r.push_back(c);
  }
  return r;
}

std::vector<std::string> splitCsv(const std::string &line, char delim = ',') {
  std::vector<std::string> out;
  std::stringstream ss(line);
  std::string tok;
  while (std::getline(ss, tok, delim)) {
    std::string t = trim(tok);
    if (!t.empty())
      out.push_back(t);
  }
  return out;
}

uint32_t parseCapsString(const std::string &s) {
  std::string u = toUpper(s);
  uint32_t c = PIN_CAP_NONE;
  if (u.find("GPIO") != std::string::npos || u.find("IO") != std::string::npos)
    c |= PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT;
  if (u.find("IN") != std::string::npos)
    c |= PIN_CAP_GPIO_IN;
  if (u.find("OUT") != std::string::npos)
    c |= PIN_CAP_GPIO_OUT;
  if (u.find("ADC") != std::string::npos ||
      u.find("AIN") != std::string::npos || u.find("AD0") != std::string::npos)
    c |= PIN_CAP_ADC;
  if (u.find("DAC") != std::string::npos || u.find("AOUT") != std::string::npos)
    c |= PIN_CAP_DAC;
  if (u.find("PWM") != std::string::npos || u.find("OC") != std::string::npos ||
      u.find("TIM") != std::string::npos)
    c |= PIN_CAP_PWM;
  if (u.find("UART") != std::string::npos ||
      u.find("TX") != std::string::npos || u.find("RX") != std::string::npos)
    c |= PIN_CAP_UART;
  if (u.find("SPI") != std::string::npos ||
      u.find("MOSI") != std::string::npos ||
      u.find("MISO") != std::string::npos || u.find("SCK") != std::string::npos)
    c |= PIN_CAP_SPI;
  if (u.find("I2C") != std::string::npos ||
      u.find("SDA") != std::string::npos || u.find("SCL") != std::string::npos)
    c |= PIN_CAP_I2C;
  if (u.find("INT") != std::string::npos ||
      u.find("EXTI") != std::string::npos ||
      u.find("EINT") != std::string::npos)
    c |= PIN_CAP_EXT_INT;
  if (u.find("CAN") != std::string::npos)
    c |= PIN_CAP_CAN;
  if (u.find("USB") != std::string::npos)
    c |= PIN_CAP_USB;
  if (u.find("VCC") != std::string::npos ||
      u.find("VDD") != std::string::npos || u.find("PWR") != std::string::npos)
    c |= PIN_CAP_POWER;
  if (u.find("GND") != std::string::npos || u.find("VSS") != std::string::npos)
    c |= PIN_CAP_GND;
  if (u.find("RST") != std::string::npos ||
      u.find("RESET") != std::string::npos)
    c |= PIN_CAP_RESET;
  if (u.find("XTAL") != std::string::npos ||
      u.find("OSC") != std::string::npos || u.find("CLK") != std::string::npos)
    c |= PIN_CAP_CLOCK;
  return c;
}

PinSpec makeGpioPin(int phys, const std::string &name,
                    const std::string &aliases, int gpioIdx, uint32_t caps,
                    int adcCh, int adcBits, uint32_t adcKsps, int dacCh,
                    int dacBits, int driveMa, bool tol5V, uint32_t regDir,
                    uint32_t regOut, uint32_t regIn, uint32_t mask,
                    std::vector<std::string> alts) {
  PinSpec p;
  p.physicalPin = phys;
  p.name = name;
  p.aliases = aliases;
  p.gpioIndex = gpioIdx;
  p.capabilities = caps;
  p.adcChannel = adcCh;
  p.adcBits = (adcCh >= 0) ? adcBits : 0;
  p.adcMaxSampleRateHz = (adcCh >= 0) ? adcKsps * 1000u : 0;
  p.dacChannel = dacCh;
  p.dacBits = (dacCh >= 0) ? dacBits : 0;
  p.maxDriveMa = driveMa;
  p.is5VTolerant = tol5V;
  p.regDirAddr = regDir;
  p.regOutAddr = regOut;
  p.regInAddr = regIn;
  p.regBitMask = mask;
  p.altFunctions = std::move(alts);
  return p;
}

McuDatasheet buildLpc2148Datasheet(const McuEntry *m) {
  McuDatasheet ds;
  ds.mcuId = m ? m->id : "lpc2148";
  ds.name = m ? m->name : "LPC2148";
  ds.vendor = "NXP";
  ds.packageName = "LQFP64";
  ds.nominalClockHz = (m ? static_cast<uint32_t>(m->clockMHz) : 60u) * 1000000u;
  ds.maxClockHz = 60000000u;
  ds.vccMinMv = 3000;
  ds.vccMaxMv = 3600;
  ds.vrefMv = 3300;
  ds.vilMaxMv = 800;
  ds.vihMinMv = 2000;
  ds.adcResolutionBits = 10;
  ds.adcMaxSampleRateHz = 400000u; // 400 kSPS (2.44 us conversion)
  ds.dacResolutionBits = 10;
  ds.sourceAttribution = "Built-in NXP LPC214x Datasheet + CMSIS-SVD";

  // Port 0: P0.0..P0.31 (real LPC2148 LQFP64 capabilities)
  struct LpcPinDef {
    int phys;
    const char *name;
    const char *alias;
    int gpio;
    uint32_t caps;
    int adc;
    int dac;
    const char *af0;
    const char *af1;
    const char *af2;
  };
  const LpcPinDef defs[] = {
      {19, "P0.0", "TXD0,PWM1", 0,
       PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT | PIN_CAP_UART | PIN_CAP_PWM, -1, -1,
       "GPIO0.0", "TXD0", "PWM1"},
      {21, "P0.1", "RXD0,PWM3,EINT0", 1,
       PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT | PIN_CAP_UART | PIN_CAP_PWM |
           PIN_CAP_EXT_INT,
       -1, -1, "GPIO0.1", "RXD0", "PWM3"},
      {22, "P0.2", "SCL0,CAP0.0", 2,
       PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT | PIN_CAP_I2C, -1, -1, "GPIO0.2",
       "SCL0", "CAP0.0"},
      {26, "P0.3", "SDA0,MAT0.0,EINT1", 3,
       PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT | PIN_CAP_I2C | PIN_CAP_EXT_INT, -1,
       -1, "GPIO0.3", "SDA0", "EINT1"},
      {27, "P0.4", "SCK0,AD0.6", 4,
       PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT | PIN_CAP_SPI | PIN_CAP_ADC, 6, -1,
       "GPIO0.4", "SCK0", "AD0.6"},
      {29, "P0.5", "MISO0,AD0.7", 5,
       PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT | PIN_CAP_SPI | PIN_CAP_ADC, 7, -1,
       "GPIO0.5", "MISO0", "AD0.7"},
      {30, "P0.6", "MOSI0,AD1.0", 6,
       PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT | PIN_CAP_SPI | PIN_CAP_ADC, 8, -1,
       "GPIO0.6", "MOSI0", "AD1.0"},
      {31, "P0.7", "SSEL0,PWM2,EINT2", 7,
       PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT | PIN_CAP_SPI | PIN_CAP_PWM |
           PIN_CAP_EXT_INT,
       -1, -1, "GPIO0.7", "SSEL0", "PWM2"},
      {33, "P0.8", "TXD1,PWM4,AD1.1", 8,
       PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT | PIN_CAP_UART | PIN_CAP_PWM |
           PIN_CAP_ADC,
       9, -1, "GPIO0.8", "TXD1", "AD1.1"},
      {34, "P0.9", "RXD1,PWM6,EINT3", 9,
       PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT | PIN_CAP_UART | PIN_CAP_PWM |
           PIN_CAP_EXT_INT,
       -1, -1, "GPIO0.9", "RXD1", "PWM6"},
      {35, "P0.10", "RTS1,AD1.2", 10,
       PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT | PIN_CAP_UART | PIN_CAP_ADC, 10, -1,
       "GPIO0.10", "RTS1", "AD1.2"},
      {37, "P0.11", "CTS1,SCL1", 11,
       PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT | PIN_CAP_UART | PIN_CAP_I2C, -1, -1,
       "GPIO0.11", "CTS1", "SCL1"},
      {38, "P0.12", "DSR1,AD1.3", 12,
       PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT | PIN_CAP_ADC, 11, -1, "GPIO0.12",
       "DSR1", "AD1.3"},
      {39, "P0.13", "DTR1,AD1.4", 13,
       PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT | PIN_CAP_ADC, 12, -1, "GPIO0.13",
       "DTR1", "AD1.4"},
      {41, "P0.14", "DCD1,EINT1,SDA1", 14,
       PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT | PIN_CAP_I2C | PIN_CAP_EXT_INT, -1,
       -1, "GPIO0.14", "EINT1", "SDA1"},
      {45, "P0.15", "RI1,EINT2,AD1.5", 15,
       PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT | PIN_CAP_EXT_INT | PIN_CAP_ADC, 13,
       -1, "GPIO0.15", "EINT2", "AD1.5"},
      {46, "P0.16", "EINT0,MAT0.2", 16,
       PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT | PIN_CAP_EXT_INT, -1, -1, "GPIO0.16",
       "EINT0", "MAT0.2"},
      {47, "P0.17", "SCK1,CAP1.2", 17,
       PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT | PIN_CAP_SPI, -1, -1, "GPIO0.17",
       "SCK1", "CAP1.2"},
      {53, "P0.18", "MISO1", 18,
       PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT | PIN_CAP_SPI, -1, -1, "GPIO0.18",
       "MISO1", "MAT1.3"},
      {54, "P0.19", "MOSI1", 19,
       PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT | PIN_CAP_SPI, -1, -1, "GPIO0.19",
       "MOSI1", "MAT1.2"},
      {55, "P0.20", "SSEL1,EINT3", 20,
       PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT | PIN_CAP_SPI | PIN_CAP_EXT_INT, -1,
       -1, "GPIO0.20", "SSEL1", "EINT3"},
      {1, "P0.21", "PWM5,AD1.6", 21,
       PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT | PIN_CAP_PWM | PIN_CAP_ADC, 14, -1,
       "GPIO0.21", "PWM5", "AD1.6"},
      {2, "P0.22", "AD1.7", 22,
       PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT | PIN_CAP_ADC, 15, -1, "GPIO0.22",
       "AD1.7", "CAP0.0"},
      {58, "P0.23", "VBUS", 23, PIN_CAP_GPIO_IN | PIN_CAP_USB, -1, -1,
       "GPIO0.23", "VBUS", ""},
      {9, "P0.25", "AD0.4,AOUT", 25,
       PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT | PIN_CAP_ADC | PIN_CAP_DAC, 4, 0,
       "GPIO0.25", "AD0.4", "AOUT(DAC)"},
      {13, "P0.28", "AD0.1", 28,
       PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT | PIN_CAP_ADC, 1, -1, "GPIO0.28",
       "AD0.1", "CAP0.2"},
      {14, "P0.29", "AD0.2", 29,
       PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT | PIN_CAP_ADC, 2, -1, "GPIO0.29",
       "AD0.2", "CAP0.3"},
      {15, "P0.30", "AD0.3,EINT3", 30,
       PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT | PIN_CAP_ADC | PIN_CAP_EXT_INT, 3,
       -1, "GPIO0.30", "AD0.3", "EINT3"},
      {17, "P0.31", "UP_LED", 31, PIN_CAP_GPIO_OUT | PIN_CAP_USB, -1, -1,
       "GPIO0.31", "UP_LED", ""},
  };
  for (const auto &d : defs) {
    std::vector<std::string> alts = {d.af0};
    if (d.af1[0])
      alts.push_back(d.af1);
    if (d.af2[0])
      alts.push_back(d.af2);
    ds.pins.push_back(makeGpioPin(d.phys, d.name, d.alias, d.gpio, d.caps,
                                  d.adc, 10, 400, d.dac, 10, 4, true,
                                  0xE0028008u, 0xE0028004u, 0xE0028000u,
                                  (1u << d.gpio), std::move(alts)));
  }
  // Add P1.16..P1.23 (mapped to gpioIndex 32..39)
  for (int b = 16; b <= 23; ++b) {
    std::string pname = "P1." + std::to_string(b);
    ds.pins.push_back(makeGpioPin(16 + (b - 16), pname, "", 16 + b,
                                  PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT, -1, 0, 0,
                                  -1, 0, 4, true, 0xE0028018u, 0xE0028014u,
                                  0xE0028010u, (1u << b), {pname}));
  }
  ds.pins.push_back(makeGpioPin(23, "VDD3V3", "VCC", -1, PIN_CAP_POWER, -1, 0,
                                0, -1, 0, 0, false, 0, 0, 0, 0,
                                {"3.3V Supply"}));
  ds.pins.push_back(makeGpioPin(6, "VSS", "GND", -1, PIN_CAP_GND, -1, 0, 0, -1,
                                0, 0, false, 0, 0, 0, 0, {"Ground"}));
  ds.pins.push_back(makeGpioPin(57, "RESET", "NRST", -1, PIN_CAP_RESET, -1, 0,
                                0, -1, 0, 0, true, 0, 0, 0, 0,
                                {"Active-Low Reset"}));
  return ds;
}

McuDatasheet buildAtmega328pDatasheet(const McuEntry *m) {
  McuDatasheet ds;
  ds.mcuId = m ? m->id : "atmega328p";
  ds.name = m ? m->name : "ATmega328P";
  ds.vendor = "Microchip";
  ds.packageName = "DIP28";
  ds.nominalClockHz = (m ? static_cast<uint32_t>(m->clockMHz) : 16u) * 1000000u;
  ds.maxClockHz = 20000000u;
  ds.vccMinMv = 1800;
  ds.vccMaxMv = 5500;
  ds.vrefMv = 5000;
  ds.vilMaxMv = 1500;
  ds.vihMinMv = 3000;
  ds.adcResolutionBits = 10;
  ds.adcMaxSampleRateHz = 15000u; // 15 kSPS at full 10-bit resolution
  ds.dacResolutionBits = 0;
  ds.sourceAttribution = "Built-in Microchip ATmega328P Datasheet + ATDF";

  // Arduino Uno mapping: D0..D13 (PD0..PD7 = gpio 0..7, PB0..PB5 = gpio 8..13),
  // A0..A5 (PC0..PC5 = gpio 14..19)
  for (int i = 0; i < 8; ++i) {
    std::string nm = "PD" + std::to_string(i);
    std::string al = "D" + std::to_string(i);
    uint32_t caps = PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT;
    if (i == 0 || i == 1)
      caps |= PIN_CAP_UART;
    if (i == 2 || i == 3)
      caps |= PIN_CAP_EXT_INT;
    if (i == 3 || i == 5 || i == 6)
      caps |= PIN_CAP_PWM;
    ds.pins.push_back(makeGpioPin(2 + i, nm, al, i, caps, -1, 0, 0, -1, 0, 40,
                                  true, 0x2Au, 0x2Bu, 0x29u, (1u << i),
                                  {nm, al}));
  }
  for (int i = 0; i < 6; ++i) {
    std::string nm = "PB" + std::to_string(i);
    std::string al = "D" + std::to_string(8 + i);
    uint32_t caps = PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT;
    if (i == 1 || i == 2 || i == 3)
      caps |= PIN_CAP_PWM;
    if (i >= 2)
      caps |= PIN_CAP_SPI;
    ds.pins.push_back(makeGpioPin(14 + i, nm, al, 8 + i, caps, -1, 0, 0, -1, 0,
                                  40, true, 0x24u, 0x25u, 0x23u, (1u << i),
                                  {nm, al}));
  }
  for (int i = 0; i < 6; ++i) {
    std::string nm = "PC" + std::to_string(i);
    std::string al = "A" + std::to_string(i) + ",D" + std::to_string(14 + i);
    uint32_t caps = PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT | PIN_CAP_ADC;
    if (i == 4 || i == 5)
      caps |= PIN_CAP_I2C;
    ds.pins.push_back(makeGpioPin(23 + i, nm, al, 14 + i, caps, i, 10, 15, -1,
                                  0, 40, true, 0x27u, 0x28u, 0x26u, (1u << i),
                                  {nm, "ADC" + std::to_string(i)}));
  }
  ds.pins.push_back(makeGpioPin(7, "VCC", "5V", -1, PIN_CAP_POWER, -1, 0, 0, -1,
                                0, 0, true, 0, 0, 0, 0, {"5V Supply"}));
  ds.pins.push_back(makeGpioPin(8, "GND", "VSS", -1, PIN_CAP_GND, -1, 0, 0, -1,
                                0, 0, true, 0, 0, 0, 0, {"Ground"}));
  return ds;
}

McuDatasheet buildParametricDatasheet(const McuEntry &m) {
  if (m.id == "lpc2148" || m.id == "lpc2129")
    return buildLpc2148Datasheet(&m);
  if (m.id == "atmega328p" || m.id == "atmega2560" || m.id == "atmega32u4" ||
      m.id == "attiny85" || m.id == "attiny13a") {
    McuDatasheet ds = buildAtmega328pDatasheet(&m);
    ds.mcuId = m.id;
    ds.name = m.name;
    ds.nominalClockHz = static_cast<uint32_t>(m.clockMHz) * 1000000u;
    ds.maxClockHz = ds.nominalClockHz;
    if (m.id == "attiny85" || m.id == "attiny13a") {
      ds.packageName = "DIP8";
      ds.pins.resize(8);
    } else if (m.id == "atmega2560") {
      ds.packageName = "TQFP100";
    }
    return ds;
  }

  McuDatasheet ds;
  ds.mcuId = m.id;
  ds.name = m.name;
  ds.vendor = m.vendor;
  ds.nominalClockHz = static_cast<uint32_t>(std::max(1, m.clockMHz)) * 1000000u;
  ds.maxClockHz = ds.nominalClockHz;

  bool is5V =
      (m.family.find("MCS-51") != std::string::npos || m.family == "AVR" ||
       m.family.find("PIC (8-bit)") != std::string::npos || m.id == "z80");
  bool isStm32 =
      (m.family.find("STM32") != std::string::npos || m.id.find("gd32") == 0);
  bool isRp = (m.id == "rp2040" || m.id == "rp2350");
  bool isEsp = (m.id.find("esp") == 0);
  bool is8051 = (m.family.find("MCS-51") != std::string::npos);

  ds.vccMinMv = is5V ? 4500 : 2000;
  ds.vccMaxMv = is5V ? 5500 : 3600;
  ds.vrefMv = is5V ? 5000 : 3300;
  ds.vilMaxMv = is5V ? 1500 : 800;
  ds.vihMinMv = is5V ? 3000 : 2000;

  if (m.id == "ra4m1") {
    ds.adcResolutionBits = 14;
    ds.adcMaxSampleRateHz = 1000000u;
  } else if (m.id.find("tms320") == 0) {
    ds.adcResolutionBits = 16;
    ds.adcMaxSampleRateHz = 1100000u;
  } else if (m.bitWidth >= 32) {
    ds.adcResolutionBits = 12;
    ds.adcMaxSampleRateHz = isStm32 ? 2400000u : 500000u;
  } else {
    ds.adcResolutionBits = 10;
    ds.adcMaxSampleRateHz = 200000u;
  }

  bool hasDac = (m.peripherals.find("DAC") != std::string::npos);
  ds.dacResolutionBits = hasDac ? 12 : 0;
  ds.packageName =
      is8051 ? "DIP40"
             : (isRp ? "QFN56"
                     : (isStm32 ? "LQFP48"
                                : (m.bitWidth == 8 ? "DIP28" : "LQFP64")));
  ds.sourceAttribution =
      "BopCore Parametric Datasheet (" + m.vendor + " " + m.core + ")";

  int pinTotal = is8051 ? 32 : (isRp ? 30 : 32);
  bool hasAdc = (m.peripherals.find("ADC") != std::string::npos);
  int adcCount = hasAdc ? (isRp ? 4 : 8) : 0;

  for (int i = 0; i < pinTotal; ++i) {
    std::string pname;
    std::string alias;
    uint32_t regOut = 0x4001080Cu;
    uint32_t regIn = 0x40010808u;
    uint32_t regDir = 0x40010800u;
    if (is8051) {
      int port = i / 8;
      int bit = i % 8;
      pname = "P" + std::to_string(port) + "." + std::to_string(bit);
      regOut = regIn = regDir = static_cast<uint32_t>(0x80 + port * 0x10);
    } else if (isRp) {
      pname = "GP" + std::to_string(i);
      alias = "GPIO" + std::to_string(i);
      regOut = 0xD0000010u;
      regIn = 0xD0000004u;
      regDir = 0xD0000020u;
    } else if (isEsp) {
      pname = "GPIO" + std::to_string(i);
      alias = "IO" + std::to_string(i);
      regOut = 0x60004004u;
      regIn = 0x6000403Cu;
      regDir = 0x60004020u;
    } else if (isStm32) {
      char portChar = static_cast<char>('A' + (i / 16));
      pname = std::string("P") + portChar + std::to_string(i % 16);
      uint32_t base = 0x40020000u + static_cast<uint32_t>(i / 16) * 0x400u;
      regDir = base;
      regIn = base + 0x10u;
      regOut = base + 0x14u;
    } else {
      pname = "GPIO" + std::to_string(i);
      alias = "P" + std::to_string(i);
    }

    uint32_t caps = PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT | PIN_CAP_EXT_INT;
    if (i < 16)
      caps |= PIN_CAP_PWM;
    if (i == 0 || i == 1)
      caps |= PIN_CAP_UART;
    if (i >= 2 && i <= 5)
      caps |= PIN_CAP_SPI;
    if (i == 6 || i == 7)
      caps |= PIN_CAP_I2C;

    int adcCh = -1;
    if (hasAdc) {
      if (isRp && i >= 26 && i <= 29) {
        adcCh = i - 26;
        caps |= PIN_CAP_ADC;
      } else if (!isRp && i < adcCount) {
        adcCh = i;
        caps |= PIN_CAP_ADC;
      }
    }
    int dacCh = (hasDac && i == 15) ? 0 : -1;
    if (dacCh >= 0)
      caps |= PIN_CAP_DAC;

    std::vector<std::string> alts = {pname};
    if (adcCh >= 0)
      alts.push_back("ADC" + std::to_string(adcCh));
    if (dacCh >= 0)
      alts.push_back("DAC0");

    ds.pins.push_back(
        makeGpioPin(i + 1, pname, alias, i, caps, adcCh, ds.adcResolutionBits,
                    ds.adcMaxSampleRateHz / 1000u, dacCh, ds.dacResolutionBits,
                    is5V ? 20 : 8, is5V || isStm32, regDir, regOut, regIn,
                    (1u << (i & 31)), std::move(alts)));
  }
  ds.pins.push_back(makeGpioPin(pinTotal + 1, is5V ? "VCC5V" : "VDD3V3", "VCC",
                                -1, PIN_CAP_POWER, -1, 0, 0, -1, 0, 0, is5V, 0,
                                0, 0, 0, {"Power"}));
  ds.pins.push_back(makeGpioPin(pinTotal + 2, "GND", "VSS", -1, PIN_CAP_GND, -1,
                                0, 0, -1, 0, 0, true, 0, 0, 0, 0, {"Ground"}));
  return ds;
}

bool parseModmXml(const std::string &xmlText, McuDatasheet &ds) {
  pugi::xml_document doc;
  if (!doc.load_string(xmlText.c_str()))
    return false;
  pugi::xml_node dev = doc.child("rca").child("device");
  if (!dev)
    dev = doc.child("device");
  if (!dev)
    return false;

  std::string target = dev.attribute("target").as_string();
  if (!target.empty())
    ds.name = toUpper(target);
  std::string pkg = dev.attribute("package").as_string();
  if (!pkg.empty())
    ds.packageName = pkg;

  std::vector<PinSpec> parsed;
  int phys = 1;
  int gpioCounter = 0;
  for (pugi::xml_node drv : dev.children("driver")) {
    std::string dtype = drv.attribute("type").as_string();
    if (dtype == "core") {
      for (pugi::xml_node ch : drv.children("parameter")) {
        if (std::string(ch.attribute("name").as_string()) == "frequency") {
          uint32_t f = ch.text().as_uint(0);
          if (f > 0)
            ds.maxClockHz = ds.nominalClockHz = f;
        }
      }
    } else if (dtype == "adc") {
      for (pugi::xml_node ch : drv.children("parameter")) {
        if (std::string(ch.attribute("name").as_string()) == "resolution") {
          int bits = ch.text().as_int(0);
          if (bits > 0)
            ds.adcResolutionBits = bits;
        }
      }
    } else if (dtype == "gpio") {
      for (pugi::xml_node gp : drv.children("gpio")) {
        std::string port = gp.attribute("port").as_string();
        std::string pin = gp.attribute("pin").as_string();
        std::string pname = "P" + toUpper(port) + pin;
        uint32_t caps = PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT;
        int adcCh = -1;
        std::vector<std::string> alts = {pname};
        for (pugi::xml_node sig : gp.children("signal")) {
          std::string sdrv = sig.attribute("driver").as_string();
          std::string sname = sig.attribute("name").as_string();
          alts.push_back(sdrv + ":" + sname);
          caps |= parseCapsString(sdrv + " " + sname);
          if (sdrv == "adc" && sname.rfind("in", 0) == 0) {
            adcCh = std::atoi(sname.c_str() + 2);
          }
        }
        parsed.push_back(makeGpioPin(phys++, pname, "", gpioCounter++, caps,
                                     adcCh, ds.adcResolutionBits,
                                     ds.adcMaxSampleRateHz / 1000u, -1, 0, 8,
                                     true, 0, 0, 0, 0, std::move(alts)));
      }
    }
  }
  if (parsed.empty())
    return false;
  ds.pins = std::move(parsed);
  return true;
}

bool parseAtdfXml(const std::string &xmlText, McuDatasheet &ds) {
  pugi::xml_document doc;
  if (!doc.load_string(xmlText.c_str()))
    return false;
  pugi::xml_node root = doc.child("avr-tools-device-file");
  if (!root)
    return false;
  pugi::xml_node dev = root.child("devices").child("device");
  if (!dev)
    return false;
  if (dev.attribute("name"))
    ds.name = dev.attribute("name").as_string();

  std::vector<PinSpec> parsed;
  int gpioCounter = 0;
  for (pugi::xml_node pinout : dev.child("pinouts").children("pinout")) {
    ds.packageName = pinout.attribute("name").as_string("DIP");
    for (pugi::xml_node p : pinout.children("pin")) {
      int pos =
          p.attribute("position").as_int(static_cast<int>(parsed.size() + 1));
      std::string pad = p.attribute("pad").as_string();
      uint32_t caps = parseCapsString(pad);
      if (!(caps & (PIN_CAP_POWER | PIN_CAP_GND | PIN_CAP_RESET))) {
        caps |= PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT;
      }
      int gIdx =
          (caps & (PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT)) ? gpioCounter++ : -1;
      parsed.push_back(makeGpioPin(pos, pad, "", gIdx, caps, -1, 0, 0, -1, 0,
                                   20, true, 0, 0, 0, 0, {pad}));
    }
    break;
  }
  if (parsed.empty())
    return false;
  ds.pins = std::move(parsed);
  return true;
}

bool parseSvdXml(const std::string &xmlText, McuDatasheet &ds) {
  pugi::xml_document doc;
  if (!doc.load_string(xmlText.c_str()))
    return false;
  pugi::xml_node dev = doc.child("device");
  if (!dev)
    return false;
  std::string dname = dev.child("name").text().as_string();
  if (!dname.empty())
    ds.name = dname;

  // Preserve/enrich existing pinout with real SVD peripheral base addresses &
  // ADC/GPIO register metadata
  for (pugi::xml_node per : dev.child("peripherals").children("peripheral")) {
    std::string pname = toUpper(per.child("name").text().as_string());
    std::string baseStr = per.child("baseAddress").text().as_string();
    uint32_t baseAddr =
        static_cast<uint32_t>(std::strtoul(baseStr.c_str(), nullptr, 0));
    if (pname.find("GPIO") != std::string::npos && baseAddr != 0) {
      for (auto &pin : ds.pins) {
        if (pin.regOutAddr == 0 && pin.gpioIndex >= 0) {
          pin.regDirAddr = baseAddr;
          pin.regInAddr = baseAddr + 0x10u;
          pin.regOutAddr = baseAddr + 0x14u;
        }
      }
    }
  }
  return !ds.pins.empty();
}

bool parseCsvDatasheet(const std::string &csvText, McuDatasheet &ds) {
  std::istringstream ss(csvText);
  std::string line;
  std::vector<PinSpec> parsed;
  int gpioCounter = 0;
  bool first = true;
  while (std::getline(ss, line)) {
    line = trim(line);
    if (line.empty() || line[0] == '#')
      continue;
    auto cols = splitCsv(line, ',');
    if (first && !cols.empty() &&
        toLower(cols[0]).find("pin") != std::string::npos) {
      first = false;
      continue;
    }
    first = false;
    if (cols.size() < 2)
      continue;
    int phys = std::atoi(cols[0].c_str());
    std::string name = cols[1];
    uint32_t caps = (cols.size() > 2) ? parseCapsString(cols[2])
                                      : (PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT);
    int adcCh = (cols.size() > 3 && !cols[3].empty() && cols[3] != "-")
                    ? std::atoi(cols[3].c_str())
                    : -1;
    int adcBits = (cols.size() > 4 && std::atoi(cols[4].c_str()) > 0)
                      ? std::atoi(cols[4].c_str())
                      : ds.adcResolutionBits;
    uint32_t adcKsps = (cols.size() > 5 && std::atoi(cols[5].c_str()) > 0)
                           ? static_cast<uint32_t>(std::atoi(cols[5].c_str()))
                           : (ds.adcMaxSampleRateHz / 1000u);
    int dacCh = (cols.size() > 6 && !cols[6].empty() && cols[6] != "-")
                    ? std::atoi(cols[6].c_str())
                    : -1;
    bool tol5V = (cols.size() > 7)
                     ? (toLower(cols[7]) == "1" || toLower(cols[7]) == "true" ||
                        toLower(cols[7]) == "yes")
                     : false;
    std::vector<std::string> alts = (cols.size() > 8)
                                        ? splitCsv(cols[8], ';')
                                        : std::vector<std::string>{name};
    int gIdx =
        (caps & (PIN_CAP_GPIO_IN | PIN_CAP_GPIO_OUT)) ? gpioCounter++ : -1;
    parsed.push_back(makeGpioPin(
        phys > 0 ? phys : static_cast<int>(parsed.size() + 1), name, "", gIdx,
        caps, adcCh, adcBits, adcKsps, dacCh, ds.dacResolutionBits, 8, tol5V, 0,
        0, 0, 0, std::move(alts)));
  }
  if (parsed.empty())
    return false;
  ds.pins = std::move(parsed);
  return true;
}

} // namespace

std::string PinSpec::capSummary() const {
  std::vector<std::string> items;
  if (hasCap(PIN_CAP_GPIO_IN) || hasCap(PIN_CAP_GPIO_OUT))
    items.push_back("GPIO");
  if (hasCap(PIN_CAP_ADC)) {
    items.push_back("ADC" + std::to_string(adcChannel >= 0 ? adcChannel : 0) +
                    "(" + std::to_string(adcBits) + "b/" +
                    std::to_string(adcMaxSampleRateHz / 1000u) + "kSPS)");
  }
  if (hasCap(PIN_CAP_DAC))
    items.push_back("DAC" + std::to_string(dacChannel >= 0 ? dacChannel : 0));
  if (hasCap(PIN_CAP_PWM))
    items.push_back("PWM");
  if (hasCap(PIN_CAP_UART))
    items.push_back("UART");
  if (hasCap(PIN_CAP_SPI))
    items.push_back("SPI");
  if (hasCap(PIN_CAP_I2C))
    items.push_back("I2C");
  if (hasCap(PIN_CAP_EXT_INT))
    items.push_back("INT");
  if (hasCap(PIN_CAP_POWER))
    items.push_back("PWR");
  if (hasCap(PIN_CAP_GND))
    items.push_back("GND");
  if (hasCap(PIN_CAP_RESET))
    items.push_back("RST");
  std::ostringstream ss;
  for (size_t i = 0; i < items.size(); ++i) {
    if (i > 0)
      ss << ",";
    ss << items[i];
  }
  return ss.str();
}

const PinSpec *McuDatasheet::findPinByName(const std::string &token) const {
  std::string low = toLower(trim(token));
  if (low.empty())
    return nullptr;
  for (const auto &p : pins) {
    if (toLower(p.name) == low)
      return &p;
    auto als = splitCsv(p.aliases, ',');
    for (const auto &a : als) {
      if (toLower(a) == low)
        return &p;
    }
  }
  // Numeric fallback: "16" -> gpioIndex 16
  bool allDigits = std::all_of(low.begin(), low.end(),
                               [](unsigned char c) { return std::isdigit(c); });
  if (allDigits) {
    return findPinByGpioIndex(std::atoi(low.c_str()));
  }
  return nullptr;
}

const PinSpec *McuDatasheet::findPinByGpioIndex(int gpioIdx) const {
  for (const auto &p : pins) {
    if (p.gpioIndex == gpioIdx)
      return &p;
  }
  return nullptr;
}

const PinSpec *McuDatasheet::findPinByPhysical(int physPin) const {
  for (const auto &p : pins) {
    if (p.physicalPin == physPin)
      return &p;
  }
  return nullptr;
}

std::vector<const PinSpec *> McuDatasheet::gpioPins() const {
  std::vector<const PinSpec *> out;
  for (const auto &p : pins) {
    if (p.gpioIndex >= 0)
      out.push_back(&p);
  }
  return out;
}

McuDatasheet McuPinDatabase::getDatasheet(const std::string &mcuId) {
  std::string cachedJsonPath = PackManager::packDirFor(mcuId) + "\\pinout.json";
  std::string cachedJson = readWholeFile(cachedJsonPath);
  if (!cachedJson.empty()) {
    McuDatasheet ds;
    if (fromJson(cachedJson, ds)) {
      ds.localPackFile = cachedJsonPath;
      return ds;
    }
  }
  const McuEntry *m = McuCatalog::findById(mcuId);
  if (!m)
    m = McuCatalog::findById("lpc2148");
  return buildParametricDatasheet(*m);
}

bool McuPinDatabase::importFromFile(const std::string &mcuId,
                                    const std::string &filePath,
                                    std::string &outMessage) {
  std::string content = readWholeFile(filePath);
  if (content.empty()) {
    outMessage = "Failed to read datasheet file: " + filePath;
    return false;
  }
  std::string ext;
  size_t dot = filePath.find_last_of('.');
  if (dot != std::string::npos)
    ext = toLower(filePath.substr(dot + 1));
  return importFromContent(mcuId, content, ext, "Imported: " + filePath,
                           outMessage);
}

bool McuPinDatabase::importFromContent(const std::string &mcuId,
                                       const std::string &content,
                                       const std::string &formatHint,
                                       const std::string &attribution,
                                       std::string &outMessage) {
  const McuEntry *m = McuCatalog::findById(mcuId);
  McuDatasheet ds =
      m ? buildParametricDatasheet(*m) : buildLpc2148Datasheet(nullptr);
  ds.mcuId = mcuId;
  std::string hint = toLower(formatHint);

  bool ok = false;
  if (hint == "json" || content.find("\"pins\"") != std::string::npos) {
    ok = fromJson(content, ds);
  }
  if (!ok && (hint == "atdf" ||
              content.find("<avr-tools-device-file") != std::string::npos)) {
    ok = parseAtdfXml(content, ds);
  }
  if (!ok &&
      (hint == "svd" || content.find("<peripherals>") != std::string::npos)) {
    ok = parseSvdXml(content, ds);
  }
  if (!ok && (hint == "xml" || content.find("<driver") != std::string::npos)) {
    ok = parseModmXml(content, ds);
  }
  if (!ok && (hint == "csv" || content.find(',') != std::string::npos)) {
    ok = parseCsvDatasheet(content, ds);
  }
  if (!ok) {
    outMessage = "Unrecognized datasheet/pinout format (supported: "
                 "pinout.json, modm XML, ATDF, CMSIS-SVD, CSV).";
    return false;
  }

  ds.sourceAttribution = attribution;
  std::string outPath = PackManager::packDirFor(mcuId) + "\\pinout.json";
  if (!writeWholeFile(outPath, toJson(ds))) {
    outMessage = "Parsed datasheet, but failed to write cache at " + outPath;
    return false;
  }
  outMessage = "Imported " + std::to_string(ds.pins.size()) + " pins (" +
               std::to_string(ds.adcResolutionBits) + "-bit ADC @ " +
               std::to_string(ds.adcMaxSampleRateHz / 1000u) + " kSPS) -> " +
               outPath;
  return true;
}

bool McuPinDatabase::downloadDatasheetUrl(const std::string &mcuId,
                                          const std::string &url,
                                          std::string &outMessage) {
  std::string body, err;
  if (!httpDownloadUrl(url, body, err)) {
    outMessage = "Download failed: " + err;
    return false;
  }
  std::string hint;
  size_t dot = url.find_last_of('.');
  if (dot != std::string::npos)
    hint = url.substr(dot + 1);
  return importFromContent(mcuId, body, hint, "Downloaded: " + url, outMessage);
}

std::vector<DatasheetSourceLink>
McuPinDatabase::suggestOpenSourceUrls(const std::string &mcuId) {
  std::vector<DatasheetSourceLink> out;
  const McuEntry *m = McuCatalog::findById(mcuId);
  if (m && !m->svdOrConfigUrl.empty()) {
    out.push_back({"CMSIS-SVD Official Register/Peripheral XML", "svd",
                   m->svdOrConfigUrl});
  }
  if (mcuId.find("stm32") == 0) {
    std::string upper = toUpper(mcuId);
    out.push_back({"embassy-rs stm32-data JSON", "json",
                   "https://raw.githubusercontent.com/embassy-rs/"
                   "stm32-data-generated/main/data/chips/" +
                       upper + ".json"});
  }
  if (mcuId == "atmega328p" || mcuId == "atmega2560" || mcuId == "atmega32u4" ||
      mcuId == "attiny85") {
    out.push_back({"modm-devices AVR XML", "xml",
                   "https://raw.githubusercontent.com/modm-io/modm-devices/"
                   "develop/devices/avr/" +
                       mcuId + ".xml"});
  }
  return out;
}

std::string McuPinDatabase::toJson(const McuDatasheet &ds) {
  std::ostringstream ss;
  ss << "{\n"
     << "  \"mcuId\": \"" << jsonEscape(ds.mcuId) << "\",\n"
     << "  \"name\": \"" << jsonEscape(ds.name) << "\",\n"
     << "  \"vendor\": \"" << jsonEscape(ds.vendor) << "\",\n"
     << "  \"package\": \"" << jsonEscape(ds.packageName) << "\",\n"
     << "  \"nominalClockHz\": " << ds.nominalClockHz << ",\n"
     << "  \"maxClockHz\": " << ds.maxClockHz << ",\n"
     << "  \"vccMinMv\": " << ds.vccMinMv << ",\n"
     << "  \"vccMaxMv\": " << ds.vccMaxMv << ",\n"
     << "  \"vrefMv\": " << ds.vrefMv << ",\n"
     << "  \"vilMaxMv\": " << ds.vilMaxMv << ",\n"
     << "  \"vihMinMv\": " << ds.vihMinMv << ",\n"
     << "  \"adcResolutionBits\": " << ds.adcResolutionBits << ",\n"
     << "  \"adcMaxSampleRateHz\": " << ds.adcMaxSampleRateHz << ",\n"
     << "  \"dacResolutionBits\": " << ds.dacResolutionBits << ",\n"
     << "  \"attribution\": \"" << jsonEscape(ds.sourceAttribution) << "\",\n"
     << "  \"pins\": [\n";
  for (size_t i = 0; i < ds.pins.size(); ++i) {
    const auto &p = ds.pins[i];
    ss << "    {\"phys\":" << p.physicalPin << ",\"name\":\""
       << jsonEscape(p.name) << "\""
       << ",\"aliases\":\"" << jsonEscape(p.aliases) << "\""
       << ",\"gpio\":" << p.gpioIndex << ",\"caps\":" << p.capabilities
       << ",\"adcCh\":" << p.adcChannel << ",\"adcBits\":" << p.adcBits
       << ",\"adcKsps\":" << (p.adcMaxSampleRateHz / 1000u)
       << ",\"dacCh\":" << p.dacChannel << ",\"dacBits\":" << p.dacBits
       << ",\"driveMa\":" << p.maxDriveMa
       << ",\"tol5V\":" << (p.is5VTolerant ? 1 : 0)
       << ",\"regOut\":" << p.regOutAddr << ",\"regIn\":" << p.regInAddr
       << ",\"regDir\":" << p.regDirAddr << ",\"mask\":" << p.regBitMask << "}";
    if (i + 1 < ds.pins.size())
      ss << ",";
    ss << "\n";
  }
  ss << "  ]\n}\n";
  return ss.str();
}

bool McuPinDatabase::fromJson(const std::string &json, McuDatasheet &outDs) {
  auto exInt = [&](const std::string &sec, const char *k, int defVal) -> int {
    std::string pat = std::string("\"") + k + "\":";
    size_t p = sec.find(pat);
    if (p == std::string::npos)
      return defVal;
    return std::atoi(sec.c_str() + p + pat.size());
  };
  auto exUInt = [&](const std::string &sec, const char *k,
                    uint32_t defVal) -> uint32_t {
    std::string pat = std::string("\"") + k + "\":";
    size_t p = sec.find(pat);
    if (p == std::string::npos)
      return defVal;
    return static_cast<uint32_t>(
        std::strtoul(sec.c_str() + p + pat.size(), nullptr, 10));
  };
  auto exStr = [&](const std::string &sec, const char *k) -> std::string {
    std::string pat = std::string("\"") + k + "\":";
    size_t p = sec.find(pat);
    if (p == std::string::npos)
      return "";
    p += pat.size();
    while (p < sec.size() && (sec[p] == ' ' || sec[p] == '\t' ||
                              sec[p] == '\r' || sec[p] == '\n'))
      ++p;
    if (p >= sec.size() || sec[p] != '"')
      return "";
    ++p;
    size_t q = sec.find('"', p);
    return (q == std::string::npos) ? "" : sec.substr(p, q - p);
  };

  size_t pinsPos = json.find("\"pins\"");
  if (pinsPos == std::string::npos)
    return false;
  std::string hdr = json.substr(0, pinsPos);
  outDs.mcuId = exStr(hdr, "mcuId");
  outDs.name = exStr(hdr, "name");
  outDs.vendor = exStr(hdr, "vendor");
  outDs.packageName = exStr(hdr, "package");
  outDs.nominalClockHz = exUInt(hdr, "nominalClockHz", 16000000u);
  outDs.maxClockHz = exUInt(hdr, "maxClockHz", outDs.nominalClockHz);
  outDs.vccMinMv = exInt(hdr, "vccMinMv", 2700);
  outDs.vccMaxMv = exInt(hdr, "vccMaxMv", 3600);
  outDs.vrefMv = exInt(hdr, "vrefMv", 3300);
  outDs.vilMaxMv = exInt(hdr, "vilMaxMv", 800);
  outDs.vihMinMv = exInt(hdr, "vihMinMv", 2000);
  outDs.adcResolutionBits = exInt(hdr, "adcResolutionBits", 10);
  outDs.adcMaxSampleRateHz = exUInt(hdr, "adcMaxSampleRateHz", 200000u);
  outDs.dacResolutionBits = exInt(hdr, "dacResolutionBits", 0);
  outDs.sourceAttribution = exStr(hdr, "attribution");

  outDs.pins.clear();
  size_t pos = pinsPos;
  while ((pos = json.find('{', pos)) != std::string::npos) {
    size_t end = json.find('}', pos);
    if (end == std::string::npos)
      break;
    std::string obj = json.substr(pos, end - pos + 1);
    PinSpec p;
    p.physicalPin = exInt(obj, "phys", 0);
    p.name = exStr(obj, "name");
    p.aliases = exStr(obj, "aliases");
    p.gpioIndex = exInt(obj, "gpio", -1);
    p.capabilities = exUInt(obj, "caps", 0);
    p.adcChannel = exInt(obj, "adcCh", -1);
    p.adcBits = exInt(obj, "adcBits", 0);
    p.adcMaxSampleRateHz = exUInt(obj, "adcKsps", 0) * 1000u;
    p.dacChannel = exInt(obj, "dacCh", -1);
    p.dacBits = exInt(obj, "dacBits", 0);
    p.maxDriveMa = exInt(obj, "driveMa", 4);
    p.is5VTolerant = exInt(obj, "tol5V", 0) != 0;
    p.regOutAddr = exUInt(obj, "regOut", 0);
    p.regInAddr = exUInt(obj, "regIn", 0);
    p.regDirAddr = exUInt(obj, "regDir", 0);
    p.regBitMask = exUInt(obj, "mask", 0);
    if (!p.name.empty())
      outDs.pins.push_back(std::move(p));
    pos = end + 1;
  }
  return !outDs.pins.empty();
}

std::string McuPinDatabase::formatHumanReport(const McuDatasheet &ds) {
  std::ostringstream ss;
  ss << "MCU Datasheet: " << ds.name << " (" << ds.vendor << ", "
     << ds.packageName << ")\r\n"
     << "Clock: " << (ds.nominalClockHz / 1000000.0) << " MHz (Max "
     << (ds.maxClockHz / 1000000.0) << " MHz) | VCC: " << (ds.vccMinMv / 1000.0)
     << "V.." << (ds.vccMaxMv / 1000.0) << "V | Vref: " << (ds.vrefMv / 1000.0)
     << "V\r\n"
     << "ADC: " << ds.adcResolutionBits << "-bit @ "
     << (ds.adcMaxSampleRateHz / 1000u)
     << " kSPS | DAC: " << ds.dacResolutionBits
     << "-bit | Source: " << ds.sourceAttribution << "\r\n"
     << "Pins (" << ds.pins.size() << "):\r\n";
  for (const auto &p : ds.pins) {
    ss << "  Pin " << p.physicalPin << " [" << p.name << "]";
    if (!p.aliases.empty())
      ss << " (" << p.aliases << ")";
    ss << " -> " << p.capSummary() << (p.is5VTolerant ? " [5V-tol]" : " [3.3V]")
       << "\r\n";
  }
  return ss.str();
}

} // namespace bopcore
