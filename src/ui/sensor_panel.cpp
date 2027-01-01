#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>

#include "../bridge/usb_driver_hub.h"
#include "../core/component_db.h"
#include "sensor_panel.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace bopcore {

namespace {

constexpr double kTwoPi = 6.28318530717958647692;

enum class CurveType {
  Manual = 0,
  Ramp = 1,
  Sine = 2,
  Triangle = 3,
  Square = 4,
  Pulse = 5,
  Noise = 6,
};

const char *curveTypeName(CurveType c) {
  switch (c) {
  case CurveType::Manual:
    return "Manual";
  case CurveType::Ramp:
    return "Ramp";
  case CurveType::Sine:
    return "Sine";
  case CurveType::Triangle:
    return "Triangle";
  case CurveType::Square:
    return "Square";
  case CurveType::Pulse:
    return "Pulse";
  case CurveType::Noise:
    return "Noise";
  }
  return "Manual";
}

struct SensorChannel {
  std::string id;        // Unique key ("ckt:12" or "db:...")
  std::string name;      // Display name
  std::string source;    // "Circuit" or "Database" or "Bridge"
  std::string unit;      // "C", "%", "mm", "lux", "ppm", "0/1", "V", etc.
  int circuitCompId = 0; // >0 if linked to a CircuitComp
  bool isDigital = false;
  bool enabled = true;
  CurveType curve = CurveType::Manual;
  double value = 0.0;
  double minVal = 0.0;
  double maxVal = 100.0;
  double freqHz = 0.5;
  double phase = 0.0;
  std::string bridgeKey; // Optional BridgeManager field mapping
};

std::string toLowerStr(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return s;
}

bool looksLikeSensorPart(const std::string &textLower) {
  static const char *const kKw[] = {
      "sensor", "temp", "ntc", "ptc", "therm", "lm35", "ds18", "dht", "bme",
      "bmp", "gas", "mq-", "mq2", "mq3", "mq4", "mq5", "mq7", "mq9", "mq135",
      "co2", "voc", "smoke", "dist", "hc-sr", "hcsr", "vl53", "tof", "sonar",
      "ultrasonic", "prox", "pir", "ir ", "photod", "photores", "ldr", "lux",
      "light", "bh1750", "tsl256", "press", "baro", "imu", "accel", "gyro",
      "mpu", "hall", "mag", "compass", "soil", "moist", "humid", "ph ", "flow",
      "turbid", "ina219", "acs712", "pot", "mic", "sound", "flex", "force",
      "load", "strain", "rain", "uv", "flame", "color", "tcs", "radar", "lidar",
      "trigger", "reed", "tilt", "knock", "vibr", "heartbeat", "spo2", "ecg",
  };
  for (const char *kw : kKw) {
    if (textLower.find(kw) != std::string::npos)
      return true;
  }
  return false;
}

std::string inferUnitFromName(const std::string &lower, bool &outDigital,
                              double &outMin, double &outMax, double &outVal,
                              std::string &outBridgeKey) {
  outDigital = false;
  outBridgeKey.clear();
  if (lower.find("trigger") != std::string::npos ||
      lower.find("pir") != std::string::npos ||
      lower.find("reed") != std::string::npos ||
      lower.find("flame") != std::string::npos ||
      lower.find("knock") != std::string::npos ||
      lower.find("tilt") != std::string::npos ||
      lower.find("button") != std::string::npos ||
      lower.find("switch") != std::string::npos) {
    outDigital = true;
    outMin = 0.0;
    outMax = 1.0;
    outVal = 0.0;
    return "0/1";
  }
  if (lower.find("temp") != std::string::npos ||
      lower.find("therm") != std::string::npos ||
      lower.find("ntc") != std::string::npos ||
      lower.find("lm35") != std::string::npos ||
      lower.find("ds18") != std::string::npos) {
    outMin = -40.0;
    outMax = 125.0;
    outVal = 24.5;
    outBridgeKey = "temp";
    return "C";
  }
  if (lower.find("hum") != std::string::npos ||
      lower.find("moist") != std::string::npos ||
      lower.find("soil") != std::string::npos) {
    outMin = 0.0;
    outMax = 100.0;
    outVal = 52.0;
    outBridgeKey = "humidity";
    return "%";
  }
  if (lower.find("gas") != std::string::npos ||
      lower.find("mq") != std::string::npos ||
      lower.find("co2") != std::string::npos ||
      lower.find("voc") != std::string::npos ||
      lower.find("smoke") != std::string::npos) {
    outMin = 0.0;
    outMax = 5000.0;
    outVal = 400.0;
    return "ppm";
  }
  if (lower.find("dist") != std::string::npos ||
      lower.find("tof") != std::string::npos ||
      lower.find("vl53") != std::string::npos ||
      lower.find("hc-sr") != std::string::npos ||
      lower.find("ultrasonic") != std::string::npos ||
      lower.find("lidar") != std::string::npos) {
    outMin = 0.0;
    outMax = 4000.0;
    outVal = 420.0;
    outBridgeKey = "tof";
    return "mm";
  }
  if (lower.find("prox") != std::string::npos) {
    outMin = 0.0;
    outMax = 255.0;
    outVal = 180.0;
    outBridgeKey = "ir";
    return "cnt";
  }
  if (lower.find("lux") != std::string::npos ||
      lower.find("light") != std::string::npos ||
      lower.find("ldr") != std::string::npos ||
      lower.find("bh1750") != std::string::npos) {
    outMin = 0.0;
    outMax = 2000.0;
    outVal = 350.0;
    outBridgeKey = "lux";
    return "lx";
  }
  if (lower.find("press") != std::string::npos ||
      lower.find("baro") != std::string::npos ||
      lower.find("bmp") != std::string::npos) {
    outMin = 300.0;
    outMax = 1100.0;
    outVal = 1013.0;
    outBridgeKey = "pressure";
    return "hPa";
  }
  if (lower.find("pot") != std::string::npos) {
    outMin = 0.0;
    outMax = 3300.0;
    outVal = 1650.0;
    outBridgeKey = "pot";
    return "mV";
  }
  outMin = 0.0;
  outMax = 100.0;
  outVal = 0.0;
  return "val";
}

double evaluateCurve(const SensorChannel &ch, double tSec) {
  if (ch.curve == CurveType::Manual)
    return ch.isDigital ? (ch.value >= 0.5 ? 1.0 : 0.0) : ch.value;

  double lo = std::min(ch.minVal, ch.maxVal);
  double hi = std::max(ch.minVal, ch.maxVal);
  double span = hi - lo;
  if (span <= 0.0)
    return lo;

  double f = std::max(0.001, ch.freqHz);
  double cyc = std::fmod(tSec * f + ch.phase, 1.0);
  if (cyc < 0.0)
    cyc += 1.0;

  double out = lo;
  switch (ch.curve) {
  case CurveType::Ramp:
    out = lo + cyc * span;
    break;
  case CurveType::Sine:
    out = lo + 0.5 * (1.0 + std::sin(cyc * kTwoPi)) * span;
    break;
  case CurveType::Triangle:
    out = lo + (cyc < 0.5 ? (cyc * 2.0) : (2.0 - cyc * 2.0)) * span;
    break;
  case CurveType::Square:
    out = (cyc < 0.5) ? hi : lo;
    break;
  case CurveType::Pulse:
    out = (cyc < 0.15) ? hi : lo;
    break;
  case CurveType::Noise: {
    double r = static_cast<double>(std::rand()) / static_cast<double>(RAND_MAX);
    out = lo + r * span;
    break;
  }
  case CurveType::Manual:
    out = ch.value;
    break;
  }
  if (ch.isDigital) {
    double mid = lo + 0.5 * span;
    out = (out >= mid) ? 1.0 : 0.0;
  }
  return out;
}

// ============================================================================
// Searchable Database Sensor Picker Modal
// ============================================================================
struct SensorPickResult {
  bool accepted = false;
  std::string name;
  std::string unit;
  bool isDigital = false;
  double minVal = 0.0;
  double maxVal = 100.0;
  double initVal = 0.0;
  std::string bridgeKey;
};

enum {
  IDC_SPICK_QUERY = 5201,
  IDC_SPICK_SEARCH = 5202,
  IDC_SPICK_LIST = 5203,
  IDC_SPICK_DIGITAL = 5204,
  IDC_SPICK_CUSTOM_NAME = 5205,
  IDC_SPICK_OK = 5206,
  IDC_SPICK_CANCEL = 5207,
};

struct SensorPickState {
  HWND hwnd = nullptr;
  HWND hQuery = nullptr;
  HWND hList = nullptr;
  HWND hDigital = nullptr;
  HWND hCustomName = nullptr;
  HFONT hFont = nullptr;
  std::vector<DbPartSummary> results;
  SensorPickResult out;
  bool done = false;
};

void populatePickerList(SensorPickState *st, const std::string &q) {
  if (!st->hList)
    return;
  st->results.clear();
  auto &db = ComponentDatabase::instance();
  if (db.isOpen()) {
    std::string effective = q.empty() ? "sensor" : q;
    st->results = db.searchParts(effective, "ALL", 180);
    if (st->results.empty() && !q.empty()) {
      st->results = db.searchParts("", "ALL", 120);
    }
  }
  SendMessageA(st->hList, WM_SETREDRAW, FALSE, 0);
  ListView_DeleteAllItems(st->hList);
  for (size_t i = 0; i < st->results.size(); ++i) {
    const auto &p = st->results[i];
    LVITEMA it{};
    it.mask = LVIF_TEXT;
    it.iItem = static_cast<int>(i);
    std::string label = p.displayName.empty() ? p.name : p.displayName;
    it.pszText = const_cast<char *>(label.c_str());
    ListView_InsertItem(st->hList, &it);
    ListView_SetItemText(st->hList, static_cast<int>(i), 1,
                         const_cast<char *>(p.uiCategory.c_str()));
    ListView_SetItemText(st->hList, static_cast<int>(i), 2,
                         const_cast<char *>(p.library.c_str()));
  }
  SendMessageA(st->hList, WM_SETREDRAW, TRUE, 0);
  InvalidateRect(st->hList, nullptr, FALSE);
}

LRESULT CALLBACK SensorPickProc(HWND hwnd, UINT msg, WPARAM wParam,
                                LPARAM lParam) {
  auto *st = reinterpret_cast<SensorPickState *>(
      GetWindowLongPtrA(hwnd, GWLP_USERDATA));
  switch (msg) {
  case WM_CREATE: {
    auto *cs = reinterpret_cast<CREATESTRUCTA *>(lParam);
    st = reinterpret_cast<SensorPickState *>(cs->lpCreateParams);
    st->hwnd = hwnd;
    SetWindowLongPtrA(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
    st->hFont = CreateFontA(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                            CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                            DEFAULT_PITCH, "Segoe UI");
    auto setF = [&](HWND h) {
      SendMessageA(h, WM_SETFONT, reinterpret_cast<WPARAM>(st->hFont), TRUE);
    };

    HWND lQ = CreateWindowA("STATIC", "Search DB (gas, distance, MQ-135, temp...):",
                            WS_CHILD | WS_VISIBLE, 12, 12, 260, 18, hwnd,
                            nullptr, nullptr, nullptr);
    setF(lQ);
    st->hQuery = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "",
                                 WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 12, 32,
                                 380, 24, hwnd,
                                 reinterpret_cast<HMENU>(IDC_SPICK_QUERY),
                                 nullptr, nullptr);
    setF(st->hQuery);
    HWND bSearch = CreateWindowA("BUTTON", "Search",
                                 WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 400, 31,
                                 76, 26, hwnd,
                                 reinterpret_cast<HMENU>(IDC_SPICK_SEARCH),
                                 nullptr, nullptr);
    setF(bSearch);

    st->hList = CreateWindowExA(
        WS_EX_CLIENTEDGE, WC_LISTVIEWA, "",
        WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL, 12, 64, 464, 240,
        hwnd, reinterpret_cast<HMENU>(IDC_SPICK_LIST), nullptr, nullptr);
    ListView_SetExtendedListViewStyle(st->hList,
                                      LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    setF(st->hList);
    const char *cols[] = {"Part / Sensor", "Category", "Library"};
    int widths[] = {230, 115, 110};
    for (int i = 0; i < 3; ++i) {
      LVCOLUMNA c{};
      c.mask = LVCF_TEXT | LVCF_WIDTH;
      c.pszText = const_cast<char *>(cols[i]);
      c.cx = widths[i];
      ListView_InsertColumn(st->hList, i, &c);
    }

    HWND lC = CreateWindowA("STATIC", "Or custom sensor name:",
                            WS_CHILD | WS_VISIBLE, 12, 312, 160, 18, hwnd,
                            nullptr, nullptr, nullptr);
    setF(lC);
    st->hCustomName = CreateWindowExA(
        WS_EX_CLIENTEDGE, "EDIT", "", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
        12, 332, 260, 24, hwnd,
        reinterpret_cast<HMENU>(IDC_SPICK_CUSTOM_NAME), nullptr, nullptr);
    setF(st->hCustomName);
    st->hDigital = CreateWindowA(
        "BUTTON", "Digital Trigger (0/1)",
        WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 286, 334, 180, 20, hwnd,
        reinterpret_cast<HMENU>(IDC_SPICK_DIGITAL), nullptr, nullptr);
    setF(st->hDigital);

    HWND bOk = CreateWindowA("BUTTON", "Add Sensor",
                             WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, 286, 368,
                             96, 28, hwnd,
                             reinterpret_cast<HMENU>(IDC_SPICK_OK), nullptr,
                             nullptr);
    setF(bOk);
    HWND bCancel = CreateWindowA("BUTTON", "Cancel",
                                 WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 390,
                                 368, 86, 28, hwnd,
                                 reinterpret_cast<HMENU>(IDC_SPICK_CANCEL),
                                 nullptr, nullptr);
    setF(bCancel);

    populatePickerList(st, "sensor");
    return 0;
  }
  case WM_COMMAND: {
    int id = LOWORD(wParam);
    if (id == IDC_SPICK_SEARCH) {
      char buf[128] = {};
      GetWindowTextA(st->hQuery, buf, sizeof(buf));
      populatePickerList(st, buf);
      return 0;
    }
    if (id == IDC_SPICK_OK) {
      char custom[128] = {};
      GetWindowTextA(st->hCustomName, custom, sizeof(custom));
      std::string chosen = custom;
      if (chosen.empty()) {
        int sel = ListView_GetNextItem(st->hList, -1, LVNI_SELECTED);
        if (sel >= 0 && sel < static_cast<int>(st->results.size())) {
          const auto &p = st->results[static_cast<size_t>(sel)];
          chosen = p.displayName.empty() ? p.name : p.displayName;
        }
      }
      if (chosen.empty()) {
        MessageBoxA(hwnd, "Select a sensor from the list or enter a custom name.",
                    "Add Sensor", MB_OK | MB_ICONINFORMATION);
        return 0;
      }
      bool isDig =
          (SendMessageA(st->hDigital, BM_GETCHECK, 0, 0) == BST_CHECKED);
      bool inferredDig = false;
      double mn = 0.0, mx = 100.0, iv = 0.0;
      std::string bk;
      std::string unit =
          inferUnitFromName(toLowerStr(chosen), inferredDig, mn, mx, iv, bk);
      if (isDig) {
        unit = "0/1";
        mn = 0.0;
        mx = 1.0;
        iv = 0.0;
        inferredDig = true;
      }
      st->out.accepted = true;
      st->out.name = chosen;
      st->out.unit = unit;
      st->out.isDigital = inferredDig;
      st->out.minVal = mn;
      st->out.maxVal = mx;
      st->out.initVal = iv;
      st->out.bridgeKey = bk;
      st->done = true;
      return 0;
    }
    if (id == IDC_SPICK_CANCEL) {
      st->done = true;
      return 0;
    }
    break;
  }
  case WM_CLOSE:
    if (st)
      st->done = true;
    return 0;
  case WM_DESTROY:
    if (st && st->hFont) {
      DeleteObject(st->hFont);
      st->hFont = nullptr;
    }
    return 0;
  }
  return DefWindowProcA(hwnd, msg, wParam, lParam);
}

SensorPickResult showAddSensorPicker(HWND parent, HINSTANCE hInst) {
  static bool reg = false;
  if (!reg) {
    WNDCLASSA wc{};
    wc.lpfnWndProc = SensorPickProc;
    wc.hInstance = hInst;
    wc.lpszClassName = "BopSensorPickDlg";
    wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    RegisterClassA(&wc);
    reg = true;
  }
  SensorPickState st;
  RECT pr{};
  GetWindowRect(parent, &pr);
  int w = 504, h = 442;
  EnableWindow(parent, FALSE);
  HWND dlg = CreateWindowExA(
      WS_EX_DLGMODALFRAME, "BopSensorPickDlg", "Add Sensor from Database",
      WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
      pr.left + ((pr.right - pr.left) - w) / 2,
      pr.top + ((pr.bottom - pr.top) - h) / 2, w, h, parent, nullptr, hInst,
      &st);
  MSG msg{};
  while (!st.done && IsWindow(dlg)) {
    while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
      TranslateMessage(&msg);
      DispatchMessageA(&msg);
      if (msg.message == WM_QUIT)
        st.done = true;
    }
    Sleep(10);
  }
  if (IsWindow(dlg))
    DestroyWindow(dlg);
  EnableWindow(parent, TRUE);
  SetForegroundWindow(parent);
  return st.out;
}

// ============================================================================
// Embedded Modular Sensors & I/O Panel (Child HWND)
// ============================================================================
enum {
  IDC_SP_ADD = 5301,
  IDC_SP_SYNC = 5302,
  IDC_SP_REMOVE = 5303,
  IDC_SP_LIST = 5304,
  IDC_SP_VAL = 5305,
  IDC_SP_CURVE = 5306,
  IDC_SP_MIN = 5307,
  IDC_SP_MAX = 5308,
  IDC_SP_FREQ = 5309,
  IDC_SP_DIGITAL = 5310,
  IDC_SP_ENABLED = 5311,
  IDC_SP_APPLY = 5312,
  IDC_SP_DRIVERS = 5313,
};

struct SensorPanelState {
  HINSTANCE hInst = nullptr;
  BridgeManager *bridge = nullptr;
  CircuitSimulator *sim = nullptr;
  HWND hwnd = nullptr;
  HWND bAdd = nullptr;
  HWND bSync = nullptr;
  HWND bRem = nullptr;
  HWND bDrivers = nullptr;
  HWND hList = nullptr;
  HWND lInfo = nullptr;
  HWND eVal = nullptr;
  HWND cCurve = nullptr;
  HWND eMin = nullptr;
  HWND eMax = nullptr;
  HWND eFreq = nullptr;
  HWND chkDigital = nullptr;
  HWND chkEnabled = nullptr;
  HWND bApply = nullptr;
  HFONT uiFont = nullptr;
  HFONT monoFont = nullptr;
  bool ownsFonts = false;
  double simTime = 0.0;
  int selectedIdx = -1;
  size_t lastCompCount = 0;
  size_t lastWireCount = 0;
  int nextCustomId = 1;
  std::vector<SensorChannel> channels;
};

void seedDefaultChannels(SensorPanelState *st) {
  if (!st->channels.empty())
    return;
  auto add = [&](const std::string &id, const std::string &name,
                 const std::string &unit, bool dig, double val, double mn,
                 double mx, const std::string &bk) {
    SensorChannel c;
    c.id = id;
    c.name = name;
    c.source = "Bridge";
    c.unit = unit;
    c.isDigital = dig;
    c.value = val;
    c.minVal = mn;
    c.maxVal = mx;
    c.freqHz = 0.25;
    c.bridgeKey = bk;
    st->channels.push_back(std::move(c));
  };
  add("br:temp", "Temperature", "C", false, 24.5, -40.0, 125.0, "temp");
  add("br:hum", "Humidity", "%", false, 52.0, 0.0, 100.0, "humidity");
  add("br:ir", "IR Proximity", "cnt", false, 180.0, 0.0, 255.0, "ir");
  add("br:tof", "ToF Distance", "mm", false, 420.0, 0.0, 4000.0, "tof");
  add("br:lux", "Light (Lux)", "lx", false, 350.0, 0.0, 2000.0, "lux");
  add("br:press", "Pressure", "hPa", false, 1013.0, 300.0, 1100.0, "pressure");
  add("br:pot", "Potentiometer", "mV", false, 1650.0, 0.0, 3300.0, "pot");
}

void formatSensorValue(const SensorChannel &ch, char *buf, size_t n) {
  if (ch.isDigital) {
    std::snprintf(buf, n, "%d", ch.value >= 0.5 ? 1 : 0);
  } else if (std::fabs(ch.value) >= 100.0) {
    std::snprintf(buf, n, "%.1f", ch.value);
  } else {
    std::snprintf(buf, n, "%.2f", ch.value);
  }
}

void rebuildSensorList(SensorPanelState *st) {
  if (!st || !st->hList)
    return;
  int selBefore = st->selectedIdx;
  SendMessageA(st->hList, WM_SETREDRAW, FALSE, 0);
  int oldCount = ListView_GetItemCount(st->hList);
  int newCount = static_cast<int>(st->channels.size());
  if (oldCount > newCount) {
    for (int i = oldCount - 1; i >= newCount; --i)
      ListView_DeleteItem(st->hList, i);
  }
  for (int i = 0; i < newCount; ++i) {
    const auto &ch = st->channels[static_cast<size_t>(i)];
    char vb[32], mnb[32], mxb[32], fb[32];
    formatSensorValue(ch, vb, sizeof(vb));
    std::snprintf(mnb, sizeof(mnb), "%.1f", ch.minVal);
    std::snprintf(mxb, sizeof(mxb), "%.1f", ch.maxVal);
    std::snprintf(fb, sizeof(fb), "%.2f", ch.freqHz);
    if (i >= oldCount) {
      LVITEMA it{};
      it.mask = LVIF_TEXT;
      it.iItem = i;
      it.pszText = const_cast<char *>(ch.name.c_str());
      ListView_InsertItem(st->hList, &it);
    } else {
      ListView_SetItemText(st->hList, i, 0, const_cast<char *>(ch.name.c_str()));
    }
    ListView_SetItemText(st->hList, i, 1, const_cast<char *>(ch.source.c_str()));
    ListView_SetItemText(st->hList, i, 2, vb);
    ListView_SetItemText(st->hList, i, 3, const_cast<char *>(ch.unit.c_str()));
    ListView_SetItemText(st->hList, i, 4,
                         const_cast<char *>(curveTypeName(ch.curve)));
    ListView_SetItemText(st->hList, i, 5, mnb);
    ListView_SetItemText(st->hList, i, 6, mxb);
    ListView_SetItemText(st->hList, i, 7, fb);
    ListView_SetItemText(st->hList, i, 8,
                         const_cast<char *>(ch.enabled ? "Yes" : "No"));
  }
  if (selBefore >= 0 && selBefore < newCount) {
    ListView_SetItemState(st->hList, selBefore, LVIS_SELECTED | LVIS_FOCUSED,
                          LVIS_SELECTED | LVIS_FOCUSED);
  }
  SendMessageA(st->hList, WM_SETREDRAW, TRUE, 0);
  InvalidateRect(st->hList, nullptr, FALSE);
}

void loadEditorFromSelection(SensorPanelState *st) {
  if (!st || st->selectedIdx < 0 ||
      st->selectedIdx >= static_cast<int>(st->channels.size()))
    return;
  const auto &ch = st->channels[static_cast<size_t>(st->selectedIdx)];
  char b[32];
  formatSensorValue(ch, b, sizeof(b));
  SetWindowTextA(st->eVal, b);
  SendMessageA(st->cCurve, CB_SETCURSEL, static_cast<WPARAM>(ch.curve), 0);
  std::snprintf(b, sizeof(b), "%.2f", ch.minVal);
  SetWindowTextA(st->eMin, b);
  std::snprintf(b, sizeof(b), "%.2f", ch.maxVal);
  SetWindowTextA(st->eMax, b);
  std::snprintf(b, sizeof(b), "%.2f", ch.freqHz);
  SetWindowTextA(st->eFreq, b);
  SendMessageA(st->chkDigital, BM_SETCHECK,
               ch.isDigital ? BST_CHECKED : BST_UNCHECKED, 0);
  SendMessageA(st->chkEnabled, BM_SETCHECK,
               ch.enabled ? BST_CHECKED : BST_UNCHECKED, 0);
}

void syncFromCircuit(SensorPanelState *st) {
  if (!st || !st->sim)
    return;
  const auto &comps = st->sim->components();
  const auto &wires = st->sim->wires();
  st->lastCompCount = comps.size();
  st->lastWireCount = wires.size();

  std::set<int> wiredIds;
  for (const auto &w : wires) {
    wiredIds.insert(w.fromCompId);
    wiredIds.insert(w.toCompId);
  }

  bool changed = false;
  for (const auto &comp : comps) {
    if (wiredIds.find(comp.id) == wiredIds.end())
      continue;
    std::string meta =
        toLowerStr(comp.label + " " + comp.dbPartName + " " + comp.dbPartKey +
                   " " + comp.mnaClass + " " + comp.valueLabel);
    if (!looksLikeSensorPart(meta))
      continue;

    std::string cid = "ckt:" + std::to_string(comp.id);
    bool exists = false;
    for (auto &ch : st->channels) {
      if (ch.id == cid) {
        exists = true;
        break;
      }
    }
    if (!exists) {
      SensorChannel ch;
      ch.id = cid;
      ch.name = comp.label.empty() ? comp.dbPartName : comp.label;
      if (ch.name.empty())
        ch.name = "Sensor #" + std::to_string(comp.id);
      ch.source = "Circuit";
      ch.circuitCompId = comp.id;
      bool dig = false;
      double mn = 0.0, mx = 100.0, iv = comp.value;
      std::string bk;
      ch.unit = inferUnitFromName(meta, dig, mn, mx, iv, bk);
      if (!comp.valueUnit.empty() && ch.unit == "val")
        ch.unit = comp.valueUnit;
      ch.isDigital = dig;
      ch.minVal = mn;
      ch.maxVal = mx;
      ch.value = dig ? (comp.closed ? 1.0 : 0.0) : iv;
      ch.freqHz = 0.25;
      ch.bridgeKey = bk;
      st->channels.push_back(std::move(ch));
      changed = true;
    }
  }
  if (changed)
    rebuildSensorList(st);
}

void pushChannelValuesToBridgeAndCircuit(SensorPanelState *st) {
  if (!st)
    return;
  bool updateBridge = (st->bridge != nullptr);
  SensorSnapshot snap{};
  if (updateBridge)
    snap = st->bridge->snapshot();

  for (const auto &ch : st->channels) {
    if (!ch.enabled)
      continue;
    if (updateBridge && !ch.bridgeKey.empty()) {
      if (ch.bridgeKey == "temp")
        snap.tempC = ch.value;
      else if (ch.bridgeKey == "humidity")
        snap.humidityPct = std::clamp(ch.value, 0.0, 100.0);
      else if (ch.bridgeKey == "ir")
        snap.irProximity = static_cast<uint32_t>(std::max(0.0, ch.value));
      else if (ch.bridgeKey == "tof")
        snap.tofDistanceMm = static_cast<uint32_t>(std::max(0.0, ch.value));
      else if (ch.bridgeKey == "lux")
        snap.lightLux = static_cast<uint32_t>(std::max(0.0, ch.value));
      else if (ch.bridgeKey == "pressure")
        snap.pressureHpa = static_cast<uint32_t>(std::max(0.0, ch.value));
      else if (ch.bridgeKey == "pot")
        snap.potMv = static_cast<uint32_t>(std::max(0.0, ch.value));
    }
    if (st->sim && ch.circuitCompId > 0) {
      for (auto &comp : st->sim->componentsMut()) {
        if (comp.id == ch.circuitCompId) {
          if (ch.isDigital) {
            comp.closed = (ch.value >= 0.5);
            comp.value = comp.closed ? 1.0 : 0.0;
          } else if (comp.type == CompType::Potentiometer) {
            double den = std::max(1.0, ch.maxVal - ch.minVal);
            comp.value = std::clamp((ch.value - ch.minVal) / den, 0.0, 1.0);
          } else {
            comp.value = ch.value;
          }
          break;
        }
      }
    }
  }
  if (updateBridge)
    st->bridge->setManualValues(snap);
}

void layoutSensorPanel(SensorPanelState *st) {
  if (!st || !st->hwnd)
    return;
  RECT rc{};
  GetClientRect(st->hwnd, &rc);
  int w = std::max(180, static_cast<int>(rc.right));
  int h = std::max(160, static_cast<int>(rc.bottom));
  int pad = 4;
  int topH = 28;
  int botH = 82;

  MoveWindow(st->bAdd, pad, 2, 108, 24, TRUE);
  MoveWindow(st->bSync, pad + 112, 2, 92, 24, TRUE);
  MoveWindow(st->bRem, pad + 208, 2, 68, 24, TRUE);
  MoveWindow(st->bDrivers, std::max(pad + 280, w - 88), 2, 84, 24, TRUE);

  int listH = std::max(60, h - topH - botH - pad);
  MoveWindow(st->hList, 0, topH, w, listH, TRUE);

  int edY = topH + listH + 4;
  MoveWindow(st->lInfo, pad, edY, w - pad * 2, 16, TRUE);
  edY += 18;
  int colW = std::max(46, (w - pad * 6) / 5);
  MoveWindow(st->eVal, pad, edY, colW, 22, TRUE);
  MoveWindow(st->cCurve, pad * 2 + colW, edY, colW + 14, 160, TRUE);
  MoveWindow(st->eMin, pad * 3 + colW * 2 + 14, edY, colW - 4, 22, TRUE);
  MoveWindow(st->eMax, pad * 4 + colW * 3 + 10, edY, colW - 4, 22, TRUE);
  MoveWindow(st->eFreq, pad * 5 + colW * 4 + 6, edY,
             std::max(40, w - (pad * 6 + colW * 4 + 6)), 22, TRUE);

  edY += 26;
  MoveWindow(st->chkDigital, pad, edY + 2, 118, 20, TRUE);
  MoveWindow(st->chkEnabled, pad + 124, edY + 2, 80, 20, TRUE);
  MoveWindow(st->bApply, std::max(pad + 210, w - 76), edY, 72, 24, TRUE);
}

LRESULT CALLBACK SensorPanelProc(HWND hwnd, UINT msg, WPARAM wParam,
                                 LPARAM lParam) {
  auto *st = reinterpret_cast<SensorPanelState *>(
      GetWindowLongPtrA(hwnd, GWLP_USERDATA));
  switch (msg) {
  case WM_SIZE:
    layoutSensorPanel(st);
    return 0;
  case WM_NOTIFY: {
    NMHDR *nm = reinterpret_cast<NMHDR *>(lParam);
    if (st && nm && nm->hwndFrom == st->hList && nm->code == LVN_ITEMCHANGED) {
      auto *lv = reinterpret_cast<NMLISTVIEW *>(lParam);
      if ((lv->uNewState & LVIS_SELECTED) && !(lv->uOldState & LVIS_SELECTED)) {
        st->selectedIdx = lv->iItem;
        loadEditorFromSelection(st);
      }
    }
    break;
  }
  case WM_COMMAND: {
    if (!st)
      break;
    int id = LOWORD(wParam);
    if (id == IDC_SP_ADD) {
      auto pick = showAddSensorPicker(hwnd, st->hInst);
      if (pick.accepted) {
        SensorChannel ch;
        ch.id = "db:" + std::to_string(st->nextCustomId++);
        ch.name = pick.name;
        ch.source = "Database";
        ch.unit = pick.unit;
        ch.isDigital = pick.isDigital;
        ch.value = pick.initVal;
        ch.minVal = pick.minVal;
        ch.maxVal = pick.maxVal;
        ch.freqHz = 0.5;
        ch.bridgeKey = pick.bridgeKey;
        st->channels.push_back(std::move(ch));
        st->selectedIdx = static_cast<int>(st->channels.size()) - 1;
        rebuildSensorList(st);
        loadEditorFromSelection(st);
        pushChannelValuesToBridgeAndCircuit(st);
      }
      return 0;
    }
    if (id == IDC_SP_SYNC) {
      syncFromCircuit(st);
      return 0;
    }
    if (id == IDC_SP_REMOVE) {
      if (st->selectedIdx >= 0 &&
          st->selectedIdx < static_cast<int>(st->channels.size())) {
        st->channels.erase(st->channels.begin() + st->selectedIdx);
        st->selectedIdx =
            std::min(st->selectedIdx, static_cast<int>(st->channels.size()) - 1);
        rebuildSensorList(st);
        loadEditorFromSelection(st);
      }
      return 0;
    }
    if (id == IDC_SP_DRIVERS) {
      showDriverHubDialog(hwnd, st->hInst);
      return 0;
    }
    if (id == IDC_SP_APPLY) {
      if (st->selectedIdx >= 0 &&
          st->selectedIdx < static_cast<int>(st->channels.size())) {
        auto &ch = st->channels[static_cast<size_t>(st->selectedIdx)];
        char b[64] = {};
        GetWindowTextA(st->eVal, b, sizeof(b));
        ch.value = std::atof(b);
        int cv = static_cast<int>(SendMessageA(st->cCurve, CB_GETCURSEL, 0, 0));
        ch.curve = static_cast<CurveType>(std::clamp(cv, 0, 6));
        GetWindowTextA(st->eMin, b, sizeof(b));
        ch.minVal = std::atof(b);
        GetWindowTextA(st->eMax, b, sizeof(b));
        ch.maxVal = std::atof(b);
        GetWindowTextA(st->eFreq, b, sizeof(b));
        ch.freqHz = std::max(0.001, std::atof(b));
        ch.isDigital =
            (SendMessageA(st->chkDigital, BM_GETCHECK, 0, 0) == BST_CHECKED);
        ch.enabled =
            (SendMessageA(st->chkEnabled, BM_GETCHECK, 0, 0) == BST_CHECKED);
        if (ch.isDigital)
          ch.value = (ch.value >= 0.5) ? 1.0 : 0.0;
        rebuildSensorList(st);
        pushChannelValuesToBridgeAndCircuit(st);
      }
      return 0;
    }
    break;
  }
  }
  return DefWindowProcA(hwnd, msg, wParam, lParam);
}

// ============================================================================
// USB Driver Hub Dialog (kept unchanged)
// ============================================================================
enum {
  IDC_DRV_LIST = 5101,
  IDC_DRV_REFRESH,
  IDC_DRV_INSTALL,
  IDC_DRV_LOG,
  IDC_DRV_CLOSE
};

struct DriverDlgState {
  HWND hwnd = nullptr;
  HWND hList = nullptr;
  HWND hLog = nullptr;
  HFONT hFont = nullptr;
  std::vector<UsbDeviceInfo> devs;
  bool done = false;
};

void refreshDriverList(DriverDlgState *st) {
  st->devs = UsbDriverHub::scanConnectedDevices();
  ListView_DeleteAllItems(st->hList);
  for (size_t i = 0; i < st->devs.size(); ++i) {
    const auto &d = st->devs[i];
    LVITEMA it{};
    it.mask = LVIF_TEXT;
    it.iItem = static_cast<int>(i);
    it.pszText = const_cast<char *>(d.vidPid.c_str());
    ListView_InsertItem(st->hList, &it);
    ListView_SetItemText(st->hList, static_cast<int>(i), 1,
                         const_cast<char *>(d.friendlyName.c_str()));
    ListView_SetItemText(st->hList, static_cast<int>(i), 2,
                         const_cast<char *>(d.driverHint.c_str()));
    ListView_SetItemText(st->hList, static_cast<int>(i), 3,
                         const_cast<char *>(d.comPort.c_str()));
  }
  std::ostringstream ss;
  ss << "Found " << st->devs.size() << " USB/serial device(s).";
  SetWindowTextA(st->hLog, ss.str().c_str());
}

LRESULT CALLBACK DriverDlgProc(HWND hwnd, UINT msg, WPARAM wParam,
                               LPARAM lParam) {
  auto *st = reinterpret_cast<DriverDlgState *>(
      GetWindowLongPtrA(hwnd, GWLP_USERDATA));
  switch (msg) {
  case WM_CREATE: {
    auto *cs = reinterpret_cast<CREATESTRUCTA *>(lParam);
    st = reinterpret_cast<DriverDlgState *>(cs->lpCreateParams);
    st->hwnd = hwnd;
    SetWindowLongPtrA(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
    st->hFont = CreateFontA(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                            CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                            DEFAULT_PITCH, "Segoe UI");
    auto setF = [&](HWND h) {
      SendMessageA(h, WM_SETFONT, reinterpret_cast<WPARAM>(st->hFont), TRUE);
    };

    HWND hdr = CreateWindowA(
        "STATIC", "Detected USB / Serial / JTAG Hardware:",
        WS_CHILD | WS_VISIBLE, 14, 12, 420, 20, hwnd, nullptr, nullptr,
        nullptr);
    setF(hdr);

    st->hList = CreateWindowExA(
        WS_EX_CLIENTEDGE, WC_LISTVIEWA, "",
        WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL, 14, 36, 670, 260,
        hwnd, reinterpret_cast<HMENU>(IDC_DRV_LIST), nullptr, nullptr);
    ListView_SetExtendedListViewStyle(st->hList,
                                      LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    setF(st->hList);
    const char *cols[] = {"VID:PID", "Device", "Recommended Driver", "Status"};
    int widths[] = {90, 260, 175, 130};
    for (int i = 0; i < 4; ++i) {
      LVCOLUMNA c{};
      c.mask = LVCF_TEXT | LVCF_WIDTH;
      c.pszText = const_cast<char *>(cols[i]);
      c.cx = widths[i];
      ListView_InsertColumn(st->hList, i, &c);
    }

    HWND bRef = CreateWindowA(
        "BUTTON", "Refresh Devices", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 14,
        306, 130, 28, hwnd, reinterpret_cast<HMENU>(IDC_DRV_REFRESH), nullptr,
        nullptr);
    setF(bRef);
    HWND bInst = CreateWindowA(
        "BUTTON", "Install / Repair Driver (Admin)",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 154, 306, 210, 28, hwnd,
        reinterpret_cast<HMENU>(IDC_DRV_INSTALL), nullptr, nullptr);
    setF(bInst);
    HWND bClose = CreateWindowA("BUTTON", "Close",
                                WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 594, 306,
                                90, 28, hwnd,
                                reinterpret_cast<HMENU>(IDC_DRV_CLOSE), nullptr,
                                nullptr);
    setF(bClose);

    st->hLog = CreateWindowExA(
        WS_EX_CLIENTEDGE, "EDIT", "",
        WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY | WS_VSCROLL, 14,
        344, 670, 96, hwnd, reinterpret_cast<HMENU>(IDC_DRV_LOG), nullptr,
        nullptr);
    setF(st->hLog);

    refreshDriverList(st);
    return 0;
  }
  case WM_COMMAND: {
    int id = LOWORD(wParam);
    if (id == IDC_DRV_REFRESH) {
      refreshDriverList(st);
      return 0;
    }
    if (id == IDC_DRV_INSTALL) {
      int sel = ListView_GetNextItem(st->hList, -1, LVNI_SELECTED);
      if (sel < 0 || sel >= static_cast<int>(st->devs.size())) {
        SetWindowTextA(st->hLog, "Select a USB device row first.");
        return 0;
      }
      std::string dir = UsbDriverHub::driverDirectory();
      ShellExecuteA(hwnd, "open", dir.c_str(), nullptr, nullptr, SW_SHOW);
      SetWindowTextA(st->hLog,
                     ("Opened driver folder: " + dir +
                      "\r\nSelect the driver matching " +
                      st->devs[sel].driverHint + ".")
                         .c_str());
      return 0;
    }
    if (id == IDC_DRV_CLOSE) {
      st->done = true;
      return 0;
    }
    break;
  }
  case WM_CLOSE:
    st->done = true;
    return 0;
  case WM_DESTROY:
    if (st && st->hFont)
      DeleteObject(st->hFont);
    return 0;
  }
  return DefWindowProcA(hwnd, msg, wParam, lParam);
}

} // namespace

HWND createSensorPanelChild(HWND parent, HINSTANCE hInst,
                            BridgeManager *bridge, CircuitSimulator *sim) {
  static bool reg = false;
  if (!reg) {
    WNDCLASSA wc{};
    wc.lpfnWndProc = SensorPanelProc;
    wc.hInstance = hInst;
    wc.lpszClassName = "BopCoreSensorPanel";
    wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(RGB(244, 246, 250));
    RegisterClassA(&wc);
    reg = true;
  }

  auto *st = new SensorPanelState();
  st->hInst = hInst;
  st->bridge = bridge;
  st->sim = sim;
  st->uiFont = CreateFontA(-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH, "Segoe UI");
  st->monoFont = CreateFontA(-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                             FIXED_PITCH | FF_MODERN, "Consolas");
  st->ownsFonts = true;

  st->hwnd = CreateWindowExA(
      WS_EX_CLIENTEDGE, "BopCoreSensorPanel", "",
      WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0, 0, 320, 300, parent,
      nullptr, hInst, nullptr);
  SetWindowLongPtrA(st->hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));

  auto setUi = [&](HWND h) {
    SendMessageA(h, WM_SETFONT, reinterpret_cast<WPARAM>(st->uiFont), TRUE);
  };

  st->bAdd = CreateWindowA("BUTTON", "+ Add Sensor...",
                           WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 0, 0,
                           st->hwnd, reinterpret_cast<HMENU>(IDC_SP_ADD), hInst,
                           nullptr);
  setUi(st->bAdd);
  st->bSync = CreateWindowA("BUTTON", "Sync Circuit",
                            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 0, 0,
                            st->hwnd, reinterpret_cast<HMENU>(IDC_SP_SYNC),
                            hInst, nullptr);
  setUi(st->bSync);
  st->bRem = CreateWindowA("BUTTON", "Remove",
                           WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 0, 0,
                           st->hwnd, reinterpret_cast<HMENU>(IDC_SP_REMOVE),
                           hInst, nullptr);
  setUi(st->bRem);
  st->bDrivers = CreateWindowA("BUTTON", "USB Hub...",
                               WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 0,
                               0, st->hwnd,
                               reinterpret_cast<HMENU>(IDC_SP_DRIVERS), hInst,
                               nullptr);
  setUi(st->bDrivers);

  st->hList = CreateWindowExA(
      0, WC_LISTVIEWA, "", WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL,
      0, 0, 0, 0, st->hwnd, reinterpret_cast<HMENU>(IDC_SP_LIST), hInst,
      nullptr);
  ListView_SetExtendedListViewStyle(st->hList,
                                    LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
  SendMessageA(st->hList, WM_SETFONT, reinterpret_cast<WPARAM>(st->monoFont),
               TRUE);
  const char *cols[] = {"Sensor", "Source", "Value", "Unit", "Curve",
                        "Min",    "Max",    "Hz",    "On"};
  int widths[] = {112, 62, 62, 42, 62, 50, 50, 44, 34};
  for (int i = 0; i < 9; ++i) {
    LVCOLUMNA c{};
    c.mask = LVCF_TEXT | LVCF_WIDTH;
    c.pszText = const_cast<char *>(cols[i]);
    c.cx = widths[i];
    ListView_InsertColumn(st->hList, i, &c);
  }

  st->lInfo = CreateWindowA(
      "STATIC", "Value          Curve            Min          Max          Hz",
      WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, st->hwnd, nullptr, hInst, nullptr);
  setUi(st->lInfo);
  st->eVal = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "0",
                             WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 0, 0,
                             st->hwnd, reinterpret_cast<HMENU>(IDC_SP_VAL),
                             hInst, nullptr);
  setUi(st->eVal);
  st->cCurve = CreateWindowA("COMBOBOX", "",
                             WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 0, 0, 0,
                             0, st->hwnd, reinterpret_cast<HMENU>(IDC_SP_CURVE),
                             hInst, nullptr);
  setUi(st->cCurve);
  for (int i = 0; i <= 6; ++i) {
    SendMessageA(st->cCurve, CB_ADDSTRING, 0,
                 reinterpret_cast<LPARAM>(curveTypeName(static_cast<CurveType>(i))));
  }
  SendMessageA(st->cCurve, CB_SETCURSEL, 0, 0);
  st->eMin = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "0",
                             WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 0, 0,
                             st->hwnd, reinterpret_cast<HMENU>(IDC_SP_MIN),
                             hInst, nullptr);
  setUi(st->eMin);
  st->eMax = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "100",
                             WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 0, 0,
                             st->hwnd, reinterpret_cast<HMENU>(IDC_SP_MAX),
                             hInst, nullptr);
  setUi(st->eMax);
  st->eFreq = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "0.25",
                              WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 0,
                              0, st->hwnd, reinterpret_cast<HMENU>(IDC_SP_FREQ),
                              hInst, nullptr);
  setUi(st->eFreq);
  st->chkDigital = CreateWindowA("BUTTON", "Digital (0/1)",
                                 WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 0, 0,
                                 0, 0, st->hwnd,
                                 reinterpret_cast<HMENU>(IDC_SP_DIGITAL), hInst,
                                 nullptr);
  setUi(st->chkDigital);
  st->chkEnabled = CreateWindowA("BUTTON", "Enabled",
                                 WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 0, 0,
                                 0, 0, st->hwnd,
                                 reinterpret_cast<HMENU>(IDC_SP_ENABLED), hInst,
                                 nullptr);
  setUi(st->chkEnabled);
  st->bApply = CreateWindowA("BUTTON", "Apply",
                             WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 0, 0,
                             st->hwnd, reinterpret_cast<HMENU>(IDC_SP_APPLY),
                             hInst, nullptr);
  setUi(st->bApply);

  seedDefaultChannels(st);
  syncFromCircuit(st);
  st->selectedIdx = st->channels.empty() ? -1 : 0;
  rebuildSensorList(st);
  loadEditorFromSelection(st);
  layoutSensorPanel(st);
  return st->hwnd;
}

void tickSensorPanelChild(HWND hwnd, double dtSeconds) {
  if (!hwnd || !IsWindow(hwnd))
    return;
  auto *st = reinterpret_cast<SensorPanelState *>(
      GetWindowLongPtrA(hwnd, GWLP_USERDATA));
  if (!st)
    return;

  if (st->sim && (st->sim->components().size() != st->lastCompCount ||
                  st->sim->wires().size() != st->lastWireCount)) {
    syncFromCircuit(st);
  }

  st->simTime += std::max(0.0, dtSeconds);
  bool anyUpdated = false;
  for (size_t i = 0; i < st->channels.size(); ++i) {
    auto &ch = st->channels[i];
    if (!ch.enabled || ch.curve == CurveType::Manual)
      continue;
    double nv = evaluateCurve(ch, st->simTime);
    if (std::fabs(nv - ch.value) > 1e-4) {
      ch.value = nv;
      anyUpdated = true;
      if (st->hList && IsWindowVisible(hwnd)) {
        char vb[32];
        formatSensorValue(ch, vb, sizeof(vb));
        ListView_SetItemText(st->hList, static_cast<int>(i), 2, vb);
      }
    }
  }
  if (anyUpdated)
    pushChannelValuesToBridgeAndCircuit(st);
}

void refreshSensorPanelFromCircuit(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd))
    return;
  auto *st = reinterpret_cast<SensorPanelState *>(
      GetWindowLongPtrA(hwnd, GWLP_USERDATA));
  if (st)
    syncFromCircuit(st);
}

void setSensorPanelFont(HWND hwnd, HFONT uiFont, HFONT monoFont) {
  if (!hwnd || !IsWindow(hwnd))
    return;
  auto *st = reinterpret_cast<SensorPanelState *>(
      GetWindowLongPtrA(hwnd, GWLP_USERDATA));
  if (!st)
    return;
  auto setUi = [&](HWND h) {
    if (h)
      SendMessageA(h, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont), TRUE);
  };
  setUi(st->bAdd);
  setUi(st->bSync);
  setUi(st->bRem);
  setUi(st->bDrivers);
  setUi(st->lInfo);
  setUi(st->eVal);
  setUi(st->cCurve);
  setUi(st->eMin);
  setUi(st->eMax);
  setUi(st->eFreq);
  setUi(st->chkDigital);
  setUi(st->chkEnabled);
  setUi(st->bApply);
  if (st->hList)
    SendMessageA(st->hList, WM_SETFONT, reinterpret_cast<WPARAM>(monoFont),
                 TRUE);
}

void destroySensorPanelChild(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd))
    return;
  auto *st = reinterpret_cast<SensorPanelState *>(
      GetWindowLongPtrA(hwnd, GWLP_USERDATA));
  if (!st)
    return;
  if (st->ownsFonts) {
    if (st->uiFont)
      DeleteObject(st->uiFont);
    if (st->monoFont)
      DeleteObject(st->monoFont);
  }
  SetWindowLongPtrA(hwnd, GWLP_USERDATA, 0);
  DestroyWindow(hwnd);
  delete st;
}

void showSensorBridgeDialog(HWND parent, HINSTANCE hInst,
                            BridgeManager *bridge) {
  static bool reg = false;
  if (!reg) {
    WNDCLASSA wc{};
    wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = hInst;
    wc.lpszClassName = "BopCoreSensorDialogHost";
    wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    RegisterClassA(&wc);
    reg = true;
  }
  RECT pr{};
  GetWindowRect(parent, &pr);
  int w = 720, h = 440;
  HWND dlg = CreateWindowExA(
      0, "BopCoreSensorDialogHost", "BopCore - Sensors & I/O Studio",
      WS_OVERLAPPEDWINDOW | WS_VISIBLE | WS_CLIPCHILDREN,
      pr.left + ((pr.right - pr.left) - w) / 2,
      pr.top + ((pr.bottom - pr.top) - h) / 2, w, h, parent, nullptr, hInst,
      nullptr);
  HWND child = createSensorPanelChild(dlg, hInst, bridge, nullptr);
  RECT cr{};
  GetClientRect(dlg, &cr);
  MoveWindow(child, 0, 0, cr.right, cr.bottom, TRUE);
  ShowWindow(child, SW_SHOW);
  MSG msg{};
  while (IsWindow(dlg)) {
    while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
      if (msg.message == WM_QUIT)
        break;
      TranslateMessage(&msg);
      DispatchMessageA(&msg);
    }
    tickSensorPanelChild(child, 0.05);
    Sleep(50);
  }
}

void showDriverHubDialog(HWND parent, HINSTANCE hInst) {
  static bool reg = false;
  if (!reg) {
    WNDCLASSA wc{};
    wc.lpfnWndProc = DriverDlgProc;
    wc.hInstance = hInst;
    wc.lpszClassName = "BopCoreDriverHubDlg";
    wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    RegisterClassA(&wc);
    reg = true;
  }
  DriverDlgState st;
  RECT pr{};
  GetWindowRect(parent, &pr);
  int w = 716, h = 490;
  EnableWindow(parent, FALSE);
  HWND dlg = CreateWindowExA(
      WS_EX_DLGMODALFRAME, "BopCoreDriverHubDlg",
      "BopCore - USB Hardware Driver Hub",
      WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
      pr.left + ((pr.right - pr.left) - w) / 2,
      pr.top + ((pr.bottom - pr.top) - h) / 2, w, h, parent, nullptr, hInst,
      &st);
  MSG msg{};
  while (!st.done && IsWindow(dlg)) {
    while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
      TranslateMessage(&msg);
      DispatchMessageA(&msg);
      if (msg.message == WM_QUIT)
        st.done = true;
    }
    Sleep(10);
  }
  if (IsWindow(dlg))
    DestroyWindow(dlg);
  EnableWindow(parent, TRUE);
  SetForegroundWindow(parent);
}

} // namespace bopcore
