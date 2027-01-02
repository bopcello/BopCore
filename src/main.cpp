#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <string>
#include <unordered_set>
#include <vector>

#include "arm_asm.h"
#include "arm_cpu.h"
#include "bridge/bridge_manager.h"
#include "bridge/keyboard_matrix.h"
#include "circuit/circuit_importer.h"
#include "circuit/circuit_sim.h"
#include "circuit/ngspice_backend.h"
#include "core/catalog.h"
#include "core/compiler_runner.h"
#include "core/component_db.h"
#include "core/debug_controller.h"
#include "core/industry_importer.h"
#include "core/lang_handler.h"
#include "core/mcu_engine.h"
#include "core/pack_manager.h"
#include "core/pin_database.h"
#include "core/pin_router.h"
#include "core/project_manager.h"
#include "engines/universal_engine.h"
#include "ui/circuit_panel.h"
#include "ui/library_dialog.h"
#include "ui/project_panel.h"
#include "ui/sensor_panel.h"
#include <dbt.h>
#include <memory>
#include <unordered_map>

#include "ILexer.h"
#include "Lexilla.h"
#include "SciLexer.h"
#include "Scintilla.h"

#ifdef _MSC_VER
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "comdlg32.lib")
#endif

// ============================================================================
// IDs & Constants
// ============================================================================
enum {
  ID_FILE_NEW = 1001,
  ID_FILE_OPEN,
  ID_FILE_SAVE,
  ID_FILE_SAVEAS,
  ID_FILE_EXIT,
  ID_PROJ_NEW,
  ID_PROJ_OPEN,
  ID_PROJ_SAVE,
  ID_PROJ_IMPORT,
  ID_IMPORT_PROJECT,
  ID_IMPORT_CIRCUIT,
  ID_IMPORT_CODE,
  ID_IMPORT_FIRMWARE,
  ID_IMPORT_CONFIG,
  ID_IMPORT_DATASHEET,
  ID_IMPORT_ANY,
  ID_PROJ_MANAGER,
  ID_PROJ_ADD_FILE,
  ID_PROJ_REMOVE_FILE,

  ID_EDIT_UNDO = 1101,
  ID_EDIT_CUT,
  ID_EDIT_COPY,
  ID_EDIT_PASTE,
  ID_EDIT_SELECTALL,

  ID_BUILD_ASM = 1201,
  ID_BUILD_ALL,

  ID_DBG_RUN = 1301,
  ID_DBG_STOP,
  ID_DBG_RESET,
  ID_DBG_STEP_INTO,
  ID_DBG_STEP_OVER,
  ID_DBG_STEP_OUT,
  ID_DBG_RUN_CURSOR,
  ID_DBG_TOGGLE_BP,
  ID_DBG_CLEAR_BP,
  ID_DBG_MODE,
  ID_DBG_REG_TRACE,
  ID_DBG_BP_WATCH,
  ID_DBG_BITFIELDS,
  ID_DBG_EXEC_TRACE,
  ID_DBG_PROFILER,
  ID_DBG_SNAPSHOTS,

  ID_PERIPH_GPIO = 1401,
  ID_PERIPH_SRAM,
  ID_PERIPH_FLASH,
  ID_PERIPH_TIMER0,
  ID_PERIPH_BRIDGE_MMIO,
  ID_PERIPH_CIRCUIT,
  ID_PERIPH_SENSORS,
  ID_PERIPH_DRIVERS,

  ID_TX_TARGET_ASM = 1430,
  ID_TX_ARM_ASM,
  ID_TX_8051_ASM,
  ID_TX_AVR_ASM,
  ID_TX_Z80_ASM,
  ID_TX_RISCV_ASM,
  ID_TX_C,
  ID_TX_INO,
  ID_TX_PY,
  ID_TX_RUST,
  ID_TX_SPIN,
  ID_TX_TOOLCHAINS,

  ID_LANG_ASM = 1450,
  ID_LANG_C,
  ID_LANG_MAKEFILE,
  ID_LANG_TEXT,

  ID_HELP_ABOUT = 1501,
  ID_TOOLS_LIBRARY = 1502,
  ID_VIEW_RESET = 1503,
  ID_VIEW_SAVE = 1504,
  ID_VIEW_RESTORE_SAVED = 1505,
  ID_VIEW_TOGGLE_LEFT = 1520,
  ID_VIEW_TOGGLE_EDITOR = 1521,
  ID_VIEW_TOGGLE_MEMORY = 1522,
  ID_VIEW_TOGGLE_OUTPUT = 1523,
  ID_VIEW_TOGGLE_DISASM = 1524,
  ID_VIEW_TOGGLE_CIRCUIT = 1525,
  ID_VIEW_TOGGLE_SENSORS = 1526,
  ID_VIEW_FONT_INC = 1530,
  ID_VIEW_FONT_DEC = 1531,
  ID_VIEW_FONT_RESET = 1532,
  ID_HELP_USER_MANUAL = 1506,
  ID_HELP_SHORTCUTS = 1507,
  ID_HELP_RELEASE_NOTES = 1508,
  ID_HELP_GITHUB = 1509,
  ID_HELP_REPORT_ISSUE = 1510,
  ID_HELP_LICENSE = 1511,
  ID_HELP_HOVER_MODE = 1512,

  ID_CTRL_EDITOR = 2001,
  ID_CTRL_OUTPUT,
  ID_CTRL_MEM_ADDR,
  ID_CTRL_MEM_GO,
  ID_CTRL_REG_EDIT,
  ID_CTRL_REG_WRITE,
  ID_CTRL_FILE_COMBO,
  ID_CTRL_RUNMODE_COMBO,
  ID_CTRL_LANG_COMBO,
  ID_CTRL_SPEED_COMBO,
  ID_CTRL_STATUSBAR,
  ID_CTRL_TOOLBAR,
  ID_CTRL_LEFT_TABS,
  ID_CTRL_EDITOR_TABS,
  ID_CTRL_WELCOME_CLOSE,
  ID_CTRL_TRACE_FILTER,
  ID_CTRL_TRACE_CLEAR,
  ID_CTRL_TRACE_COPY,
  ID_CTRL_TRACE_LIST,
  ID_CTRL_TRACE_INFO,
  ID_CTRL_EXPLORER_TREE,

  TIMER_RUN = 3001
};

enum EditorLang {
  LANG_ASM = 0,
  LANG_C = 1,
  LANG_PYTHON = 2,
  LANG_RUST = 3,
  LANG_MAKEFILE = 4,
  LANG_XML = 5,
  LANG_JSON = 6,
  LANG_TEXT = 7
};

static std::string g_activeMcuId;

static constexpr int MARK_BREAKPOINT = 0;
static constexpr int MARK_PC_ARROW = 1;
static constexpr int MARK_PC_LINE = 2;

// ============================================================================
// Global State
// ============================================================================
static HINSTANCE g_hInst = nullptr;
static HWND g_hwndMain = nullptr;
static HWND g_hwndStatus = nullptr;
static HWND g_hwndEditor = nullptr;
static HWND g_hwndEditorTabs = nullptr;
static HWND g_hwndWelcomeText = nullptr;
static HWND g_hwndWelcomeClose = nullptr;
static bool g_showWelcome = true;
static HWND g_hwndRegView = nullptr;
static HWND g_hwndLeftTabs = nullptr;
static int g_leftActiveTab = 1; // 0=Explorer, 1=Registers, 2=History
static HWND g_hwndCircuitPane = nullptr;
static HWND g_hwndSensorsPane = nullptr;
static HMENU g_hViewMenu = nullptr;
static bool g_showLeftPane = true;
static bool g_showEditorPane = true;
static bool g_showMemoryPane = true;
static bool g_showOutputPane = true;
static bool g_showDisasmPane = false;  // Hidden by default
static bool g_showCircuitPane = true;  // Docked right by default
static bool g_showSensorsPane = false; // Docked right when toggled on
static int g_uiFontPt = 9;
static int g_monoFontPt = 10;
static constexpr UINT_PTR TIMER_DOCKED = 2;
static HWND g_hwndTracePane = nullptr;
static HWND g_hwndTraceFilter = nullptr;
static HWND g_hwndTraceClearBtn = nullptr;
static HWND g_hwndTraceCopyBtn = nullptr;
static HWND g_hwndTraceList = nullptr;
static HWND g_hwndTraceInfo = nullptr;
static uint64_t g_lastTraceUiVersion = UINT64_MAX;
static HWND g_hwndExplorerTree = nullptr;
static std::unordered_map<HTREEITEM, int> g_explorerSourceItemMap;
static HTREEITEM g_explorerStartupItem = nullptr;
static HWND g_hwndRegEdit = nullptr;
static HWND g_hwndRegWriteBtn = nullptr;
static WNDPROC g_origRegEditProc = nullptr;
static WNDPROC g_origRegListProc = nullptr;
static bool g_regEditActive = false;
static bool g_regEditIsFlag = false;
static bool g_regEditEditable = true;
static std::string g_regEditName;
static int g_regEditBitWidth = 32;
static HWND g_hwndDisasm = nullptr;
static HWND g_hwndOutput = nullptr;
static HWND g_hwndMemView = nullptr;
static HWND g_hwndMemAddr = nullptr;
static HWND g_hwndMemGo = nullptr;
static HWND g_hwndFileCombo = nullptr;
static HWND g_hwndAddFileBtn = nullptr;
static HWND g_hwndRemFileBtn = nullptr;
static HWND g_hwndRunModeCombo = nullptr;
static HWND g_hwndLangCombo = nullptr;
static HWND g_hwndSpeedCombo = nullptr;
static HWND g_hwndHelpHoverBtn = nullptr;
static HWND g_hwndTooltip = nullptr;
static HWND g_hwndHelpBtnTip = nullptr;
static bool g_hoverHelpMode = false;
static int g_runSpeedMode =
    3; // 0=0.5Hz,1=1Hz,2=2Hz,3=4Hz,4=8Hz,5=16Hz,6=32Hz,7=Realtime,8=Custom
static int g_prevSpeedMode = 3;
static double g_customSpeedHz = 4.0;
static constexpr double kMinSpeedHz = 0.0001;
static constexpr double kMaxSpeedHz = 1000000000.0; // 1 GHz
static double g_stepAccumulator = 0.0;
static double g_effectiveRunHz = 0.0;
static std::chrono::steady_clock::time_point g_lastRunTick{};

static std::string formatFreqHz(double hz) {
  char buf[64];
  if (hz >= 1e9)
    std::snprintf(buf, sizeof(buf), "%.4g GHz", hz / 1e9);
  else if (hz >= 1e6)
    std::snprintf(buf, sizeof(buf), "%.4g MHz", hz / 1e6);
  else if (hz >= 1e3)
    std::snprintf(buf, sizeof(buf), "%.4g kHz", hz / 1e3);
  else if (hz >= 1.0)
    std::snprintf(buf, sizeof(buf), "%.4g Hz", hz);
  else
    std::snprintf(buf, sizeof(buf), "%.6g Hz", hz);
  return buf;
}

static bool parseFreqHz(const std::string &raw, double &outHz) {
  std::string s = raw;
  s.erase(s.begin(), std::find_if(s.begin(), s.end(), [](unsigned char c) {
            return !std::isspace(c);
          }));
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())))
    s.pop_back();
  if (s.empty())
    return false;
  char *endp = nullptr;
  double val = std::strtod(s.c_str(), &endp);
  if (endp == s.c_str() || !std::isfinite(val) || val <= 0.0)
    return false;
  std::string unit(endp);
  unit.erase(unit.begin(),
             std::find_if(unit.begin(), unit.end(),
                          [](unsigned char c) { return !std::isspace(c); }));
  while (!unit.empty() && std::isspace(static_cast<unsigned char>(unit.back())))
    unit.pop_back();
  std::transform(unit.begin(), unit.end(), unit.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  double mul = 1.0;
  if (unit.empty() || unit == "hz")
    mul = 1.0;
  else if (unit == "k" || unit == "khz")
    mul = 1e3;
  else if (unit == "m" || unit == "mhz")
    mul = 1e6;
  else if (unit == "g" || unit == "ghz")
    mul = 1e9;
  else
    return false;
  double hz = val * mul;
  if (!std::isfinite(hz) || hz < kMinSpeedHz || hz > kMaxSpeedHz)
    return false;
  outHz = hz;
  return true;
}

static double getTargetSpeedHz(const bopcore::IMcuEngine *eng) {
  switch (g_runSpeedMode) {
  case 0:
    return 0.5;
  case 1:
    return 1.0;
  case 2:
    return 2.0;
  case 3:
    return 4.0;
  case 4:
    return 8.0;
  case 5:
    return 16.0;
  case 6:
    return 32.0;
  case 7:
    return eng ? std::max(kMinSpeedHz, static_cast<double>(eng->clockHz()))
               : 1000000.0;
  case 8:
    return std::clamp(g_customSpeedHz, kMinSpeedHz, kMaxSpeedHz);
  default:
    return 4.0;
  }
}

static UINT getRunTimerMs(const bopcore::IMcuEngine *eng) {
  double hz = getTargetSpeedHz(eng);
  if (hz >= 32.0)
    return 15;
  double ms = 1000.0 / std::max(hz, kMinSpeedHz);
  if (ms > 250.0)
    return 250;
  if (ms < 15.0)
    return 15;
  return static_cast<UINT>(ms);
}

static HMODULE g_hScintilla = nullptr;
static HMODULE g_hLexilla = nullptr;
static Lexilla::CreateLexerFn g_createLexer = nullptr;
static EditorLang g_currentLang = LANG_ASM;

static HFONT g_fontUi = nullptr;
static HFONT g_fontUiBold = nullptr;
static HFONT g_fontMono = nullptr;

static std::unique_ptr<bopcore::IMcuEngine> g_engine;
static std::vector<std::unique_ptr<bopcore::IMcuEngine>> g_extraEngines;
static std::vector<bopcore::McuDatasheet> g_extraDatasheets;
static bopcore::BridgeManager g_bridge;
static bopcore::CircuitSimulator g_circuitSim;
static bopcore::NgspiceBackend g_ngspice;
static bopcore::KeyboardMatrix g_matrix;
static bopcore::BopProject g_project;
static bopcore::McuDatasheet g_activeDatasheet;
static bopcore::AssembleOutput g_asmOut;
static std::string g_startupFilePath;
static bool g_runAllFiles = false;
static bool g_startupOpenCircuit = false;
static bool g_startupRun = false;
static std::unordered_map<uint32_t, int> g_addrToLineMap;
static std::unordered_map<int, uint32_t> g_lineToAddrMap;
static std::unordered_set<uint32_t> g_breakpoints;
static bopcore::DebugController g_debugCtrl;
static std::string g_currentFile;
static bool g_dirty = false;
static bool g_running = false;
static bool g_debugMode = false;

static void syncDebugHookAttachment() {
  bopcore::IDebugHook *hook = g_debugMode ? &g_debugCtrl : nullptr;
  if (g_engine)
    g_engine->setDebugHook(hook);
  for (auto &ee : g_extraEngines) {
    if (ee)
      ee->setDebugHook(hook);
  }
}
static bool g_cpsrExpanded = true;
static bool g_coreExpanded = true;
static uint32_t g_memViewBase = 0x40000000;
static int g_disasmScroll = 0;
static int g_memScroll = 0;

struct RegChangeEntry {
  uint64_t step = 0;
  uint32_t pc = 0;
  int line = -1;
  uint32_t prev = 0;
  uint32_t value = 0;
};

struct RegTraceStore {
  uint64_t stepCount = 0;
  uint64_t version = 0;
  std::unordered_map<std::string, uint32_t> lastValues;
  std::unordered_map<std::string, std::vector<RegChangeEntry>> history;
  static constexpr size_t kMaxEntriesPerReg = 4096;

  void clear() {
    stepCount = 0;
    lastValues.clear();
    history.clear();
    ++version;
  }

  void seed(const bopcore::IMcuEngine *eng) {
    clear();
    if (!eng)
      return;
    for (const auto &r : eng->getRegisters()) {
      lastValues[r.name] = r.value;
    }
    ++version;
  }

  void recordStep(const bopcore::IMcuEngine *eng, uint32_t prevPc,
                  int prevLine) {
    if (!eng)
      return;
    ++stepCount;
    bool any = false;
    for (const auto &r : eng->getRegisters()) {
      auto it = lastValues.find(r.name);
      if (it == lastValues.end() || it->second != r.value) {
        uint32_t oldVal = (it == lastValues.end()) ? 0 : it->second;
        auto &vec = history[r.name];
        if (vec.size() >= kMaxEntriesPerReg)
          vec.erase(vec.begin());
        vec.push_back({stepCount, prevPc, prevLine, oldVal, r.value});
        lastValues[r.name] = r.value;
        any = true;
      }
    }
    if (any || (stepCount & 0x3Fu) == 0)
      ++version;
  }

  size_t totalChanges() const {
    size_t n = 0;
    for (const auto &kv : history)
      n += kv.second.size();
    return n;
  }
};

static RegTraceStore g_regTrace;

static int lineForAddr(uint32_t addr) {
  auto it = g_addrToLineMap.find(addr);
  return (it != g_addrToLineMap.end()) ? it->second : -1;
}

[[maybe_unused]] static void showRegisterTraceDialog(HWND owner) {
  struct TraceRow {
    std::string reg;
    RegChangeEntry e;
  };
  struct TraceDlgState {
    bool done = false;
    HWND hCombo = nullptr;
    HWND hList = nullptr;
    HWND hInfo = nullptr;
    HFONT hFont = nullptr;
    HFONT hMono = nullptr;
    std::vector<TraceRow> shown;
  } st;

  auto populate = [&](HWND hwnd) {
    (void)hwnd;
    char selBuf[64] = "ALL";
    int sel = static_cast<int>(SendMessageA(st.hCombo, CB_GETCURSEL, 0, 0));
    if (sel > 0) {
      SendMessageA(st.hCombo, CB_GETLBTEXT, static_cast<WPARAM>(sel),
                   reinterpret_cast<LPARAM>(selBuf));
    }
    bool all = (sel <= 0);
    st.shown.clear();
    for (const auto &kv : g_regTrace.history) {
      if (!all && kv.first != selBuf)
        continue;
      for (const auto &e : kv.second) {
        st.shown.push_back({kv.first, e});
      }
    }
    std::sort(st.shown.begin(), st.shown.end(),
              [](const TraceRow &a, const TraceRow &b) {
                if (a.e.step != b.e.step)
                  return a.e.step < b.e.step;
                return a.reg < b.reg;
              });

    ListView_DeleteAllItems(st.hList);
    for (size_t i = 0; i < st.shown.size(); ++i) {
      const auto &tr = st.shown[i];
      LVITEMA it{};
      it.mask = LVIF_TEXT;
      it.iItem = static_cast<int>(i);
      it.pszText = const_cast<char *>(tr.reg.c_str());
      ListView_InsertItem(st.hList, &it);

      char b[64];
      std::snprintf(b, sizeof(b), "%llu",
                    static_cast<unsigned long long>(tr.e.step));
      ListView_SetItemText(st.hList, static_cast<int>(i), 1, b);
      if (tr.e.line >= 0)
        std::snprintf(b, sizeof(b), "%d", tr.e.line + 1);
      else
        std::snprintf(b, sizeof(b), "-");
      ListView_SetItemText(st.hList, static_cast<int>(i), 2, b);
      std::snprintf(b, sizeof(b), "0x%08X", tr.e.pc);
      ListView_SetItemText(st.hList, static_cast<int>(i), 3, b);
      std::snprintf(b, sizeof(b), "0x%08X", tr.e.prev);
      ListView_SetItemText(st.hList, static_cast<int>(i), 4, b);
      std::snprintf(b, sizeof(b), "0x%08X", tr.e.value);
      ListView_SetItemText(st.hList, static_cast<int>(i), 5, b);
    }

    char info[192];
    std::snprintf(info, sizeof(info),
                  "Mode: %s  |  Steps: %llu  |  Changes shown: %zu  |  "
                  "Total stored: %zu",
                  g_debugMode ? "DEBUG ON" : "DEBUG OFF",
                  static_cast<unsigned long long>(g_regTrace.stepCount),
                  st.shown.size(), g_regTrace.totalChanges());
    SetWindowTextA(st.hInfo, info);
  };

  static bool reg = false;
  static auto dlgProc = [](HWND hwnd, UINT msg, WPARAM wParam,
                           LPARAM lParam) -> LRESULT {
    auto *p = reinterpret_cast<TraceDlgState *>(
        GetWindowLongPtrA(hwnd, GWLP_USERDATA));
    if (msg == WM_CREATE) {
      auto *cs = reinterpret_cast<CREATESTRUCTA *>(lParam);
      SetWindowLongPtrA(hwnd, GWLP_USERDATA,
                        reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
      return 0;
    }
    if (!p)
      return DefWindowProcA(hwnd, msg, wParam, lParam);
    if (msg == WM_COMMAND) {
      int id = LOWORD(wParam);
      int code = HIWORD(wParam);
      if (id == 9001 && code == CBN_SELCHANGE) {
        PostMessageA(hwnd, WM_APP + 1, 0, 0);
        return 0;
      }
      if (id == 9002) { // Clear
        g_regTrace.seed(g_engine.get());
        PostMessageA(hwnd, WM_APP + 1, 0, 0);
        return 0;
      }
      if (id == 9003) { // Copy CSV
        std::ostringstream ss;
        ss << "reg,step,line,pc,prev,new\r\n";
        for (const auto &tr : p->shown) {
          char pc[16], pr[16], nw[16];
          std::snprintf(pc, sizeof(pc), "0x%08X", tr.e.pc);
          std::snprintf(pr, sizeof(pr), "0x%08X", tr.e.prev);
          std::snprintf(nw, sizeof(nw), "0x%08X", tr.e.value);
          ss << tr.reg << "," << tr.e.step << ","
             << (tr.e.line >= 0 ? tr.e.line + 1 : -1) << "," << pc << "," << pr
             << "," << nw << "\r\n";
        }
        std::string out = ss.str();
        if (OpenClipboard(hwnd)) {
          EmptyClipboard();
          HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, out.size() + 1);
          if (hMem) {
            void *dst = GlobalLock(hMem);
            if (dst) {
              std::memcpy(dst, out.c_str(), out.size() + 1);
              GlobalUnlock(hMem);
              SetClipboardData(CF_TEXT, hMem);
            } else {
              GlobalFree(hMem);
            }
          }
          CloseClipboard();
        }
        return 0;
      }
      if (id == IDOK || id == IDCANCEL || id == 9004) {
        p->done = true;
        DestroyWindow(hwnd);
        return 0;
      }
    }
    if (msg == WM_CLOSE) {
      p->done = true;
      DestroyWindow(hwnd);
      return 0;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
  };
  if (!reg) {
    WNDCLASSA wc{};
    wc.lpfnWndProc = dlgProc;
    wc.hInstance = g_hInst;
    wc.lpszClassName = "BopCoreRegTraceDlg";
    wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    RegisterClassA(&wc);
    reg = true;
  }

  RECT pr{};
  GetWindowRect(owner, &pr);
  int w = 700, h = 440;
  HWND hwnd = CreateWindowExA(WS_EX_DLGMODALFRAME, "BopCoreRegTraceDlg",
                              "Register Trace History (Debug Mode)",
                              WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                              pr.left + ((pr.right - pr.left) - w) / 2,
                              pr.top + ((pr.bottom - pr.top) - h) / 2, w, h,
                              owner, nullptr, g_hInst, &st);
  st.hFont =
      CreateFontA(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                  OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                  DEFAULT_PITCH, "Segoe UI");
  st.hMono =
      CreateFontA(-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                  OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                  FIXED_PITCH, "Consolas");

  HWND lbl = CreateWindowA("STATIC", "Register:", WS_CHILD | WS_VISIBLE, 12, 13,
                           62, 20, hwnd, nullptr, g_hInst, nullptr);
  SendMessageA(lbl, WM_SETFONT, reinterpret_cast<WPARAM>(st.hFont), TRUE);

  st.hCombo = CreateWindowA(
      "COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL, 76,
      10, 120, 240, hwnd, reinterpret_cast<HMENU>(9001), g_hInst, nullptr);
  SendMessageA(st.hCombo, WM_SETFONT, reinterpret_cast<WPARAM>(st.hFont), TRUE);
  SendMessageA(st.hCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>("ALL"));
  std::vector<std::string> regNames;
  for (const auto &kv : g_regTrace.history)
    regNames.push_back(kv.first);
  std::sort(regNames.begin(), regNames.end());
  for (const auto &rn : regNames)
    SendMessageA(st.hCombo, CB_ADDSTRING, 0,
                 reinterpret_cast<LPARAM>(rn.c_str()));
  SendMessageA(st.hCombo, CB_SETCURSEL, 0, 0);

  HWND bClr = CreateWindowA(
      "BUTTON", "Clear Trace", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 210, 9,
      96, 24, hwnd, reinterpret_cast<HMENU>(9002), g_hInst, nullptr);
  SendMessageA(bClr, WM_SETFONT, reinterpret_cast<WPARAM>(st.hFont), TRUE);
  HWND bCsv = CreateWindowA(
      "BUTTON", "Copy CSV", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 314, 9, 86,
      24, hwnd, reinterpret_cast<HMENU>(9003), g_hInst, nullptr);
  SendMessageA(bCsv, WM_SETFONT, reinterpret_cast<WPARAM>(st.hFont), TRUE);
  HWND bCls = CreateWindowA(
      "BUTTON", "Close", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, 604, 9, 78,
      24, hwnd, reinterpret_cast<HMENU>(9004), g_hInst, nullptr);
  SendMessageA(bCls, WM_SETFONT, reinterpret_cast<WPARAM>(st.hFont), TRUE);

  st.hList = CreateWindowExA(WS_EX_CLIENTEDGE, WC_LISTVIEWA, "",
                             WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL,
                             12, 42, 670, 336, hwnd, nullptr, g_hInst, nullptr);
  ListView_SetExtendedListViewStyle(st.hList,
                                    LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
  SendMessageA(st.hList, WM_SETFONT, reinterpret_cast<WPARAM>(st.hMono), TRUE);
  const char *cols[] = {"Reg", "Step", "Line", "PC", "Prev", "New"};
  int widths[] = {76, 70, 62, 118, 126, 126};
  for (int i = 0; i < 6; ++i) {
    LVCOLUMNA c{};
    c.mask = LVCF_TEXT | LVCF_WIDTH;
    c.pszText = const_cast<char *>(cols[i]);
    c.cx = widths[i];
    ListView_InsertColumn(st.hList, i, &c);
  }

  st.hInfo = CreateWindowA("STATIC", "", WS_CHILD | WS_VISIBLE, 12, 384, 670,
                           20, hwnd, nullptr, g_hInst, nullptr);
  SendMessageA(st.hInfo, WM_SETFONT, reinterpret_cast<WPARAM>(st.hFont), TRUE);

  populate(hwnd);
  EnableWindow(owner, FALSE);
  MSG msg;
  while (!st.done && GetMessageA(&msg, nullptr, 0, 0)) {
    if (msg.hwnd == hwnd && msg.message == WM_APP + 1) {
      populate(hwnd);
      continue;
    }
    if (!IsDialogMessageA(hwnd, &msg)) {
      TranslateMessage(&msg);
      DispatchMessageA(&msg);
    }
  }
  if (st.hFont)
    DeleteObject(st.hFont);
  if (st.hMono)
    DeleteObject(st.hMono);
  EnableWindow(owner, TRUE);
  SetForegroundWindow(owner);
}

// DPI scaling state (96 = 100%, 144 = 150%, 192 = 200%)
static int g_dpi = 96;
static inline int S(int px) { return MulDiv(px, g_dpi, 96); }

static bool promptCustomSpeedHz(HWND owner, double currentHz, double mcuHz,
                                double &outHz) {
  struct DlgState {
    bool done = false;
    bool accepted = false;
    double value = 4.0;
    double mcuHz = 1.0;
    HWND edit = nullptr;
    HWND err = nullptr;
  } st;
  st.value = currentHz;
  st.mcuHz = mcuHz;

  static bool reg = false;
  if (!reg) {
    WNDCLASSA wc{};
    wc.lpfnWndProc = [](HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) -> LRESULT {
      auto *s =
          reinterpret_cast<DlgState *>(GetWindowLongPtrA(hwnd, GWLP_USERDATA));
      switch (msg) {
      case WM_CREATE: {
        auto *cs = reinterpret_cast<CREATESTRUCTA *>(lp);
        s = static_cast<DlgState *>(cs->lpCreateParams);
        SetWindowLongPtrA(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));
        break;
      }
      case WM_COMMAND:
        if (s && LOWORD(wp) == IDOK) {
          char buf[128] = "";
          GetWindowTextA(s->edit, buf, sizeof(buf));
          double parsed = 0.0;
          if (!parseFreqHz(buf, parsed)) {
            SetWindowTextA(
                s->err,
                "Enter 0.0001 Hz to 1 GHz (supports Hz, kHz, MHz, GHz).");
            return 0;
          }
          s->value = parsed;
          s->accepted = true;
          s->done = true;
          DestroyWindow(hwnd);
          return 0;
        }
        if (s && LOWORD(wp) == IDCANCEL) {
          s->done = true;
          DestroyWindow(hwnd);
          return 0;
        }
        break;
      case WM_CLOSE:
        if (s)
          s->done = true;
        DestroyWindow(hwnd);
        return 0;
      }
      return DefWindowProcA(hwnd, msg, wp, lp);
    };
    wc.hInstance = g_hInst;
    wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = "BopCoreCustomSpeedDlg";
    RegisterClassA(&wc);
    reg = true;
  }

  int w = S(420), h = S(198);
  RECT pr{};
  GetWindowRect(owner, &pr);
  int x = pr.left + (pr.right - pr.left - w) / 2;
  int y = pr.top + (pr.bottom - pr.top - h) / 2;

  HWND dlg = CreateWindowExA(WS_EX_DLGMODALFRAME, "BopCoreCustomSpeedDlg",
                             "Custom Execution Speed",
                             WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE, x,
                             y, w, h, owner, nullptr, g_hInst, &st);

  std::string info = "Target MCU nominal clock: " + formatFreqHz(mcuHz) +
                     "\r\nRange: 0.0001 Hz to 1 GHz (overclocking runs up to "
                     "host CPU limit).";
  HWND hLbl =
      CreateWindowA("STATIC", info.c_str(), WS_CHILD | WS_VISIBLE, S(16), S(14),
                    S(380), S(36), dlg, nullptr, g_hInst, nullptr);
  SendMessageA(hLbl, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontUi), TRUE);

  std::string defText = formatFreqHz(currentHz);
  st.edit =
      CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", defText.c_str(),
                      WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, S(16), S(56),
                      S(376), S(26), dlg, nullptr, g_hInst, nullptr);
  SendMessageA(st.edit, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontMono), TRUE);
  SendMessageA(st.edit, EM_SETSEL, 0, -1);

  st.err = CreateWindowA("STATIC", "", WS_CHILD | WS_VISIBLE, S(16), S(88),
                         S(376), S(20), dlg, nullptr, g_hInst, nullptr);
  SendMessageA(st.err, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontUi), TRUE);

  HWND hOk = CreateWindowA(
      "BUTTON", "OK", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, S(214), S(118),
      S(84), S(28), dlg, reinterpret_cast<HMENU>(IDOK), g_hInst, nullptr);
  SendMessageA(hOk, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontUi), TRUE);

  HWND hCancel = CreateWindowA(
      "BUTTON", "Cancel", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, S(308), S(118),
      S(84), S(28), dlg, reinterpret_cast<HMENU>(IDCANCEL), g_hInst, nullptr);
  SendMessageA(hCancel, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontUi), TRUE);

  EnableWindow(owner, FALSE);
  SetFocus(st.edit);

  MSG msg;
  while (!st.done && GetMessageA(&msg, nullptr, 0, 0)) {
    if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN) {
      SendMessageA(dlg, WM_COMMAND, IDOK, 0);
      continue;
    }
    if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
      SendMessageA(dlg, WM_COMMAND, IDCANCEL, 0);
      continue;
    }
    TranslateMessage(&msg);
    DispatchMessageA(&msg);
  }

  EnableWindow(owner, TRUE);
  SetForegroundWindow(owner);
  if (st.accepted) {
    outHz = st.value;
    return true;
  }
  return false;
}

// Layout dimensions (logical 96-DPI base values)
enum MainPaneId {
  PANE_REGS = 0,
  PANE_EDITOR = 1,
  PANE_DISASM = 2,
  PANE_OUTPUT = 3,
  PANE_MEMORY = 4
};
enum { WM_START_PANE_DRAG = WM_USER + 50 };

static int g_paneOrder[5] = {PANE_REGS, PANE_EDITOR, PANE_DISASM, PANE_MEMORY,
                             PANE_OUTPUT};
static int g_leftPaneW = 280;
static int g_rightPaneW = 480;
static int g_bottomPaneH = 200;
static double g_centerSplit = 0.55; // editor vs disassembly (when shown)
static double g_bottomSplit = 0.42; // memory vs build output

enum DragMode {
  DRAG_NONE = 0,
  DRAG_SPLIT_LEFT = 1,
  DRAG_SPLIT_CENTER = 2,
  DRAG_SPLIT_HORIZ = 3,
  DRAG_SPLIT_BOT = 4,
  DRAG_PANE_SWAP = 5,
  DRAG_SPLIT_RIGHT = 6
};
static int g_dragMode = DRAG_NONE;
static int g_dragSourceSlot = -1;

static void enableDpiAwareness() {
  HMODULE hUser = GetModuleHandleA("user32.dll");
  if (hUser) {
    using SetCtxFn = BOOL(WINAPI *)(HANDLE);
    auto fn = reinterpret_cast<SetCtxFn>(reinterpret_cast<void *>(
        GetProcAddress(hUser, "SetProcessDpiAwarenessContext")));
    if (fn && fn(reinterpret_cast<HANDLE>(
                  -4))) { // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
      return;
    }
    using SetAwareFn = BOOL(WINAPI *)(void);
    auto fn2 = reinterpret_cast<SetAwareFn>(
        reinterpret_cast<void *>(GetProcAddress(hUser, "SetProcessDPIAware")));
    if (fn2)
      fn2();
  }
}

static int queryWindowDpi(HWND hwnd) {
  HMODULE hUser = GetModuleHandleA("user32.dll");
  if (hUser) {
    using GetDpiFn = UINT(WINAPI *)(HWND);
    auto fn = reinterpret_cast<GetDpiFn>(
        reinterpret_cast<void *>(GetProcAddress(hUser, "GetDpiForWindow")));
    if (fn && hwnd) {
      UINT d = fn(hwnd);
      if (d >= 72)
        return static_cast<int>(d);
    }
  }
  HDC hdc = GetDC(hwnd);
  int d = GetDeviceCaps(hdc, LOGPIXELSY);
  ReleaseDC(hwnd, hdc);
  return (d >= 72) ? d : 96;
}

static void createScaledFonts() {
  if (g_fontUi)
    DeleteObject(g_fontUi);
  if (g_fontUiBold)
    DeleteObject(g_fontUiBold);
  if (g_fontMono)
    DeleteObject(g_fontMono);

  g_fontUi = CreateFontA(
      -MulDiv(g_uiFontPt, g_dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
      DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
      CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Segoe UI");
  g_fontUiBold = CreateFontA(
      -MulDiv(g_uiFontPt, g_dpi, 72), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
      DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
      CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Segoe UI");
  g_fontMono = CreateFontA(
      -MulDiv(g_monoFontPt, g_dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
      DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
      CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, "Consolas");
}

// ============================================================================
// Scintilla Helper & Syntax Highlighting Configuration
// ============================================================================
static inline LRESULT sci(UINT msg, WPARAM wp = 0, LPARAM lp = 0) {
  if (!g_hwndEditor)
    return 0;
  return SendMessageA(g_hwndEditor, msg, wp, lp);
}

static void sciSetStyle(int style, COLORREF fore,
                        COLORREF back = RGB(255, 255, 255), bool bold = false,
                        bool italic = false) {
  sci(SCI_STYLESETFORE, style, fore);
  sci(SCI_STYLESETBACK, style, back);
  sci(SCI_STYLESETBOLD, style, bold ? 1 : 0);
  sci(SCI_STYLESETITALIC, style, italic ? 1 : 0);
}

static void applyEditorLanguage(EditorLang lang) {
  g_currentLang = lang;
  if (g_hwndLangCombo) {
    SendMessageA(g_hwndLangCombo, CB_SETCURSEL, static_cast<WPARAM>(lang), 0);
  }

  sci(SCI_STYLESETFONT, STYLE_DEFAULT, reinterpret_cast<LPARAM>("Consolas"));
  sci(SCI_STYLESETSIZE, STYLE_DEFAULT, 10);
  sci(SCI_STYLESETFORE, STYLE_DEFAULT, RGB(0, 0, 0));
  sci(SCI_STYLESETBACK, STYLE_DEFAULT, RGB(255, 255, 255));
  sci(SCI_STYLECLEARALL);

  // Line number margin style
  sci(SCI_STYLESETFORE, STYLE_LINENUMBER, RGB(115, 115, 115));
  sci(SCI_STYLESETBACK, STYLE_LINENUMBER, RGB(240, 240, 240));
  sci(SCI_STYLESETFONT, STYLE_LINENUMBER, reinterpret_cast<LPARAM>("Consolas"));
  sci(SCI_STYLESETSIZE, STYLE_LINENUMBER, 9);

  if (!g_createLexer)
    return;

  if (lang == LANG_ASM) {
    sci(SCI_SETILEXER, 0, reinterpret_cast<LPARAM>(g_createLexer("asm")));
    sci(SCI_SETPROPERTY,
        reinterpret_cast<WPARAM>("lexer.asm.comment.delimiter"),
        reinterpret_cast<LPARAM>(";"));

    // Keywords 0: ARM7TDMI CPU Instructions (including conditional/S forms)
    static const char *kArmIns =
        "mov movs moveq movne movgt movlt movge movle movcs movcc movmi movpl "
        "mvn mvns "
        "add adds addeq addne addgt addlt addge addle adc adcs "
        "sub subs subeq subne subgt sublt subge suble rsb rsbs sbc sbcs rsc "
        "rscs "
        "and ands orr orrs eor eors bic bics tst teq cmp cmn "
        "mul muls mla mlas umull umlal smull smlal "
        "b bl bx beq bne bgt blt bge ble bhi bls bcs bcc bhs blo bmi bpl bvs "
        "bvc bal bleq blne "
        "ldr ldrb ldrh ldrsb ldrsh ldreq ldrne ldrgt ldrlt "
        "str strb strh streq strne strgt strlt "
        "ldm ldmia ldmib ldmda ldmdb ldmfd ldmed ldmfa ldmea "
        "stm stmia stmib stmda stmdb stmfd stmed stmfa stmea "
        "push pop swp swpb mrs msr swi nop adr";
    // Keywords 1: Barrel shifts / math ops
    static const char *kArmShift = "lsl lsr asr ror rrx";
    // Keywords 2: ARM7TDMI Registers
    static const char *kArmRegs =
        "r0 r1 r2 r3 r4 r5 r6 r7 r8 r9 r10 r11 r12 r13 r14 r15 "
        "sp lr pc sl fp ip cpsr spsr cpsr_c cpsr_f cpsr_cxsf spsr_cxsf";
    // Keywords 3: Keil ARMASM & GNU Directives
    static const char *kArmDirs =
        "area entry end export import extern equ rn dcd dcw dcb space fill "
        "align ltorg "
        "code readonly data readwrite global .text .data .word .hword .byte "
        ".ascii .asciz .space .align .end .equ .global";
    // Keywords 4: LPC2148 Peripheral Registers
    static const char *kLpcPeriph =
        "pinsel0 pinsel1 pinsel2 iopin0 ioset0 iodir0 ioclr0 iopin1 ioset1 "
        "iodir1 ioclr1 "
        "io0pin io0set io0dir io0clr io1pin io1set io1dir io1clr "
        "fio0dir fio0mask fio0pin fio0set fio0clr fio1dir fio1mask fio1pin "
        "fio1set fio1clr "
        "u0rbr u0thr u0dll u0ier u0dlm u0iir u0fcr u0lcr u0lsr u0scr "
        "t0ir t0tcr t0tc t0pr t0pc t0mcr t0mr0 pll0con pll0cfg pll0stat "
        "pll0feed vpbdiv mamcr mamtim";

    sci(SCI_SETKEYWORDS, 0, reinterpret_cast<LPARAM>(kArmIns));
    sci(SCI_SETKEYWORDS, 1, reinterpret_cast<LPARAM>(kArmShift));
    sci(SCI_SETKEYWORDS, 2, reinterpret_cast<LPARAM>(kArmRegs));
    sci(SCI_SETKEYWORDS, 3, reinterpret_cast<LPARAM>(kArmDirs));
    sci(SCI_SETKEYWORDS, 4, reinterpret_cast<LPARAM>(kLpcPeriph));

    sciSetStyle(SCE_ASM_COMMENT, RGB(0, 128, 0), RGB(255, 255, 255), false,
                true);
    sciSetStyle(SCE_ASM_COMMENTBLOCK, RGB(0, 128, 0), RGB(255, 255, 255), false,
                true);
    sciSetStyle(SCE_ASM_COMMENTDIRECTIVE, RGB(0, 128, 0), RGB(255, 255, 255),
                false, true);
    sciSetStyle(SCE_ASM_NUMBER, RGB(180, 75, 0), RGB(255, 255, 255), false,
                false);
    sciSetStyle(SCE_ASM_STRING, RGB(163, 21, 21), RGB(255, 255, 255), false,
                false);
    sciSetStyle(SCE_ASM_CHARACTER, RGB(163, 21, 21), RGB(255, 255, 255), false,
                false);
    sciSetStyle(SCE_ASM_OPERATOR, RGB(60, 60, 60), RGB(255, 255, 255), true,
                false);
    sciSetStyle(SCE_ASM_CPUINSTRUCTION, RGB(0, 0, 205), RGB(255, 255, 255),
                true, false);
    sciSetStyle(SCE_ASM_MATHINSTRUCTION, RGB(0, 95, 180), RGB(255, 255, 255),
                true, false);
    sciSetStyle(SCE_ASM_REGISTER, RGB(160, 0, 0), RGB(255, 255, 255), true,
                false);
    sciSetStyle(SCE_ASM_DIRECTIVE, RGB(128, 0, 128), RGB(255, 255, 255), true,
                false);
    sciSetStyle(SCE_ASM_DIRECTIVEOPERAND, RGB(0, 115, 125), RGB(255, 255, 255),
                true, false);
  } else if (lang == LANG_C) {
    sci(SCI_SETILEXER, 0, reinterpret_cast<LPARAM>(g_createLexer("cpp")));
    static const char *kCWords =
        "auto break case char const continue default do double else enum "
        "extern float for goto if "
        "inline int long register restrict return short signed sizeof static "
        "struct switch typedef "
        "union unsigned void volatile while __irq __asm __inline bool true "
        "false uint8_t uint16_t uint32_t int32_t";
    static const char *kLpcC =
        "PINSEL0 PINSEL1 PINSEL2 IO0PIN IO0SET IO0DIR IO0CLR IO1PIN IO1SET "
        "IO1DIR IO1CLR "
        "IOPIN0 IOSET0 IODIR0 IOCLR0 IOPIN1 IOSET1 IODIR1 IOCLR1 "
        "FIO0DIR FIO0MASK FIO0PIN FIO0SET FIO0CLR FIO1DIR FIO1MASK FIO1PIN "
        "FIO1SET FIO1CLR "
        "U0RBR U0THR U0DLL U0IER U0DLM U0IIR U0FCR U0LCR U0LSR U0SCR "
        "T0IR T0TCR T0TC T0PR T0PC T0MCR T0MR0 T1IR T1TCR T1TC T1PR T1PC T1MCR "
        "T1MR0 "
        "PLL0CON PLL0CFG PLL0STAT PLL0FEED PLL1CON PLL1CFG PLL1STAT PLL1FEED "
        "VPBDIV MAMCR MAMTIM VICIRQStatus VICIntEnable VICIntEnClr VICVectAddr "
        "VICVectCntl0 AD0CR AD0GDR DACR";
    sci(SCI_SETKEYWORDS, 0, reinterpret_cast<LPARAM>(kCWords));
    sci(SCI_SETKEYWORDS, 1, reinterpret_cast<LPARAM>(kLpcC));

    sciSetStyle(SCE_C_COMMENT, RGB(0, 128, 0), RGB(255, 255, 255), false, true);
    sciSetStyle(SCE_C_COMMENTLINE, RGB(0, 128, 0), RGB(255, 255, 255), false,
                true);
    sciSetStyle(SCE_C_COMMENTDOC, RGB(0, 128, 0), RGB(255, 255, 255), false,
                true);
    sciSetStyle(SCE_C_NUMBER, RGB(180, 75, 0), RGB(255, 255, 255), false,
                false);
    sciSetStyle(SCE_C_STRING, RGB(163, 21, 21), RGB(255, 255, 255), false,
                false);
    sciSetStyle(SCE_C_CHARACTER, RGB(163, 21, 21), RGB(255, 255, 255), false,
                false);
    sciSetStyle(SCE_C_PREPROCESSOR, RGB(128, 0, 128), RGB(255, 255, 255), true,
                false);
    sciSetStyle(SCE_C_WORD, RGB(0, 0, 205), RGB(255, 255, 255), true, false);
    sciSetStyle(SCE_C_WORD2, RGB(0, 115, 125), RGB(255, 255, 255), true, false);
    sciSetStyle(SCE_C_OPERATOR, RGB(40, 40, 40), RGB(255, 255, 255), false,
                false);
  } else if (lang == LANG_PYTHON) {
    sci(SCI_SETILEXER, 0, reinterpret_cast<LPARAM>(g_createLexer("python")));
    static const char *kPyWords =
        "and as assert break class continue def del elif else except False "
        "finally for from global if import in is lambda None nonlocal not or "
        "pass raise return True try while with yield async await";
    static const char *kPyMcu =
        "machine Pin ADC PWM SPI I2C UART Timer RTC WDT utime time network "
        "bluetooth ubluetooth micropython const bytearray";
    sci(SCI_SETKEYWORDS, 0, reinterpret_cast<LPARAM>(kPyWords));
    sci(SCI_SETKEYWORDS, 1, reinterpret_cast<LPARAM>(kPyMcu));
    sciSetStyle(SCE_P_COMMENTLINE, RGB(0, 128, 0), RGB(255, 255, 255), false,
                true);
    sciSetStyle(SCE_P_NUMBER, RGB(180, 75, 0));
    sciSetStyle(SCE_P_STRING, RGB(163, 21, 21));
    sciSetStyle(SCE_P_CHARACTER, RGB(163, 21, 21));
    sciSetStyle(SCE_P_WORD, RGB(0, 0, 205), RGB(255, 255, 255), true);
    sciSetStyle(SCE_P_WORD2, RGB(0, 115, 125), RGB(255, 255, 255), true);
    sciSetStyle(SCE_P_DEFNAME, RGB(121, 94, 38), RGB(255, 255, 255), true);
    sciSetStyle(SCE_P_CLASSNAME, RGB(38, 127, 153), RGB(255, 255, 255), true);
  } else if (lang == LANG_RUST) {
    sci(SCI_SETILEXER, 0, reinterpret_cast<LPARAM>(g_createLexer("rust")));
    static const char *kRsWords =
        "as async await break const continue crate dyn else enum extern false "
        "fn for if impl in let loop match mod move mut pub ref return Self "
        "self static struct super trait true type unsafe use where while";
    sci(SCI_SETKEYWORDS, 0, reinterpret_cast<LPARAM>(kRsWords));
    sciSetStyle(SCE_RUST_COMMENTLINE, RGB(0, 128, 0), RGB(255, 255, 255), false,
                true);
    sciSetStyle(SCE_RUST_COMMENTBLOCK, RGB(0, 128, 0), RGB(255, 255, 255),
                false, true);
    sciSetStyle(SCE_RUST_NUMBER, RGB(180, 75, 0));
    sciSetStyle(SCE_RUST_STRING, RGB(163, 21, 21));
    sciSetStyle(SCE_RUST_WORD, RGB(0, 0, 205), RGB(255, 255, 255), true);
    sciSetStyle(SCE_RUST_WORD2, RGB(0, 115, 125), RGB(255, 255, 255), true);
  } else if (lang == LANG_MAKEFILE) {
    sci(SCI_SETILEXER, 0, reinterpret_cast<LPARAM>(g_createLexer("makefile")));
  } else if (lang == LANG_XML) {
    sci(SCI_SETILEXER, 0, reinterpret_cast<LPARAM>(g_createLexer("xml")));
    sciSetStyle(SCE_H_TAG, RGB(0, 0, 180), RGB(255, 255, 255), true);
    sciSetStyle(SCE_H_ATTRIBUTE, RGB(180, 0, 0));
    sciSetStyle(SCE_H_DOUBLESTRING, RGB(163, 21, 21));
    sciSetStyle(SCE_H_COMMENT, RGB(0, 128, 0), RGB(255, 255, 255), false, true);
  } else if (lang == LANG_JSON) {
    sci(SCI_SETILEXER, 0, reinterpret_cast<LPARAM>(g_createLexer("json")));
    sciSetStyle(SCE_JSON_PROPERTYNAME, RGB(0, 75, 160), RGB(255, 255, 255),
                true);
    sciSetStyle(SCE_JSON_STRING, RGB(163, 21, 21));
    sciSetStyle(SCE_JSON_NUMBER, RGB(180, 75, 0));
    sciSetStyle(SCE_JSON_KEYWORD, RGB(128, 0, 128), RGB(255, 255, 255), true);
  } else {
    sci(SCI_SETILEXER, 0, 0);
  }
  sci(SCI_COLOURISE, 0, -1);
}

static EditorLang detectLanguageFromPath(const std::string &path) {
  std::string ext;
  size_t dot = path.find_last_of('.');
  if (dot != std::string::npos) {
    ext = path.substr(dot + 1);
    for (char &c : ext)
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  if (ext == "c" || ext == "h" || ext == "cpp" || ext == "hpp" || ext == "cc" ||
      ext == "ino")
    return LANG_C;
  if (ext == "py")
    return LANG_PYTHON;
  if (ext == "rs")
    return LANG_RUST;
  if (ext == "xml" || ext == "svd")
    return LANG_XML;
  if (ext == "json")
    return LANG_JSON;
  if (ext == "s" || ext == "asm" || ext == "inc" || ext == "a51" ||
      ext == "spin" || ext == "spin2")
    return LANG_ASM;
  if (ext == "mk" || ext == "ld" || ext == "sct" ||
      path.find("Makefile") != std::string::npos)
    return LANG_MAKEFILE;
  return LANG_ASM;
}

static bopcore::SourceLang editorLangToSourceLang(EditorLang el,
                                                  const std::string &code) {
  if (el == LANG_PYTHON)
    return bopcore::SourceLang::Python;
  if (el == LANG_RUST)
    return bopcore::SourceLang::Rust;
  if (el == LANG_C) {
    return (code.find("void setup(") != std::string::npos)
               ? bopcore::SourceLang::ArduinoIno
               : bopcore::SourceLang::C;
  }
  if (el == LANG_ASM)
    return bopcore::SourceLang::Asm;
  return bopcore::LangHandler::detectLanguage(code, g_currentFile);
}

static void syncEditorMarkers() {
  if (!g_hwndEditor || !g_engine)
    return;
  sci(SCI_MARKERDELETEALL, MARK_BREAKPOINT, 0);
  sci(SCI_MARKERDELETEALL, MARK_PC_ARROW, 0);
  sci(SCI_MARKERDELETEALL, MARK_PC_LINE, 0);

  for (uint32_t addr : g_breakpoints) {
    auto it = g_addrToLineMap.find(addr);
    if (it != g_addrToLineMap.end()) {
      sci(SCI_MARKERADD, it->second - 1, MARK_BREAKPOINT);
    }
  }
  if (!g_engine->isHalted()) {
    auto it = g_addrToLineMap.find(g_engine->getPC());
    if (it != g_addrToLineMap.end()) {
      int ln0 = it->second - 1;
      sci(SCI_MARKERADD, ln0, MARK_PC_ARROW);
      sci(SCI_MARKERADD, ln0, MARK_PC_LINE);
    }
  }
}

// ============================================================================
// Utility
// ============================================================================
static std::string getEditorText() {
  int len = static_cast<int>(sci(SCI_GETLENGTH, 0, 0));
  if (len <= 0)
    return "";
  std::string s(static_cast<size_t>(len) + 1, '\0');
  sci(SCI_GETTEXT, static_cast<WPARAM>(len + 1),
      reinterpret_cast<LPARAM>(&s[0]));
  s.resize(static_cast<size_t>(len));
  return s;
}

static void setEditorText(const std::string &txt) {
  sci(SCI_SETTEXT, 0, reinterpret_cast<LPARAM>(txt.c_str()));
  sci(SCI_EMPTYUNDOBUFFER);
  sci(SCI_COLOURISE, 0, -1);
  g_dirty = false;
}

static void appendOutput(const std::string &txt) {
  int len = GetWindowTextLengthA(g_hwndOutput);
  SendMessageA(g_hwndOutput, EM_SETSEL, len, len);
  SendMessageA(g_hwndOutput, EM_REPLACESEL, FALSE,
               reinterpret_cast<LPARAM>(txt.c_str()));
}

static void setOutputText(const std::string &txt) {
  SetWindowTextA(g_hwndOutput, txt.c_str());
}

static int getEditorCurrentLine() {
  Sci_Position pos = static_cast<Sci_Position>(sci(SCI_GETCURRENTPOS, 0, 0));
  return static_cast<int>(
             sci(SCI_LINEFROMPOSITION, static_cast<WPARAM>(pos), 0)) +
         1;
}

static void updateStatusBar() {
  if (!g_hwndStatus)
    return;
  if (!g_engine) {
    SendMessageA(g_hwndStatus, SB_SETTEXTA, 0,
                 reinterpret_cast<LPARAM>("Ready"));
    SendMessageA(g_hwndStatus, SB_SETTEXTA, 1,
                 reinterpret_cast<LPARAM>("No MCU selected"));
    SendMessageA(g_hwndStatus, SB_SETTEXTA, 2,
                 reinterpret_cast<LPARAM>("PC: -"));
    SendMessageA(g_hwndStatus, SB_SETTEXTA, 3,
                 reinterpret_cast<LPARAM>("States: 0"));
    SendMessageA(g_hwndStatus, SB_SETTEXTA, 4,
                 reinterpret_cast<LPARAM>("t1: 0.000000 sec"));
    Sci_Position pos = static_cast<Sci_Position>(sci(SCI_GETCURRENTPOS, 0, 0));
    int ln = static_cast<int>(
                 sci(SCI_LINEFROMPOSITION, static_cast<WPARAM>(pos), 0)) +
             1;
    int col =
        static_cast<int>(sci(SCI_GETCOLUMN, static_cast<WPARAM>(pos), 0)) + 1;
    char buf[64];
    std::snprintf(buf, sizeof(buf), "Ln %d, Col %d", ln, col);
    SendMessageA(g_hwndStatus, SB_SETTEXTA, 5, reinterpret_cast<LPARAM>(buf));
    return;
  }
  std::string haltStr = g_engine->haltReason();
  std::string runStr;
  if (g_running) {
    double tgt = getTargetSpeedHz(g_engine.get());
    double nom = static_cast<double>(std::max(1, g_engine->clockHz()));
    runStr = "Running (" + formatFreqHz(tgt);
    if (tgt > nom)
      runStr += ", OC";
    if (g_effectiveRunHz > 0.0 && tgt > 64.0)
      runStr += ", actual " + formatFreqHz(g_effectiveRunHz);
    runStr += ")...";
  }
  const char *stateStr =
      g_running ? runStr.c_str()
                : (g_engine->isHalted() ? haltStr.c_str() : "Ready");
  SendMessageA(g_hwndStatus, SB_SETTEXTA, 0,
               reinterpret_cast<LPARAM>(stateStr));
  std::string arch = g_engine->archSummary();
  SendMessageA(g_hwndStatus, SB_SETTEXTA, 1,
               reinterpret_cast<LPARAM>(arch.c_str()));

  char buf[64];
  std::snprintf(buf, sizeof(buf), "PC: 0x%08X", g_engine->getPC());
  SendMessageA(g_hwndStatus, SB_SETTEXTA, 2, reinterpret_cast<LPARAM>(buf));

  std::snprintf(buf, sizeof(buf), "States: %llu",
                static_cast<unsigned long long>(g_engine->cycles()));
  SendMessageA(g_hwndStatus, SB_SETTEXTA, 3, reinterpret_cast<LPARAM>(buf));

  double hz = static_cast<double>(std::max(1, g_engine->clockHz()));
  double sec = static_cast<double>(g_engine->cycles()) / hz;
  std::snprintf(buf, sizeof(buf), "t1: %.6f sec", sec);
  SendMessageA(g_hwndStatus, SB_SETTEXTA, 4, reinterpret_cast<LPARAM>(buf));

  Sci_Position pos = static_cast<Sci_Position>(sci(SCI_GETCURRENTPOS, 0, 0));
  int ln =
      static_cast<int>(sci(SCI_LINEFROMPOSITION, static_cast<WPARAM>(pos), 0)) +
      1;
  int col =
      static_cast<int>(sci(SCI_GETCOLUMN, static_cast<WPARAM>(pos), 0)) + 1;
  std::snprintf(buf, sizeof(buf), "Ln %d, Col %d", ln, col);
  SendMessageA(g_hwndStatus, SB_SETTEXTA, 5, reinterpret_cast<LPARAM>(buf));
}

static void refreshRegView();
static void refreshTraceTab(bool force = false);
static void refreshExplorerTree();
static void showStartupCodeViewer(HWND owner);

static void refreshAllDebugViews(bool ensurePcVisible = true) {
  if (ensurePcVisible && !g_asmOut.codeAddrs.empty() && g_engine) {
    uint32_t pc = g_engine->getPC();
    auto it = std::lower_bound(g_asmOut.codeAddrs.begin(),
                               g_asmOut.codeAddrs.end(), pc);
    if (it != g_asmOut.codeAddrs.end()) {
      int idx = static_cast<int>(it - g_asmOut.codeAddrs.begin());
      RECT rc;
      GetClientRect(g_hwndDisasm, &rc);
      int visRows = std::max(1, static_cast<int>((rc.bottom - S(22)) / S(18)));
      if (idx < g_disasmScroll || idx >= g_disasmScroll + visRows - 1) {
        g_disasmScroll = std::max(0, idx - visRows / 3);
      }
    }
  }
  refreshRegView();
  InvalidateRect(g_hwndDisasm, nullptr, FALSE);
  InvalidateRect(g_hwndMemView, nullptr, FALSE);
  if (g_leftActiveTab == 2)
    refreshTraceTab(false);
  else if (g_leftActiveTab == 0 && ensurePcVisible)
    refreshExplorerTree();
  syncEditorMarkers();
  updateStatusBar();
}

// ============================================================================
// Assembler & Debugger Actions
// ============================================================================
static void doAssemble(bool forceAllFiles = false);
static void refreshFileCombo();

static int getMcuCoreCount(const std::string &mcuId) {
  std::string id = mcuId;
  std::transform(id.begin(), id.end(), id.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  if (id == "p8x32a" || id.find("propeller") != std::string::npos)
    return 8;
  if (id == "esp32" || id == "esp32s3" || id == "rp2040" ||
      id.find("stm32h747") != std::string::npos ||
      id.find("stm32h745") != std::string::npos ||
      id.find("lpc43") != std::string::npos)
    return 2;
  return 1;
}

static void refreshFileCombo() {
  if (!g_hwndFileCombo)
    return;
  SendMessageA(g_hwndFileCombo, CB_RESETCONTENT, 0, 0);
  int activeIdx = 0;
  for (size_t i = 0; i < g_project.sources.size(); ++i) {
    SendMessageA(g_hwndFileCombo, CB_ADDSTRING, 0,
                 reinterpret_cast<LPARAM>(g_project.sources[i].name.c_str()));
    if (g_project.sources[i].name == g_project.activeSourceName)
      activeIdx = static_cast<int>(i);
  }
  if (!g_project.sources.empty()) {
    SendMessageA(g_hwndFileCombo, CB_SETCURSEL, activeIdx, 0);
  }
  if (g_hwndEditorTabs)
    InvalidateRect(g_hwndEditorTabs, nullptr, FALSE);
  if (g_hwndExplorerTree)
    refreshExplorerTree();
}

static void applyLoadedProject(bool preferCachedBinary = true) {
  g_activeMcuId = g_project.mcuId;
  if (g_activeMcuId.empty()) {
    g_engine.reset();
    g_extraEngines.clear();
    g_extraDatasheets.clear();
    g_breakpoints.clear();
    g_debugCtrl.clearBreakpoints();
    g_currentFile.clear();
    if (g_project.circuit.bopcktJson.empty()) {
      g_circuitSim.clear();
    } else {
      g_circuitSim.fromJson(g_project.circuit.bopcktJson);
    }
    if (g_hwndCircuitPane) {
      bopcore::syncCircuitStudioEngines(g_hwndCircuitPane, nullptr, {});
    }
    setEditorText("");
    SetWindowTextA(g_hwndMain, "BopCore");
    refreshFileCombo();
    refreshAllDebugViews(false);
    return;
  }
  g_activeDatasheet = bopcore::McuPinDatabase::getDatasheet(g_activeMcuId);
  g_engine = bopcore::createEngineForMcu(g_activeMcuId);
  g_engine->attachBridge(&g_bridge);
  g_extraEngines.clear();
  g_extraDatasheets.clear();
  g_breakpoints.clear();
  g_debugCtrl.clearBreakpoints();
  for (uint32_t bp : g_project.firmware.breakpoints) {
    g_breakpoints.insert(bp);
    g_debugCtrl.addBreakpoint(bp);
  }
  syncDebugHookAttachment();

  if (!g_project.circuit.bopcktJson.empty()) {
    g_circuitSim.fromJson(g_project.circuit.bopcktJson);
  }
  if (!g_project.hidMatrix.rowPins.empty()) {
    g_matrix.configure(g_project.hidMatrix, g_activeDatasheet);
  } else {
    g_project.hidMatrix =
        bopcore::KeyboardMatrix::createDefault4x4Preset(g_activeMcuId);
    g_matrix.configure(g_project.hidMatrix, g_activeDatasheet);
  }

  auto regs = g_engine->memoryRegions();
  if (!regs.empty()) {
    g_memViewBase = regs[0].base;
    g_memScroll = 0;
    char mbuf[32];
    std::snprintf(mbuf, sizeof(mbuf), "0x%08X", g_memViewBase);
    SetWindowTextA(g_hwndMemAddr, mbuf);
  }

  if (auto *sf = g_project.activeSource()) {
    g_currentFile = sf->path.empty() ? sf->name : sf->path;
    setEditorText(sf->content);
    EditorLang el = LANG_ASM;
    if (sf->lang == "c" || sf->lang == "ino")
      el = LANG_C;
    else if (sf->lang == "py")
      el = LANG_PYTHON;
    else if (sf->lang == "rs")
      el = LANG_RUST;
    applyEditorLanguage(el);
  }
  refreshFileCombo();

  const bopcore::McuEntry *m = bopcore::McuCatalog::findById(g_activeMcuId);
  std::string title =
      g_project.name + " [" + (m ? m->name : g_activeMcuId) + "] - BopCore";
  SetWindowTextA(g_hwndMain, title.c_str());

  if (g_hwndCircuitPane) {
    std::vector<bopcore::IMcuEngine *> extraPtrs;
    for (auto &ee : g_extraEngines)
      extraPtrs.push_back(ee.get());
    bopcore::syncCircuitStudioEngines(g_hwndCircuitPane, g_engine.get(),
                                      extraPtrs);
  }
  if (g_hwndSensorsPane) {
    bopcore::refreshSensorPanelFromCircuit(g_hwndSensorsPane);
  }
  if (preferCachedBinary &&
      bopcore::ProjectManager::isFirmwareCacheValid(g_project)) {
    std::string cacheMsg;
    if (bopcore::ProjectManager::loadCachedFirmwareIntoEngine(
            g_project, g_engine.get(), g_asmOut, cacheMsg)) {
      g_addrToLineMap.clear();
      g_lineToAddrMap.clear();
      for (const auto &kv : g_asmOut.addrToLine)
        g_addrToLineMap[kv.first] = kv.second;
      for (const auto &kv : g_asmOut.lineToAddr)
        g_lineToAddrMap[kv.first] = kv.second;
      setOutputText("[ProjectManager] " + cacheMsg + "\r\n");
      g_disasmScroll = 0;
      refreshAllDebugViews(true);
      return;
    }
  }
  doAssemble();
}

static std::string langFromExtension(const std::string &name) {
  std::string lower = name;
  std::transform(
      lower.begin(), lower.end(), lower.begin(),
      [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  auto ends = [&](const char *ext) {
    size_t el = std::strlen(ext);
    return lower.size() >= el && lower.compare(lower.size() - el, el, ext) == 0;
  };
  if (ends(".c") || ends(".h"))
    return "c";
  if (ends(".ino") || ends(".cpp"))
    return "ino";
  if (ends(".py"))
    return "py";
  if (ends(".rs"))
    return "rs";
  if (ends(".spin") || ends(".spin2"))
    return "spin";
  return "asm";
}

static EditorLang editorLangFromStr(const std::string &lang) {
  if (lang == "c" || lang == "ino")
    return LANG_C;
  if (lang == "py")
    return LANG_PYTHON;
  if (lang == "rs")
    return LANG_RUST;
  return LANG_ASM;
}

static void switchToProjectFile(int idx) {
  if (idx < 0 || static_cast<size_t>(idx) >= g_project.sources.size())
    return;
  if (auto *cur = g_project.activeSource()) {
    cur->content = getEditorText();
    cur->sha256 = bopcore::PackManager::sha256Hex(cur->content);
  }
  const auto &next = g_project.sources[static_cast<size_t>(idx)];
  g_project.activeSourceName = next.name;
  g_currentFile = next.path.empty() ? next.name : next.path;
  setEditorText(next.content);
  applyEditorLanguage(editorLangFromStr(next.lang));
  InvalidateRect(g_hwndMain, nullptr, TRUE);
}

namespace {
struct AddFileDlgState {
  HWND hwnd = nullptr;
  HWND hEdit = nullptr;
  HFONT hFont = nullptr;
  bool accepted = false;
  bool fromDisk = false;
  std::string fileName;
  std::string diskPath;
  bool done = false;
};

enum {
  IDC_AF_EDIT = 7501,
  IDC_AF_BROWSE = 7502,
  IDC_AF_OK = 7503,
  IDC_AF_CANCEL = 7504
};

LRESULT CALLBACK AddFileDlgProc(HWND hwnd, UINT msg, WPARAM wParam,
                                LPARAM lParam) {
  auto *st = reinterpret_cast<AddFileDlgState *>(
      GetWindowLongPtrA(hwnd, GWLP_USERDATA));
  switch (msg) {
  case WM_CREATE: {
    auto *cs = reinterpret_cast<CREATESTRUCTA *>(lParam);
    st = reinterpret_cast<AddFileDlgState *>(cs->lpCreateParams);
    st->hwnd = hwnd;
    SetWindowLongPtrA(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
    st->hFont =
        CreateFontA(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                    DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                    CLEARTYPE_QUALITY, DEFAULT_PITCH, "Segoe UI");

    HWND lbl = CreateWindowA(
        "STATIC",
        "Enter new source file name (e.g. sensor.c, driver.s, task.py):",
        WS_CHILD | WS_VISIBLE, 14, 14, 390, 20, hwnd, nullptr, nullptr,
        nullptr);
    SendMessageA(lbl, WM_SETFONT, reinterpret_cast<WPARAM>(st->hFont), TRUE);

    st->hEdit = CreateWindowExA(
        WS_EX_CLIENTEDGE, "EDIT", st->fileName.c_str(),
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 14, 38, 390, 24, hwnd,
        reinterpret_cast<HMENU>(IDC_AF_EDIT), nullptr, nullptr);
    SendMessageA(st->hEdit, WM_SETFONT, reinterpret_cast<WPARAM>(st->hFont),
                 TRUE);

    HWND bBrowse = CreateWindowA(
        "BUTTON", "Browse Existing File...",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 14, 74, 160, 28, hwnd,
        reinterpret_cast<HMENU>(IDC_AF_BROWSE), nullptr, nullptr);
    SendMessageA(bBrowse, WM_SETFONT, reinterpret_cast<WPARAM>(st->hFont),
                 TRUE);

    HWND bOk = CreateWindowA(
        "BUTTON", "Add File", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, 224, 74,
        86, 28, hwnd, reinterpret_cast<HMENU>(IDC_AF_OK), nullptr, nullptr);
    SendMessageA(bOk, WM_SETFONT, reinterpret_cast<WPARAM>(st->hFont), TRUE);

    HWND bCan = CreateWindowA(
        "BUTTON", "Cancel", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 318, 74, 86,
        28, hwnd, reinterpret_cast<HMENU>(IDC_AF_CANCEL), nullptr, nullptr);
    SendMessageA(bCan, WM_SETFONT, reinterpret_cast<WPARAM>(st->hFont), TRUE);

    SetFocus(st->hEdit);
    SendMessageA(st->hEdit, EM_SETSEL, 0, -1);
    return 0;
  }
  case WM_COMMAND: {
    int id = LOWORD(wParam);
    if (id == IDC_AF_BROWSE) {
      char path[MAX_PATH] = "";
      OPENFILENAMEA ofn{};
      ofn.lStructSize = sizeof(ofn);
      ofn.hwndOwner = hwnd;
      ofn.lpstrFilter =
          "Source Files (*.c;*.cpp;*.ino;*.s;*.asm;*.py;*.rs;*.h)\0"
          "*.c;*.cpp;*.ino;*.s;*.asm;*.py;*.rs;*.h\0All Files (*.*)\0*.*\0";
      ofn.lpstrFile = path;
      ofn.nMaxFile = MAX_PATH;
      ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
      if (GetOpenFileNameA(&ofn)) {
        st->fromDisk = true;
        st->diskPath = path;
        std::string full(path);
        size_t sl = full.find_last_of("\\/");
        st->fileName = (sl != std::string::npos) ? full.substr(sl + 1) : full;
        st->accepted = true;
        st->done = true;
        DestroyWindow(hwnd);
      }
      return 0;
    }
    if (id == IDC_AF_OK) {
      char buf[260]{};
      GetWindowTextA(st->hEdit, buf, sizeof(buf));
      std::string name(buf);
      size_t a = name.find_first_not_of(" \t\r\n");
      size_t b = name.find_last_not_of(" \t\r\n");
      if (a == std::string::npos) {
        MessageBoxA(hwnd, "Please enter a file name.", "Add Source File",
                    MB_OK | MB_ICONWARNING);
        return 0;
      }
      st->fileName = name.substr(a, b - a + 1);
      st->accepted = true;
      st->done = true;
      DestroyWindow(hwnd);
      return 0;
    }
    if (id == IDC_AF_CANCEL) {
      st->done = true;
      DestroyWindow(hwnd);
      return 0;
    }
    return 0;
  }
  case WM_CLOSE:
    st->done = true;
    DestroyWindow(hwnd);
    return 0;
  case WM_DESTROY:
    if (st->hFont)
      DeleteObject(st->hFont);
    return 0;
  }
  return DefWindowProcA(hwnd, msg, wParam, lParam);
}
} // namespace

static void promptAddProjectFile(HWND parent) {
  static bool registered = false;
  if (!registered) {
    WNDCLASSA wc{};
    wc.lpfnWndProc = AddFileDlgProc;
    wc.hInstance = g_hInst;
    wc.lpszClassName = "BopCoreAddFileDlg";
    wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    RegisterClassA(&wc);
    registered = true;
  }

  const bopcore::McuEntry *m = bopcore::McuCatalog::findById(g_activeMcuId);
  std::string defExt = m ? m->starterExt : ".s";

  AddFileDlgState st;
  st.fileName =
      "module_" + std::to_string(g_project.sources.size() + 1) + defExt;

  int w = 428, h = 148;
  RECT pr{};
  GetWindowRect(parent, &pr);
  int x = pr.left + ((pr.right - pr.left) - w) / 2;
  int y = pr.top + ((pr.bottom - pr.top) - h) / 2;

  EnableWindow(parent, FALSE);
  HWND dlg = CreateWindowExA(WS_EX_DLGMODALFRAME, "BopCoreAddFileDlg",
                             "Add Source File to Project",
                             WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE, x,
                             y, w, h, parent, nullptr, g_hInst, &st);
  ShowWindow(dlg, SW_SHOW);
  UpdateWindow(dlg);

  MSG msg;
  while (!st.done && GetMessageA(&msg, nullptr, 0, 0)) {
    if (!IsDialogMessageA(dlg, &msg)) {
      TranslateMessage(&msg);
      DispatchMessageA(&msg);
    }
  }
  EnableWindow(parent, TRUE);
  SetForegroundWindow(parent);

  if (!st.accepted || st.fileName.empty())
    return;

  // Ensure unique name in project
  for (const auto &existing : g_project.sources) {
    if (existing.name == st.fileName) {
      MessageBoxA(
          parent,
          ("A file named '" + st.fileName + "' already exists in this project.")
              .c_str(),
          "Duplicate File Name", MB_OK | MB_ICONWARNING);
      return;
    }
  }

  if (auto *cur = g_project.activeSource()) {
    cur->content = getEditorText();
    cur->sha256 = bopcore::PackManager::sha256Hex(cur->content);
  }

  bopcore::ProjectSourceFile nf;
  nf.name = st.fileName;
  nf.lang = langFromExtension(nf.name);
  nf.embedded = true;
  if (st.fromDisk && !st.diskPath.empty()) {
    nf.path = st.diskPath;
    FILE *f = std::fopen(st.diskPath.c_str(), "rb");
    if (f) {
      std::fseek(f, 0, SEEK_END);
      long sz = std::ftell(f);
      std::fseek(f, 0, SEEK_SET);
      nf.content.resize(static_cast<size_t>(sz), '\0');
      if (sz > 0)
        std::fread(&nf.content[0], 1, static_cast<size_t>(sz), f);
      std::fclose(f);
    }
  } else {
    if (nf.lang == "c" || nf.lang == "ino") {
      nf.content = "// YOUR CODE HERE\r\n";
    } else if (nf.lang == "py") {
      nf.content = "# YOUR CODE HERE\r\n";
    } else if (nf.lang == "rs") {
      nf.content = "// YOUR CODE HERE\r\n";
    } else if (nf.lang == "spin") {
      nf.content = "' YOUR CODE HERE\r\n";
    } else {
      nf.content = "; YOUR CODE HERE\r\n";
    }
  }
  nf.sha256 = bopcore::PackManager::sha256Hex(nf.content);

  g_project.sources.push_back(std::move(nf));
  refreshFileCombo();
  switchToProjectFile(static_cast<int>(g_project.sources.size()) - 1);

  if (!g_project.filePath.empty()) {
    std::string err;
    bopcore::ProjectManager::saveProject(g_project, g_project.filePath, err);
  }
  appendOutput("[Project] Added source file '" + st.fileName + "'.\r\n");
}

static void removeActiveProjectFile(HWND parent) {
  if (g_project.sources.size() <= 1) {
    MessageBoxA(parent, "A project must contain at least one source file.",
                "Remove Source File", MB_OK | MB_ICONINFORMATION);
    return;
  }
  std::string targetName = g_project.activeSourceName;
  std::string prompt = "Remove '" + targetName + "' from the project?";
  if (MessageBoxA(parent, prompt.c_str(), "Remove Source File",
                  MB_YESNO | MB_ICONQUESTION) != IDYES)
    return;

  for (size_t i = 0; i < g_project.sources.size(); ++i) {
    if (g_project.sources[i].name == targetName) {
      g_project.sources.erase(g_project.sources.begin() +
                              static_cast<ptrdiff_t>(i));
      break;
    }
  }
  g_project.activeSourceName = g_project.sources[0].name;
  refreshFileCombo();
  switchToProjectFile(0);

  if (!g_project.filePath.empty()) {
    std::string err;
    bopcore::ProjectManager::saveProject(g_project, g_project.filePath, err);
  }
  appendOutput("[Project] Removed source file '" + targetName + "'.\r\n");
}

static void doNewProject(HWND parent) {
  // Step 1 (Keil uVision style): Ask for the target MCU BEFORE saving.
  bopcore::LibrarySelection sel = bopcore::showLibraryExplorerDialog(
      parent, g_hInst, g_activeMcuId, "New Project - Select MCU", "Next...");
  if (!sel.accepted || sel.mcuId.empty())
    return;

  // Save the new .bopproj file.
  char path[MAX_PATH] = "NewProject.bopproj";
  OPENFILENAMEA ofn{};
  ofn.lStructSize = sizeof(ofn);
  ofn.hwndOwner = parent;
  ofn.lpstrFilter =
      "BopCore Project (*.bopproj)\0*.bopproj\0All Files (*.*)\0*.*\0";
  ofn.lpstrFile = path;
  ofn.nMaxFile = MAX_PATH;
  ofn.lpstrDefExt = "bopproj";
  ofn.lpstrTitle = "Save New Project";
  ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
  if (!GetSaveFileNameA(&ofn))
    return;

  std::string fullPath(path);
  size_t sl = fullPath.find_last_of("\\/");
  std::string baseName =
      (sl != std::string::npos) ? fullPath.substr(sl + 1) : fullPath;
  size_t dot = baseName.find_last_of('.');
  std::string projName =
      (dot != std::string::npos) ? baseName.substr(0, dot) : baseName;
  if (projName.empty())
    projName = "New_BopCore_Project";

  bopcore::BopProject newProj =
      bopcore::ProjectManager::createDefault(sel.mcuId, projName);
  std::string err;
  if (!bopcore::ProjectManager::saveProject(newProj, fullPath, err)) {
    MessageBoxA(parent, err.c_str(), "Create New Project Failed",
                MB_OK | MB_ICONERROR);
    return;
  }

  g_circuitSim.clear();
  g_project = std::move(newProj);
  applyLoadedProject(false);
  appendOutput("[Project] Created & saved '" + projName + "' for MCU '" +
               sel.mcuId + "' -> " + fullPath + "\r\n");
}

static std::string translateSourceToTargetAsm(const std::string &code,
                                              bopcore::SourceLang sl,
                                              const std::string &mcuId,
                                              std::string &outNote) {
  if (sl == bopcore::SourceLang::Asm)
    return code;
  bopcore::TranspileResult tx =
      bopcore::LangHandler::prepareForExecution(code, sl, mcuId);
  outNote = std::string("Auto-translated ") +
            bopcore::LangHandler::langName(sl) + " -> " +
            bopcore::LangHandler::archName(tx.targetArch) + " ASM\r\n";
  return tx.code;
}

static void doAssemble(bool forceAllFiles) {
  if (!g_engine)
    return;
  if (g_running) {
    KillTimer(g_hwndMain, TIMER_RUN);
    g_running = false;
  }
  std::string src = getEditorText();
  if (auto *sf = g_project.activeSource()) {
    sf->content = src;
    sf->sha256 = bopcore::PackManager::sha256Hex(src);
  }

  const bool buildAll =
      (forceAllFiles || g_runAllFiles) && (g_project.sources.size() > 1);
  const int mcuCores = getMcuCoreCount(g_activeMcuId);

  g_extraEngines.clear();
  g_extraDatasheets.clear();
  if (g_hwndCircuitPane) {
    bopcore::syncCircuitStudioEngines(g_hwndCircuitPane, g_engine.get(), {});
  }

  bopcore::SourceLang sl = editorLangToSourceLang(g_currentLang, src);
  std::string buildSrc = src;
  std::string compilerUsed = g_engine->engineName();
  std::string intelHex;
  std::vector<uint8_t> flatBin;

  std::string out = "Build target '" + g_engine->archSummary() + "' via " +
                    g_engine->engineName() + "\r\n";

  if (buildAll && mcuCores > 1) {
    // Multi-core MCU (e.g. ESP32, RP2040, STM32H747, Propeller): run files in
    // parallel across cores!
    out += "[Multi-Core] Target MCU '" + g_activeMcuId + "' has " +
           std::to_string(mcuCores) + " cores; loading up to " +
           std::to_string(mcuCores) + " project files simultaneously.\r\n";

    // Core 0 runs the active source file
    std::string note0;
    buildSrc = translateSourceToTargetAsm(src, sl, g_activeMcuId, note0);
    out += "  Core 0: " + g_project.activeSourceName +
           (note0.empty() ? "\r\n" : (" -> " + note0));

    int coreIdx = 1;
    for (const auto &psf : g_project.sources) {
      if (psf.name == g_project.activeSourceName)
        continue;
      if (coreIdx >= mcuCores) {
        out += "  [Warning] '" + psf.name + "' skipped (all " +
               std::to_string(mcuCores) + " MCU cores assigned).\r\n";
        continue;
      }
      auto ee = bopcore::createEngineForMcu(g_activeMcuId);
      if (ee) {
        ee->attachBridge(&g_bridge);
        bopcore::SourceLang psl =
            bopcore::LangHandler::detectLanguage(psf.content, psf.name);
        std::string noteN;
        std::string asmN =
            translateSourceToTargetAsm(psf.content, psl, g_activeMcuId, noteN);
        auto resN = ee->assemble(asmN);
        if (resN.success) {
          out += "  Core " + std::to_string(coreIdx) + ": " + psf.name +
                 " -> OK (" + std::to_string(resN.codeSize) + " bytes)\r\n";
        } else {
          out += "  Core " + std::to_string(coreIdx) + ": " + psf.name +
                 " -> Build Error(s)\r\n";
        }
        g_extraDatasheets.push_back(g_activeDatasheet);
        g_extraEngines.push_back(std::move(ee));
        ++coreIdx;
      }
    }
  } else if (buildAll) {
    // Single-core MCU: combine/link all project source files into one image
    std::string combinedAsm;
    std::string fileList;
    // Active file first so its entry point is at the start
    std::string note0;
    combinedAsm += "; === " + g_project.activeSourceName + " ===\r\n";
    combinedAsm += translateSourceToTargetAsm(src, sl, g_activeMcuId, note0);
    combinedAsm += "\r\n";
    fileList = g_project.activeSourceName;

    for (const auto &psf : g_project.sources) {
      if (psf.name == g_project.activeSourceName)
        continue;
      bopcore::SourceLang psl =
          bopcore::LangHandler::detectLanguage(psf.content, psf.name);
      std::string noteN;
      combinedAsm += "; === " + psf.name + " ===\r\n";
      combinedAsm +=
          translateSourceToTargetAsm(psf.content, psl, g_activeMcuId, noteN);
      combinedAsm += "\r\n";
      fileList += ", " + psf.name;
    }
    buildSrc = combinedAsm;
    sl = bopcore::SourceLang::Asm;
    out += "[Build All] Linked " + std::to_string(g_project.sources.size()) +
           " files (" + fileList + ") for single-core MCU '" + g_activeMcuId +
           "'\r\n";
  } else {
    if (sl != bopcore::SourceLang::Asm) {
      if (sl == bopcore::SourceLang::C ||
          sl == bopcore::SourceLang::ArduinoIno) {
        bopcore::CompileOutput co =
            bopcore::CompilerRunner::compileWithBundledToolchain(src, sl,
                                                                 g_activeMcuId);
        if (co.usedExternalCompiler) {
          if (co.ok) {
            compilerUsed = co.compilerUsed;
            flatBin = co.flatBinary;
            char cbuf[256];
            std::snprintf(
                cbuf, sizeof(cbuf),
                "[Compiler] %s -> OK (%zu bytes, %zu HEX records)\r\n",
                co.compilerUsed.c_str(), co.flatBinary.size(),
                co.hexRecords.size());
            out += cbuf;
          } else {
            out +=
                "[Compiler] " + co.compilerUsed +
                " diagnostics (falling back to BopCore Built-In Engine):\r\n";
            if (!co.stdoutLog.empty()) {
              out += co.stdoutLog;
              if (out.back() != '\n')
                out += "\r\n";
            }
          }
        }
      }
      std::string note;
      buildSrc = translateSourceToTargetAsm(src, sl, g_activeMcuId, note);
      out += note;
    }
  }

  g_asmOut = g_engine->assemble(buildSrc);
  if (flatBin.empty()) {
    flatBin = g_engine->dumpProgramBinary();
  }
  g_addrToLineMap.clear();
  g_lineToAddrMap.clear();
  if (sl == bopcore::SourceLang::Asm) {
    for (const auto &kv : g_asmOut.addrToLine)
      g_addrToLineMap[kv.first] = kv.second;
    for (const auto &kv : g_asmOut.lineToAddr)
      g_lineToAddrMap[kv.first] = kv.second;
  }

  auto addedPins = bopcore::PinRouter::autoAddMissingPins(
      src, g_activeDatasheet, g_circuitSim, g_project.circuit.bindings);
  if (!addedPins.empty()) {
    out += "[Circuit Studio] Auto-added missing pin(s): ";
    for (size_t i = 0; i < addedPins.size(); ++i) {
      if (i > 0)
        out += ", ";
      out += addedPins[i];
    }
    out += "\r\n";
  }

  auto pinReports = bopcore::PinRouter::analyzeCodePinUsage(
      src, g_activeDatasheet, g_circuitSim, g_project.circuit.bindings);
  std::string pinSummary =
      bopcore::PinRouter::formatAnalysisSummary(pinReports);
  if (!pinSummary.empty()) {
    out += pinSummary;
  }

  int errs = 0, warns = 0;
  for (const auto &pr : pinReports) {
    for (const auto &perr : pr.errors) {
      char pbuf[512];
      std::snprintf(pbuf, sizeof(pbuf), "source(%d): error: %s\r\n",
                    pr.lineNumber > 0 ? pr.lineNumber : 1, perr.c_str());
      out += pbuf;
      errs++;
    }
    for (const auto &pwarn : pr.warnings) {
      char pbuf[512];
      std::snprintf(pbuf, sizeof(pbuf), "source(%d): warning: %s\r\n",
                    pr.lineNumber > 0 ? pr.lineNumber : 1, pwarn.c_str());
      out += pbuf;
      warns++;
    }
  }
  if (errs > 0) {
    g_asmOut.success = false;
  }

  if (g_asmOut.success) {
    std::vector<uint32_t> bps(g_breakpoints.begin(), g_breakpoints.end());
    bopcore::ProjectManager::updateFirmwareCache(
        g_project, compilerUsed, g_asmOut, buildSrc, intelHex, flatBin, bps);
    out += "[Cache] Firmware binary cached in .bopproj (no rebuild needed "
           "until code/MCU changes)\r\n";
  }

  for (const auto &m : g_asmOut.messages) {
    char lineBuf[512];
    std::snprintf(lineBuf, sizeof(lineBuf), "source(%d): %s: %s\r\n", m.line,
                  m.isError ? "error" : "warning", m.text.c_str());
    out += lineBuf;
    if (m.isError)
      errs++;
    else
      warns++;
  }
  char summary[256];
  std::snprintf(summary, sizeof(summary),
                "\"%s\" - %d Error(s), %d Warning(s). Code: %u bytes, "
                "Data: %u bytes, Entry: 0x%08X\r\n",
                g_activeMcuId.c_str(), errs, warns, g_asmOut.codeSize,
                g_asmOut.dataSize, g_asmOut.entryPoint);
  out += summary;
  setOutputText(out);

  if (g_hwndCircuitPane) {
    std::vector<bopcore::IMcuEngine *> extraPtrs;
    for (auto &ee : g_extraEngines)
      extraPtrs.push_back(ee.get());
    bopcore::syncCircuitStudioEngines(g_hwndCircuitPane, g_engine.get(),
                                      extraPtrs);
  }

  g_disasmScroll = 0;
  refreshAllDebugViews(true);
}

static void doReset() {
  if (!g_engine)
    return;
  if (g_running) {
    KillTimer(g_hwndMain, TIMER_RUN);
    g_running = false;
  }
  g_engine->reset();
  g_debugCtrl.resetHitCounts();
  syncDebugHookAttachment();
  if (g_debugMode) {
    g_regTrace.seed(g_engine.get());
  } else {
    g_regTrace.clear();
  }
  char buf[128];
  std::snprintf(buf, sizeof(buf), "CPU Reset (PC = 0x%08X).\r\n",
                g_engine->getPC());
  appendOutput(buf);
  refreshAllDebugViews(true);
}

static void doStepInto() {
  if (!g_engine || g_running || !g_asmOut.success)
    return;
  if (g_engine->isHalted()) {
    appendOutput("CPU is halted. Press Reset (Ctrl+F5) to restart.\r\n");
    return;
  }
  g_bridge.tick(0.01);
  g_matrix.pollHostKeyboard();
  g_matrix.applyMatrixSignalsToMcu(g_engine.get());
  uint32_t prevPc = g_engine->getPC();
  int prevLine = lineForAddr(prevPc);
  g_engine->step();
  if (g_debugMode) {
    g_regTrace.recordStep(g_engine.get(), prevPc, prevLine);
  }
  for (auto &ee : g_extraEngines) {
    if (ee && !ee->isHalted())
      ee->step();
  }
  {
    std::vector<bopcore::IMcuEngine *> allEng = {g_engine.get()};
    std::vector<bopcore::McuDatasheet> allDs = {g_activeDatasheet};
    for (size_t ei = 0; ei < g_extraEngines.size(); ++ei) {
      allEng.push_back(g_extraEngines[ei].get());
      allDs.push_back(ei < g_extraDatasheets.size() ? g_extraDatasheets[ei]
                                                    : g_activeDatasheet);
    }
    bopcore::PinRouter::syncStepMulti(allEng, allDs, g_circuitSim, &g_ngspice,
                                      &g_bridge, 0.01,
                                      g_project.circuit.bindings);
  }
  std::string u = g_engine->takeUartOutput();
  if (!u.empty()) {
    appendOutput("UART: " + u + "\r\n");
  }
  if (g_engine->isHalted()) {
    appendOutput(g_engine->haltReason() + "\r\n");
  }
  refreshAllDebugViews(true);
}

static void doStepOver() {
  if (!g_engine || g_running || !g_asmOut.success || g_engine->isHalted())
    return;
  uint32_t pc = g_engine->getPC();
  std::string dis = g_engine->disassembleAt(pc);
  if (dis.rfind("BL ", 0) == 0 || dis.rfind("CALL ", 0) == 0 ||
      dis.rfind("LCALL ", 0) == 0 || dis.rfind("RCALL ", 0) == 0) {
    uint32_t retAddr = pc + 4;
    for (int i = 0; i < 200000 && !g_engine->isHalted(); ++i) {
      uint32_t spc = g_engine->getPC();
      g_engine->step();
      if (g_debugMode)
        g_regTrace.recordStep(g_engine.get(), spc, lineForAddr(spc));
      if (g_engine->getPC() == retAddr ||
          g_breakpoints.count(g_engine->getPC()))
        break;
    }
    std::string u = g_engine->takeUartOutput();
    if (!u.empty())
      appendOutput("UART: " + u + "\r\n");
    refreshAllDebugViews(true);
  } else {
    doStepInto();
  }
}

static void doStepOut() {
  if (!g_engine || g_running || !g_asmOut.success || g_engine->isHalted())
    return;
  for (int i = 0; i < 5000 && !g_engine->isHalted(); ++i) {
    uint32_t spc = g_engine->getPC();
    g_engine->step();
    if (g_debugMode)
      g_regTrace.recordStep(g_engine.get(), spc, lineForAddr(spc));
    if (g_breakpoints.count(g_engine->getPC()))
      break;
  }
  std::string u = g_engine->takeUartOutput();
  if (!u.empty())
    appendOutput("UART: " + u + "\r\n");
  refreshAllDebugViews(true);
}

static void doRunToCursor() {
  if (!g_engine || g_running || !g_asmOut.success || g_engine->isHalted())
    return;
  int line = getEditorCurrentLine();
  auto it = g_lineToAddrMap.find(line);
  if (it == g_lineToAddrMap.end())
    return;
  uint32_t target = it->second;
  for (int i = 0; i < 500000 && !g_engine->isHalted(); ++i) {
    uint32_t spc = g_engine->getPC();
    g_engine->step();
    if (g_debugMode)
      g_regTrace.recordStep(g_engine.get(), spc, lineForAddr(spc));
    if (g_engine->getPC() == target || g_breakpoints.count(g_engine->getPC()))
      break;
  }
  refreshAllDebugViews(true);
}

static void cancelRegEdit();

static void doRun() {
  if (!g_engine || g_running)
    return;
  if (!g_asmOut.success) {
    // Try loading zero-rebuild firmware cache from .bopproj before running
    if (auto *sf = g_project.activeSource())
      sf->content = getEditorText();
    if (bopcore::ProjectManager::isFirmwareCacheValid(g_project)) {
      std::string msg;
      if (bopcore::ProjectManager::loadCachedFirmwareIntoEngine(
              g_project, g_engine.get(), g_asmOut, msg)) {
        appendOutput("[Cache] " + msg + "\r\n");
      }
    }
    if (!g_asmOut.success)
      return;
  }
  if (g_engine->isHalted()) {
    doReset();
  }
  cancelRegEdit();
  g_running = true;
  g_stepAccumulator = 0.0;
  g_effectiveRunHz = 0.0;
  g_lastRunTick = std::chrono::steady_clock::now();
  updateStatusBar();
  refreshAllDebugViews(true);
  SetTimer(g_hwndMain, TIMER_RUN, getRunTimerMs(g_engine.get()), nullptr);
}

static void doStop() {
  if (!g_running)
    return;
  KillTimer(g_hwndMain, TIMER_RUN);
  g_running = false;
  appendOutput("Execution stopped by user.\r\n");
  refreshAllDebugViews(true);
}

static void toggleBreakpointAtAddr(uint32_t addr) {
  if (g_breakpoints.count(addr)) {
    g_breakpoints.erase(addr);
    g_debugCtrl.removeBreakpointAtAddr(addr);
  } else {
    g_breakpoints.insert(addr);
    g_debugCtrl.addBreakpoint(addr, "", bopcore::HitCompareMode::Always, 0,
                              lineForAddr(addr));
  }
  syncEditorMarkers();
  InvalidateRect(g_hwndDisasm, nullptr, FALSE);
}

static void toggleBreakpointAtCurrentLine() {
  int line = getEditorCurrentLine();
  auto it = g_lineToAddrMap.find(line);
  if (it != g_lineToAddrMap.end()) {
    toggleBreakpointAtAddr(it->second);
  }
}

// ============================================================================
// File Open / Save
// ============================================================================
static void doFileOpen() {
  char path[MAX_PATH] = "";
  OPENFILENAMEA ofn{};
  ofn.lStructSize = sizeof(ofn);
  ofn.hwndOwner = g_hwndMain;
  ofn.lpstrFilter =
      "ARM Assembly (*.s;*.asm)\0*.s;*.asm\0All Files (*.*)\0*.*\0";
  ofn.lpstrFile = path;
  ofn.nMaxFile = MAX_PATH;
  ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
  if (GetOpenFileNameA(&ofn)) {
    FILE *f = std::fopen(path, "rb");
    if (f) {
      std::fseek(f, 0, SEEK_END);
      long sz = std::ftell(f);
      std::fseek(f, 0, SEEK_SET);
      std::string content(static_cast<size_t>(sz), '\0');
      if (sz > 0)
        std::fread(&content[0], 1, static_cast<size_t>(sz), f);
      std::fclose(f);
      g_currentFile = path;
      applyEditorLanguage(detectLanguageFromPath(path));
      setEditorText(content);
      if (g_currentLang == LANG_ASM)
        doAssemble();
      else
        InvalidateRect(g_hwndMain, nullptr, TRUE);
    }
  }
}

static void doFileSave(bool saveAs) {
  char path[MAX_PATH] = "";
  if (!saveAs && !g_currentFile.empty()) {
    std::strncpy(path, g_currentFile.c_str(), MAX_PATH - 1);
  } else {
    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_hwndMain;
    ofn.lpstrFilter = "ARM Assembly (*.s)\0*.s\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = "s";
    ofn.Flags = OFN_OVERWRITEPROMPT;
    if (!GetSaveFileNameA(&ofn))
      return;
  }
  FILE *f = std::fopen(path, "wb");
  if (f) {
    std::string txt = getEditorText();
    if (!txt.empty())
      std::fwrite(txt.data(), 1, txt.size(), f);
    std::fclose(f);
    g_currentFile = path;
    g_dirty = false;
  }
}

// ============================================================================
// Custom Keil Pane Drawing Helpers
// ============================================================================
static void drawKeilPaneHeader(HDC hdc, RECT rc, const char *title) {
  HBRUSH hdrBr = CreateSolidBrush(RGB(224, 228, 236));
  FillRect(hdc, &rc, hdrBr);
  DeleteObject(hdrBr);

  HPEN pen = CreatePen(PS_SOLID, 1, RGB(160, 165, 175));
  HPEN oldP = static_cast<HPEN>(SelectObject(hdc, pen));
  MoveToEx(hdc, rc.left, rc.bottom - 1, nullptr);
  LineTo(hdc, rc.right, rc.bottom - 1);
  SelectObject(hdc, oldP);
  DeleteObject(pen);

  SetBkMode(hdc, TRANSPARENT);
  SetTextColor(hdc, RGB(30, 35, 45));
  HFONT oldF = static_cast<HFONT>(SelectObject(hdc, g_fontUiBold));
  RECT tr = rc;
  tr.left += S(6);
  DrawTextA(hdc, title, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
  SelectObject(hdc, oldF);
}

static void drawBreakpointDot(HDC hdc, int cx, int cy) {
  int r = S(5);
  HBRUSH br = CreateSolidBrush(RGB(205, 35, 35));
  HPEN pen = CreatePen(PS_SOLID, 1, RGB(130, 15, 15));
  HGDIOBJ ob = SelectObject(hdc, br);
  HGDIOBJ op = SelectObject(hdc, pen);
  Ellipse(hdc, cx - r, cy - r, cx + r + 1, cy + r + 1);
  SelectObject(hdc, ob);
  SelectObject(hdc, op);
  DeleteObject(br);
  DeleteObject(pen);
}

static void drawPcArrow(HDC hdc, int x, int cy) {
  POINT pts[7] = {{x, cy - S(3)},  {x + S(6), cy - S(3)}, {x + S(6), cy - S(6)},
                  {x + S(12), cy}, {x + S(6), cy + S(6)}, {x + S(6), cy + S(3)},
                  {x, cy + S(3)}};
  HBRUSH br = CreateSolidBrush(RGB(255, 220, 40));
  HPEN pen = CreatePen(PS_SOLID, 1, RGB(120, 90, 0));
  HGDIOBJ ob = SelectObject(hdc, br);
  HGDIOBJ op = SelectObject(hdc, pen);
  Polygon(hdc, pts, 7);
  SelectObject(hdc, ob);
  SelectObject(hdc, op);
  DeleteObject(br);
  DeleteObject(pen);
}

// ============================================================================
// Registers Pane WindowProc (3 columns: Register | Value (Hex) | Decimal)
// ============================================================================
static bool parseRegInputValue(const std::string &raw, uint32_t &outVal) {
  std::string s;
  for (char c : raw) {
    if (!std::isspace(static_cast<unsigned char>(c)) && c != '_')
      s.push_back(c);
  }
  if (s.empty())
    return false;
  char *endPtr = nullptr;
  // Binary prefix 0b / 0B
  if (s.size() > 2 && s[0] == '0' && (s[1] == 'b' || s[1] == 'B')) {
    unsigned long long v = std::strtoull(s.c_str() + 2, &endPtr, 2);
    if (endPtr && *endPtr == '\0') {
      outVal = static_cast<uint32_t>(v);
      return true;
    }
    return false;
  }
  // Trailing 'h' / 'H' hex suffix
  if (s.size() > 1 && (s.back() == 'h' || s.back() == 'H')) {
    std::string hx = s.substr(0, s.size() - 1);
    unsigned long long v = std::strtoull(hx.c_str(), &endPtr, 16);
    if (endPtr && *endPtr == '\0') {
      outVal = static_cast<uint32_t>(v);
      return true;
    }
    return false;
  }
  // Signed decimal
  if (s[0] == '-') {
    long long v = std::strtoll(s.c_str(), &endPtr, 10);
    if (endPtr && *endPtr == '\0') {
      outVal = static_cast<uint32_t>(static_cast<int32_t>(v));
      return true;
    }
    return false;
  }
  // Auto-detect 0x hex or base-10 decimal (avoid octal surprise for e.g. 08)
  if (s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
    unsigned long long v = std::strtoull(s.c_str() + 2, &endPtr, 16);
    if (endPtr && *endPtr == '\0') {
      outVal = static_cast<uint32_t>(v);
      return true;
    }
    return false;
  }
  unsigned long long v = std::strtoull(s.c_str(), &endPtr, 10);
  if (endPtr && *endPtr == '\0') {
    outVal = static_cast<uint32_t>(v);
    return true;
  }
  return false;
}

static void cancelRegEdit() {
  g_regEditActive = false;
  if (g_hwndRegEdit)
    ShowWindow(g_hwndRegEdit, SW_HIDE);
  if (g_hwndRegWriteBtn)
    ShowWindow(g_hwndRegWriteBtn, SW_HIDE);
  if (g_hwndRegView)
    InvalidateRect(g_hwndRegView, nullptr, FALSE);
}

static void commitRegEdit() {
  if (!g_regEditActive || !g_engine || !g_hwndRegEdit)
    return;
  if (g_running) {
    appendOutput(
        "[Reg] Stop execution (Esc) before forcibly writing a register.\r\n");
    return;
  }
  if (!g_regEditEditable) {
    appendOutput("[Reg] " + g_regEditName + " is read-only.\r\n");
    cancelRegEdit();
    return;
  }
  char buf[128] = {};
  GetWindowTextA(g_hwndRegEdit, buf, sizeof(buf));
  uint32_t val = 0;
  if (!parseRegInputValue(buf, val)) {
    appendOutput(
        std::string("[Reg] Invalid value '") + buf +
        "'. Use decimal (e.g. 120, -5), hex (0x78), or binary (0b1111).\r\n");
    return;
  }
  uint32_t mask = (g_regEditBitWidth >= 32) ? 0xFFFFFFFFu
                                            : ((1u << g_regEditBitWidth) - 1u);
  val &= mask;

  bool ok = g_regEditIsFlag ? g_engine->setStatusFlag(g_regEditName, val)
                            : g_engine->setRegister(g_regEditName, val);
  if (ok) {
    char msg[192];
    if (g_regEditBitWidth <= 8)
      std::snprintf(msg, sizeof(msg), "[Reg] Force-wrote %s = 0x%02X (%u)\r\n",
                    g_regEditName.c_str(), val & 0xFFu, val & 0xFFu);
    else if (g_regEditBitWidth <= 16)
      std::snprintf(msg, sizeof(msg), "[Reg] Force-wrote %s = 0x%04X (%u)\r\n",
                    g_regEditName.c_str(), val & 0xFFFFu, val & 0xFFFFu);
    else
      std::snprintf(msg, sizeof(msg), "[Reg] Force-wrote %s = 0x%08X (%u)\r\n",
                    g_regEditName.c_str(), val, val);
    appendOutput(msg);
    if (g_engine->isHalted()) {
      appendOutput(
          "[Reg] CPU is halted. Press Step Into (F11) only if unhalted, or "
          "press Run (F5) when stopped at a breakpoint / Stop (Esc).\r\n");
    }
    cancelRegEdit();
    refreshAllDebugViews(false);
  } else {
    appendOutput("[Reg] Register '" + g_regEditName +
                 "' could not be written.\r\n");
    cancelRegEdit();
  }
}

static LRESULT CALLBACK RegEditSubProc(HWND hwnd, UINT msg, WPARAM wParam,
                                       LPARAM lParam) {
  if (msg == WM_KEYDOWN) {
    if (wParam == VK_RETURN) {
      commitRegEdit();
      return 0;
    }
    if (wParam == VK_ESCAPE) {
      cancelRegEdit();
      return 0;
    }
  }
  return CallWindowProcA(g_origRegEditProc, hwnd, msg, wParam, lParam);
}

static void ensureRegEditControls(HWND parent) {
  if (!g_hwndRegEdit) {
    g_hwndRegEdit = CreateWindowExA(
        WS_EX_CLIENTEDGE, "EDIT", "", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 80, 18,
        parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_CTRL_REG_EDIT)),
        g_hInst, nullptr);
    SendMessageA(g_hwndRegEdit, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_fontMono), TRUE);
    g_origRegEditProc = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrA(g_hwndRegEdit, GWLP_WNDPROC,
                          reinterpret_cast<LONG_PTR>(RegEditSubProc)));
  }
  if (!g_hwndRegWriteBtn) {
    g_hwndRegWriteBtn = CreateWindowExA(
        0, "BUTTON", "Write", WS_CHILD | BS_PUSHBUTTON, 0, 0, 46, 18, parent,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_CTRL_REG_WRITE)),
        g_hInst, nullptr);
    SendMessageA(g_hwndRegWriteBtn, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_fontUi), TRUE);
  }
}

static void beginRegEdit(HWND hwnd, const std::string &name, uint32_t value,
                         int bitWidth, bool isFlag, bool editable, int rowY,
                         int rowH, int colX, int colW, bool initDecimal) {
  if (g_running || !g_engine)
    return;
  if (!editable) {
    appendOutput("[Reg] " + name + " is read-only and cannot be edited.\r\n");
    return;
  }
  ensureRegEditControls(hwnd);
  RECT rc;
  GetClientRect(hwnd, &rc);
  g_regEditActive = true;
  g_regEditIsFlag = isFlag;
  g_regEditEditable = editable;
  g_regEditName = name;
  g_regEditBitWidth = bitWidth;

  char vbuf[32];
  if (initDecimal) {
    std::snprintf(vbuf, sizeof(vbuf), "%u", value);
  } else if (bitWidth <= 8) {
    std::snprintf(vbuf, sizeof(vbuf), "0x%02X", value & 0xFFu);
  } else if (bitWidth <= 16) {
    std::snprintf(vbuf, sizeof(vbuf), "0x%04X", value & 0xFFFFu);
  } else {
    std::snprintf(vbuf, sizeof(vbuf), "0x%08X", value);
  }

  int btnW = S(46);
  int editW = std::max(S(60), colW - S(2));
  int editX = colX;
  if (editX + editW + btnW + S(4) > rc.right) {
    editX =
        std::max<int>(S(4), static_cast<int>(rc.right) - btnW - editW - S(4));
  }
  SetWindowPos(g_hwndRegEdit, HWND_TOP, editX, rowY, editW, rowH,
               SWP_SHOWWINDOW);
  SetWindowPos(g_hwndRegWriteBtn, HWND_TOP, editX + editW + S(2), rowY, btnW,
               rowH, SWP_SHOWWINDOW);
  SetWindowTextA(g_hwndRegEdit, vbuf);
  SendMessageA(g_hwndRegEdit, EM_SETSEL, 0, -1);
  SetFocus(g_hwndRegEdit);
}

enum RegRowKind {
  REG_ROW_CORE = 0,
  REG_ROW_REG = 1,
  REG_ROW_FLAG_HEADER = 2,
  REG_ROW_FLAG = 3,
};

struct RegViewRow {
  RegRowKind kind = REG_ROW_CORE;
  std::string name;
  std::string col0;
  std::string col1;
  std::string col2;
  uint32_t value = 0;
  int bitWidth = 32;
  bool isFlag = false;
  bool editable = true;
  bool changed = false;
};

static std::vector<RegViewRow> g_regRows;

static void refreshRegView() {
  if (!g_hwndRegView)
    return;

  std::vector<RegViewRow> rows;
  RegViewRow coreRow;
  coreRow.kind = REG_ROW_CORE;
  coreRow.col0 = g_coreExpanded ? "[-] Core" : "[+] Core";
  rows.push_back(std::move(coreRow));

  if (g_coreExpanded && g_engine) {
    auto regs = g_engine->getRegisters();
    auto flags = g_engine->getStatusFlags();
    rows.reserve(1 + regs.size() + flags.size());

    for (const auto &rv : regs) {
      char hbuf[32], dbuf[32];
      if (rv.bitWidth <= 8) {
        std::snprintf(hbuf, sizeof(hbuf), "0x%02X", rv.value & 0xFFu);
        std::snprintf(dbuf, sizeof(dbuf), "%u", rv.value & 0xFFu);
      } else if (rv.bitWidth <= 16) {
        std::snprintf(hbuf, sizeof(hbuf), "0x%04X", rv.value & 0xFFFFu);
        std::snprintf(dbuf, sizeof(dbuf), "%u", rv.value & 0xFFFFu);
      } else {
        std::snprintf(hbuf, sizeof(hbuf), "0x%08X", rv.value);
        std::snprintf(dbuf, sizeof(dbuf), "%u", rv.value);
      }
      RegViewRow r;
      r.kind = REG_ROW_REG;
      r.name = rv.name;
      r.col0 = "  " + rv.name;
      r.col1 = hbuf;
      r.col2 = dbuf;
      r.value = rv.value;
      r.bitWidth = rv.bitWidth;
      r.isFlag = false;
      r.editable = rv.editable;
      r.changed = (rv.value != rv.prevValue);
      rows.push_back(std::move(r));
    }

    if (!flags.empty()) {
      char cbuf[32], dbuf[32];
      std::snprintf(cbuf, sizeof(cbuf), "0x%08X", flags[0].value);
      std::snprintf(dbuf, sizeof(dbuf), "%u", flags[0].value);
      RegViewRow hdr;
      hdr.kind = REG_ROW_FLAG_HEADER;
      hdr.name = flags[0].name;
      hdr.col0 =
          std::string(g_cpsrExpanded ? "  [-] " : "  [+] ") + flags[0].name;
      hdr.col1 = cbuf;
      hdr.col2 = dbuf;
      hdr.value = flags[0].value;
      hdr.bitWidth = flags[0].bitWidth;
      hdr.isFlag = true;
      hdr.editable = flags[0].editable;
      hdr.changed = (flags[0].value != flags[0].prevValue);
      rows.push_back(std::move(hdr));

      if (g_cpsrExpanded) {
        for (size_t fi = 1; fi < flags.size(); ++fi) {
          char fb[16];
          std::snprintf(fb, sizeof(fb), "%u", flags[fi].value);
          RegViewRow fr;
          fr.kind = REG_ROW_FLAG;
          fr.name = flags[fi].name;
          fr.col0 = "    " + flags[fi].name;
          fr.col1 = fb;
          fr.col2 = fb;
          fr.value = flags[fi].value;
          fr.bitWidth = flags[fi].bitWidth;
          fr.isFlag = true;
          fr.editable = flags[fi].editable;
          fr.changed = (flags[fi].value != flags[fi].prevValue);
          rows.push_back(std::move(fr));
        }
      }
    }
  }

  int oldCount = ListView_GetItemCount(g_hwndRegView);
  int newCount = static_cast<int>(rows.size());
  bool changedAny = (oldCount != newCount);

  SendMessageA(g_hwndRegView, WM_SETREDRAW, FALSE, 0);
  if (oldCount > newCount) {
    for (int i = oldCount - 1; i >= newCount; --i)
      ListView_DeleteItem(g_hwndRegView, i);
  }
  for (int i = 0; i < newCount; ++i) {
    const auto &r = rows[static_cast<size_t>(i)];
    const bool hasOld = (i < static_cast<int>(g_regRows.size()));
    const RegViewRow *oldR =
        hasOld ? &g_regRows[static_cast<size_t>(i)] : nullptr;

    if (i >= oldCount) {
      LVITEMA it{};
      it.mask = LVIF_TEXT;
      it.iItem = i;
      it.pszText = const_cast<char *>(r.col0.c_str());
      ListView_InsertItem(g_hwndRegView, &it);
      ListView_SetItemText(g_hwndRegView, i, 1,
                           const_cast<char *>(r.col1.c_str()));
      ListView_SetItemText(g_hwndRegView, i, 2,
                           const_cast<char *>(r.col2.c_str()));
      changedAny = true;
    } else {
      if (!oldR || oldR->col0 != r.col0) {
        ListView_SetItemText(g_hwndRegView, i, 0,
                             const_cast<char *>(r.col0.c_str()));
        changedAny = true;
      }
      if (!oldR || oldR->col1 != r.col1) {
        ListView_SetItemText(g_hwndRegView, i, 1,
                             const_cast<char *>(r.col1.c_str()));
        changedAny = true;
      }
      if (!oldR || oldR->col2 != r.col2) {
        ListView_SetItemText(g_hwndRegView, i, 2,
                             const_cast<char *>(r.col2.c_str()));
        changedAny = true;
      }
      if (!oldR || oldR->changed != r.changed || oldR->editable != r.editable) {
        changedAny = true;
      }
    }
  }
  g_regRows = std::move(rows);
  SendMessageA(g_hwndRegView, WM_SETREDRAW, TRUE, 0);
  if (changedAny)
    InvalidateRect(g_hwndRegView, nullptr, FALSE);
}

static LRESULT CALLBACK RegListSubProc(HWND hwnd, UINT msg, WPARAM wParam,
                                       LPARAM lParam) {
  switch (msg) {
  case WM_COMMAND:
    if (LOWORD(wParam) == ID_CTRL_REG_WRITE) {
      commitRegEdit();
      return 0;
    }
    break;
  case WM_VSCROLL:
  case WM_HSCROLL:
  case WM_MOUSEWHEEL:
    cancelRegEdit();
    break;
  case WM_NOTIFY: {
    NMHDR *nm = reinterpret_cast<NMHDR *>(lParam);
    if (nm &&
        (nm->code == HDN_BEGINTRACKA || nm->code == HDN_BEGINTRACKW ||
         nm->code == HDN_ITEMCHANGINGA || nm->code == HDN_ITEMCHANGINGW)) {
      cancelRegEdit();
    }
    break;
  }
  }
  return CallWindowProcA(g_origRegListProc, hwnd, msg, wParam, lParam);
}

static void handleRegListClick(int rowIdx, int subItem) {
  if (!g_hwndRegView || rowIdx < 0 ||
      rowIdx >= static_cast<int>(g_regRows.size())) {
    cancelRegEdit();
    return;
  }
  const auto &row = g_regRows[static_cast<size_t>(rowIdx)];
  if (row.kind == REG_ROW_CORE) {
    cancelRegEdit();
    g_coreExpanded = !g_coreExpanded;
    refreshRegView();
    return;
  }
  if (row.kind == REG_ROW_FLAG_HEADER && subItem == 0) {
    cancelRegEdit();
    g_cpsrExpanded = !g_cpsrExpanded;
    refreshRegView();
    return;
  }
  if ((subItem == 1 || subItem == 2) && !g_running && g_engine) {
    RECT subRc{};
    if (!ListView_GetSubItemRect(g_hwndRegView, rowIdx, subItem, LVIR_BOUNDS,
                                 &subRc))
      return;
    int colX = subRc.left;
    int colW = subRc.right - subRc.left;
    int rowY = subRc.top;
    int rowH = std::max(S(16), static_cast<int>(subRc.bottom - subRc.top));
    bool initDec = (subItem == 2);
    beginRegEdit(g_hwndRegView, row.name, row.value, row.bitWidth, row.isFlag,
                 row.editable, rowY, rowH, colX, colW, initDec);
    return;
  }
  cancelRegEdit();
}

// ============================================================================
// Disassembly Pane WindowProc
// ============================================================================
static LRESULT CALLBACK DisasmViewProc(HWND hwnd, UINT msg, WPARAM wParam,
                                       LPARAM lParam) {
  switch (msg) {
  case WM_GETMINMAXINFO: {
    auto *mmi = reinterpret_cast<MINMAXINFO *>(lParam);
    if (mmi) {
      mmi->ptMinTrackSize.x = S(g_showCircuitPane ? 860 : 640);
      mmi->ptMinTrackSize.y = S(540);
    }
    return 0;
  }

  case WM_ERASEBKGND:
    return 1;
  case WM_SIZE:
    InvalidateRect(hwnd, nullptr, FALSE);
    return 0;
  case WM_MOUSEWHEEL: {
    int delta = GET_WHEEL_DELTA_WPARAM(wParam);
    g_disasmScroll = std::max(0, g_disasmScroll - (delta / 120) * 3);
    InvalidateRect(hwnd, nullptr, FALSE);
    return 0;
  }
  case WM_LBUTTONDOWN: {
    int x = LOWORD(lParam);
    int y = HIWORD(lParam);
    int hdrH = S(22), rowH = S(18);
    if (y < hdrH) {
      POINT pt = {x, y};
      MapWindowPoints(hwnd, g_hwndMain, &pt, 1);
      SendMessageA(g_hwndMain, WM_START_PANE_DRAG, PANE_DISASM,
                   MAKELPARAM(pt.x, pt.y));
      return 0;
    }
    if (y >= hdrH && x <= S(28)) {
      int row = (y - hdrH) / rowH + g_disasmScroll;
      if (row >= 0 && row < static_cast<int>(g_asmOut.codeAddrs.size())) {
        toggleBreakpointAtAddr(g_asmOut.codeAddrs[static_cast<size_t>(row)]);
      }
    }
    return 0;
  }
  case WM_PAINT: {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);

    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
    HGDIOBJ oldBmp = SelectObject(memDC, bmp);

    HBRUSH bg = CreateSolidBrush(RGB(255, 255, 255));
    FillRect(memDC, &rc, bg);
    DeleteObject(bg);

    int hdrH = S(22), gutW = S(26), rowH = S(18);
    RECT hdr = {0, 0, rc.right, hdrH};
    drawKeilPaneHeader(memDC, hdr, "Disassembly");

    // Gutter background
    RECT gut = {0, hdrH, gutW, rc.bottom};
    HBRUSH gbr = CreateSolidBrush(RGB(242, 242, 242));
    FillRect(memDC, &gut, gbr);
    DeleteObject(gbr);

    SetBkMode(memDC, TRANSPARENT);
    HFONT oldF = static_cast<HFONT>(SelectObject(memDC, g_fontMono));

    int visRows = (rc.bottom - hdrH) / rowH + 1;
    int total = static_cast<int>(g_asmOut.codeAddrs.size());

    for (int i = 0; i < visRows && g_engine; ++i) {
      int idx = g_disasmScroll + i;
      if (idx >= total)
        break;
      uint32_t addr = g_asmOut.codeAddrs[static_cast<size_t>(idx)];
      uint32_t word = g_engine->readMem32(addr);
      int y = hdrH + i * rowH;

      bool isPc = (addr == g_engine->getPC());
      bool isBp = (g_breakpoints.count(addr) > 0);

      if (isPc) {
        RECT hl = {gutW, y, rc.right, y + rowH};
        HBRUSH ybr = CreateSolidBrush(RGB(255, 243, 150));
        FillRect(memDC, &hl, ybr);
        DeleteObject(ybr);
      }
      if (isBp) {
        drawBreakpointDot(memDC, gutW / 2, y + rowH / 2);
      }
      if (isPc) {
        drawPcArrow(memDC, S(6), y + rowH / 2);
      }

      std::string dis = g_engine->disassembleAt(addr);
      // Split into mnemonic and operands for crisp aligned columns across all
      // MCUs
      std::string mnem = dis;
      std::string ops;
      size_t ws = dis.find_first_of(" \t");
      if (ws != std::string::npos) {
        mnem = dis.substr(0, ws);
        size_t opStart = dis.find_first_not_of(" \t", ws);
        if (opStart != std::string::npos) {
          ops = dis.substr(opStart);
        }
      }

      SetTextColor(memDC, RGB(110, 110, 110));
      RECT ar = {gutW + S(4), y, gutW + S(94), y + rowH};
      char abuf[16];
      std::snprintf(abuf, sizeof(abuf), "0x%08X", addr);
      DrawTextA(memDC, abuf, -1, &ar, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

      SetTextColor(memDC, RGB(0, 90, 150));
      RECT wr = {gutW + S(98), y, gutW + S(176), y + rowH};
      char wbuf[16];
      std::snprintf(wbuf, sizeof(wbuf), "%08X", word);
      DrawTextA(memDC, wbuf, -1, &wr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

      SetTextColor(memDC, RGB(0, 0, 0));
      RECT mr = {gutW + S(180), y, gutW + S(258), y + rowH};
      DrawTextA(memDC, mnem.c_str(), -1, &mr,
                DT_LEFT | DT_VCENTER | DT_SINGLELINE);

      if (!ops.empty()) {
        RECT opr = {gutW + S(260), y, rc.right - S(4), y + rowH};
        DrawTextA(memDC, ops.c_str(), -1, &opr,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE);
      }
    }

    SelectObject(memDC, oldF);
    BitBlt(hdc, 0, 0, rc.right, rc.bottom, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(bmp);
    DeleteDC(memDC);
    EndPaint(hwnd, &ps);
    return 0;
  }
  }
  return DefWindowProcA(hwnd, msg, wParam, lParam);
}

// ============================================================================
// Memory 1 Pane WindowProc
// ============================================================================
static LRESULT CALLBACK MemViewProc(HWND hwnd, UINT msg, WPARAM wParam,
                                    LPARAM lParam) {
  switch (msg) {
  case WM_GETMINMAXINFO: {
    auto *mmi = reinterpret_cast<MINMAXINFO *>(lParam);
    if (mmi) {
      mmi->ptMinTrackSize.x = S(g_showCircuitPane ? 860 : 640);
      mmi->ptMinTrackSize.y = S(540);
    }
    return 0;
  }

  case WM_ERASEBKGND:
    return 1;
  case WM_SIZE:
    InvalidateRect(hwnd, nullptr, FALSE);
    return 0;
  case WM_LBUTTONDOWN: {
    int y = HIWORD(lParam);
    if (y < S(22)) {
      POINT pt = {LOWORD(lParam), y};
      MapWindowPoints(hwnd, g_hwndMain, &pt, 1);
      SendMessageA(g_hwndMain, WM_START_PANE_DRAG, PANE_MEMORY,
                   MAKELPARAM(pt.x, pt.y));
    }
    return 0;
  }
  case WM_MOUSEWHEEL: {
    int delta = GET_WHEEL_DELTA_WPARAM(wParam);
    g_memScroll = std::max(0, g_memScroll - (delta / 120) * 2);
    InvalidateRect(hwnd, nullptr, FALSE);
    return 0;
  }
  case WM_PAINT: {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);

    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
    HGDIOBJ oldBmp = SelectObject(memDC, bmp);

    HBRUSH bg = CreateSolidBrush(RGB(255, 255, 255));
    FillRect(memDC, &rc, bg);
    DeleteObject(bg);

    int hdrH = S(22), barH = S(26), rowH = S(17);
    RECT hdr = {0, 0, rc.right, hdrH};
    drawKeilPaneHeader(memDC, hdr, "Memory 1");

    // Sub-bar for Address input
    RECT bar = {0, hdrH, rc.right, hdrH + barH};
    HBRUSH bbr = CreateSolidBrush(RGB(245, 245, 245));
    FillRect(memDC, &bar, bbr);
    DeleteObject(bbr);

    SetBkMode(memDC, TRANSPARENT);
    HFONT oldF = static_cast<HFONT>(SelectObject(memDC, g_fontUi));
    SetTextColor(memDC, RGB(40, 40, 40));
    RECT lr = {S(6), hdrH, S(64), hdrH + barH};
    DrawTextA(memDC, "Address:", -1, &lr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    SelectObject(memDC, g_fontMono);
    int topY = hdrH + barH + S(2);
    int visRows = (rc.bottom - topY) / rowH + 1;
    uint32_t base = g_memViewBase + static_cast<uint32_t>(g_memScroll) * 16u;

    for (int r = 0; r < visRows; ++r) {
      uint32_t addr = base + static_cast<uint32_t>(r) * 16u;
      int y = topY + r * rowH;

      char abuf[16];
      std::snprintf(abuf, sizeof(abuf), "0x%08X:", addr);
      SetTextColor(memDC, RGB(90, 90, 90));
      RECT ar = {S(6), y, S(98), y + rowH};
      DrawTextA(memDC, abuf, -1, &ar, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

      char ascii[17] = {};
      int x = S(104);
      for (int c = 0; c < 16; ++c) {
        uint32_t a = addr + static_cast<uint32_t>(c);
        uint8_t val = g_engine ? g_engine->readMem8(a) : 0;
        char bb[4];
        std::snprintf(bb, sizeof(bb), "%02X", val);
        SetTextColor(memDC, RGB(0, 0, 0));
        RECT br = {x, y, x + S(22), y + rowH};
        DrawTextA(memDC, bb, -1, &br, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        x += (c % 4 == 3) ? S(28) : S(21);
        ascii[c] = (val >= 32 && val < 127) ? static_cast<char>(val) : '.';
      }
      SetTextColor(memDC, RGB(0, 90, 0));
      RECT ascr = {x + S(6), y, rc.right - S(4), y + rowH};
      DrawTextA(memDC, ascii, -1, &ascr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }

    SelectObject(memDC, oldF);
    BitBlt(hdc, 0, 0, rc.right, rc.bottom, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(bmp);
    DeleteDC(memDC);
    EndPaint(hwnd, &ps);
    return 0;
  }
  }
  return DefWindowProcA(hwnd, msg, wParam, lParam);
}

struct TbBtnInfo {
  int id;
  const char *label;
  int x;
  int w;
  HWND hwnd;
};
static TbBtnInfo g_tbBtns[] = {
    {ID_FILE_NEW, "New", 6, 40, nullptr},
    {ID_FILE_OPEN, "Open", 48, 44, nullptr},
    {ID_FILE_SAVE, "Save", 94, 44, nullptr},
    {ID_BUILD_ASM, "Build", 148, 48, nullptr},
    {ID_DBG_RESET, "Reset", 206, 48, nullptr},
    {ID_DBG_RUN, "Run", 256, 42, nullptr},
    {ID_DBG_STOP, "Stop", 300, 44, nullptr},
    {ID_DBG_STEP_INTO, "Step Into", 348, 66, nullptr},
    {ID_DBG_STEP_OVER, "Step Over", 416, 68, nullptr},
    {ID_DBG_STEP_OUT, "Step Out", 486, 62, nullptr},
    {ID_DBG_TOGGLE_BP, "Breakpoint", 550, 74, nullptr},
};

static void layoutToolbar() {
  for (auto &b : g_tbBtns) {
    if (b.hwnd) {
      MoveWindow(b.hwnd, S(b.x), S(4), S(b.w), S(26), TRUE);
      SendMessageA(b.hwnd, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontUi),
                   TRUE);
    }
  }
  if (g_hwndFileCombo) {
    MoveWindow(g_hwndFileCombo, S(630), S(5), S(130), S(180), TRUE);
    SendMessageA(g_hwndFileCombo, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_fontUi), TRUE);
  }
  if (g_hwndAddFileBtn) {
    MoveWindow(g_hwndAddFileBtn, S(764), S(4), S(42), S(26), TRUE);
    SendMessageA(g_hwndAddFileBtn, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_fontUi), TRUE);
  }
  if (g_hwndRemFileBtn) {
    MoveWindow(g_hwndRemFileBtn, S(808), S(4), S(40), S(26), TRUE);
    SendMessageA(g_hwndRemFileBtn, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_fontUi), TRUE);
  }
  if (g_hwndRunModeCombo) {
    MoveWindow(g_hwndRunModeCombo, S(852), S(5), S(112), S(140), TRUE);
    SendMessageA(g_hwndRunModeCombo, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_fontUi), TRUE);
  }
  if (g_hwndLangCombo) {
    MoveWindow(g_hwndLangCombo, S(968), S(5), S(104), S(140), TRUE);
    SendMessageA(g_hwndLangCombo, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_fontUi), TRUE);
  }
  if (g_hwndSpeedCombo) {
    MoveWindow(g_hwndSpeedCombo, S(1076), S(5), S(96), S(180), TRUE);
    SendMessageA(g_hwndSpeedCombo, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_fontUi), TRUE);
  }
  if (g_hwndHelpHoverBtn) {
    MoveWindow(g_hwndHelpHoverBtn, S(1178), S(4), S(78), S(26), TRUE);
    SendMessageA(g_hwndHelpHoverBtn, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_fontUi), TRUE);
  }
}

// ============================================================================
// Layout Management (Single-Screen 5-Pane Keil uVision Layout)
// ============================================================================
struct MainLayoutRects {
  RECT slot[5]{};
  RECT splitLeft{};
  RECT splitCenter{};
  RECT splitHoriz{};
  RECT splitBot{};
  RECT splitRight{};
  RECT rightCircuit{};
  RECT rightSensors{};
  int tbH = 0;
  int hdrH = 0;
  int gap = 0;
  int availH = 0;
  int topH = 0;
  int botY = 0;
  int centerX = 0;
  int centerW = 0;
  int mainW = 0;
};

static MainLayoutRects computeMainLayout(const RECT &rc) {
  MainLayoutRects lay;
  lay.tbH = S(34);
  lay.hdrH = S(22);
  lay.gap = S(5);

  RECT stRc{};
  if (g_hwndStatus)
    GetWindowRect(g_hwndStatus, &stRc);
  int stH = stRc.bottom - stRc.top;

  lay.availH = std::max(S(200), static_cast<int>(rc.bottom) - lay.tbH - stH);

  // Reserve docked right column (Circuit Studio and/or I/O Sensors)
  bool anyRight = (g_showCircuitPane || g_showSensorsPane);
  int rightW = 0;
  if (anyRight) {
    int minRightW = g_showCircuitPane ? S(420) : S(240);
    int maxRightW = std::max(minRightW, static_cast<int>(rc.right) - S(320));
    rightW = std::clamp(S(g_rightPaneW), minRightW, maxRightW);
    lay.mainW = std::max(S(260), static_cast<int>(rc.right) - rightW - lay.gap);
    int rx = lay.mainW + lay.gap;
    lay.splitRight = {lay.mainW - S(2), lay.tbH, rx + S(2),
                      lay.tbH + lay.availH};
    if (g_showCircuitPane && g_showSensorsPane) {
      int topR = (lay.availH - lay.gap) / 2 + (lay.availH - lay.gap) / 8;
      lay.rightCircuit = {rx, lay.tbH, rc.right, lay.tbH + topR};
      lay.rightSensors = {rx, lay.tbH + topR + lay.gap, rc.right,
                          lay.tbH + lay.availH};
    } else if (g_showCircuitPane) {
      lay.rightCircuit = {rx, lay.tbH, rc.right, lay.tbH + lay.availH};
    } else {
      lay.rightSensors = {rx, lay.tbH, rc.right, lay.tbH + lay.availH};
    }
  } else {
    lay.mainW = static_cast<int>(rc.right);
  }

  bool anyBot = (g_showMemoryPane || g_showOutputPane);
  bool anyTop = (g_showLeftPane || g_showEditorPane || g_showDisasmPane);
  int botH = 0;
  if (anyBot && anyTop) {
    int maxBotH = std::max(S(80), lay.availH - S(120) - lay.gap);
    botH = std::clamp(S(g_bottomPaneH), S(80), maxBotH);
    lay.topH = lay.availH - botH - lay.gap;
    lay.botY = lay.tbH + lay.topH + lay.gap;
    lay.splitHoriz = {0, lay.tbH + lay.topH - S(2), lay.mainW, lay.botY + S(2)};
  } else if (anyBot) {
    botH = lay.availH;
    lay.topH = 0;
    lay.botY = lay.tbH;
  } else {
    lay.topH = lay.availH;
    lay.botY = lay.tbH + lay.availH;
  }

  // Top row: left (Explorer|Registers|History), editor, optional disassembly
  int leftW = 0;
  if (g_showLeftPane) {
    bool anyCenter = (g_showEditorPane || g_showDisasmPane);
    if (anyCenter) {
      int maxLeftW = std::max(S(100), lay.mainW - S(200));
      leftW = std::clamp(S(g_leftPaneW), S(100), maxLeftW);
      lay.centerX = leftW + lay.gap;
      lay.centerW = std::max(S(120), lay.mainW - lay.centerX);
      lay.splitLeft = {leftW - S(2), lay.tbH, lay.centerX + S(2),
                       lay.tbH + lay.topH};
    } else {
      leftW = lay.mainW;
      lay.centerX = lay.mainW;
      lay.centerW = 0;
    }
  } else {
    lay.centerX = 0;
    lay.centerW = lay.mainW;
  }

  int edPaneW = lay.centerW;
  int disX = lay.mainW;
  int disW = 0;
  if (g_showEditorPane && g_showDisasmPane) {
    double cs = std::clamp(g_centerSplit, 0.15, 0.85);
    edPaneW = static_cast<int>((lay.centerW - lay.gap) * cs);
    disX = lay.centerX + edPaneW + lay.gap;
    disW = std::max(S(80), lay.mainW - disX);
    lay.splitCenter = {lay.centerX + edPaneW - S(2), lay.tbH, disX + S(2),
                       lay.tbH + lay.topH};
  } else if (g_showDisasmPane) {
    edPaneW = 0;
    disX = lay.centerX;
    disW = lay.centerW;
  }

  lay.slot[0] = g_showLeftPane ? RECT{0, lay.tbH, leftW, lay.tbH + lay.topH}
                               : RECT{0, 0, 0, 0};
  lay.slot[1] = g_showEditorPane
                    ? RECT{lay.centerX, lay.tbH, lay.centerX + edPaneW,
                           lay.tbH + lay.topH}
                    : RECT{0, 0, 0, 0};
  lay.slot[2] = g_showDisasmPane
                    ? RECT{disX, lay.tbH, disX + disW, lay.tbH + lay.topH}
                    : RECT{0, 0, 0, 0};

  // Bottom row: slot[3] = Memory (bottom-left), slot[4] = Build Output
  // (bottom-center)
  if (g_showMemoryPane && g_showOutputPane) {
    double bs = std::clamp(g_bottomSplit, 0.15, 0.85);
    int botLeftW = static_cast<int>((lay.mainW - lay.gap) * bs);
    int outX = botLeftW + lay.gap;
    int outW = std::max(S(80), lay.mainW - outX);
    lay.slot[3] = {0, lay.botY, botLeftW, lay.botY + botH};
    lay.slot[4] = {outX, lay.botY, outX + outW, lay.botY + botH};
    lay.splitBot = {botLeftW - S(2), lay.botY, outX + S(2), lay.botY + botH};
  } else if (g_showMemoryPane) {
    lay.slot[3] = {0, lay.botY, lay.mainW, lay.botY + botH};
    lay.slot[4] = {0, 0, 0, 0};
  } else if (g_showOutputPane) {
    lay.slot[3] = {0, 0, 0, 0};
    lay.slot[4] = {0, lay.botY, lay.mainW, lay.botY + botH};
  } else {
    lay.slot[3] = {0, 0, 0, 0};
    lay.slot[4] = {0, 0, 0, 0};
  }
  return lay;
}

static void refreshTraceTab(bool force) {
  if (!g_hwndTraceList || !g_hwndTraceFilter || !g_hwndTraceInfo)
    return;
  if (!force && g_lastTraceUiVersion == g_regTrace.version)
    return;
  g_lastTraceUiVersion = g_regTrace.version;

  // Preserve current filter selection
  char prevSel[64] = "All";
  int curSel =
      static_cast<int>(SendMessageA(g_hwndTraceFilter, CB_GETCURSEL, 0, 0));
  if (curSel > 0) {
    SendMessageA(g_hwndTraceFilter, CB_GETLBTEXT, static_cast<WPARAM>(curSel),
                 reinterpret_cast<LPARAM>(prevSel));
  }

  std::vector<std::string> regNames;
  regNames.reserve(g_regTrace.history.size());
  for (const auto &kv : g_regTrace.history)
    regNames.push_back(kv.first);
  std::sort(regNames.begin(), regNames.end());

  SendMessageA(g_hwndTraceFilter, WM_SETREDRAW, FALSE, 0);
  SendMessageA(g_hwndTraceFilter, CB_RESETCONTENT, 0, 0);
  SendMessageA(g_hwndTraceFilter, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>("All"));
  int restoreIdx = 0;
  for (size_t i = 0; i < regNames.size(); ++i) {
    SendMessageA(g_hwndTraceFilter, CB_ADDSTRING, 0,
                 reinterpret_cast<LPARAM>(regNames[i].c_str()));
    if (curSel > 0 && regNames[i] == prevSel)
      restoreIdx = static_cast<int>(i + 1);
  }
  SendMessageA(g_hwndTraceFilter, CB_SETCURSEL, restoreIdx, 0);
  SendMessageA(g_hwndTraceFilter, WM_SETREDRAW, TRUE, 0);

  bool showAll = (restoreIdx == 0);
  std::string filterReg =
      showAll ? "" : regNames[static_cast<size_t>(restoreIdx - 1)];

  struct TraceRow {
    std::string reg;
    RegChangeEntry e;
  };
  std::vector<TraceRow> rows;
  for (const auto &kv : g_regTrace.history) {
    if (!showAll && kv.first != filterReg)
      continue;
    for (const auto &e : kv.second)
      rows.push_back({kv.first, e});
  }
  std::sort(rows.begin(), rows.end(), [](const TraceRow &a, const TraceRow &b) {
    if (a.e.step != b.e.step)
      return a.e.step < b.e.step;
    return a.reg < b.reg;
  });

  // Cap displayed rows to the latest 1500 entries so UI stays instant
  size_t startIdx = (rows.size() > 1500) ? (rows.size() - 1500) : 0;

  SendMessageA(g_hwndTraceList, WM_SETREDRAW, FALSE, 0);
  ListView_DeleteAllItems(g_hwndTraceList);
  for (size_t i = startIdx; i < rows.size(); ++i) {
    const auto &tr = rows[i];
    int rowIdx = static_cast<int>(i - startIdx);
    LVITEMA it{};
    it.mask = LVIF_TEXT;
    it.iItem = rowIdx;
    it.pszText = const_cast<char *>(tr.reg.c_str());
    ListView_InsertItem(g_hwndTraceList, &it);

    char b[48];
    std::snprintf(b, sizeof(b), "%llu",
                  static_cast<unsigned long long>(tr.e.step));
    ListView_SetItemText(g_hwndTraceList, rowIdx, 1, b);
    if (tr.e.line >= 0)
      std::snprintf(b, sizeof(b), "%d", tr.e.line + 1);
    else
      std::snprintf(b, sizeof(b), "-");
    ListView_SetItemText(g_hwndTraceList, rowIdx, 2, b);
    std::snprintf(b, sizeof(b), "0x%08X", tr.e.pc);
    ListView_SetItemText(g_hwndTraceList, rowIdx, 3, b);
    std::snprintf(b, sizeof(b), "0x%08X", tr.e.prev);
    ListView_SetItemText(g_hwndTraceList, rowIdx, 4, b);
    std::snprintf(b, sizeof(b), "0x%08X", tr.e.value);
    ListView_SetItemText(g_hwndTraceList, rowIdx, 5, b);
  }
  SendMessageA(g_hwndTraceList, WM_SETREDRAW, TRUE, 0);
  InvalidateRect(g_hwndTraceList, nullptr, FALSE);

  char info[192];
  std::snprintf(info, sizeof(info),
                "Debug Mode: %s | Steps: %llu | Changes: %zu",
                g_debugMode ? "ON" : "OFF",
                static_cast<unsigned long long>(g_regTrace.stepCount),
                g_regTrace.totalChanges());
  SetWindowTextA(g_hwndTraceInfo, info);
}

static void copyTraceTabCsv(HWND owner) {
  char selBuf[64] = "All";
  int sel =
      static_cast<int>(SendMessageA(g_hwndTraceFilter, CB_GETCURSEL, 0, 0));
  if (sel > 0) {
    SendMessageA(g_hwndTraceFilter, CB_GETLBTEXT, static_cast<WPARAM>(sel),
                 reinterpret_cast<LPARAM>(selBuf));
  }
  bool all = (sel <= 0);
  struct TraceRow {
    std::string reg;
    RegChangeEntry e;
  };
  std::vector<TraceRow> rows;
  for (const auto &kv : g_regTrace.history) {
    if (!all && kv.first != selBuf)
      continue;
    for (const auto &e : kv.second)
      rows.push_back({kv.first, e});
  }
  std::sort(rows.begin(), rows.end(), [](const TraceRow &a, const TraceRow &b) {
    if (a.e.step != b.e.step)
      return a.e.step < b.e.step;
    return a.reg < b.reg;
  });
  std::ostringstream ss;
  ss << "register,step,line,pc,prev,new\r\n";
  for (const auto &tr : rows) {
    char pc[16], pr[16], nw[16];
    std::snprintf(pc, sizeof(pc), "0x%08X", tr.e.pc);
    std::snprintf(pr, sizeof(pr), "0x%08X", tr.e.prev);
    std::snprintf(nw, sizeof(nw), "0x%08X", tr.e.value);
    ss << tr.reg << "," << tr.e.step << ","
       << (tr.e.line >= 0 ? tr.e.line + 1 : -1) << "," << pc << "," << pr << ","
       << nw << "\r\n";
  }
  std::string out = ss.str();
  if (OpenClipboard(owner)) {
    EmptyClipboard();
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, out.size() + 1);
    if (hMem) {
      void *dst = GlobalLock(hMem);
      if (dst) {
        std::memcpy(dst, out.c_str(), out.size() + 1);
        GlobalUnlock(hMem);
        SetClipboardData(CF_TEXT, hMem);
      } else {
        GlobalFree(hMem);
      }
    }
    CloseClipboard();
  }
}

static void showStartupCodeViewer(HWND owner) {
  auto sc =
      bopcore::ComponentDatabase::instance().getMcuStartupCode(g_activeMcuId);
  if (!sc.found) {
    MessageBoxA(owner, "No startup code record found for the active MCU.",
                "Startup Code", MB_OK | MB_ICONINFORMATION);
    return;
  }

  static bool reg = false;
  if (!reg) {
    WNDCLASSA wc{};
    wc.lpfnWndProc = [](HWND h, UINT m, WPARAM wp, LPARAM lp) -> LRESULT {
      if (m == WM_COMMAND && (LOWORD(wp) == IDOK || LOWORD(wp) == IDCANCEL)) {
        DestroyWindow(h);
        return 0;
      }
      if (m == WM_SIZE) {
        HWND hMeta = GetDlgItem(h, 9101);
        HWND hCode = GetDlgItem(h, 9102);
        HWND hClose = GetDlgItem(h, IDOK);
        RECT rc{};
        GetClientRect(h, &rc);
        if (hMeta)
          MoveWindow(hMeta, 12, 10, rc.right - 24, 42, TRUE);
        if (hCode)
          MoveWindow(hCode, 12, 58, rc.right - 24, rc.bottom - 104, TRUE);
        if (hClose)
          MoveWindow(hClose, rc.right - 92, rc.bottom - 36, 80, 26, TRUE);
        return 0;
      }
      if (m == WM_CLOSE) {
        DestroyWindow(h);
        return 0;
      }
      return DefWindowProcA(h, m, wp, lp);
    };
    wc.hInstance = g_hInst;
    wc.lpszClassName = "BopStartupViewer";
    wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    RegisterClassA(&wc);
    reg = true;
  }

  std::string title =
      sc.startupFile + " — Startup Code (" + g_activeMcuId + ")";
  RECT pr{};
  GetWindowRect(owner, &pr);
  int w = 740, h = 520;
  HWND dlg = CreateWindowExA(WS_EX_DLGMODALFRAME, "BopStartupViewer",
                             title.c_str(), WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             pr.left + ((pr.right - pr.left) - w) / 2,
                             pr.top + ((pr.bottom - pr.top) - h) / 2, w, h,
                             owner, nullptr, g_hInst, nullptr);
  std::ostringstream meta;
  meta << "Language: " << sc.language
       << "   |   Reset Vector: " << sc.resetVector
       << "   |   Entry: " << sc.entrySymbol << "\r\n"
       << "Memory: " << sc.linkerOrigin << "   |   Source: " << sc.sourceRepo;
  HWND hMeta = CreateWindowA("STATIC", meta.str().c_str(),
                             WS_CHILD | WS_VISIBLE, 12, 10, w - 40, 42, dlg,
                             reinterpret_cast<HMENU>(9101), g_hInst, nullptr);
  SendMessageA(hMeta, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontUi), TRUE);

  // Convert LF to CRLF for Win32 EDIT control
  std::string crlf;
  crlf.reserve(sc.startupCode.size() + 128);
  for (size_t i = 0; i < sc.startupCode.size(); ++i) {
    if (sc.startupCode[i] == '\n' && (i == 0 || sc.startupCode[i - 1] != '\r'))
      crlf.push_back('\r');
    crlf.push_back(sc.startupCode[i]);
  }
  HWND hCode = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", crlf.c_str(),
                               WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL |
                                   ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL |
                                   ES_AUTOHSCROLL,
                               12, 58, w - 40, h - 140, dlg,
                               reinterpret_cast<HMENU>(9102), g_hInst, nullptr);
  SendMessageA(hCode, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontMono), TRUE);

  HWND hClose = CreateWindowA(
      "BUTTON", "Close", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, w - 108,
      h - 72, 80, 26, dlg, reinterpret_cast<HMENU>(IDOK), g_hInst, nullptr);
  SendMessageA(hClose, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontUi), TRUE);
}

static void refreshExplorerTree() {
  if (!g_hwndExplorerTree)
    return;
  g_explorerSourceItemMap.clear();
  g_explorerStartupItem = nullptr;

  SendMessageA(g_hwndExplorerTree, WM_SETREDRAW, FALSE, 0);
  TreeView_DeleteAllItems(g_hwndExplorerTree);

  auto addNode = [&](HTREEITEM parent, const std::string &text,
                     bool expand = true) -> HTREEITEM {
    TVINSERTSTRUCTA tvis{};
    tvis.hParent = parent;
    tvis.hInsertAfter = TVI_LAST;
    tvis.item.mask = TVIF_TEXT;
    tvis.item.pszText = const_cast<char *>(text.c_str());
    HTREEITEM h = TreeView_InsertItem(g_hwndExplorerTree, &tvis);
    if (expand && parent != TVI_ROOT)
      TreeView_Expand(g_hwndExplorerTree, parent, TVE_EXPAND);
    return h;
  };

  auto &db = bopcore::ComponentDatabase::instance();
  auto spec = db.getMcuSpec(g_activeMcuId);
  auto memMap = db.getMcuMemoryMap(g_activeMcuId);
  auto startup = db.getMcuStartupCode(g_activeMcuId);

  std::string mcuTitle =
      spec.found ? (spec.name + " (" + spec.core + ")") : g_activeMcuId;
  HTREEITEM hRoot = addNode(TVI_ROOT, "Target: " + mcuTitle, true);

  // Flash & SRAM Storage Check against actual MCU Flash capacity
  const bopcore::McuEntry *catEntry =
      bopcore::McuCatalog::findById(g_activeMcuId);
  uint64_t flashTotalBytes =
      (spec.found && spec.flashKb > 0)
          ? static_cast<uint64_t>(spec.flashKb) * 1024ull
          : (catEntry && catEntry->flashKB > 0
                 ? static_cast<uint64_t>(catEntry->flashKB) * 1024ull
                 : 65536ull);
  uint64_t usedBytes = static_cast<uint64_t>(g_asmOut.codeSize) +
                       static_cast<uint64_t>(g_asmOut.dataSize);
  if (usedBytes == 0) {
    for (const auto &sf : g_project.sources)
      usedBytes += sf.content.size();
  }
  bool overflow = (usedBytes > flashTotalBytes);
  char flashBuf[192];
  std::snprintf(flashBuf, sizeof(flashBuf),
                "Flash Storage: %llu / %llu B (%.1f%%) [%s]",
                static_cast<unsigned long long>(usedBytes),
                static_cast<unsigned long long>(flashTotalBytes),
                (100.0 * static_cast<double>(usedBytes)) /
                    static_cast<double>(std::max<uint64_t>(1, flashTotalBytes)),
                overflow ? "OVERFLOW" : "OK");
  HTREEITEM hStorage = addNode(hRoot, flashBuf, true);
  if (spec.found) {
    char sramBuf[128];
    std::snprintf(sramBuf, sizeof(sramBuf), "SRAM: %d KB  |  Clock: %.1f MHz",
                  spec.sramKb, spec.clockMhz);
    addNode(hStorage, sramBuf, false);
  }
  if (!memMap.empty()) {
    HTREEITEM hMem = addNode(hStorage, "Memory Map", false);
    for (const auto &r : memMap) {
      char mbuf[192];
      double kb = static_cast<double>(r.sizeBytes) / 1024.0;
      if (kb >= 1024.0)
        std::snprintf(mbuf, sizeof(mbuf), "%s  %s  (%.1f MB) [%s]",
                      r.regionName.c_str(), r.baseAddr.c_str(), kb / 1024.0,
                      r.accessPerm.c_str());
      else
        std::snprintf(mbuf, sizeof(mbuf), "%s  %s  (%.0f KB) [%s]",
                      r.regionName.c_str(), r.baseAddr.c_str(), kb,
                      r.accessPerm.c_str());
      addNode(hMem, mbuf, false);
    }
  }

  // Source Group (project files with real size)
  HTREEITEM hSrc = addNode(hRoot, "Source Group", true);
  for (size_t i = 0; i < g_project.sources.size(); ++i) {
    const auto &sf = g_project.sources[i];
    bool isActive = (sf.name == g_project.activeSourceName);
    char sbuf[256];
    std::snprintf(sbuf, sizeof(sbuf), "%s%s  (%zu B)", sf.name.c_str(),
                  isActive ? " *" : "", sf.content.size());
    HTREEITEM hItem = addNode(hSrc, sbuf, false);
    g_explorerSourceItemMap[hItem] = static_cast<int>(i);
  }

  // Startup / Boot Code from SQLite
  if (startup.found) {
    HTREEITEM hBoot = addNode(hRoot, "Startup", true);
    std::string entry = startup.startupFile +
                        "  (Reset: " + startup.resetVector + " -> " +
                        startup.entrySymbol + ")";
    g_explorerStartupItem = addNode(hBoot, entry, false);
  }

  TreeView_Expand(g_hwndExplorerTree, hRoot, TVE_EXPAND);
  TreeView_Expand(g_hwndExplorerTree, hSrc, TVE_EXPAND);
  SendMessageA(g_hwndExplorerTree, WM_SETREDRAW, TRUE, 0);
  InvalidateRect(g_hwndExplorerTree, nullptr, FALSE);
}

static LRESULT CALLBACK TracePaneProc(HWND hwnd, UINT msg, WPARAM wParam,
                                      LPARAM lParam) {
  switch (msg) {
  case WM_GETMINMAXINFO: {
    auto *mmi = reinterpret_cast<MINMAXINFO *>(lParam);
    if (mmi) {
      mmi->ptMinTrackSize.x = S(g_showCircuitPane ? 860 : 640);
      mmi->ptMinTrackSize.y = S(540);
    }
    return 0;
  }

  case WM_ERASEBKGND:
    return 1;
  case WM_PAINT: {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    HBRUSH br = CreateSolidBrush(RGB(242, 244, 248));
    FillRect(hdc, &rc, br);
    DeleteObject(br);
    EndPaint(hwnd, &ps);
    return 0;
  }
  case WM_SIZE: {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    int pad = S(4);
    int topH = S(26);
    int botH = S(20);
    int w = std::max(S(60), static_cast<int>(rc.right));
    int h = std::max(S(60), static_cast<int>(rc.bottom));
    if (g_hwndTraceFilter)
      MoveWindow(g_hwndTraceFilter, pad, S(3), std::max(S(60), w - S(138)),
                 S(220), FALSE);
    if (g_hwndTraceClearBtn)
      MoveWindow(g_hwndTraceClearBtn, std::max(pad + S(62), w - S(130)), S(2),
                 S(56), S(23), FALSE);
    if (g_hwndTraceCopyBtn)
      MoveWindow(g_hwndTraceCopyBtn, std::max(pad + S(122), w - S(70)), S(2),
                 S(66), S(23), FALSE);
    if (g_hwndTraceList)
      MoveWindow(g_hwndTraceList, 0, topH, w, std::max(S(20), h - topH - botH),
                 FALSE);
    if (g_hwndTraceInfo)
      MoveWindow(g_hwndTraceInfo, pad, h - botH + S(2), w - pad * 2,
                 botH - S(2), FALSE);
    return 0;
  }
  case WM_COMMAND: {
    int id = LOWORD(wParam);
    int code = HIWORD(wParam);
    if (id == ID_CTRL_TRACE_FILTER && code == CBN_SELCHANGE) {
      refreshTraceTab(true);
      return 0;
    }
    if (id == ID_CTRL_TRACE_CLEAR) {
      g_regTrace.seed(g_engine.get());
      refreshTraceTab(true);
      return 0;
    }
    if (id == ID_CTRL_TRACE_COPY) {
      copyTraceTabCsv(hwnd);
      return 0;
    }
    break;
  }
  }
  return DefWindowProcA(hwnd, msg, wParam, lParam);
}

static void switchLeftTab(int idx) {
  g_leftActiveTab = std::clamp(idx, 0, 2);
  if (g_hwndLeftTabs)
    TabCtrl_SetCurSel(g_hwndLeftTabs, g_leftActiveTab);
  const bool showExp = g_showLeftPane && (g_leftActiveTab == 0);
  const bool showReg = g_showLeftPane && (g_leftActiveTab == 1);
  const bool showHis = g_showLeftPane && (g_leftActiveTab == 2);
  if (g_hwndExplorerTree)
    ShowWindow(g_hwndExplorerTree, showExp ? SW_SHOW : SW_HIDE);
  if (g_hwndRegView)
    ShowWindow(g_hwndRegView, showReg ? SW_SHOW : SW_HIDE);
  if (g_hwndTracePane)
    ShowWindow(g_hwndTracePane, showHis ? SW_SHOW : SW_HIDE);
  if (showReg)
    refreshRegView();
  else if (showHis)
    refreshTraceTab(true);
  else if (showExp)
    refreshExplorerTree();
  if (g_hwndMain)
    InvalidateRect(g_hwndMain, nullptr, FALSE);
}

static void syncViewMenuChecks() {
  if (!g_hViewMenu)
    return;
  auto chk = [&](UINT id, bool on) {
    CheckMenuItem(g_hViewMenu, id,
                  MF_BYCOMMAND | (on ? MF_CHECKED : MF_UNCHECKED));
  };
  chk(ID_VIEW_TOGGLE_LEFT, g_showLeftPane);
  chk(ID_VIEW_TOGGLE_EDITOR, g_showEditorPane);
  chk(ID_VIEW_TOGGLE_MEMORY, g_showMemoryPane);
  chk(ID_VIEW_TOGGLE_OUTPUT, g_showOutputPane);
  chk(ID_VIEW_TOGGLE_DISASM, g_showDisasmPane);
  chk(ID_VIEW_TOGGLE_CIRCUIT, g_showCircuitPane);
  chk(ID_VIEW_TOGGLE_SENSORS, g_showSensorsPane);
}

static void layoutChildren(bool relayoutChrome = true);
static void applyFontSize(int uiPt, int monoPt) {
  g_uiFontPt = std::clamp(uiPt, 7, 20);
  g_monoFontPt = std::clamp(monoPt, 7, 24);
  createScaledFonts();
  auto setUi = [](HWND h) {
    if (h)
      SendMessageA(h, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontUi), TRUE);
  };
  auto setMono = [](HWND h) {
    if (h)
      SendMessageA(h, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontMono), TRUE);
  };
  setUi(g_hwndLeftTabs);
  setUi(g_hwndExplorerTree);
  setUi(g_hwndEditorTabs);
  setUi(g_hwndWelcomeText);
  setUi(g_hwndWelcomeClose);
  setUi(g_hwndStatus);
  setUi(g_hwndTraceFilter);
  setUi(g_hwndTraceClearBtn);
  setUi(g_hwndTraceCopyBtn);
  setUi(g_hwndTraceInfo);
  setUi(g_hwndMemAddr);
  setUi(g_hwndMemGo);
  setMono(g_hwndRegView);
  setMono(g_hwndTraceList);
  setMono(g_hwndOutput);
  if (g_hwndSensorsPane)
    bopcore::setSensorPanelFont(g_hwndSensorsPane, g_fontUi, g_fontMono);
  if (g_hwndEditor) {
    sci(SCI_STYLESETSIZE, STYLE_DEFAULT, g_monoFontPt);
    sci(SCI_STYLESETSIZE, STYLE_LINENUMBER, std::max(7, g_monoFontPt - 1));
  }
  layoutChildren();
}

// VS Code-style multi-file editor tab bar
struct EditorTabHit {
  RECT tabRect;
  RECT closeRect;
  int idx;
};
static std::vector<EditorTabHit> g_editorTabHits;
static RECT g_editorPlusRect{};

static LRESULT CALLBACK EditorTabBarProc(HWND hwnd, UINT msg, WPARAM wParam,
                                         LPARAM lParam) {
  switch (msg) {
  case WM_GETMINMAXINFO: {
    auto *mmi = reinterpret_cast<MINMAXINFO *>(lParam);
    if (mmi) {
      mmi->ptMinTrackSize.x = S(g_showCircuitPane ? 860 : 640);
      mmi->ptMinTrackSize.y = S(540);
    }
    return 0;
  }

  case WM_ERASEBKGND:
    return 1;
  case WM_LBUTTONDOWN: {
    POINT pt = {static_cast<short>(LOWORD(lParam)),
                static_cast<short>(HIWORD(lParam))};
    if (PtInRect(&g_editorPlusRect, pt)) {
      SendMessageA(g_hwndMain, WM_COMMAND, ID_FILE_NEW, 0);
      return 0;
    }
    for (const auto &hit : g_editorTabHits) {
      if (PtInRect(&hit.closeRect, pt)) {
        if (hit.idx >= 0 &&
            static_cast<size_t>(hit.idx) < g_project.sources.size()) {
          g_project.sources.erase(g_project.sources.begin() + hit.idx);
          if (g_project.sources.empty()) {
            g_project.activeSourceName.clear();
            g_currentFile.clear();
            setEditorText("");
          } else {
            int nextIdx = std::min(
                hit.idx, static_cast<int>(g_project.sources.size()) - 1);
            g_project.activeSourceName = g_project.sources[nextIdx].name;
            g_currentFile = g_project.sources[nextIdx].path.empty()
                                ? g_project.sources[nextIdx].name
                                : g_project.sources[nextIdx].path;
            setEditorText(g_project.sources[nextIdx].content);
            applyEditorLanguage(
                editorLangFromStr(g_project.sources[nextIdx].lang));
          }
          refreshFileCombo();
          InvalidateRect(hwnd, nullptr, FALSE);
          InvalidateRect(g_hwndMain, nullptr, FALSE);
        }
        return 0;
      }
      if (PtInRect(&hit.tabRect, pt)) {
        switchToProjectFile(hit.idx);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
      }
    }
    return 0;
  }
  case WM_PAINT: {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);

    int cw = std::max(1, static_cast<int>(rc.right));
    int ch = std::max(1, static_cast<int>(rc.bottom));
    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, cw, ch);
    HGDIOBJ oldBmp = SelectObject(memDC, bmp);

    HBRUSH bgBr = CreateSolidBrush(RGB(236, 238, 242));
    FillRect(memDC, &rc, bgBr);
    DeleteObject(bgBr);

    HPEN borderPen = CreatePen(PS_SOLID, 1, RGB(210, 214, 222));
    HPEN oldPen = static_cast<HPEN>(SelectObject(memDC, borderPen));
    MoveToEx(memDC, 0, rc.bottom - 1, nullptr);
    LineTo(memDC, rc.right, rc.bottom - 1);

    HFONT oldFont = static_cast<HFONT>(SelectObject(memDC, g_fontUi));
    SetBkMode(memDC, TRANSPARENT);
    g_editorTabHits.clear();

    int x = 0;
    const int tabH = rc.bottom;
    const int padL = S(10);
    const int closeW = S(18);
    const int padR = S(4);

    for (size_t i = 0; i < g_project.sources.size(); ++i) {
      const auto &sf = g_project.sources[i];
      const bool active = (sf.name == g_project.activeSourceName);
      SIZE sz{};
      GetTextExtentPoint32A(memDC, sf.name.c_str(),
                            static_cast<int>(sf.name.size()), &sz);
      int tw = std::max(S(72), static_cast<int>(sz.cx) + padL + closeW + padR);
      if (x + tw > rc.right - S(28))
        break;
      RECT tr = {x, 0, x + tw, tabH};
      RECT cr = {x + tw - closeW - padR, (tabH - S(16)) / 2, x + tw - padR,
                 (tabH + S(16)) / 2};

      HBRUSH tBr =
          CreateSolidBrush(active ? RGB(255, 255, 255) : RGB(228, 231, 237));
      FillRect(memDC, &tr, tBr);
      DeleteObject(tBr);

      if (active) {
        RECT accent = {tr.left, 0, tr.right, S(2)};
        HBRUSH aBr = CreateSolidBrush(RGB(0, 120, 212));
        FillRect(memDC, &accent, aBr);
        DeleteObject(aBr);
      }

      MoveToEx(memDC, tr.right - 1, 0, nullptr);
      LineTo(memDC, tr.right - 1, tabH);

      RECT textR = {tr.left + padL, 0, cr.left - S(2), tabH};
      SetTextColor(memDC, active ? RGB(20, 20, 20) : RGB(80, 86, 96));
      DrawTextA(memDC, sf.name.c_str(), -1, &textR,
                DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

      SetTextColor(memDC, active ? RGB(90, 90, 90) : RGB(130, 134, 142));
      DrawTextA(memDC, "x", -1, &cr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

      g_editorTabHits.push_back({tr, cr, static_cast<int>(i)});
      x += tw;
    }

    // '+' button for new blank file tab
    g_editorPlusRect = {x + S(2), S(2), x + S(26), tabH - S(2)};
    SetTextColor(memDC, RGB(60, 68, 78));
    DrawTextA(memDC, "+", -1, &g_editorPlusRect,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    BitBlt(hdc, 0, 0, cw, ch, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldFont);
    SelectObject(memDC, oldPen);
    DeleteObject(borderPen);
    SelectObject(memDC, oldBmp);
    DeleteObject(bmp);
    DeleteDC(memDC);
    EndPaint(hwnd, &ps);
    return 0;
  }
  }
  return DefWindowProcA(hwnd, msg, wParam, lParam);
}

static void layoutChildren(bool relayoutChrome) {
  RECT rc;
  GetClientRect(g_hwndMain, &rc);

  if (relayoutChrome) {
    layoutToolbar();
    if (g_hwndStatus)
      SendMessageA(g_hwndStatus, WM_SIZE, 0, 0);
  }

  MainLayoutRects lay = computeMainLayout(rc);
  const int hdrH = lay.hdrH;
  const int tabBarH = S(24);
  const int edTabH = S(24);
  const int welcomeH = g_showWelcome ? S(24) : 0;
  const UINT swpFlags = SWP_NOZORDER | SWP_NOACTIVATE;

  HDWP hdwp = BeginDeferWindowPos(20);
  auto moveWin = [&](HWND h, int x, int y, int w, int ht) {
    if (!h)
      return;
    RECT cur{};
    if (GetWindowRect(h, &cur)) {
      MapWindowPoints(nullptr, g_hwndMain, reinterpret_cast<LPPOINT>(&cur), 2);
      if (cur.left == x && cur.top == y && (cur.right - cur.left) == w &&
          (cur.bottom - cur.top) == ht) {
        return;
      }
    }
    if (hdwp)
      hdwp = DeferWindowPos(hdwp, h, nullptr, x, y, w, ht, swpFlags);
    else
      SetWindowPos(h, nullptr, x, y, w, ht, swpFlags);
  };

  auto showPane = [&](HWND h, bool vis) {
    if (!h)
      return;
    bool cur = (IsWindowVisible(h) != FALSE);
    if (cur != vis)
      ShowWindow(h, vis ? SW_SHOW : SW_HIDE);
  };

  showPane(g_hwndLeftTabs, g_showLeftPane);
  showPane(g_hwndExplorerTree, g_showLeftPane && g_leftActiveTab == 0);
  showPane(g_hwndRegView, g_showLeftPane && g_leftActiveTab == 1);
  showPane(g_hwndTracePane, g_showLeftPane && g_leftActiveTab == 2);
  showPane(g_hwndEditorTabs, g_showEditorPane);
  showPane(g_hwndWelcomeText, g_showEditorPane && g_showWelcome);
  showPane(g_hwndWelcomeClose, g_showEditorPane && g_showWelcome);
  showPane(g_hwndEditor, g_showEditorPane);
  showPane(g_hwndDisasm, g_showDisasmPane);
  showPane(g_hwndOutput, g_showOutputPane);
  showPane(g_hwndMemView, g_showMemoryPane);
  showPane(g_hwndMemAddr, g_showMemoryPane);
  showPane(g_hwndMemGo, g_showMemoryPane);
  showPane(g_hwndCircuitPane, g_showCircuitPane);
  showPane(g_hwndSensorsPane, g_showSensorsPane);

  for (int s = 0; s < 5; ++s) {
    RECT r = lay.slot[s];
    if (r.right <= r.left || r.bottom <= r.top)
      continue;
    int w = std::max(S(40), static_cast<int>(r.right - r.left));
    int h = std::max(S(40), static_cast<int>(r.bottom - r.top));
    switch (g_paneOrder[s]) {
    case PANE_REGS: {
      int topY = r.top;
      int bodyH = std::max(S(20), h - tabBarH);
      moveWin(g_hwndLeftTabs, r.left, topY, w, tabBarH);
      moveWin(g_hwndExplorerTree, r.left, topY + tabBarH, w, bodyH);
      moveWin(g_hwndRegView, r.left, topY + tabBarH, w, bodyH);
      moveWin(g_hwndTracePane, r.left, topY + tabBarH, w, bodyH);
      break;
    }
    case PANE_EDITOR: {
      int curY = r.top + hdrH;
      moveWin(g_hwndEditorTabs, r.left, curY, w, edTabH);
      curY += edTabH;
      if (g_showWelcome) {
        int closeW = S(22);
        moveWin(g_hwndWelcomeText, r.left + S(6), curY + S(2),
                std::max(S(20), w - closeW - S(10)), welcomeH - S(4));
        moveWin(g_hwndWelcomeClose, r.right - closeW - S(2), curY + S(2),
                closeW, welcomeH - S(4));
        curY += welcomeH;
      }
      moveWin(g_hwndEditor, r.left, curY, w,
              std::max(S(20), static_cast<int>(r.bottom) - curY));
      break;
    }
    case PANE_DISASM:
      moveWin(g_hwndDisasm, r.left, r.top, w, h);
      break;
    case PANE_OUTPUT:
      moveWin(g_hwndOutput, r.left, r.top + hdrH, w, std::max(S(20), h - hdrH));
      break;
    case PANE_MEMORY:
      moveWin(g_hwndMemView, r.left, r.top, w, h);
      moveWin(g_hwndMemAddr, r.left + S(66), r.top + hdrH + S(3), S(112),
              S(20));
      moveWin(g_hwndMemGo, r.left + S(182), r.top + hdrH + S(2), S(40), S(22));
      break;
    }
  }
  if (g_showCircuitPane && g_hwndCircuitPane) {
    RECT r = lay.rightCircuit;
    moveWin(g_hwndCircuitPane, r.left, r.top + hdrH,
            std::max(S(80), static_cast<int>(r.right - r.left)),
            std::max(S(80), static_cast<int>(r.bottom - r.top) - hdrH));
  }
  if (g_showSensorsPane && g_hwndSensorsPane) {
    RECT r = lay.rightSensors;
    moveWin(g_hwndSensorsPane, r.left, r.top + hdrH,
            std::max(S(80), static_cast<int>(r.right - r.left)),
            std::max(S(80), static_cast<int>(r.bottom - r.top) - hdrH));
  }
  if (hdwp)
    EndDeferWindowPos(hdwp);

  if (relayoutChrome) {
    // Status bar parts
    int parts[6] = {std::max(S(160), static_cast<int>(rc.right) - S(560)),
                    std::max(S(280), static_cast<int>(rc.right) - S(405)),
                    std::max(S(380), static_cast<int>(rc.right) - S(290)),
                    std::max(S(460), static_cast<int>(rc.right) - S(190)),
                    std::max(S(540), static_cast<int>(rc.right) - S(90)),
                    -1};
    SendMessageA(g_hwndStatus, SB_SETPARTS, 6, reinterpret_cast<LPARAM>(parts));
  }
  RedrawWindow(g_hwndMain, nullptr, nullptr,
               RDW_INVALIDATE | RDW_NOERASE | RDW_NOCHILDREN | RDW_UPDATENOW);
}

// ============================================================================
// Toolbar & Menu Creation
// ============================================================================
static void createMenuBar(HWND hwnd) {
  HMENU hMenu = CreateMenu();

  HMENU hFile = CreatePopupMenu();
  AppendMenuA(hFile, MF_STRING, ID_FILE_NEW, "&New File\tCtrl+N");
  AppendMenuA(hFile, MF_STRING, ID_FILE_OPEN, "&Open File...\tCtrl+O");
  AppendMenuA(hFile, MF_STRING, ID_FILE_SAVE, "&Save File\tCtrl+S");
  AppendMenuA(hFile, MF_STRING, ID_FILE_SAVEAS, "Save File &As...");
  AppendMenuA(hFile, MF_SEPARATOR, 0, nullptr);
  AppendMenuA(hFile, MF_STRING, ID_PROJ_NEW, "New &Project...");
  AppendMenuA(hFile, MF_STRING, ID_PROJ_OPEN, "Open P&roject...");
  AppendMenuA(hFile, MF_STRING, ID_PROJ_SAVE, "Save Pro&ject...");
  HMENU hImport = CreatePopupMenu();
  AppendMenuA(hImport, MF_STRING, ID_IMPORT_PROJECT, "&Project...");
  AppendMenuA(hImport, MF_STRING, ID_IMPORT_CIRCUIT, "&Circuit...");
  AppendMenuA(hImport, MF_STRING, ID_IMPORT_CODE, "C&ode...");
  AppendMenuA(hImport, MF_STRING, ID_IMPORT_FIRMWARE, "&Firmware...");
  AppendMenuA(hImport, MF_STRING, ID_IMPORT_CONFIG, "Co&nfig...");
  AppendMenuA(hImport, MF_STRING, ID_IMPORT_DATASHEET, "&Datasheet...");
  AppendMenuA(hImport, MF_SEPARATOR, 0, nullptr);
  AppendMenuA(hImport, MF_STRING, ID_IMPORT_ANY, "&Any Supported File...");
  AppendMenuA(hFile, MF_POPUP, reinterpret_cast<UINT_PTR>(hImport), "&Import");
  AppendMenuA(hFile, MF_SEPARATOR, 0, nullptr);
  AppendMenuA(hFile, MF_STRING, ID_FILE_EXIT, "E&xit");
  AppendMenuA(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hFile), "&File");

  HMENU hEdit = CreatePopupMenu();
  AppendMenuA(hEdit, MF_STRING, ID_EDIT_UNDO, "&Undo\tCtrl+Z");
  AppendMenuA(hEdit, MF_SEPARATOR, 0, nullptr);
  AppendMenuA(hEdit, MF_STRING, ID_EDIT_CUT, "Cu&t\tCtrl+X");
  AppendMenuA(hEdit, MF_STRING, ID_EDIT_COPY, "&Copy\tCtrl+C");
  AppendMenuA(hEdit, MF_STRING, ID_EDIT_PASTE, "&Paste\tCtrl+V");
  AppendMenuA(hEdit, MF_SEPARATOR, 0, nullptr);
  AppendMenuA(hEdit, MF_STRING, ID_EDIT_SELECTALL, "Select &All\tCtrl+A");
  AppendMenuA(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hEdit), "&Edit");

  HMENU hProj = CreatePopupMenu();
  AppendMenuA(hProj, MF_STRING, ID_PROJ_MANAGER,
              "&Project Manager...\tCtrl+Shift+P");
  AppendMenuA(hProj, MF_SEPARATOR, 0, nullptr);
  AppendMenuA(hProj, MF_STRING, ID_PROJ_ADD_FILE, "&Add File...");
  AppendMenuA(hProj, MF_STRING, ID_PROJ_REMOVE_FILE, "&Remove Active File");
  AppendMenuA(hProj, MF_SEPARATOR, 0, nullptr);
  AppendMenuA(hProj, MF_STRING, ID_BUILD_ASM, "&Build Active File\tF7");
  AppendMenuA(hProj, MF_STRING, ID_BUILD_ALL, "Build &All Files");
  AppendMenuA(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hProj), "&Project");

  HMENU hDbg = CreatePopupMenu();
  AppendMenuA(hDbg, MF_STRING, ID_DBG_RUN, "&Run\tF5");
  AppendMenuA(hDbg, MF_STRING, ID_DBG_STOP, "&Stop\tEsc");
  AppendMenuA(hDbg, MF_STRING, ID_DBG_RESET, "R&eset CPU\tCtrl+F5");
  AppendMenuA(hDbg, MF_SEPARATOR, 0, nullptr);
  AppendMenuA(hDbg, MF_STRING, ID_DBG_STEP_INTO, "Step &Into\tF11");
  AppendMenuA(hDbg, MF_STRING, ID_DBG_STEP_OVER, "Step &Over\tF10");
  AppendMenuA(hDbg, MF_STRING, ID_DBG_STEP_OUT, "Step O&ut\tCtrl+F11");
  AppendMenuA(hDbg, MF_STRING, ID_DBG_RUN_CURSOR, "Run to &Cursor\tCtrl+F10");
  AppendMenuA(hDbg, MF_SEPARATOR, 0, nullptr);
  AppendMenuA(hDbg, MF_STRING, ID_DBG_TOGGLE_BP, "&Toggle Breakpoint\tF9");
  AppendMenuA(hDbg, MF_STRING, ID_DBG_CLEAR_BP, "Clear &All Breakpoints");
  AppendMenuA(hDbg, MF_SEPARATOR, 0, nullptr);
  AppendMenuA(hDbg, MF_STRING | (g_debugMode ? MF_CHECKED : 0), ID_DBG_MODE,
              "&Debug Mode\tCtrl+Shift+D");
  AppendMenuA(hDbg, MF_STRING, ID_DBG_REG_TRACE, "Register &Trace...");
  AppendMenuA(hDbg, MF_STRING, ID_DBG_BP_WATCH,
              "&Breakpoints && Watchpoints...");
  AppendMenuA(hDbg, MF_STRING, ID_DBG_BITFIELDS, "Peripheral &Bitfields...");
  AppendMenuA(hDbg, MF_STRING, ID_DBG_EXEC_TRACE,
              "&Execution Trace && Faults...");
  AppendMenuA(hDbg, MF_STRING, ID_DBG_PROFILER, "Coverage && &Profiler...");
  AppendMenuA(hDbg, MF_STRING, ID_DBG_SNAPSHOTS, "State &Snapshots...");
  AppendMenuA(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hDbg), "&Debug");

  HMENU hPer = CreatePopupMenu();
  AppendMenuA(hPer, MF_STRING, ID_PERIPH_CIRCUIT,
              "&Circuit Studio...\tCtrl+Shift+C");
  AppendMenuA(hPer, MF_STRING, ID_PERIPH_SENSORS,
              "&Sensors && I/O...\tCtrl+Shift+S");
  AppendMenuA(hPer, MF_STRING, ID_PERIPH_DRIVERS,
              "&USB Drivers...\tCtrl+Shift+U");
  AppendMenuA(hPer, MF_SEPARATOR, 0, nullptr);
  AppendMenuA(hPer, MF_STRING, ID_PERIPH_SRAM, "Memory: &SRAM (0x40000000)");
  AppendMenuA(hPer, MF_STRING, ID_PERIPH_FLASH, "Memory: &Flash (0x00000000)");
  AppendMenuA(hPer, MF_STRING, ID_PERIPH_GPIO, "Memory: &GPIO (0xE0028000)");
  AppendMenuA(hPer, MF_STRING, ID_PERIPH_TIMER0,
              "Memory: &Timer 0 (0xE0004000)");
  AppendMenuA(hPer, MF_STRING, ID_PERIPH_BRIDGE_MMIO,
              "Memory: S&ensors (0xE0100000)");
  AppendMenuA(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hPer),
              "&Peripherals");

  HMENU hTx = CreatePopupMenu();
  AppendMenuA(hTx, MF_STRING, ID_TX_TARGET_ASM, "Active MCU &Assembly");
  AppendMenuA(hTx, MF_SEPARATOR, 0, nullptr);
  AppendMenuA(hTx, MF_STRING, ID_TX_ARM_ASM, "ARMv4T ASM (.s)");
  AppendMenuA(hTx, MF_STRING, ID_TX_8051_ASM, "Intel 8051 ASM (.asm)");
  AppendMenuA(hTx, MF_STRING, ID_TX_AVR_ASM, "AVR8 ASM (.asm)");
  AppendMenuA(hTx, MF_STRING, ID_TX_Z80_ASM, "Zilog Z80 ASM (.asm)");
  AppendMenuA(hTx, MF_STRING, ID_TX_RISCV_ASM, "RISC-V RV32 ASM (.s)");
  AppendMenuA(hTx, MF_SEPARATOR, 0, nullptr);
  AppendMenuA(hTx, MF_STRING, ID_TX_C, "&C (.c)");
  AppendMenuA(hTx, MF_STRING, ID_TX_INO, "&Arduino (.ino)");
  AppendMenuA(hTx, MF_STRING, ID_TX_PY, "Micro&Python (.py)");
  AppendMenuA(hTx, MF_STRING, ID_TX_RUST, "&Rust (.rs)");
  AppendMenuA(hTx, MF_STRING, ID_TX_SPIN, "Propeller &Spin2 (.spin2)");
  AppendMenuA(hTx, MF_SEPARATOR, 0, nullptr);
  AppendMenuA(hTx, MF_STRING, ID_TX_TOOLCHAINS, "Check &Toolchains...");
  AppendMenuA(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hTx), "&Translate");

  HMENU hLib = CreatePopupMenu();
  AppendMenuA(hLib, MF_STRING, ID_TOOLS_LIBRARY,
              "&Browse MCUs...\tCtrl+Shift+L");
  AppendMenuA(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hLib), "&Library");

  HMENU hView = CreatePopupMenu();
  g_hViewMenu = hView;
  AppendMenuA(hView, MF_STRING, ID_VIEW_TOGGLE_LEFT,
              "&Explorer / Registers / History");
  AppendMenuA(hView, MF_STRING, ID_VIEW_TOGGLE_EDITOR, "Edi&tor");
  AppendMenuA(hView, MF_STRING, ID_VIEW_TOGGLE_MEMORY, "&Memory");
  AppendMenuA(hView, MF_STRING, ID_VIEW_TOGGLE_OUTPUT, "&Build Output");
  AppendMenuA(hView, MF_STRING, ID_VIEW_TOGGLE_DISASM, "&Disassembly");
  AppendMenuA(hView, MF_STRING, ID_VIEW_TOGGLE_CIRCUIT, "&Circuit Studio");
  AppendMenuA(hView, MF_STRING, ID_VIEW_TOGGLE_SENSORS, "I/O &Sensors");
  AppendMenuA(hView, MF_SEPARATOR, 0, nullptr);
  HMENU hFont = CreatePopupMenu();
  AppendMenuA(hFont, MF_STRING, ID_VIEW_FONT_INC,
              "&Increase Font Size\tCtrl+=");
  AppendMenuA(hFont, MF_STRING, ID_VIEW_FONT_DEC,
              "&Decrease Font Size\tCtrl+-");
  AppendMenuA(hFont, MF_STRING, ID_VIEW_FONT_RESET, "&Reset Font Size\tCtrl+0");
  AppendMenuA(hView, MF_POPUP, reinterpret_cast<UINT_PTR>(hFont), "&Font Size");
  AppendMenuA(hView, MF_SEPARATOR, 0, nullptr);
  AppendMenuA(hView, MF_STRING, ID_VIEW_SAVE, "&Save Current View");
  AppendMenuA(hView, MF_STRING, ID_VIEW_RESTORE_SAVED, "&Restore Saved View");
  AppendMenuA(hView, MF_SEPARATOR, 0, nullptr);
  AppendMenuA(hView, MF_STRING, ID_VIEW_RESET, "Restore &Default View");
  AppendMenuA(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hView), "&View");
  syncViewMenuChecks();

  HMENU hHelp = CreatePopupMenu();
  AppendMenuA(hHelp, MF_STRING, ID_HELP_USER_MANUAL, "&User Manual...\tF1");
  AppendMenuA(hHelp, MF_STRING, ID_HELP_HOVER_MODE, "&What's this");
  AppendMenuA(hHelp, MF_STRING, ID_HELP_SHORTCUTS, "&Keyboard Shortcuts...");
  AppendMenuA(hHelp, MF_SEPARATOR, 0, nullptr);
  AppendMenuA(hHelp, MF_STRING, ID_HELP_RELEASE_NOTES, "What's &New...");
  AppendMenuA(hHelp, MF_STRING, ID_TX_TOOLCHAINS, "Check &Toolchains...");
  AppendMenuA(hHelp, MF_SEPARATOR, 0, nullptr);
  AppendMenuA(hHelp, MF_STRING, ID_HELP_GITHUB, "&GitHub");
  AppendMenuA(hHelp, MF_STRING, ID_HELP_REPORT_ISSUE, "&Report Issue");
  AppendMenuA(hHelp, MF_SEPARATOR, 0, nullptr);
  AppendMenuA(hHelp, MF_STRING, ID_HELP_LICENSE, "&License...");
  AppendMenuA(hHelp, MF_STRING, ID_HELP_ABOUT, "&About BopCore...");
  AppendMenuA(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hHelp), "&Help");

  SetMenu(hwnd, hMenu);
}

static void createTopToolbar(HWND hwnd) {
  for (auto &b : g_tbBtns) {
    b.hwnd = CreateWindowA(
        "BUTTON", b.label, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, S(b.x), S(4),
        S(b.w), S(26), hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(b.id)), g_hInst, nullptr);
    SendMessageA(b.hwnd, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontUi), TRUE);
  }

  g_hwndFileCombo = CreateWindowA(
      "COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
      S(608), S(5), S(150), S(180), hwnd,
      reinterpret_cast<HMENU>(ID_CTRL_FILE_COMBO), g_hInst, nullptr);
  SendMessageA(g_hwndFileCombo, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontUi),
               TRUE);

  g_hwndAddFileBtn = CreateWindowA(
      "BUTTON", "+File", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, S(762), S(4),
      S(46), S(26), hwnd, reinterpret_cast<HMENU>(ID_PROJ_ADD_FILE), g_hInst,
      nullptr);
  SendMessageA(g_hwndAddFileBtn, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontUi),
               TRUE);

  g_hwndRemFileBtn = CreateWindowA(
      "BUTTON", "-File", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, S(810), S(4),
      S(44), S(26), hwnd, reinterpret_cast<HMENU>(ID_PROJ_REMOVE_FILE), g_hInst,
      nullptr);
  SendMessageA(g_hwndRemFileBtn, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontUi),
               TRUE);

  g_hwndRunModeCombo = CreateWindowA(
      "COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
      S(858), S(5), S(126), S(140), hwnd,
      reinterpret_cast<HMENU>(ID_CTRL_RUNMODE_COMBO), g_hInst, nullptr);
  SendMessageA(g_hwndRunModeCombo, WM_SETFONT,
               reinterpret_cast<WPARAM>(g_fontUi), TRUE);
  SendMessageA(g_hwndRunModeCombo, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>("Run: Active File"));
  SendMessageA(g_hwndRunModeCombo, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>("Run: All Files"));
  SendMessageA(g_hwndRunModeCombo, CB_SETCURSEL, 0, 0);

  g_hwndLangCombo = CreateWindowA(
      "COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
      S(988), S(5), S(118), S(200), hwnd,
      reinterpret_cast<HMENU>(ID_CTRL_LANG_COMBO), g_hInst, nullptr);
  SendMessageA(g_hwndLangCombo, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontUi),
               TRUE);
  SendMessageA(g_hwndLangCombo, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>("ASM (.s / .asm)"));
  SendMessageA(g_hwndLangCombo, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>("C / C++ / .ino"));
  SendMessageA(g_hwndLangCombo, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>("MicroPython (.py)"));
  SendMessageA(g_hwndLangCombo, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>("Rust (.rs)"));
  SendMessageA(g_hwndLangCombo, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>("Linker / Make"));
  SendMessageA(g_hwndLangCombo, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>("SVD / XML"));
  SendMessageA(g_hwndLangCombo, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>("JSON Config"));
  SendMessageA(g_hwndLangCombo, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>("Plain Text"));
  SendMessageA(g_hwndLangCombo, CB_SETCURSEL, 0, 0);

  g_hwndSpeedCombo = CreateWindowA(
      "COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
      S(1110), S(5), S(112), S(240), hwnd,
      reinterpret_cast<HMENU>(ID_CTRL_SPEED_COMBO), g_hInst, nullptr);
  SendMessageA(g_hwndSpeedCombo, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontUi),
               TRUE);
  SendMessageA(g_hwndSpeedCombo, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>("0.5 Hz"));
  SendMessageA(g_hwndSpeedCombo, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>("1 Hz"));
  SendMessageA(g_hwndSpeedCombo, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>("2 Hz"));
  SendMessageA(g_hwndSpeedCombo, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>("4 Hz"));
  SendMessageA(g_hwndSpeedCombo, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>("8 Hz"));
  SendMessageA(g_hwndSpeedCombo, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>("16 Hz"));
  SendMessageA(g_hwndSpeedCombo, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>("32 Hz"));
  SendMessageA(g_hwndSpeedCombo, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>("Realtime"));
  SendMessageA(g_hwndSpeedCombo, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>("Custom..."));
  SendMessageA(g_hwndSpeedCombo, CB_SETCURSEL, 3, 0);

  g_hwndHelpHoverBtn = CreateWindowA(
      "BUTTON", "What's this",
      WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | BS_PUSHLIKE | BS_CENTER,
      S(1178), S(4), S(78), S(26), hwnd,
      reinterpret_cast<HMENU>(ID_HELP_HOVER_MODE), g_hInst, nullptr);
  SendMessageA(g_hwndHelpHoverBtn, WM_SETFONT,
               reinterpret_cast<WPARAM>(g_fontUi), TRUE);
}

struct HoverTipEntry {
  HWND ctrl;
  const char *shortText; // Always shown on hover (empty = no tooltip when
                         // What's this is OFF)
  const char *fullText;  // Shown when What's this is ON
};
static std::vector<HoverTipEntry> g_hoverTips;

static void registerHoverTip(HWND parent, HWND ctrl, const char *shortText,
                             const char *fullText) {
  if (!g_hwndTooltip || !ctrl)
    return;
  g_hoverTips.push_back({ctrl, shortText, fullText});
  const char *initial = g_hoverHelpMode ? fullText : shortText;
  if (!initial)
    initial = "";
  TOOLINFOA ti{};
  ti.cbSize = sizeof(ti);
  ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS | TTF_TRANSPARENT;
  ti.hwnd = parent;
  ti.uId = reinterpret_cast<UINT_PTR>(ctrl);
  ti.lpszText = const_cast<LPSTR>(initial);
  SendMessageA(g_hwndTooltip, TTM_ADDTOOLA, 0, reinterpret_cast<LPARAM>(&ti));
}

static void refreshHoverTipTexts(HWND parent) {
  if (!g_hwndTooltip)
    return;
  for (const auto &e : g_hoverTips) {
    const char *txt = g_hoverHelpMode ? e.fullText : e.shortText;
    if (!txt)
      txt = "";
    TOOLINFOA ti{};
    ti.cbSize = sizeof(ti);
    ti.uFlags = TTF_IDISHWND;
    ti.hwnd = parent;
    ti.uId = reinterpret_cast<UINT_PTR>(e.ctrl);
    ti.lpszText = const_cast<LPSTR>(txt);
    SendMessageA(g_hwndTooltip, TTM_UPDATETIPTEXTA, 0,
                 reinterpret_cast<LPARAM>(&ti));
  }
}

static void initHoverTooltips(HWND hwnd) {
  g_hoverTips.clear();
  g_hwndTooltip = CreateWindowExA(
      WS_EX_TOPMOST | WS_EX_TRANSPARENT, TOOLTIPS_CLASSA, nullptr,
      WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, CW_USEDEFAULT, CW_USEDEFAULT,
      CW_USEDEFAULT, CW_USEDEFAULT, hwnd, nullptr, g_hInst, nullptr);
  if (g_hwndTooltip) {
    SendMessageA(g_hwndTooltip, TTM_SETMAXTIPWIDTH, 0, S(340));
    SendMessageA(g_hwndTooltip, TTM_SETDELAYTIME, TTDT_INITIAL, 250);
    SendMessageA(g_hwndTooltip, TTM_SETDELAYTIME, TTDT_AUTOPOP, 20000);
    SendMessageA(g_hwndTooltip, TTM_SETDELAYTIME, TTDT_RESHOW, 200);

    // Toolbar buttons: always show shortcut; description only when What's this
    // is ON
    static const char *const kBtnShort[] = {
        "New (Ctrl+N)",        "Open (Ctrl+O)",         "Save (Ctrl+S)",
        "Build (F7)",          "Reset CPU (Ctrl+F5)",   "Run (F5)",
        "Stop (Esc)",          "Step Into (F11)",       "Step Over (F10)",
        "Step Out (Ctrl+F11)", "Toggle Breakpoint (F9)"};
    static const char *const kBtnFull[] = {
        "New (Ctrl+N)\nClear the editor and start a blank source file.",
        "Open (Ctrl+O)\nLoad a source file into the editor.",
        "Save (Ctrl+S)\nSave the active file to disk.",
        "Build (F7)\nCompile or assemble the active file.",
        "Reset CPU (Ctrl+F5)\nReset PC, registers, and peripherals.",
        "Run (F5)\nStart continuous execution at the selected speed.",
        "Stop (Esc)\nPause simulation immediately.",
        "Step Into (F11)\nExecute one instruction, entering calls.",
        "Step Over (F10)\nExecute one instruction, stepping over calls.",
        "Step Out (Ctrl+F11)\nRun until the current subroutine returns.",
        "Toggle Breakpoint (F9)\nToggle a breakpoint on the current line."};
    for (size_t i = 0; i < sizeof(g_tbBtns) / sizeof(g_tbBtns[0]); ++i) {
      registerHoverTip(hwnd, g_tbBtns[i].hwnd, kBtnShort[i], kBtnFull[i]);
    }

    registerHoverTip(hwnd, g_hwndFileCombo, "",
                     "Active File: Switch between project source files.");
    registerHoverTip(hwnd, g_hwndAddFileBtn, "",
                     "Add File: Add a source file to the project.");
    registerHoverTip(hwnd, g_hwndRemFileBtn, "",
                     "Remove File: Remove the active file from the project.");
    registerHoverTip(
        hwnd, g_hwndRunModeCombo, "",
        "Run Mode: Execute only the active file or all project files.");
    registerHoverTip(hwnd, g_hwndLangCombo, "",
                     "Language: Override editor syntax highlighting.");
    registerHoverTip(hwnd, g_hwndSpeedCombo, "",
                     "Speed: Set simulation rate from 0.5 Hz to Realtime.");

    // Panes & memory controls
    registerHoverTip(hwnd, g_hwndRegView, "",
                     "Registers: Live CPU registers and status flags.");
    registerHoverTip(hwnd, g_hwndEditor, "",
                     "Editor: Firmware source editor. Click the line margin "
                     "for breakpoints.");
    registerHoverTip(hwnd, g_hwndDisasm, "",
                     "Disassembly: Decoded instructions around the PC.");
    registerHoverTip(hwnd, g_hwndOutput, "",
                     "Output: Build logs, UART output, and status messages.");
    registerHoverTip(hwnd, g_hwndMemView, "",
                     "Memory: Live hex/ASCII memory view.");
    registerHoverTip(hwnd, g_hwndMemAddr, "",
                     "Address: Hex start address (e.g. 0x40000000 for SRAM).");
    registerHoverTip(hwnd, g_hwndMemGo, "",
                     "Go: Jump Memory view to the entered address.");
    registerHoverTip(hwnd, g_hwndStatus, "",
                     "Status: Active MCU, run state, cycle count, and PC.");

    SendMessageA(g_hwndTooltip, TTM_ACTIVATE, TRUE, 0);
  }

  // Always-on tooltip for the 'What's this' toggle button itself
  g_hwndHelpBtnTip = CreateWindowExA(
      WS_EX_TOPMOST | WS_EX_TRANSPARENT, TOOLTIPS_CLASSA, nullptr,
      WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, CW_USEDEFAULT, CW_USEDEFAULT,
      CW_USEDEFAULT, CW_USEDEFAULT, hwnd, nullptr, g_hInst, nullptr);
  if (g_hwndHelpBtnTip && g_hwndHelpHoverBtn) {
    SendMessageA(g_hwndHelpBtnTip, TTM_SETMAXTIPWIDTH, 0, S(300));
    SendMessageA(g_hwndHelpBtnTip, TTM_SETDELAYTIME, TTDT_INITIAL, 250);
    TOOLINFOA ti{};
    ti.cbSize = sizeof(ti);
    ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS | TTF_TRANSPARENT;
    ti.hwnd = hwnd;
    ti.uId = reinterpret_cast<UINT_PTR>(g_hwndHelpHoverBtn);
    ti.lpszText = const_cast<LPSTR>("What's this: Toggle hover descriptions.");
    SendMessageA(g_hwndHelpBtnTip, TTM_ADDTOOLA, 0,
                 reinterpret_cast<LPARAM>(&ti));
    SendMessageA(g_hwndHelpBtnTip, TTM_ACTIVATE, TRUE, 0);
  }
}

static void setHoverHelpMode(HWND hwnd, bool enabled) {
  g_hoverHelpMode = enabled;
  if (g_hwndHelpHoverBtn) {
    SendMessageA(g_hwndHelpHoverBtn, BM_SETCHECK,
                 enabled ? BST_CHECKED : BST_UNCHECKED, 0);
  }
  HMENU hMenu = GetMenu(hwnd);
  if (hMenu) {
    CheckMenuItem(hMenu, ID_HELP_HOVER_MODE,
                  MF_BYCOMMAND | (enabled ? MF_CHECKED : MF_UNCHECKED));
  }
  refreshHoverTipTexts(hwnd);
  appendOutput(enabled ? "[What's this] ON.\r\n" : "[What's this] OFF.\r\n");
}

// ============================================================================
// Main WindowProc
// ============================================================================
static bool saveCurrentViewToStorage() {
  HKEY hKey = nullptr;
  if (RegCreateKeyExA(HKEY_CURRENT_USER, "Software\\bopcello\\BopCore", 0,
                      nullptr, 0, KEY_WRITE, nullptr, &hKey,
                      nullptr) != ERROR_SUCCESS) {
    return false;
  }
  char buf[256];
  std::snprintf(buf, sizeof(buf),
                "%d,%d,%.6f,%.6f,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d",
                g_leftPaneW, g_bottomPaneH, g_centerSplit, g_bottomSplit,
                g_paneOrder[0], g_paneOrder[1], g_paneOrder[2], g_paneOrder[3],
                g_paneOrder[4], g_rightPaneW, g_showLeftPane ? 1 : 0,
                g_showEditorPane ? 1 : 0, g_showMemoryPane ? 1 : 0,
                g_showOutputPane ? 1 : 0, g_showDisasmPane ? 1 : 0,
                g_showCircuitPane ? 1 : 0, g_showSensorsPane ? 1 : 0,
                g_uiFontPt, g_monoFontPt);
  LONG res = RegSetValueExA(hKey, "SavedView", 0, REG_SZ,
                            reinterpret_cast<const BYTE *>(buf),
                            static_cast<DWORD>(std::strlen(buf) + 1));
  RegCloseKey(hKey);
  return res == ERROR_SUCCESS;
}

static bool loadSavedViewFromStorage(bool relayout = true) {
  HKEY hKey = nullptr;
  if (RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\bopcello\\BopCore", 0,
                    KEY_READ, &hKey) != ERROR_SUCCESS) {
    return false;
  }
  char buf[256] = {};
  DWORD type = 0;
  DWORD size = sizeof(buf) - 1;
  LONG res = RegQueryValueExA(hKey, "SavedView", nullptr, &type,
                              reinterpret_cast<BYTE *>(buf), &size);
  RegCloseKey(hKey);
  if (res != ERROR_SUCCESS || type != REG_SZ)
    return false;

  int lw = 280, bh = 200, rw = 430;
  double cs = 0.55, bs = 0.42;
  int ord[5] = {0, 1, 2, 4, 3};
  int sl = 1, se = 1, sm = 1, so = 1, sd = 0, sc = 1, ss = 0;
  int uPt = 9, mPt = 10;
  int got = std::sscanf(
      buf, "%d,%d,%lf,%lf,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d", &lw,
      &bh, &cs, &bs, &ord[0], &ord[1], &ord[2], &ord[3], &ord[4], &rw, &sl, &se,
      &sm, &so, &sd, &sc, &ss, &uPt, &mPt);
  if (got < 9) {
    return false;
  }
  bool seen[5] = {};
  for (int i = 0; i < 5; ++i) {
    if (ord[i] < 0 || ord[i] > 4 || seen[ord[i]])
      return false;
    seen[ord[i]] = true;
  }
  g_leftPaneW = std::clamp(lw, 100, 1200);
  g_bottomPaneH = std::clamp(bh, 80, 900);
  g_centerSplit = std::clamp(cs, 0.15, 0.85);
  g_bottomSplit = std::clamp(bs, 0.15, 0.85);
  for (int i = 0; i < 5; ++i)
    g_paneOrder[i] = ord[i];
  if (got >= 17) {
    g_rightPaneW = std::clamp(rw, 420, 1200);
    g_showLeftPane = (sl != 0);
    g_showEditorPane = (se != 0);
    g_showMemoryPane = (sm != 0);
    g_showOutputPane = (so != 0);
    g_showDisasmPane = (sd != 0);
    g_showCircuitPane = (sc != 0);
    g_showSensorsPane = (ss != 0);
  }
  if (got >= 19) {
    g_uiFontPt = std::clamp(uPt, 7, 20);
    g_monoFontPt = std::clamp(mPt, 7, 24);
  }
  syncViewMenuChecks();
  if (relayout)
    layoutChildren();
  return true;
}

static LRESULT CALLBACK ManualDlgProc(HWND hDlg, UINT msg, WPARAM wParam,
                                      LPARAM lParam) {
  switch (msg) {
  case WM_COMMAND:
    if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL) {
      DestroyWindow(hDlg);
      return 0;
    }
    break;
  case WM_KEYDOWN:
    if (wParam == VK_ESCAPE || wParam == VK_RETURN) {
      DestroyWindow(hDlg);
      return 0;
    }
    break;
  case WM_CLOSE:
    DestroyWindow(hDlg);
    return 0;
  }
  return DefWindowProcA(hDlg, msg, wParam, lParam);
}

static void showUserManualDialog(HWND hwnd) {
  static const char *const kManualText =
      "BopCore v5.3.1 - User Manual\r\n"
      "============================================================\r\n"
      "\r\n"
      "1. QUICK START\r\n"
      "  - BopCore starts with a ready-to-run LPC2148 demo.\r\n"
      "  - Press Ctrl+Shift+L to pick any MCU (124 built-in families,\r\n"
      "    2,282 STM32 variants, 1,928 SVD devices, 1,291 boards).\r\n"
      "  - Press F7 to build/compile/assemble the active file.\r\n"
      "  - Press F5 to run, Esc to stop, Ctrl+F5 to reset CPU.\r\n"
      "  - Click the 'What's this' button on the top toolbar to toggle\r\n"
      "    hover descriptions over any button, dropdown, or pane.\r\n"
      "\r\n"
      "2. WORKSPACE & VIEW MENU\r\n"
      "  - Drag pane splitters to resize Registers, Editor,\r\n"
      "    Disassembly, Output Console, and Memory Inspector.\r\n"
      "  - Drag pane headers to reorder panes.\r\n"
      "  - View -> Save Current View: saves your layout in storage\r\n"
      "    (single slot, no file created) and auto-loads on launch.\r\n"
      "  - View -> Restore Saved View: re-applies your saved layout.\r\n"
      "  - View -> Restore Default View: resets to factory layout.\r\n"
      "\r\n"
      "3. PROJECTS (.bopproj) & IMPORTERS\r\n"
      "  - Ctrl+Shift+P opens Project Manager, Datasheet & 4x4 Matrix.\r\n"
      "  - .bopproj stores sources, MCU settings, circuit netlists,\r\n"
      "    and a SHA-256-verified firmware cache for instant launch.\r\n"
      "  - Supports Keil, STM32CubeMX, PlatformIO, Arduino (.ino),\r\n"
      "    MPLAB X, Zephyr, Fritzing, Wokwi, Logisim, LTspice,\r\n"
      "    SPICE, KiCad, Eagle, S-Record, and ELF32.\r\n"
      "\r\n"
      "4. EDITING, TRANSLATION & COMPILERS\r\n"
      "  - Scintilla + Lexilla syntax highlighting auto-detects ASM,\r\n"
      "    C/C++/.ino, MicroPython, Rust, Makefile, XML/SVD, JSON.\r\n"
      "  - Use the Translate menu to convert between ARM, 8051, AVR8,\r\n"
      "    Z80, RISC-V, C, Arduino, MicroPython, Rust, and Spin2.\r\n"
      "  - Help -> Probe Installed Toolchains checks bundled tcc,\r\n"
      "    sdcc, arduino-cli, ngspice, and system PATH compilers.\r\n"
      "\r\n"
      "5. CIRCUIT & NGSPICE STUDIO (Ctrl+Shift+C)\r\n"
      "  - 29,104 unified components across 8 category tabs.\r\n"
      "  - Dual physics: bundled ngspice.dll + XSPICE with MNA\r\n"
      "    fallback, plus live thermal/SOA physics (Tj, RthJA, PdMax).\r\n"
      "  - Multi-MCU co-simulation on independent voltage rails.\r\n"
      "  - Unlimited-channel oscilloscope: probe V, I (Shift+Click),\r\n"
      "    and P (Alt+Click). Run 1ps-1Ts offline transient sweeps\r\n"
      "    and export CSV or vector SVG graphs.\r\n"
      "\r\n"
      "6. VIRTUAL SENSORS & HARDWARE BRIDGE (Ctrl+Shift+S)\r\n"
      "  - Mapped at BopBridge MMIO 0xE0100000:\r\n"
      "    0x00 Temp (deci-C)      0x04 Humidity (deci-%)\r\n"
      "    0x08 IR Prox            0x0C NEC IR Code\r\n"
      "    0x10 ToF (mm)           0x14-1C IMU X/Y/Z (mg)\r\n"
      "    0x20 Light (Lux)        0x24 Pressure (hPa)\r\n"
      "    0x28 Pot (mV)           0x2C Mic ADC (12-bit)\r\n"
      "    0x30 Speaker DAC        0x34 Camera Luma (0-255)\r\n"
      "    0x38 Keyboard Mask      0x3C/0x40 Wi-Fi / BLE\r\n"
      "\r\n"
      "7. USB DRIVER HUB (Ctrl+Shift+D)\r\n"
      "  - Detects FTDI, CP210x, CH340, ST-Link, RP2040, ESP32,\r\n"
      "    Arduino, J-Link, and Microchip adapters and launches the\r\n"
      "    bundled WinUSB helper when needed.\r\n"
      "\r\n"
      "8. KEYBOARD SHORTCUTS\r\n"
      "  F1: User Manual        F7: Build      F5/Esc: Run/Stop\r\n"
      "  Ctrl+F5: Reset CPU     F11/F10: Step Into / Step Over\r\n"
      "  Ctrl+F11: Step Out     Ctrl+F10: Run to Cursor\r\n"
      "  F9: Toggle Breakpoint  Ctrl+N/O/S: New / Open / Save\r\n"
      "  Ctrl+Shift+L: MCU Lib  Ctrl+Shift+P: Project Manager\r\n"
      "  Ctrl+Shift+C: Circuit  Ctrl+Shift+S: Sensors\r\n"
      "  Ctrl+Shift+D: USB Hub\r\n";

  // Simple native Win32 popup window matching the About screen aesthetic
  static bool s_regDone = false;
  if (!s_regDone) {
    WNDCLASSA wc{};
    wc.lpfnWndProc = ManualDlgProc;
    wc.hInstance = g_hInst;
    wc.lpszClassName = "BopManualWnd";
    wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.hIcon = LoadIconA(g_hInst, MAKEINTRESOURCEA(1));
    RegisterClassA(&wc);
    s_regDone = true;
  }

  const int dlgW = S(600);
  const int dlgH = S(460);
  RECT pr{};
  GetWindowRect(hwnd, &pr);
  int x = pr.left + (pr.right - pr.left - dlgW) / 2;
  int y = pr.top + (pr.bottom - pr.top - dlgH) / 2;

  HWND hDlg = CreateWindowExA(
      WS_EX_DLGMODALFRAME, "BopManualWnd", "BopCore User Manual",
      WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE, x, y, dlgW, dlgH, hwnd,
      nullptr, g_hInst, nullptr);
  if (!hDlg) {
    MessageBoxA(hwnd, kManualText, "BopCore User Manual",
                MB_OK | MB_ICONINFORMATION);
    return;
  }

  RECT cr{};
  GetClientRect(hDlg, &cr);
  int pad = S(12);
  int btnW = S(84);
  int btnH = S(28);
  int editH = cr.bottom - pad * 3 - btnH;

  HWND hEdit = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", kManualText,
                               WS_CHILD | WS_VISIBLE | WS_VSCROLL |
                                   ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
                               pad, pad, cr.right - pad * 2, editH, hDlg,
                               nullptr, g_hInst, nullptr);
  SendMessageA(hEdit, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontMono), TRUE);

  HWND hOk = CreateWindowA(
      "BUTTON", "Close", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON | WS_TABSTOP,
      cr.right - pad - btnW, cr.bottom - pad - btnH, btnW, btnH, hDlg,
      reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDOK)), g_hInst, nullptr);
  SendMessageA(hOk, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontUi), TRUE);
  SetFocus(hOk);
}

static LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wParam,
                                    LPARAM lParam) {
  switch (msg) {
  case WM_CREATE: {
    g_dpi = queryWindowDpi(hwnd);
    createScaledFonts();

    createMenuBar(hwnd);
    createTopToolbar(hwnd);

    g_hwndStatus = CreateWindowExA(
        0, STATUSCLASSNAMEA, nullptr, WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP, 0,
        0, 0, 0, hwnd, reinterpret_cast<HMENU>(ID_CTRL_STATUSBAR), g_hInst,
        nullptr);
    SendMessageA(g_hwndStatus, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontUi),
                 TRUE);

    g_hwndLeftTabs = CreateWindowExA(
        0, WC_TABCONTROLA, "",
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | TCS_TABS | TCS_FOCUSNEVER, 0,
        0, 0, 0, hwnd, reinterpret_cast<HMENU>(ID_CTRL_LEFT_TABS), g_hInst,
        nullptr);
    SendMessageA(g_hwndLeftTabs, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontUi),
                 TRUE);
    {
      TCITEMA ti{};
      ti.mask = TCIF_TEXT;
      ti.pszText = const_cast<char *>("Explorer");
      TabCtrl_InsertItem(g_hwndLeftTabs, 0, &ti);
      ti.pszText = const_cast<char *>("Registers");
      TabCtrl_InsertItem(g_hwndLeftTabs, 1, &ti);
      ti.pszText = const_cast<char *>("History");
      TabCtrl_InsertItem(g_hwndLeftTabs, 2, &ti);
      TabCtrl_SetCurSel(g_hwndLeftTabs, g_leftActiveTab);
    }

    g_hwndEditorTabs = CreateWindowExA(
        0, "BopEditorTabs", "", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0,
        0, 0, hwnd, reinterpret_cast<HMENU>(ID_CTRL_EDITOR_TABS), g_hInst,
        nullptr);

    g_hwndWelcomeText = CreateWindowA(
        "STATIC",
        "Welcome to BopCore. Select an MCU (Tools -> Library), open a project, "
        "or click + to start.",
        WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE | SS_ENDELLIPSIS, 0, 0, 0, 0,
        hwnd, nullptr, g_hInst, nullptr);
    SendMessageA(g_hwndWelcomeText, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_fontUi), TRUE);

    g_hwndWelcomeClose = CreateWindowA(
        "BUTTON", "x", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 0, 0, hwnd,
        reinterpret_cast<HMENU>(ID_CTRL_WELCOME_CLOSE), g_hInst, nullptr);
    SendMessageA(g_hwndWelcomeClose, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_fontUi), TRUE);

    g_hwndRegView =
        CreateWindowExA(WS_EX_CLIENTEDGE, WC_LISTVIEWA, "",
                        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS |
                            WS_CLIPCHILDREN | LVS_REPORT | LVS_SINGLESEL,
                        0, 0, 0, 0, hwnd, nullptr, g_hInst, nullptr);
    ListView_SetExtendedListViewStyle(g_hwndRegView,
                                      LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    SendMessageA(g_hwndRegView, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_fontMono), TRUE);
    g_origRegListProc = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrA(g_hwndRegView, GWLP_WNDPROC,
                          reinterpret_cast<LONG_PTR>(RegListSubProc)));
    {
      const char *rCols[] = {"Register", "Value (Hex)", "Decimal"};
      int rWidths[] = {104, 92, 92};
      for (int i = 0; i < 3; ++i) {
        LVCOLUMNA c{};
        c.mask = LVCF_TEXT | LVCF_WIDTH;
        c.pszText = const_cast<char *>(rCols[i]);
        c.cx = S(rWidths[i]);
        ListView_InsertColumn(g_hwndRegView, i, &c);
      }
    }
    refreshRegView();

    g_hwndTracePane =
        CreateWindowExA(WS_EX_CLIENTEDGE, "BopTracePane", "",
                        WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0, 0, 0,
                        0, hwnd, nullptr, g_hInst, nullptr);
    g_hwndTraceFilter = CreateWindowA(
        "COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
        4, 3, 120, 220, g_hwndTracePane,
        reinterpret_cast<HMENU>(ID_CTRL_TRACE_FILTER), g_hInst, nullptr);
    SendMessageA(g_hwndTraceFilter, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_fontUi), TRUE);
    SendMessageA(g_hwndTraceFilter, CB_ADDSTRING, 0,
                 reinterpret_cast<LPARAM>("All"));
    SendMessageA(g_hwndTraceFilter, CB_SETCURSEL, 0, 0);

    g_hwndTraceClearBtn = CreateWindowA(
        "BUTTON", "Clear", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 128, 2, 56,
        23, g_hwndTracePane, reinterpret_cast<HMENU>(ID_CTRL_TRACE_CLEAR),
        g_hInst, nullptr);
    SendMessageA(g_hwndTraceClearBtn, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_fontUi), TRUE);
    g_hwndTraceCopyBtn = CreateWindowA(
        "BUTTON", "Copy CSV", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 188, 2, 66,
        23, g_hwndTracePane, reinterpret_cast<HMENU>(ID_CTRL_TRACE_COPY),
        g_hInst, nullptr);
    SendMessageA(g_hwndTraceCopyBtn, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_fontUi), TRUE);

    g_hwndTraceList = CreateWindowExA(
        0, WC_LISTVIEWA, "", WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL,
        0, 26, 200, 200, g_hwndTracePane,
        reinterpret_cast<HMENU>(ID_CTRL_TRACE_LIST), g_hInst, nullptr);
    ListView_SetExtendedListViewStyle(g_hwndTraceList,
                                      LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    SendMessageA(g_hwndTraceList, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_fontMono), TRUE);
    {
      const char *tCols[] = {"Reg", "Step", "Line", "PC", "Prev", "New"};
      int tWidths[] = {54, 48, 40, 82, 82, 82};
      for (int i = 0; i < 6; ++i) {
        LVCOLUMNA c{};
        c.mask = LVCF_TEXT | LVCF_WIDTH;
        c.pszText = const_cast<char *>(tCols[i]);
        c.cx = S(tWidths[i]);
        ListView_InsertColumn(g_hwndTraceList, i, &c);
      }
    }

    g_hwndTraceInfo = CreateWindowA(
        "STATIC", "Debug Mode: OFF | Steps: 0 | Changes: 0",
        WS_CHILD | WS_VISIBLE, 4, 228, 200, 18, g_hwndTracePane,
        reinterpret_cast<HMENU>(ID_CTRL_TRACE_INFO), g_hInst, nullptr);
    SendMessageA(g_hwndTraceInfo, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_fontUi), TRUE);

    g_hwndExplorerTree = CreateWindowExA(
        WS_EX_CLIENTEDGE, WC_TREEVIEWA, "",
        WS_CHILD | WS_CLIPSIBLINGS | TVS_HASLINES | TVS_HASBUTTONS |
            TVS_LINESATROOT | TVS_SHOWSELALWAYS,
        0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(ID_CTRL_EXPLORER_TREE),
        g_hInst, nullptr);
    SendMessageA(g_hwndExplorerTree, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_fontUi), TRUE);

    g_hwndEditor = CreateWindowExA(
        WS_EX_CLIENTEDGE, "Scintilla", "",
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_TABSTOP | WS_CLIPCHILDREN,
        0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(ID_CTRL_EDITOR), g_hInst,
        nullptr);

    // Configure Scintilla margins, markers & tabs (DPI-scaled)
    sci(SCI_SETMARGINTYPEN, 0, SC_MARGIN_NUMBER);
    sci(SCI_SETMARGINWIDTHN, 0, S(40));
    sci(SCI_SETMARGINTYPEN, 1, SC_MARGIN_SYMBOL);
    sci(SCI_SETMARGINWIDTHN, 1, S(20));
    sci(SCI_SETMARGINSENSITIVEN, 1, 1); // clickable breakpoint margin
    sci(SCI_SETMARGINMASKN, 1, (1 << MARK_BREAKPOINT) | (1 << MARK_PC_ARROW));

    sci(SCI_MARKERDEFINE, MARK_BREAKPOINT, SC_MARK_CIRCLE);
    sci(SCI_MARKERSETFORE, MARK_BREAKPOINT, RGB(130, 15, 15));
    sci(SCI_MARKERSETBACK, MARK_BREAKPOINT, RGB(205, 35, 35));

    sci(SCI_MARKERDEFINE, MARK_PC_ARROW, SC_MARK_SHORTARROW);
    sci(SCI_MARKERSETFORE, MARK_PC_ARROW, RGB(120, 90, 0));
    sci(SCI_MARKERSETBACK, MARK_PC_ARROW, RGB(255, 220, 40));

    sci(SCI_MARKERDEFINE, MARK_PC_LINE, SC_MARK_BACKGROUND);
    sci(SCI_MARKERSETBACK, MARK_PC_LINE, RGB(255, 245, 175));

    sci(SCI_SETTABWIDTH, 8);
    sci(SCI_SETUSETABS, 0);
    sci(SCI_SETINDENTATIONGUIDES, SC_IV_LOOKBOTH);
    sci(SCI_SETCARETLINEVISIBLE, 1);
    sci(SCI_SETCARETLINEBACK, RGB(248, 250, 255));
    sci(SCI_SETEOLMODE, SC_EOL_CRLF);
    applyEditorLanguage(LANG_ASM);

    g_hwndDisasm = CreateWindowExA(WS_EX_CLIENTEDGE, "KeilDisasmView", "",
                                   WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0,
                                   0, 0, 0, hwnd, nullptr, g_hInst, nullptr);

    g_hwndOutput = CreateWindowExA(
        WS_EX_CLIENTEDGE, "EDIT", "",
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_VSCROLL | ES_MULTILINE |
            ES_READONLY | ES_AUTOVSCROLL,
        0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(ID_CTRL_OUTPUT), g_hInst,
        nullptr);
    SendMessageA(g_hwndOutput, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontMono),
                 TRUE);

    g_hwndMemView = CreateWindowExA(WS_EX_CLIENTEDGE, "KeilMemView", "",
                                    WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0,
                                    0, 0, 0, hwnd, nullptr, g_hInst, nullptr);

    g_hwndMemAddr = CreateWindowExA(
        WS_EX_CLIENTEDGE, "EDIT", "0x40000000",
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 0, 0, hwnd,
        reinterpret_cast<HMENU>(ID_CTRL_MEM_ADDR), g_hInst, nullptr);
    SendMessageA(g_hwndMemAddr, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_fontMono), TRUE);

    g_hwndMemGo = CreateWindowA(
        "BUTTON", "Go", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 0, 0, hwnd,
        reinterpret_cast<HMENU>(ID_CTRL_MEM_GO), g_hInst, nullptr);
    SendMessageA(g_hwndMemGo, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontUi),
                 TRUE);

    // Start fully blank on fresh open: no MCU, no template, no files.
    g_activeMcuId.clear();
    g_project = bopcore::BopProject{};
    g_project.mcuId.clear();
    g_engine.reset();
    g_circuitSim.clear();

    // Create docked Circuit Studio right-hand panel (no floating panels in
    // default view)
    if (g_showCircuitPane && !g_hwndCircuitPane) {
      std::vector<bopcore::IMcuEngine *> extraPtrs;
      for (auto &ee : g_extraEngines)
        extraPtrs.push_back(ee.get());
      g_hwndCircuitPane = bopcore::createCircuitStudioChild(
          hwnd, g_hInst, &g_circuitSim, g_engine.get(), &g_bridge, &g_project,
          &g_ngspice, &g_matrix, extraPtrs);
    }
    SetTimer(hwnd, TIMER_DOCKED, 50, nullptr);

    loadSavedViewFromStorage(false);
    syncViewMenuChecks();
    initHoverTooltips(hwnd);

    if (!g_startupFilePath.empty()) {
      bopcore::IndustryImportResult ir =
          bopcore::IndustryImporter::importAnyFile(g_startupFilePath);
      if (ir.ok) {
        g_project = std::move(ir.project);
        applyLoadedProject(true);
        return 0;
      }
    }

    applyLoadedProject(false);
    return 0;
  }

  case WM_DPICHANGED: {
    g_dpi = HIWORD(wParam);
    createScaledFonts();
    SendMessageA(g_hwndOutput, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontMono),
                 TRUE);
    SendMessageA(g_hwndMemAddr, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_fontMono), TRUE);
    SendMessageA(g_hwndMemGo, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontUi),
                 TRUE);
    SendMessageA(g_hwndStatus, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontUi),
                 TRUE);
    sci(SCI_SETMARGINWIDTHN, 0, S(40));
    sci(SCI_SETMARGINWIDTHN, 1, S(20));
    RECT *prc = reinterpret_cast<RECT *>(lParam);
    SetWindowPos(hwnd, nullptr, prc->left, prc->top, prc->right - prc->left,
                 prc->bottom - prc->top, SWP_NOZORDER | SWP_NOACTIVATE);
    layoutChildren();
    refreshAllDebugViews(false);
    return 0;
  }

  case WM_GETMINMAXINFO: {
    auto *mmi = reinterpret_cast<MINMAXINFO *>(lParam);
    if (mmi) {
      mmi->ptMinTrackSize.x = S(g_showCircuitPane ? 860 : 640);
      mmi->ptMinTrackSize.y = S(540);
    }
    return 0;
  }

  case WM_ERASEBKGND:
    return 1;

  case WM_SIZE:
    layoutChildren();
    return 0;

  case WM_PAINT: {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);

    int cw = std::max(1, static_cast<int>(rc.right));
    int ch = std::max(1, static_cast<int>(rc.bottom));
    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, cw, ch);
    HGDIOBJ oldBmp = SelectObject(memDC, bmp);

    MainLayoutRects lay = computeMainLayout(rc);

    // Fill entire background (WS_CLIPCHILDREN prevents painting over child
    // panes)
    HBRUSH tbBr = CreateSolidBrush(RGB(238, 240, 244));
    FillRect(memDC, &rc, tbBr);
    DeleteObject(tbBr);

    for (int s = 0; s < 5; ++s) {
      RECT r = lay.slot[s];
      if (r.right <= r.left || r.bottom <= r.top)
        continue;
      RECT hdr = {r.left, r.top, r.right, r.top + lay.hdrH};
      if (g_paneOrder[s] == PANE_EDITOR) {
        drawKeilPaneHeader(memDC, hdr,
                           g_currentFile.empty() ? "Editor"
                                                 : g_currentFile.c_str());
      } else if (g_paneOrder[s] == PANE_OUTPUT) {
        drawKeilPaneHeader(memDC, hdr, "Build Output");
      }
    }
    if (g_showCircuitPane && lay.rightCircuit.right > lay.rightCircuit.left) {
      RECT hdr = {lay.rightCircuit.left, lay.rightCircuit.top,
                  lay.rightCircuit.right, lay.rightCircuit.top + lay.hdrH};
      drawKeilPaneHeader(memDC, hdr, "Circuit Simulator");
    }
    if (g_showSensorsPane && lay.rightSensors.right > lay.rightSensors.left) {
      RECT hdr = {lay.rightSensors.left, lay.rightSensors.top,
                  lay.rightSensors.right, lay.rightSensors.top + lay.hdrH};
      drawKeilPaneHeader(memDC, hdr, "I/O Sensors");
    }

    BitBlt(hdc, 0, 0, cw, ch, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(bmp);
    DeleteDC(memDC);
    EndPaint(hwnd, &ps);
    return 0;
  }

  case WM_START_PANE_DRAG: {
    int paneId = static_cast<int>(wParam);
    for (int s = 0; s < 5; ++s) {
      if (g_paneOrder[s] == paneId) {
        g_dragMode = DRAG_PANE_SWAP;
        g_dragSourceSlot = s;
        SetCapture(hwnd);
        SetCursor(LoadCursorA(nullptr, IDC_SIZEALL));
        break;
      }
    }
    return 0;
  }

  case WM_SETCURSOR: {
    if (reinterpret_cast<HWND>(wParam) == hwnd && LOWORD(lParam) == HTCLIENT) {
      POINT pt{};
      GetCursorPos(&pt);
      ScreenToClient(hwnd, &pt);
      RECT rc{};
      GetClientRect(hwnd, &rc);
      MainLayoutRects lay = computeMainLayout(rc);
      if (PtInRect(&lay.splitLeft, pt) || PtInRect(&lay.splitCenter, pt) ||
          PtInRect(&lay.splitBot, pt) || PtInRect(&lay.splitRight, pt)) {
        SetCursor(LoadCursorA(nullptr, IDC_SIZEWE));
        return TRUE;
      }
      if (PtInRect(&lay.splitHoriz, pt)) {
        SetCursor(LoadCursorA(nullptr, IDC_SIZENS));
        return TRUE;
      }
    }
    break;
  }

  case WM_LBUTTONDOWN: {
    POINT pt = {static_cast<short>(LOWORD(lParam)),
                static_cast<short>(HIWORD(lParam))};
    RECT rc{};
    GetClientRect(hwnd, &rc);
    MainLayoutRects lay = computeMainLayout(rc);
    if (PtInRect(&lay.splitLeft, pt)) {
      g_dragMode = DRAG_SPLIT_LEFT;
      SetCapture(hwnd);
      return 0;
    }
    if (PtInRect(&lay.splitCenter, pt)) {
      g_dragMode = DRAG_SPLIT_CENTER;
      SetCapture(hwnd);
      return 0;
    }
    if (PtInRect(&lay.splitHoriz, pt)) {
      g_dragMode = DRAG_SPLIT_HORIZ;
      SetCapture(hwnd);
      return 0;
    }
    if (PtInRect(&lay.splitBot, pt)) {
      g_dragMode = DRAG_SPLIT_BOT;
      SetCapture(hwnd);
      return 0;
    }
    if (PtInRect(&lay.splitRight, pt)) {
      g_dragMode = DRAG_SPLIT_RIGHT;
      SetCapture(hwnd);
      return 0;
    }
    for (int s = 0; s < 5; ++s) {
      RECT hdr = {lay.slot[s].left, lay.slot[s].top, lay.slot[s].right,
                  lay.slot[s].top + lay.hdrH};
      if (PtInRect(&hdr, pt)) {
        g_dragMode = DRAG_PANE_SWAP;
        g_dragSourceSlot = s;
        SetCapture(hwnd);
        SetCursor(LoadCursorA(nullptr, IDC_SIZEALL));
        return 0;
      }
    }
    return 0;
  }

  case WM_MOUSEMOVE: {
    if (g_dragMode == DRAG_NONE)
      return 0;
    POINT pt = {static_cast<short>(LOWORD(lParam)),
                static_cast<short>(HIWORD(lParam))};
    RECT rc{};
    GetClientRect(hwnd, &rc);
    MainLayoutRects lay = computeMainLayout(rc);
    if (g_dragMode == DRAG_SPLIT_LEFT) {
      int next = std::max(100, static_cast<int>((pt.x * 96) / g_dpi));
      if (next != g_leftPaneW) {
        g_leftPaneW = next;
        layoutChildren(false);
      }
    } else if (g_dragMode == DRAG_SPLIT_CENTER) {
      int avail = std::max(1, lay.centerW - lay.gap);
      double next = std::clamp(static_cast<double>(pt.x - lay.centerX) / avail,
                               0.15, 0.85);
      if (std::abs(next - g_centerSplit) > 1e-4) {
        g_centerSplit = next;
        layoutChildren(false);
      }
    } else if (g_dragMode == DRAG_SPLIT_HORIZ) {
      int newBotH = lay.tbH + lay.availH - static_cast<int>(pt.y);
      int next = std::max(80, (newBotH * 96) / g_dpi);
      if (next != g_bottomPaneH) {
        g_bottomPaneH = next;
        layoutChildren(false);
      }
    } else if (g_dragMode == DRAG_SPLIT_BOT) {
      int avail = std::max(1, lay.mainW - lay.gap);
      double next = std::clamp(static_cast<double>(pt.x) / avail, 0.15, 0.85);
      if (std::abs(next - g_bottomSplit) > 1e-4) {
        g_bottomSplit = next;
        layoutChildren(false);
      }
    } else if (g_dragMode == DRAG_SPLIT_RIGHT) {
      int newRightW = static_cast<int>(rc.right) - static_cast<int>(pt.x);
      int minRightW = g_showCircuitPane ? 420 : 240;
      int maxRightW = std::max(
          minRightW, static_cast<int>(
                         ((static_cast<int>(rc.right) - S(320)) * 96) / g_dpi));
      int next = std::clamp((newRightW * 96) / g_dpi, minRightW, maxRightW);
      if (next != g_rightPaneW) {
        g_rightPaneW = next;
        layoutChildren(false);
      }
    } else if (g_dragMode == DRAG_PANE_SWAP) {
      SetCursor(LoadCursorA(nullptr, IDC_SIZEALL));
    }
    return 0;
  }

  case WM_LBUTTONUP: {
    if (g_dragMode == DRAG_PANE_SWAP && g_dragSourceSlot >= 0) {
      POINT pt = {static_cast<short>(LOWORD(lParam)),
                  static_cast<short>(HIWORD(lParam))};
      RECT rc{};
      GetClientRect(hwnd, &rc);
      MainLayoutRects lay = computeMainLayout(rc);
      for (int s = 0; s < 5; ++s) {
        if (PtInRect(&lay.slot[s], pt) && s != g_dragSourceSlot) {
          std::swap(g_paneOrder[g_dragSourceSlot], g_paneOrder[s]);
          layoutChildren();
          break;
        }
      }
    }
    if (g_dragMode != DRAG_NONE) {
      g_dragMode = DRAG_NONE;
      g_dragSourceSlot = -1;
      ReleaseCapture();
    }
    return 0;
  }

  case WM_DEVICECHANGE:
    if (wParam == DBT_DEVICEARRIVAL || wParam == DBT_DEVICEREMOVECOMPLETE) {
      appendOutput(wParam == DBT_DEVICEARRIVAL
                       ? "[USB] Device connected - open Peripherals -> USB "
                         "Driver Hub to inspect.\r\n"
                       : "[USB] Device disconnected.\r\n");
    }
    return 0;

  case WM_TIMER:
    if (wParam == TIMER_DOCKED) {
      if (g_showCircuitPane && g_hwndCircuitPane)
        bopcore::tickCircuitStudioChild(g_hwndCircuitPane, 0.05);
      if (g_showSensorsPane && g_hwndSensorsPane)
        bopcore::tickSensorPanelChild(g_hwndSensorsPane, 0.05);
      return 0;
    }
    if (wParam == TIMER_RUN && g_running && g_engine) {
      auto now = std::chrono::steady_clock::now();
      double dtSec = std::chrono::duration<double>(now - g_lastRunTick).count();
      g_lastRunTick = now;
      double targetHz = getTargetSpeedHz(g_engine.get());
      if (targetHz >= 64.0) {
        if (dtSec > 0.1)
          dtSec = 0.1;
      } else {
        if (dtSec > 3600.0)
          dtSec = 3600.0;
      }
      if (dtSec < 0.0)
        dtSec = 0.0;

      g_bridge.tick(dtSec);
      g_matrix.pollHostKeyboard();
      g_matrix.applyMatrixSignalsToMcu(g_engine.get());

      g_stepAccumulator += targetHz * dtSec;
      const bool highSpeed = (targetHz > 64.0);
      auto tickBudgetEnd = now + std::chrono::milliseconds(12);
      uint64_t stepsDone = 0;

      while (g_stepAccumulator >= 1.0) {
        uint32_t prevPc = g_engine->getPC();
        if (!g_engine->step() || g_engine->isHalted()) {
          if (g_debugMode)
            g_regTrace.recordStep(g_engine.get(), prevPc, lineForAddr(prevPc));
          KillTimer(hwnd, TIMER_RUN);
          g_running = false;
          appendOutput(g_engine->haltReason() + "\r\n");
          break;
        }
        if (g_debugMode) {
          g_regTrace.recordStep(g_engine.get(), prevPc, lineForAddr(prevPc));
          if (g_debugCtrl.hasBreakEvent()) {
            KillTimer(hwnd, TIMER_RUN);
            g_running = false;
            appendOutput("[Debug] " + g_debugCtrl.breakEvent().message +
                         "\r\n");
            g_debugCtrl.clearBreakEvent();
            break;
          }
        }
        for (auto &ee : g_extraEngines) {
          if (ee && !ee->isHalted())
            ee->step();
        }
        g_stepAccumulator -= 1.0;
        stepsDone++;
        if (g_breakpoints.count(g_engine->getPC())) {
          KillTimer(hwnd, TIMER_RUN);
          g_running = false;
          char bpBuf[64];
          std::snprintf(bpBuf, sizeof(bpBuf), "Breakpoint hit at 0x%08X\r\n",
                        g_engine->getPC());
          appendOutput(bpBuf);
          break;
        }
        if (highSpeed && (stepsDone & 0xFFu) == 0 &&
            std::chrono::steady_clock::now() >= tickBudgetEnd) {
          // Host CPU limit reached for this frame; drop excess backlog so UI
          // stays responsive while overclocking at max device speed.
          g_stepAccumulator = 0.0;
          break;
        }
      }
      if (stepsDone > 0 && dtSec > 0.0) {
        double instHz = static_cast<double>(stepsDone) / dtSec;
        g_effectiveRunHz = (g_effectiveRunHz <= 0.0)
                               ? instHz
                               : (g_effectiveRunHz * 0.7 + instHz * 0.3);
      }
      if (stepsDone > 0 || !g_running) {
        std::vector<bopcore::IMcuEngine *> allEng = {g_engine.get()};
        std::vector<bopcore::McuDatasheet> allDs = {g_activeDatasheet};
        for (size_t ei = 0; ei < g_extraEngines.size(); ++ei) {
          allEng.push_back(g_extraEngines[ei].get());
          allDs.push_back(ei < g_extraDatasheets.size() ? g_extraDatasheets[ei]
                                                        : g_activeDatasheet);
        }
        bopcore::PinRouter::syncStepMulti(allEng, allDs, g_circuitSim,
                                          &g_ngspice, &g_bridge, dtSec,
                                          g_project.circuit.bindings);
        if (g_debugMode && g_engine) {
          for (const auto &reg : g_engine->memoryRegions()) {
            if (reg.name.find("SRAM") != std::string::npos ||
                reg.name.find("RAM") != std::string::npos) {
              g_debugCtrl.updateStackWatermark(g_engine->readStackPointer(),
                                               reg.base, reg.size);
              break;
            }
          }
          if (g_debugCtrl.evaluateCircuitBreakpoints(g_circuitSim,
                                                     g_engine->getPC())) {
            KillTimer(hwnd, TIMER_RUN);
            g_running = false;
            appendOutput("[Debug] " + g_debugCtrl.breakEvent().message +
                         "\r\n");
            g_debugCtrl.clearBreakEvent();
          }
        }
        std::string u = g_engine->takeUartOutput();
        if (!u.empty()) {
          appendOutput("UART: " + u + "\r\n");
        }
        for (size_t ei = 0; ei < g_extraEngines.size(); ++ei) {
          if (g_extraEngines[ei]) {
            std::string eu = g_extraEngines[ei]->takeUartOutput();
            if (!eu.empty()) {
              appendOutput("UART[Core" + std::to_string(ei + 1) + "]: " + eu +
                           "\r\n");
            }
          }
        }
        refreshAllDebugViews(true);
      } else {
        updateStatusBar();
      }
    }
    return 0;

  case WM_NOTIFY: {
    NMHDR *nm = reinterpret_cast<NMHDR *>(lParam);
    if (nm && nm->hwndFrom == g_hwndLeftTabs && nm->code == TCN_SELCHANGE) {
      int sel = TabCtrl_GetCurSel(g_hwndLeftTabs);
      switchLeftTab(sel);
      return 0;
    }
    if (nm && nm->hwndFrom == g_hwndRegView) {
      if (nm->code == NM_CLICK) {
        auto *act = reinterpret_cast<NMITEMACTIVATE *>(lParam);
        handleRegListClick(act->iItem, act->iSubItem);
        return 0;
      }
      if (nm->code == NM_CUSTOMDRAW) {
        auto *cd = reinterpret_cast<NMLVCUSTOMDRAW *>(lParam);
        switch (cd->nmcd.dwDrawStage) {
        case CDDS_PREPAINT:
          return CDRF_NOTIFYITEMDRAW;
        case CDDS_ITEMPREPAINT:
          return CDRF_NOTIFYSUBITEMDRAW;
        case CDDS_ITEMPREPAINT | CDDS_SUBITEM: {
          size_t idx = static_cast<size_t>(cd->nmcd.dwItemSpec);
          if (idx < g_regRows.size()) {
            const auto &row = g_regRows[idx];
            if (row.changed) {
              cd->clrTextBk = RGB(232, 242, 255);
              cd->clrText =
                  (cd->iSubItem == 0)
                      ? (row.editable ? RGB(20, 20, 20) : RGB(110, 110, 110))
                      : RGB(0, 0, 200);
            } else {
              cd->clrTextBk = RGB(255, 255, 255);
              cd->clrText = !row.editable ? RGB(110, 110, 110)
                                          : (cd->iSubItem == 0 ? RGB(20, 20, 20)
                                                               : RGB(0, 0, 0));
            }
          }
          return CDRF_DODEFAULT;
        }
        default:
          return CDRF_DODEFAULT;
        }
      }
    }
    if (nm && nm->hwndFrom == g_hwndExplorerTree && nm->code == NM_DBLCLK) {
      HTREEITEM hSel = TreeView_GetSelection(g_hwndExplorerTree);
      if (hSel && hSel == g_explorerStartupItem) {
        showStartupCodeViewer(hwnd);
        return 0;
      }
      auto it = g_explorerSourceItemMap.find(hSel);
      if (it != g_explorerSourceItemMap.end()) {
        int idx = it->second;
        if (idx >= 0 && idx < static_cast<int>(g_project.sources.size())) {
          // Save active editor text before switching
          if (auto *cur = g_project.activeSource())
            cur->content = getEditorText();
          g_project.activeSourceName = g_project.sources[idx].name;
          g_currentFile = g_project.activeSourceName;
          setEditorText(g_project.sources[idx].content);
          refreshFileCombo();
          refreshExplorerTree();
          {
            const bopcore::McuEntry *m =
                bopcore::McuCatalog::findById(g_activeMcuId);
            std::string title = g_currentFile + " [" +
                                (m ? m->name : g_activeMcuId) + "] - BopCore";
            SetWindowTextA(g_hwndMain, title.c_str());
          }
        }
      }
      return 0;
    }
    if (nm && nm->hwndFrom == g_hwndEditor) {
      SCNotification *scn = reinterpret_cast<SCNotification *>(lParam);
      if (nm->code == SCN_MARGINCLICK && scn->margin == 1) {
        int line1 =
            static_cast<int>(sci(SCI_LINEFROMPOSITION,
                                 static_cast<WPARAM>(scn->position), 0)) +
            1;
        auto it = g_lineToAddrMap.find(line1);
        if (it != g_lineToAddrMap.end()) {
          toggleBreakpointAtAddr(it->second);
        }
      } else if (nm->code == SCN_UPDATEUI) {
        updateStatusBar();
      }
    }
    return 0;
  }

  case WM_COMMAND: {
    int id = LOWORD(wParam);
    int notif = HIWORD(wParam);

    if (id == ID_CTRL_LANG_COMBO && notif == CBN_SELCHANGE) {
      int sel =
          static_cast<int>(SendMessageA(g_hwndLangCombo, CB_GETCURSEL, 0, 0));
      if (sel >= 0 && sel <= 7) {
        applyEditorLanguage(static_cast<EditorLang>(sel));
      }
      return 0;
    }

    if (id == ID_CTRL_FILE_COMBO && notif == CBN_SELCHANGE) {
      int sel =
          static_cast<int>(SendMessageA(g_hwndFileCombo, CB_GETCURSEL, 0, 0));
      switchToProjectFile(sel);
      return 0;
    }
    if (id == ID_CTRL_RUNMODE_COMBO && notif == CBN_SELCHANGE) {
      int sel = static_cast<int>(
          SendMessageA(g_hwndRunModeCombo, CB_GETCURSEL, 0, 0));
      g_runAllFiles = (sel == 1);
      doAssemble();
      return 0;
    }
    if (id == ID_CTRL_SPEED_COMBO && notif == CBN_SELCHANGE) {
      int sel =
          static_cast<int>(SendMessageA(g_hwndSpeedCombo, CB_GETCURSEL, 0, 0));
      if (sel == 8) {
        double mcuHz =
            g_engine ? static_cast<double>(g_engine->clockHz()) : 1000000.0;
        double chosen = g_customSpeedHz;
        if (promptCustomSpeedHz(hwnd, g_customSpeedHz, mcuHz, chosen)) {
          g_customSpeedHz = chosen;
          g_runSpeedMode = 8;
          g_prevSpeedMode = 8;
          std::string note = "Run speed: Custom (" + formatFreqHz(chosen) + ")";
          if (chosen > mcuHz)
            note += " [OVERCLOCK]";
          appendOutput(note + "\r\n");
        } else {
          SendMessageA(g_hwndSpeedCombo, CB_SETCURSEL,
                       static_cast<WPARAM>(g_prevSpeedMode), 0);
        }
      } else if (sel >= 0 && sel <= 7) {
        g_runSpeedMode = sel;
        g_prevSpeedMode = sel;
      }
      g_stepAccumulator = 0.0;
      g_effectiveRunHz = 0.0;
      g_lastRunTick = std::chrono::steady_clock::now();
      if (g_running) {
        KillTimer(hwnd, TIMER_RUN);
        SetTimer(hwnd, TIMER_RUN, getRunTimerMs(g_engine.get()), nullptr);
      }
      updateStatusBar();
      return 0;
    }
    if (id == ID_CTRL_MEM_GO) {
      char buf[64] = "";
      GetWindowTextA(g_hwndMemAddr, buf, sizeof(buf));
      g_memViewBase = static_cast<uint32_t>(std::strtoul(buf, nullptr, 0));
      g_memScroll = 0;
      InvalidateRect(g_hwndMemView, nullptr, FALSE);
      return 0;
    }

    switch (id) {
    case ID_CTRL_WELCOME_CLOSE:
      g_showWelcome = false;
      if (g_hwndWelcomeText)
        ShowWindow(g_hwndWelcomeText, SW_HIDE);
      if (g_hwndWelcomeClose)
        ShowWindow(g_hwndWelcomeClose, SW_HIDE);
      layoutChildren();
      break;
    case ID_FILE_NEW: {
      if (auto *cur = g_project.activeSource()) {
        cur->content = getEditorText();
        cur->sha256 = bopcore::PackManager::sha256Hex(cur->content);
      }
      int n = 1;
      std::string untitled;
      for (;;) {
        untitled = "untitled_" + std::to_string(n) + ".txt";
        bool exists = false;
        for (const auto &s : g_project.sources) {
          if (s.name == untitled) {
            exists = true;
            break;
          }
        }
        if (!exists)
          break;
        ++n;
      }
      bopcore::ProjectSourceFile nf;
      nf.name = untitled;
      nf.lang = "asm";
      nf.embedded = true;
      nf.content.clear();
      g_project.sources.push_back(std::move(nf));
      g_project.activeSourceName = untitled;
      g_currentFile = untitled;
      setEditorText("");
      g_breakpoints.clear();
      refreshFileCombo();
      InvalidateRect(hwnd, nullptr, FALSE);
      break;
    }
    case ID_FILE_OPEN:
      doFileOpen();
      break;
    case ID_FILE_SAVE:
      doFileSave(false);
      break;
    case ID_FILE_SAVEAS:
      doFileSave(true);
      break;
    case ID_FILE_EXIT:
      PostQuitMessage(0);
      break;

    case ID_PROJ_NEW: {
      doNewProject(hwnd);
      break;
    }
    case ID_PROJ_ADD_FILE: {
      promptAddProjectFile(hwnd);
      break;
    }
    case ID_PROJ_REMOVE_FILE: {
      removeActiveProjectFile(hwnd);
      break;
    }
    case ID_BUILD_ALL: {
      doAssemble(true);
      break;
    }
    case ID_PROJ_OPEN: {
      char path[MAX_PATH] = "";
      OPENFILENAMEA ofn{};
      ofn.lStructSize = sizeof(ofn);
      ofn.hwndOwner = hwnd;
      ofn.lpstrFilter =
          "BopCore Project (*.bopproj)\0*.bopproj\0All Files (*.*)\0*.*\0";
      ofn.lpstrFile = path;
      ofn.nMaxFile = MAX_PATH;
      ofn.Flags = OFN_FILEMUSTEXIST;
      if (GetOpenFileNameA(&ofn)) {
        bopcore::BopProject loaded;
        std::string err;
        if (bopcore::ProjectManager::loadProject(path, loaded, err)) {
          g_project = std::move(loaded);
          applyLoadedProject(true);
        } else {
          MessageBoxA(hwnd, err.c_str(), "Open .bopproj Failed",
                      MB_OK | MB_ICONERROR);
        }
      }
      break;
    }
    case ID_PROJ_SAVE: {
      if (auto *sf = g_project.activeSource())
        sf->content = getEditorText();
      g_project.circuit.bopcktJson = g_circuitSim.toJson();
      g_project.circuit.spiceNetlist =
          bopcore::CircuitImporter::exportSpiceNetlist(
              g_circuitSim, g_project.circuit.bindings, g_project.name);
      char path[MAX_PATH] = "project.bopproj";
      if (!g_project.filePath.empty())
        std::snprintf(path, sizeof(path), "%s", g_project.filePath.c_str());
      OPENFILENAMEA ofn{};
      ofn.lStructSize = sizeof(ofn);
      ofn.hwndOwner = hwnd;
      ofn.lpstrFilter =
          "BopCore Project (*.bopproj)\0*.bopproj\0All Files (*.*)\0*.*\0";
      ofn.lpstrFile = path;
      ofn.nMaxFile = MAX_PATH;
      ofn.lpstrDefExt = "bopproj";
      ofn.Flags = OFN_OVERWRITEPROMPT;
      if (GetSaveFileNameA(&ofn)) {
        std::string err;
        if (bopcore::ProjectManager::saveProject(g_project, path, err)) {
          appendOutput(std::string("[ProjectManager] Saved .bopproj -> ") +
                       path + "\r\n");
        } else {
          MessageBoxA(hwnd, err.c_str(), "Save .bopproj Failed",
                      MB_OK | MB_ICONERROR);
        }
      }
      break;
    }
    case ID_PROJ_IMPORT:
    case ID_IMPORT_PROJECT:
    case ID_IMPORT_CIRCUIT:
    case ID_IMPORT_CODE:
    case ID_IMPORT_FIRMWARE:
    case ID_IMPORT_CONFIG:
    case ID_IMPORT_DATASHEET:
    case ID_IMPORT_ANY: {
      DWORD filterIdx = 1;
      const char *title = "Import";
      switch (id) {
      case ID_IMPORT_PROJECT:
        filterIdx = 1;
        title = "Import Project";
        break;
      case ID_IMPORT_CIRCUIT:
        filterIdx = 2;
        title = "Import Circuit";
        break;
      case ID_IMPORT_CODE:
        filterIdx = 3;
        title = "Import Code";
        break;
      case ID_IMPORT_FIRMWARE:
        filterIdx = 4;
        title = "Import Firmware";
        break;
      case ID_IMPORT_CONFIG:
        filterIdx = 5;
        title = "Import Config";
        break;
      case ID_IMPORT_DATASHEET:
        filterIdx = 6;
        title = "Import Datasheet";
        break;
      default:
        filterIdx = 7;
        title = "Import";
        break;
      }
      char path[MAX_PATH] = "";
      OPENFILENAMEA ofn{};
      ofn.lStructSize = sizeof(ofn);
      ofn.hwndOwner = hwnd;
      ofn.lpstrFilter = "Project "
                        "(*.bopproj;*.uvproj;*.uvprojx;*.ioc;platformio.ini;"
                        "configurations.xml)\0"
                        "*.bopproj;*.uvproj;*.uvprojx;*.ioc;platformio.ini;"
                        "configurations.xml\0"
                        "Circuit "
                        "(*.bopckt;*.circ;*.asc;*.net;*.cir;*.sp;*.spice;*."
                        "kicad_sch;*.sch;*.dig;*.sim1;*.fzz;*.json;*.cjs)\0"
                        "*.bopckt;*.circ;*.asc;*.net;*.cir;*.sp;*.spice;*."
                        "kicad_sch;*.sch;*.dig;*.sim1;*.fzz;*.json;*.cjs\0"
                        "Code (*.c;*.cpp;*.ino;*.py;*.rs;*.s;*.asm;*.h)\0"
                        "*.c;*.cpp;*.ino;*.py;*.rs;*.s;*.asm;*.h\0"
                        "Firmware (*.hex;*.ihx;*.srec;*.s19;*.elf;*.bin)\0"
                        "*.hex;*.ihx;*.srec;*.s19;*.elf;*.bin\0"
                        "Config (*.dts;*.overlay;*.ini;*.json;*.xml)\0"
                        "*.dts;*.overlay;*.ini;*.json;*.xml\0"
                        "Datasheet (*.svd;*.xml;*.atdf;*.json;*.csv)\0"
                        "*.svd;*.xml;*.atdf;*.json;*.csv\0"
                        "All Files (*.*)\0*.*\0";
      ofn.nFilterIndex = filterIdx;
      ofn.lpstrTitle = title;
      ofn.lpstrFile = path;
      ofn.nMaxFile = MAX_PATH;
      ofn.Flags = OFN_FILEMUSTEXIST;
      if (GetOpenFileNameA(&ofn)) {
        if (id == ID_IMPORT_DATASHEET) {
          std::string msg;
          if (bopcore::McuPinDatabase::importFromFile(g_activeMcuId, path,
                                                      msg)) {
            g_activeDatasheet =
                bopcore::McuPinDatabase::getDatasheet(g_activeMcuId);
            g_matrix.configure(g_project.hidMatrix, g_activeDatasheet);
          }
          appendOutput("[Import] " + msg + "\r\n");
        } else {
          bopcore::IndustryImportResult ir =
              bopcore::IndustryImporter::importAnyFile(path);
          if (ir.ok) {
            g_project = std::move(ir.project);
            applyLoadedProject(true);
            appendOutput("[Import] " + ir.summary + "\r\n");
          } else {
            MessageBoxA(hwnd, ir.summary.c_str(), "Import Failed",
                        MB_OK | MB_ICONWARNING);
          }
        }
      }
      break;
    }
    case ID_PROJ_MANAGER: {
      if (auto *sf = g_project.activeSource())
        sf->content = getEditorText();
      g_project.circuit.bopcktJson = g_circuitSim.toJson();
      auto res = bopcore::showProjectManagerDialog(
          hwnd, g_hInst, &g_project, &g_circuitSim, &g_matrix, g_engine.get());
      if (res.loadedNewProject) {
        applyLoadedProject(true);
      } else if (res.datasheetUpdated) {
        g_activeDatasheet =
            bopcore::McuPinDatabase::getDatasheet(g_activeMcuId);
        g_matrix.configure(g_project.hidMatrix, g_activeDatasheet);
      }
      refreshAllDebugViews(false);
      break;
    }

    case ID_EDIT_UNDO:
      sci(SCI_UNDO);
      break;
    case ID_EDIT_CUT:
      sci(SCI_CUT);
      break;
    case ID_EDIT_COPY:
      sci(SCI_COPY);
      break;
    case ID_EDIT_PASTE:
      sci(SCI_PASTE);
      break;
    case ID_EDIT_SELECTALL:
      sci(SCI_SELECTALL);
      break;

    case ID_BUILD_ASM:
      doAssemble();
      break;
    case ID_DBG_RUN:
      doRun();
      break;
    case ID_DBG_STOP:
      doStop();
      break;
    case ID_DBG_RESET:
      doReset();
      break;
    case ID_DBG_STEP_INTO:
      doStepInto();
      break;
    case ID_DBG_STEP_OVER:
      doStepOver();
      break;
    case ID_DBG_STEP_OUT:
      doStepOut();
      break;
    case ID_DBG_RUN_CURSOR:
      doRunToCursor();
      break;
    case ID_DBG_TOGGLE_BP:
      toggleBreakpointAtCurrentLine();
      break;
    case ID_DBG_CLEAR_BP:
      g_breakpoints.clear();
      g_debugCtrl.clearBreakpoints();
      syncEditorMarkers();
      InvalidateRect(g_hwndDisasm, nullptr, FALSE);
      break;
    case ID_DBG_MODE:
      g_debugMode = !g_debugMode;
      CheckMenuItem(GetMenu(hwnd), ID_DBG_MODE,
                    MF_BYCOMMAND | (g_debugMode ? MF_CHECKED : MF_UNCHECKED));
      syncDebugHookAttachment();
      if (g_debugMode) {
        g_regTrace.seed(g_engine.get());
        g_debugCtrl.clearBreakEvent();
        appendOutput("[Debug] Debug Mode ON (register tracing, conditional "
                     "breakpoints & watchpoints active).\r\n");
      } else {
        g_regTrace.clear();
        g_debugCtrl.clearBreakEvent();
        appendOutput("[Debug] Debug Mode OFF (hooks detached).\r\n");
      }
      refreshTraceTab(true);
      updateStatusBar();
      break;
    case ID_DBG_REG_TRACE:
      switchLeftTab(1);
      break;
    case ID_DBG_BP_WATCH: {
      std::ostringstream ss;
      ss << "Debug Mode: "
         << (g_debugMode ? "ON (hooks attached)" : "OFF (zero-cost detached)")
         << "\r\n";
      uint32_t caps = g_engine ? g_engine->debugCapabilities() : 0;
      ss << "Timing: "
         << ((caps & bopcore::DCAP_CYCLE_ACCURATE) ? "Cycle-accurate"
                                                   : "Estimated")
         << "\r\n\r\n";
      ss << "Breakpoints (" << g_debugCtrl.breakpoints().size() << "):\r\n";
      for (const auto &bp : g_debugCtrl.breakpoints()) {
        char buf[160];
        std::snprintf(
            buf, sizeof(buf), "  #%u  0x%08X  [%s]  hits=%llu%s%s\r\n", bp.id,
            bp.addr, bp.enabled ? "ON" : "OFF",
            static_cast<unsigned long long>(bp.hitCount),
            bp.condition.empty() ? "" : "  cond: ", bp.condition.c_str());
        ss << buf;
      }
      if (g_debugCtrl.breakpoints().empty())
        ss << "  (none)\r\n";
      ss << "\r\nWatchpoints (" << g_debugCtrl.watchpoints().size() << "):\r\n";
      for (const auto &wp : g_debugCtrl.watchpoints()) {
        char buf[192];
        std::snprintf(buf, sizeof(buf),
                      "  #%u  %s 0x%08X (%uB, %s)  [%s]  hits=%llu\r\n", wp.id,
                      bopcore::DebugController::memSpaceName(wp.space), wp.addr,
                      wp.size, bopcore::DebugController::watchModeName(wp.mode),
                      wp.enabled ? "ON" : "OFF",
                      static_cast<unsigned long long>(wp.hitCount));
        ss << buf;
      }
      if (g_debugCtrl.watchpoints().empty())
        ss << "  (none)\r\n";
      ss << "\r\nCircuit Breakpoints ("
         << g_debugCtrl.circuitBreakpoints().size() << "):\r\n";
      for (const auto &cb : g_debugCtrl.circuitBreakpoints()) {
        char buf[160];
        std::snprintf(buf, sizeof(buf),
                      "  #%u  %s %s %.3f  [%s]  hits=%llu\r\n", cb.id,
                      cb.target.c_str(),
                      bopcore::DebugController::circuitMetricName(cb.metric),
                      cb.threshold, cb.enabled ? "ON" : "OFF",
                      static_cast<unsigned long long>(cb.hitCount));
        ss << buf;
      }
      if (g_debugCtrl.circuitBreakpoints().empty())
        ss << "  (none)\r\n";
      MessageBoxA(hwnd, ss.str().c_str(), "Breakpoints & Watchpoints",
                  MB_OK | MB_ICONINFORMATION);
      break;
    }
    case ID_DBG_BITFIELDS: {
      auto regs =
          bopcore::ComponentDatabase::instance().getMcuRegisters(g_activeMcuId);
      std::ostringstream ss;
      ss << "Peripheral Bitfields — " << g_activeMcuId
         << " (side-effect-free peek)\r\n\r\n";
      size_t shown = 0;
      for (const auto &r : regs) {
        if (r.bitfieldsJson.empty() || r.bitfieldsJson == "[]")
          continue;
        if (shown >= 18)
          break;
        ss << r.regName << " (" << r.addressOrAccess << ", " << r.bitWidth
           << "-bit, reset=" << r.resetValue << ")\r\n  " << r.fullName
           << "\r\n";
        ++shown;
      }
      if (shown == 0)
        ss << "No bitfield metadata available for this MCU.";
      else if (regs.size() > shown)
        ss << "\r\n... (" << regs.size() << " total registers in SQLite)";
      MessageBoxA(hwnd, ss.str().c_str(), "Peripheral Bitfields",
                  MB_OK | MB_ICONINFORMATION);
      break;
    }
    case ID_DBG_EXEC_TRACE: {
      std::ostringstream ss;
      ss << "Stack Watermark: " << g_debugCtrl.stackPeakUsedBytes() << " / "
         << g_debugCtrl.stackTotalBytes() << " B\r\n";
      ss << "Pin Transitions Recorded: " << g_debugCtrl.pinTimeline().size()
         << "\r\n";
      ss << "Faults (" << g_debugCtrl.faultLog().size() << "):\r\n";
      for (const auto &f : g_debugCtrl.faultLog())
        ss << "  " << f << "\r\n";
      if (g_debugCtrl.faultLog().empty())
        ss << "  (none)\r\n";
      ss << "\r\nRecent Execution Trace (" << g_debugCtrl.execTrace().size()
         << " entries):\r\n";
      const auto &tr = g_debugCtrl.execTrace();
      size_t start = tr.size() > 16 ? tr.size() - 16 : 0;
      for (size_t i = start; i < tr.size(); ++i) {
        char buf[160];
        std::snprintf(buf, sizeof(buf), "  [cyc=%llu] 0x%08X  %s\r\n",
                      static_cast<unsigned long long>(tr[i].cycles), tr[i].pc,
                      tr[i].disasm.c_str());
        ss << buf;
      }
      if (tr.empty())
        ss << "  (enable Debug Mode and run/step to record)\r\n";
      MessageBoxA(hwnd, ss.str().c_str(), "Execution Trace & Faults",
                  MB_OK | MB_ICONINFORMATION);
      break;
    }
    case ID_DBG_PROFILER: {
      uint32_t caps = g_engine ? g_engine->debugCapabilities() : 0;
      const char *timing =
          (caps & bopcore::DCAP_CYCLE_ACCURATE) ? "Exact" : "Est.";
      std::ostringstream ss;
      ss << "Timing Basis: " << timing << "\r\n";
      ss << "Unique PCs Covered: " << g_debugCtrl.coveredPcCount() << "\r\n";
      ss << "IRQs Tracked: " << g_debugCtrl.irqStats().size() << "\r\n\r\n";
      ss << "Top Hotspots (by cycles):\r\n";
      auto hs = g_debugCtrl.topHotspots(12);
      for (const auto &h : hs) {
        char buf[128];
        std::snprintf(buf, sizeof(buf),
                      "  0x%08X  hits=%-6llu  cycles=%-8llu (%s)\r\n", h.pc,
                      static_cast<unsigned long long>(h.hits),
                      static_cast<unsigned long long>(h.totalCycles),
                      h.isExact ? "Exact" : "Est.");
        ss << buf;
      }
      if (hs.empty())
        ss << "  (enable Debug Mode and run/step to profile)\r\n";
      MessageBoxA(hwnd, ss.str().c_str(), "Coverage & Profiler",
                  MB_OK | MB_ICONINFORMATION);
      break;
    }
    case ID_DBG_SNAPSHOTS: {
      static std::vector<bopcore::DebugSnapshot> s_snaps;
      if (g_engine) {
        uint32_t sramBase = 0x40000000u;
        uint32_t sramSize = 256u;
        for (const auto &reg : g_engine->memoryRegions()) {
          if (reg.name.find("SRAM") != std::string::npos ||
              reg.name.find("RAM") != std::string::npos) {
            sramBase = reg.base;
            sramSize = std::min<uint32_t>(reg.size, 4096u);
            break;
          }
        }
        std::string name = "Snap#" + std::to_string(s_snaps.size() + 1);
        s_snaps.push_back(g_debugCtrl.captureSnapshot(g_engine.get(), name,
                                                      sramBase, sramSize));
      }
      std::ostringstream ss;
      ss << "Captured " << s_snaps.size() << " snapshot(s).\r\n"
         << "Note: Live host I/O (mic, webcam, network) cannot be "
            "rewound.\r\n\r\n";
      if (s_snaps.size() >= 2) {
        ss << bopcore::DebugController::diffSnapshots(
            s_snaps[s_snaps.size() - 2], s_snaps.back());
      } else if (s_snaps.size() == 1) {
        ss << "Captured baseline " << s_snaps[0].name << " at PC=0x" << std::hex
           << s_snaps[0].pc << std::dec << " (cycles=" << s_snaps[0].cycles
           << "). Open again later to view diff.";
      }
      MessageBoxA(hwnd, ss.str().c_str(), "State Snapshots",
                  MB_OK | MB_ICONINFORMATION);
      break;
    }

    case ID_PERIPH_SRAM:
      g_memViewBase = 0x40000000;
      g_memScroll = 0;
      SetWindowTextA(g_hwndMemAddr, "0x40000000");
      InvalidateRect(g_hwndMemView, nullptr, FALSE);
      break;
    case ID_PERIPH_FLASH:
      g_memViewBase = 0x00000000;
      g_memScroll = 0;
      SetWindowTextA(g_hwndMemAddr, "0x00000000");
      InvalidateRect(g_hwndMemView, nullptr, FALSE);
      break;
    case ID_PERIPH_GPIO:
      g_memViewBase = 0xE0028000;
      g_memScroll = 0;
      SetWindowTextA(g_hwndMemAddr, "0xE0028000");
      InvalidateRect(g_hwndMemView, nullptr, FALSE);
      break;
    case ID_PERIPH_TIMER0:
      g_memViewBase = 0xE0004000;
      g_memScroll = 0;
      SetWindowTextA(g_hwndMemAddr, "0xE0004000");
      InvalidateRect(g_hwndMemView, nullptr, FALSE);
      break;
    case ID_PERIPH_BRIDGE_MMIO:
      g_memViewBase = 0xE0100000;
      g_memScroll = 0;
      SetWindowTextA(g_hwndMemAddr, "0xE0100000");
      InvalidateRect(g_hwndMemView, nullptr, FALSE);
      break;
    case ID_PERIPH_CIRCUIT:
      g_showCircuitPane = true;
      if (!g_hwndCircuitPane) {
        std::vector<bopcore::IMcuEngine *> extraPtrs;
        for (auto &ee : g_extraEngines)
          extraPtrs.push_back(ee.get());
        g_hwndCircuitPane = bopcore::createCircuitStudioChild(
            hwnd, g_hInst, &g_circuitSim, g_engine.get(), &g_bridge, &g_project,
            &g_ngspice, &g_matrix, extraPtrs);
      }
      syncViewMenuChecks();
      layoutChildren();
      break;
    case ID_PERIPH_SENSORS:
      g_showSensorsPane = true;
      if (!g_hwndSensorsPane) {
        g_hwndSensorsPane = bopcore::createSensorPanelChild(
            hwnd, g_hInst, &g_bridge, &g_circuitSim);
        bopcore::setSensorPanelFont(g_hwndSensorsPane, g_fontUi, g_fontMono);
      } else {
        bopcore::refreshSensorPanelFromCircuit(g_hwndSensorsPane);
      }
      syncViewMenuChecks();
      layoutChildren();
      break;
    case ID_PERIPH_DRIVERS:
      bopcore::showDriverHubDialog(hwnd, g_hInst);
      break;

    case ID_TX_TARGET_ASM:
    case ID_TX_ARM_ASM:
    case ID_TX_8051_ASM:
    case ID_TX_AVR_ASM:
    case ID_TX_Z80_ASM:
    case ID_TX_RISCV_ASM:
    case ID_TX_C:
    case ID_TX_INO:
    case ID_TX_PY:
    case ID_TX_RUST:
    case ID_TX_SPIN: {
      std::string src = getEditorText();
      bopcore::SourceLang fromL = editorLangToSourceLang(g_currentLang, src);
      bopcore::SourceLang toL = bopcore::SourceLang::Asm;
      bopcore::TargetArch arch =
          bopcore::LangHandler::archForMcuId(g_activeMcuId);
      EditorLang edLang = LANG_ASM;

      if (id == ID_TX_ARM_ASM)
        arch = bopcore::TargetArch::Arm;
      else if (id == ID_TX_8051_ASM)
        arch = bopcore::TargetArch::Mcs51;
      else if (id == ID_TX_AVR_ASM)
        arch = bopcore::TargetArch::Avr;
      else if (id == ID_TX_Z80_ASM)
        arch = bopcore::TargetArch::Z80;
      else if (id == ID_TX_RISCV_ASM)
        arch = bopcore::TargetArch::RiscV;
      else if (id == ID_TX_C) {
        toL = bopcore::SourceLang::C;
        edLang = LANG_C;
      } else if (id == ID_TX_INO) {
        toL = bopcore::SourceLang::ArduinoIno;
        edLang = LANG_C;
      } else if (id == ID_TX_PY) {
        toL = bopcore::SourceLang::Python;
        edLang = LANG_PYTHON;
      } else if (id == ID_TX_RUST) {
        toL = bopcore::SourceLang::Rust;
        edLang = LANG_RUST;
      } else if (id == ID_TX_SPIN) {
        toL = bopcore::SourceLang::Spin;
        edLang = LANG_ASM;
      }

      bopcore::TranspileResult tx =
          bopcore::LangHandler::transpile(src, fromL, toL, arch);
      setEditorText(tx.code);
      applyEditorLanguage(edLang);
      setOutputText(std::string("Translated ") +
                    bopcore::LangHandler::langName(fromL) + " -> " +
                    bopcore::LangHandler::langName(toL) + " (" +
                    bopcore::LangHandler::archName(arch) + ")\r\n");
      if (toL == bopcore::SourceLang::Asm)
        doAssemble();
      break;
    }

    case ID_TX_TOOLCHAINS: {
      auto list = bopcore::LangHandler::detectToolchains();
      setOutputText(bopcore::CompilerRunner::toolchainInventoryReport() +
                    "\r\n" + bopcore::LangHandler::formatToolchainReport(list));
      break;
    }

    case ID_TOOLS_LIBRARY: {
      bopcore::LibrarySelection sel =
          bopcore::showLibraryExplorerDialog(hwnd, g_hInst, g_activeMcuId);
      if (sel.accepted) {
        if (g_running) {
          KillTimer(hwnd, TIMER_RUN);
          g_running = false;
        }
        g_activeMcuId = sel.mcuId;
        g_project.mcuId = sel.mcuId;
        g_activeDatasheet =
            bopcore::McuPinDatabase::getDatasheet(g_activeMcuId);
        g_project.clockHz = g_activeDatasheet.nominalClockHz;
        g_project.vccMv = g_activeDatasheet.vrefMv;
        g_project.adcBits = g_activeDatasheet.adcResolutionBits;
        g_extraEngines.clear();
        g_extraDatasheets.clear();
        g_engine = bopcore::createEngineForMcu(g_activeMcuId);
        g_engine->attachBridge(&g_bridge);
        g_breakpoints.clear();
        g_debugCtrl.clearBreakpoints();
        syncDebugHookAttachment();
        if (g_hwndCircuitPane) {
          bopcore::syncCircuitStudioEngines(g_hwndCircuitPane, g_engine.get(),
                                            {});
        }
        if (g_hwndSensorsPane) {
          bopcore::refreshSensorPanelFromCircuit(g_hwndSensorsPane);
        }

        auto regs = g_engine->memoryRegions();
        if (!regs.empty()) {
          g_memViewBase = regs[0].base;
          g_memScroll = 0;
          char mbuf[32];
          std::snprintf(mbuf, sizeof(mbuf), "0x%08X", g_memViewBase);
          SetWindowTextA(g_hwndMemAddr, mbuf);
        }

        const bopcore::McuEntry *m = bopcore::McuCatalog::findById(sel.mcuId);
        std::string title = "main" + sel.templateExt + " [" +
                            (m ? m->name : sel.mcuId) + "] - BopCore";
        SetWindowTextA(hwnd, title.c_str());
        if (sel.loadTemplate) {
          std::string newFileName = "main" + sel.templateExt;
          g_currentFile = newFileName;
          if (auto *sf = g_project.activeSource()) {
            sf->name = newFileName;
            sf->path.clear();
            sf->lang = sel.langHint;
            sf->content = sel.templateCode;
            sf->sha256 = bopcore::PackManager::sha256Hex(sf->content);
            g_project.activeSourceName = newFileName;
          } else {
            bopcore::ProjectSourceFile nf;
            nf.name = newFileName;
            nf.lang = sel.langHint;
            nf.content = sel.templateCode;
            nf.sha256 = bopcore::PackManager::sha256Hex(nf.content);
            nf.embedded = true;
            g_project.activeSourceName = newFileName;
            g_project.sources.push_back(std::move(nf));
          }
          refreshFileCombo();
          setEditorText(sel.templateCode);
          EditorLang el = LANG_ASM;
          if (sel.langHint == "c" || sel.langHint == "ino")
            el = LANG_C;
          else if (sel.langHint == "py")
            el = LANG_PYTHON;
          else if (sel.langHint == "rs")
            el = LANG_RUST;
          applyEditorLanguage(el);
          doAssemble();
        } else {
          refreshAllDebugViews(false);
        }
      }
      break;
    }

    case ID_VIEW_SAVE:
      if (saveCurrentViewToStorage()) {
        appendOutput("[View] Current pane layout saved to storage.\r\n");
        MessageBoxA(hwnd,
                    "Current pane layout has been saved.\n\n"
                    "It will be restored automatically on launch and whenever "
                    "you select View -> Restore Saved View.",
                    "View Saved", MB_OK | MB_ICONINFORMATION);
      } else {
        MessageBoxA(hwnd, "Failed to save the current view layout to storage.",
                    "Save View Failed", MB_OK | MB_ICONERROR);
      }
      break;

    case ID_VIEW_RESTORE_SAVED:
      if (loadSavedViewFromStorage(true)) {
        appendOutput("[View] Saved pane layout restored.\r\n");
      } else {
        MessageBoxA(hwnd,
                    "No saved view was found in storage.\n\n"
                    "Arrange the panes as you like, then click\n"
                    "View -> Save Current View.",
                    "No Saved View", MB_OK | MB_ICONINFORMATION);
      }
      break;

    case ID_VIEW_TOGGLE_LEFT:
      g_showLeftPane = !g_showLeftPane;
      syncViewMenuChecks();
      layoutChildren();
      break;
    case ID_VIEW_TOGGLE_EDITOR:
      g_showEditorPane = !g_showEditorPane;
      syncViewMenuChecks();
      layoutChildren();
      break;
    case ID_VIEW_TOGGLE_MEMORY:
      g_showMemoryPane = !g_showMemoryPane;
      syncViewMenuChecks();
      layoutChildren();
      break;
    case ID_VIEW_TOGGLE_OUTPUT:
      g_showOutputPane = !g_showOutputPane;
      syncViewMenuChecks();
      layoutChildren();
      break;
    case ID_VIEW_TOGGLE_DISASM:
      g_showDisasmPane = !g_showDisasmPane;
      syncViewMenuChecks();
      layoutChildren();
      break;
    case ID_VIEW_TOGGLE_CIRCUIT:
      g_showCircuitPane = !g_showCircuitPane;
      if (g_showCircuitPane && !g_hwndCircuitPane) {
        std::vector<bopcore::IMcuEngine *> extraPtrs;
        for (auto &ee : g_extraEngines)
          extraPtrs.push_back(ee.get());
        g_hwndCircuitPane = bopcore::createCircuitStudioChild(
            hwnd, g_hInst, &g_circuitSim, g_engine.get(), &g_bridge, &g_project,
            &g_ngspice, &g_matrix, extraPtrs);
      }
      syncViewMenuChecks();
      layoutChildren();
      break;
    case ID_VIEW_TOGGLE_SENSORS:
      g_showSensorsPane = !g_showSensorsPane;
      if (g_showSensorsPane && !g_hwndSensorsPane) {
        g_hwndSensorsPane = bopcore::createSensorPanelChild(
            hwnd, g_hInst, &g_bridge, &g_circuitSim);
        bopcore::setSensorPanelFont(g_hwndSensorsPane, g_fontUi, g_fontMono);
      } else if (g_showSensorsPane) {
        bopcore::refreshSensorPanelFromCircuit(g_hwndSensorsPane);
      }
      syncViewMenuChecks();
      layoutChildren();
      break;
    case ID_VIEW_FONT_INC:
      applyFontSize(g_uiFontPt + 1, g_monoFontPt + 1);
      break;
    case ID_VIEW_FONT_DEC:
      applyFontSize(g_uiFontPt - 1, g_monoFontPt - 1);
      break;
    case ID_VIEW_FONT_RESET:
      applyFontSize(9, 10);
      break;
    case ID_VIEW_RESET:
      g_leftPaneW = 280;
      g_rightPaneW = 480;
      g_bottomPaneH = 200;
      g_centerSplit = 0.55;
      g_bottomSplit = 0.42;
      g_paneOrder[0] = PANE_REGS;
      g_paneOrder[1] = PANE_EDITOR;
      g_paneOrder[2] = PANE_DISASM;
      g_paneOrder[3] = PANE_MEMORY;
      g_paneOrder[4] = PANE_OUTPUT;
      g_showLeftPane = true;
      g_showEditorPane = true;
      g_showMemoryPane = true;
      g_showOutputPane = true;
      g_showDisasmPane = false;
      g_showCircuitPane = true;
      g_showSensorsPane = false;
      syncViewMenuChecks();
      layoutChildren();
      appendOutput("[View] Restored default pane layout.\r\n");
      break;

    case ID_HELP_USER_MANUAL:
      showUserManualDialog(hwnd);
      break;

    case ID_HELP_HOVER_MODE:
      setHoverHelpMode(hwnd, !g_hoverHelpMode);
      break;

    case ID_HELP_SHORTCUTS:
      MessageBoxA(hwnd,
                  "BopCore Keyboard Shortcuts\n"
                  "====================================\n\n"
                  "File & Project:\n"
                  "  Ctrl+N          : New file\n"
                  "  Ctrl+O          : Open file / project\n"
                  "  Ctrl+S          : Save active file\n"
                  "  Ctrl+Shift+P    : Project Manager, Datasheet & Matrix\n\n"
                  "Build & Debug:\n"
                  "  F7              : Build / Compile / Assemble\n"
                  "  F5              : Run firmware\n"
                  "  Esc             : Stop execution\n"
                  "  Ctrl+F5         : Reset CPU\n"
                  "  F11             : Step Into\n"
                  "  F10             : Step Over\n"
                  "  Ctrl+F11        : Step Out\n"
                  "  Ctrl+F10        : Run to Cursor\n"
                  "  F9              : Toggle Breakpoint\n\n"
                  "Studios & Tools:\n"
                  "  Ctrl+Shift+L    : MCU Library Explorer\n"
                  "  Ctrl+Shift+C    : Interactive Circuit & ngspice Studio\n"
                  "  Ctrl+Shift+S    : Virtual Sensors & Hardware Bridge\n"
                  "  Ctrl+Shift+D    : USB Driver Hub & COM Ports\n"
                  "  F1              : Open User Manual",
                  "Keyboard Shortcuts", MB_OK | MB_ICONINFORMATION);
      break;

    case ID_HELP_RELEASE_NOTES:
      MessageBoxA(hwnd,
                  "What's New in BopCore v5.3.1\n"
                  "====================================\n\n"
                  "- View menu: save, restore, or reset pane layout.\n"
                  "- Help menu: User Manual (F1), Keyboard Shortcuts,\n"
                  "  Toolchain check, License, and About.\n"
                  "- Unified Import menu grouped by file type:\n"
                  "  Project, Circuit, Code, Firmware, Config, Datasheet.\n"
                  "- Toolbar tooltips always show shortcuts; descriptions\n"
                  "  appear when 'What's this' is turned on.",
                  "What's New", MB_OK | MB_ICONINFORMATION);
      break;

    case ID_HELP_GITHUB:
      ShellExecuteA(hwnd, "open", "https://github.com/bopcello/BopCore",
                    nullptr, nullptr, SW_SHOWNORMAL);
      break;

    case ID_HELP_REPORT_ISSUE:
      ShellExecuteA(hwnd, "open", "https://github.com/bopcello/BopCore/issues",
                    nullptr, nullptr, SW_SHOWNORMAL);
      break;

    case ID_HELP_LICENSE:
      MessageBoxA(
          hwnd,
          "MIT License\n"
          "Copyright (c) bopcello\n\n"
          "Permission is hereby granted, free of charge, to any person\n"
          "obtaining a copy of this software and associated documentation\n"
          "files, to deal in the Software without restriction, including\n"
          "without limitation the rights to use, copy, modify, merge,\n"
          "publish, distribute, sublicense, and/or sell copies of the\n"
          "Software, subject to the copyright and permission notices.\n\n"
          "Third-party components (Scintilla, Lexilla, Dear ImGui,\n"
          "imgui-node-editor, pugixml, miniz, SQLite, TinyCC, SDCC,\n"
          "Arduino CLI, and ngspice) are governed by their respective\n"
          "open-source licenses.",
          "BopCore License", MB_OK | MB_ICONINFORMATION);
      break;

    case ID_HELP_ABOUT:
      MessageBoxA(
          hwnd,
          "BopCore v5.3.1\n"
          "by bopcello  |  MIT License\n\n"
          "Microcontroller emulator, compiler, and circuit simulator.\n\n"
          "Database:\n"
          "  - 124 built-in MCU families\n"
          "  - 2,282 STM32 variants\n"
          "  - 1,928 CMSIS-SVD devices\n"
          "  - 1,291 PlatformIO boards\n"
          "  - 29,104 components\n\n"
          "Bundled tools:\n"
          "  - TinyCC, SDCC, Arduino CLI, ngspice + XSPICE\n\n"
          "https://github.com/bopcello/BopCore",
          "About BopCore", MB_OK | MB_ICONINFORMATION);
      break;
    }
    return 0;
  }

  case WM_DESTROY:
    KillTimer(hwnd, TIMER_DOCKED);
    if (g_hwndCircuitPane) {
      bopcore::destroyCircuitStudioChild(g_hwndCircuitPane);
      g_hwndCircuitPane = nullptr;
    }
    if (g_hwndSensorsPane) {
      bopcore::destroySensorPanelChild(g_hwndSensorsPane);
      g_hwndSensorsPane = nullptr;
    }
    PostQuitMessage(0);
    return 0;
  }
  return DefWindowProcA(hwnd, msg, wParam, lParam);
}

// ============================================================================
// WinMain Entry Point
// ============================================================================
int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR lpCmdLine, int nCmdShow) {
  enableDpiAwareness();
  if (lpCmdLine && lpCmdLine[0]) {
    std::string cmd = lpCmdLine;
    std::istringstream iss(cmd);
    std::string tok;
    while (iss >> tok) {
      if (tok == "--circuit") {
        g_startupOpenCircuit = true;
      } else if (tok == "--run") {
        g_startupRun = true;
      } else if (g_startupFilePath.empty()) {
        if (tok.size() >= 2 && tok.front() == '"' && tok.back() == '"')
          tok = tok.substr(1, tok.size() - 2);
        g_startupFilePath = tok;
      }
    }
  }
  g_hInst = hInst;
  INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_BAR_CLASSES};
  InitCommonControlsEx(&icc);

  // Load embedded Scintilla editor + Lexilla syntax highlighter DLLs
  g_hScintilla = LoadLibraryA("Scintilla.dll");
  g_hLexilla = LoadLibraryA("Lexilla.dll");
  if (!g_hScintilla || !g_hLexilla) {
    MessageBoxA(nullptr,
                "Failed to load Scintilla.dll or Lexilla.dll.\n"
                "Keep both DLL files in the same folder as BopCore.exe.",
                "Missing Editor DLL", MB_OK | MB_ICONERROR);
    return 1;
  }
  g_createLexer = reinterpret_cast<Lexilla::CreateLexerFn>(
      GetProcAddress(g_hLexilla, LEXILLA_CREATELEXER));

  auto regClass = [&](const char *name, WNDPROC proc, HBRUSH bg = nullptr,
                      bool withIcon = false) {
    WNDCLASSA wc{};
    wc.lpfnWndProc = proc;
    wc.hInstance = hInst;
    wc.lpszClassName = name;
    wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    wc.hbrBackground = bg ? bg : reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    if (withIcon) {
      wc.hIcon = LoadIconA(hInst, MAKEINTRESOURCEA(1));
    }
    RegisterClassA(&wc);
  };

  regClass("KeilMainWnd", MainWndProc, CreateSolidBrush(RGB(238, 240, 244)),
           true);
  regClass("BopEditorTabs", EditorTabBarProc,
           CreateSolidBrush(RGB(236, 238, 242)));
  regClass("BopTracePane", TracePaneProc, CreateSolidBrush(RGB(242, 244, 248)));
  regClass("KeilDisasmView", DisasmViewProc);
  regClass("KeilMemView", MemViewProc);

  int initDpi = queryWindowDpi(nullptr);
  g_dpi = initDpi;
  RECT wa{};
  SystemParametersInfoA(SPI_GETWORKAREA, 0, &wa, 0);
  int winW = std::min(S(1280), static_cast<int>(wa.right - wa.left));
  int winH = std::min(S(780), static_cast<int>(wa.bottom - wa.top));

  g_hwndMain = CreateWindowExA(0, "KeilMainWnd", "BopCore",
                               WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                               wa.left + (wa.right - wa.left - winW) / 2,
                               wa.top + (wa.bottom - wa.top - winH) / 2, winW,
                               winH, nullptr, nullptr, hInst, nullptr);

  ShowWindow(g_hwndMain, nCmdShow);
  UpdateWindow(g_hwndMain);

  if (g_startupRun) {
    PostMessageA(g_hwndMain, WM_COMMAND, ID_BUILD_ASM, 0);
    PostMessageA(g_hwndMain, WM_COMMAND, ID_DBG_RUN, 0);
  }
  if (g_startupOpenCircuit) {
    PostMessageA(g_hwndMain, WM_COMMAND, ID_PERIPH_CIRCUIT, 0);
  }

  ACCEL accels[] = {
      {FVIRTKEY, VK_F7, ID_BUILD_ASM},
      {FVIRTKEY, VK_F5, ID_DBG_RUN},
      {FVIRTKEY | FCONTROL, VK_F5, ID_DBG_RESET},
      {FVIRTKEY, VK_ESCAPE, ID_DBG_STOP},
      {FVIRTKEY, VK_F11, ID_DBG_STEP_INTO},
      {FVIRTKEY, VK_F10, ID_DBG_STEP_OVER},
      {FVIRTKEY | FCONTROL, VK_F11, ID_DBG_STEP_OUT},
      {FVIRTKEY | FCONTROL, VK_F10, ID_DBG_RUN_CURSOR},
      {FVIRTKEY, VK_F9, ID_DBG_TOGGLE_BP},
      {FVIRTKEY | FCONTROL | FSHIFT, 'D', ID_DBG_MODE},
      {FVIRTKEY | FCONTROL, 'N', ID_FILE_NEW},
      {FVIRTKEY | FCONTROL, 'O', ID_FILE_OPEN},
      {FVIRTKEY | FCONTROL, 'S', ID_FILE_SAVE},
      {FVIRTKEY | FCONTROL | FSHIFT, 'L', ID_TOOLS_LIBRARY},
      {FVIRTKEY | FCONTROL | FSHIFT, 'P', ID_PROJ_MANAGER},
      {FVIRTKEY | FCONTROL | FSHIFT, 'C', ID_PERIPH_CIRCUIT},
      {FVIRTKEY | FCONTROL | FSHIFT, 'S', ID_PERIPH_SENSORS},
      {FVIRTKEY | FCONTROL | FSHIFT, 'U', ID_PERIPH_DRIVERS},
      {FVIRTKEY, VK_F1, ID_HELP_USER_MANUAL},
  };
  HACCEL hAccel =
      CreateAcceleratorTableA(accels, sizeof(accels) / sizeof(accels[0]));

  MSG msg;
  while (GetMessageA(&msg, nullptr, 0, 0)) {
    if (!TranslateAcceleratorA(g_hwndMain, hAccel, &msg)) {
      TranslateMessage(&msg);
      DispatchMessageA(&msg);
    }
  }
  DestroyAcceleratorTable(hAccel);
  return static_cast<int>(msg.wParam);
}
