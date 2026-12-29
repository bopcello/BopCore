#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <algorithm>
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
#include "core/industry_importer.h"
#include "core/lang_handler.h"
#include "core/mcu_engine.h"
#include "core/pack_manager.h"
#include "core/pin_database.h"
#include "core/pin_router.h"
#include "core/project_manager.h"
#include "engines/universal_engine.h"
#include "samples.h"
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
  ID_PROJ_MANAGER,

  ID_EDIT_UNDO = 1101,
  ID_EDIT_CUT,
  ID_EDIT_COPY,
  ID_EDIT_PASTE,
  ID_EDIT_SELECTALL,

  ID_BUILD_ASM = 1201,
  ID_SAMPLE_BASE = 1210, // +0..9

  ID_DBG_RUN = 1301,
  ID_DBG_STOP,
  ID_DBG_RESET,
  ID_DBG_STEP_INTO,
  ID_DBG_STEP_OVER,
  ID_DBG_STEP_OUT,
  ID_DBG_RUN_CURSOR,
  ID_DBG_TOGGLE_BP,
  ID_DBG_CLEAR_BP,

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

  ID_CTRL_EDITOR = 2001,
  ID_CTRL_OUTPUT,
  ID_CTRL_MEM_ADDR,
  ID_CTRL_MEM_GO,
  ID_CTRL_SAMPLE_COMBO,
  ID_CTRL_LANG_COMBO,
  ID_CTRL_STATUSBAR,
  ID_CTRL_TOOLBAR,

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

static std::string g_activeMcuId = "lpc2148";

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
static HWND g_hwndRegView = nullptr;
static HWND g_hwndDisasm = nullptr;
static HWND g_hwndOutput = nullptr;
static HWND g_hwndMemView = nullptr;
static HWND g_hwndMemAddr = nullptr;
static HWND g_hwndMemGo = nullptr;
static HWND g_hwndSampleCombo = nullptr;
static HWND g_hwndLangCombo = nullptr;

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
static int g_startupSampleIdx = -1;
static bool g_startupOpenCircuit = false;
static bool g_startupRun = false;
static std::unordered_map<uint32_t, int> g_addrToLineMap;
static std::unordered_map<int, uint32_t> g_lineToAddrMap;
static std::unordered_set<uint32_t> g_breakpoints;
static std::string g_currentFile;
static bool g_dirty = false;
static bool g_running = false;
static bool g_cpsrExpanded = true;
static bool g_coreExpanded = true;
static uint32_t g_memViewBase = 0x40000000;
static int g_disasmScroll = 0;
static int g_memScroll = 0;

// DPI scaling state (96 = 100%, 144 = 150%, 192 = 200%)
static int g_dpi = 96;
static inline int S(int px) { return MulDiv(px, g_dpi, 96); }

// Layout dimensions (logical 96-DPI base values)
static int g_leftPaneW = 248;
static int g_bottomPaneH = 200;
static double g_centerSplit = 0.50; // editor vs disassembly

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

  g_fontUi = CreateFontA(-MulDiv(9, g_dpi, 72), 0, 0, 0, FW_NORMAL, FALSE,
                         FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                         CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                         DEFAULT_PITCH | FF_SWISS, "Segoe UI");
  g_fontUiBold =
      CreateFontA(-MulDiv(9, g_dpi, 72), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                  DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                  CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Segoe UI");
  g_fontMono = CreateFontA(-MulDiv(10, g_dpi, 72), 0, 0, 0, FW_NORMAL, FALSE,
                           FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           FIXED_PITCH | FF_MODERN, "Consolas");
}

// ============================================================================
// Scintilla Helper & Syntax Highlighting Configuration
// ============================================================================
static inline LRESULT sci(UINT msg, WPARAM wp = 0, LPARAM lp = 0) {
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
    return bopcore::LangHandler::detectLanguage(code, g_currentFile);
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
  if (!g_hwndStatus || !g_engine)
    return;
  std::string haltStr = g_engine->haltReason();
  const char *stateStr =
      g_running ? "Running..."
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
  InvalidateRect(g_hwndRegView, nullptr, FALSE);
  InvalidateRect(g_hwndDisasm, nullptr, FALSE);
  InvalidateRect(g_hwndMemView, nullptr, FALSE);
  syncEditorMarkers();
  updateStatusBar();
}

// ============================================================================
// Assembler & Debugger Actions
// ============================================================================
static void doAssemble();

static void applyLoadedProject(bool preferCachedBinary = true) {
  g_activeMcuId = g_project.mcuId;
  g_activeDatasheet = bopcore::McuPinDatabase::getDatasheet(g_activeMcuId);
  g_engine = bopcore::createEngineForMcu(g_activeMcuId);
  g_engine->attachBridge(&g_bridge);
  g_breakpoints.clear();
  for (uint32_t bp : g_project.firmware.breakpoints)
    g_breakpoints.insert(bp);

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

  const bopcore::McuEntry *m = bopcore::McuCatalog::findById(g_activeMcuId);
  std::string title =
      g_project.name + " [" + (m ? m->name : g_activeMcuId) + "] - BopCore";
  SetWindowTextA(g_hwndMain, title.c_str());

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

static void loadSampleProject(int idx) {
  if (idx < 0 || idx >= NUM_SAMPLES)
    return;
  const auto &sp = SAMPLES[idx];
  g_project = bopcore::ProjectManager::createDefault(sp.mcuId, sp.name);
  g_extraEngines.clear();
  g_extraDatasheets.clear();
  g_circuitSim.clear();

  if (sp.circuitMode == 0) {
    // GPIO0 -> 220 Ohm -> Cyan LED -> GND
    int p0 = g_circuitSim.addComponent(bopcore::CompType::McuPin, "GPIO0", 80,
                                       120, 0, 0);
    int r1 = g_circuitSim.addComponent(bopcore::CompType::Resistor, "220 Ohm",
                                       230, 120, 220.0);
    int led = g_circuitSim.addComponent(bopcore::CompType::Led, "Cyan LED", 390,
                                        120, 0);
    int gnd = g_circuitSim.addComponent(bopcore::CompType::Ground, "GND", 520,
                                        180, 0);
    g_circuitSim.connectPins(p0, 0, r1, 0);
    g_circuitSim.connectPins(r1, 1, led, 0);
    g_circuitSim.connectPins(led, 1, gnd, 0);
  } else if (sp.circuitMode == 1) {
    // ESP32 Omnibridge: GPIO2 -> 220 -> LED -> GND, plus DAC (GPIO15) -> Buzzer
    // -> GND
    int p2 = g_circuitSim.addComponent(bopcore::CompType::McuPin, "GPIO2", 80,
                                       90, 0, 2);
    int r1 = g_circuitSim.addComponent(bopcore::CompType::Resistor, "220", 210,
                                       90, 220.0);
    int led = g_circuitSim.addComponent(bopcore::CompType::Led, "BridgeLED",
                                        340, 90, 0);
    int gnd = g_circuitSim.addComponent(bopcore::CompType::Ground, "GND", 460,
                                        140, 0);
    int dac = g_circuitSim.addComponent(bopcore::CompType::McuPin, "DAC15", 80,
                                        200, 0, 15);
    int buz = g_circuitSim.addComponent(bopcore::CompType::Buzzer, "Speaker",
                                        260, 200, 0);
    g_circuitSim.connectPins(p2, 0, r1, 0);
    g_circuitSim.connectPins(r1, 1, led, 0);
    g_circuitSim.connectPins(led, 1, gnd, 0);
    g_circuitSim.connectPins(dac, 0, buz, 0);
    g_circuitSim.connectPins(buz, 1, gnd, 0);
  } else if (sp.circuitMode == 2) {
    // 1,008-Component Mega-Circuit + Live Oscilloscope
    int p0 = g_circuitSim.addComponent(bopcore::CompType::McuPin, "GPIO0", 40,
                                       40, 0, 0);
    int gnd =
        g_circuitSim.addComponent(bopcore::CompType::Ground, "GND", 40, 220, 0);
    for (int i = 0; i < 251; ++i) {
      int rA = g_circuitSim.addComponent(bopcore::CompType::Resistor, "RA",
                                         130 + (i % 16) * 40,
                                         40 + (i / 16) * 35, 1000.0);
      int rB = g_circuitSim.addComponent(bopcore::CompType::Resistor, "RB",
                                         130 + (i % 16) * 40,
                                         60 + (i / 16) * 35, 1000.0);
      int rC = g_circuitSim.addComponent(bopcore::CompType::Resistor, "RC",
                                         130 + (i % 16) * 40,
                                         80 + (i / 16) * 35, 220.0);
      int led = g_circuitSim.addComponent(bopcore::CompType::Led, "D",
                                          130 + (i % 16) * 40,
                                          100 + (i / 16) * 35, 0.0);
      g_circuitSim.connectPins(p0, 0, rA, 0);
      g_circuitSim.connectPins(rA, 1, rB, 0);
      g_circuitSim.connectPins(rB, 1, rC, 0);
      g_circuitSim.connectPins(rC, 1, led, 0);
      g_circuitSim.connectPins(led, 1, gnd, 0);
    }
    int rTail = g_circuitSim.addComponent(bopcore::CompType::Resistor, "RTail",
                                          420, 40, 470.0);
    int cTail = g_circuitSim.addComponent(bopcore::CompType::Capacitor, "CTail",
                                          420, 120, 1e-6);
    g_circuitSim.connectPins(p0, 0, rTail, 0);
    g_circuitSim.connectPins(rTail, 1, cTail, 0);
    g_circuitSim.connectPins(cTail, 1, gnd, 0);
  } else if (sp.circuitMode == 3) {
    g_circuitSim.loadPreset(4);
    int pwmPin = g_circuitSim.addComponent(bopcore::CompType::McuPin,
                                           "PWM_GPIO0", 60, 260, 0, 0);
    int rBase = g_circuitSim.addComponent(bopcore::CompType::Resistor,
                                          "R_Base 1k", 160, 260, 1000.0);
    g_circuitSim.connectPins(pwmPin, 0, rBase, 0);
    for (const auto &c : g_circuitSim.components()) {
      if (c.type == bopcore::CompType::NpnTransistor) {
        g_circuitSim.connectPins(rBase, 1, c.id, 0);
        break;
      }
    }
  } else if (sp.circuitMode == 4) {
    // 4x4 Keyboard Matrix: Row pins GP0..GP3 and Col pins GP4..GP7
    int gnd = g_circuitSim.addComponent(bopcore::CompType::Ground, "GND", 480,
                                        160, 0);
    for (int r = 0; r < 4; ++r) {
      int rowPin = g_circuitSim.addComponent(bopcore::CompType::McuPin,
                                             "GP" + std::to_string(r), 60,
                                             60 + r * 65, 0, r);
      int res = g_circuitSim.addComponent(bopcore::CompType::Resistor,
                                          "R_Row" + std::to_string(r), 220,
                                          60 + r * 65, 1000.0);
      g_circuitSim.connectPins(rowPin, 0, res, 0);
      g_circuitSim.connectPins(res, 1, gnd, 0);
    }
    for (int c = 0; c < 4; ++c) {
      int colPin = g_circuitSim.addComponent(bopcore::CompType::McuPin,
                                             "GP" + std::to_string(4 + c), 340,
                                             60 + c * 65, 0, 4 + c);
      int res = g_circuitSim.addComponent(bopcore::CompType::Resistor,
                                          "R_Col" + std::to_string(c), 410,
                                          60 + c * 65, 10000.0);
      g_circuitSim.connectPins(colPin, 0, res, 0);
      g_circuitSim.connectPins(res, 1, gnd, 0);
    }
    g_project.hidMatrix =
        bopcore::KeyboardMatrix::createDefault4x4Preset(sp.mcuId);
    g_project.hidMatrix.enabled = true;
  } else if (sp.circuitMode == 5) {
    // I2C Pull-Up + Line Capacitance Lab (GPIO6/7 I2C + GPIO4 toggle)
    int vcc =
        g_circuitSim.addComponent(bopcore::CompType::Vcc33V, "3.3V", 60, 80, 0);
    int p4 = g_circuitSim.addComponent(bopcore::CompType::McuPin, "GPIO4", 60,
                                       160, 0, 4);
    int p6 = g_circuitSim.addComponent(bopcore::CompType::McuPin, "I2C_SDA_GP6",
                                       60, 230, 0, 6);
    int p7 = g_circuitSim.addComponent(bopcore::CompType::McuPin, "I2C_SCL_GP7",
                                       60, 300, 0, 7);
    int rpu = g_circuitSim.addComponent(bopcore::CompType::Resistor, "Rpu_4k7",
                                        200, 80, 4700.0);
    int cbus = g_circuitSim.addComponent(bopcore::CompType::Capacitor,
                                         "Cbus_50pF", 340, 80, 50e-12);
    int gnd =
        g_circuitSim.addComponent(bopcore::CompType::Ground, "GND", 460, 80, 0);
    g_circuitSim.connectPins(vcc, 0, rpu, 0);
    g_circuitSim.connectPins(rpu, 1, cbus, 0);
    g_circuitSim.connectPins(p4, 0, cbus, 0);
    g_circuitSim.connectPins(p6, 0, cbus, 0);
    g_circuitSim.connectPins(p7, 0, cbus, 0);
    g_circuitSim.connectPins(cbus, 1, gnd, 0);
  } else if (sp.circuitMode == 7) {
    // 8051 P0 (GPIO0) + P1 (GPIO8) LEDs
    int p0 = g_circuitSim.addComponent(bopcore::CompType::McuPin, "P0.0", 80,
                                       90, 0, 0);
    int r0 = g_circuitSim.addComponent(bopcore::CompType::Resistor, "220 Ohm",
                                       220, 90, 220.0);
    int led0 =
        g_circuitSim.addComponent(bopcore::CompType::Led, "P0 LED", 360, 90, 0);
    int p1 = g_circuitSim.addComponent(bopcore::CompType::McuPin, "P1.0", 80,
                                       190, 0, 8);
    int r1 = g_circuitSim.addComponent(bopcore::CompType::Resistor, "220 Ohm",
                                       220, 190, 220.0);
    int led1 = g_circuitSim.addComponent(bopcore::CompType::Led, "P1 LED", 360,
                                         190, 0);
    int gnd = g_circuitSim.addComponent(bopcore::CompType::Ground, "GND", 490,
                                        140, 0);
    g_circuitSim.connectPins(p0, 0, r0, 0);
    g_circuitSim.connectPins(r0, 1, led0, 0);
    g_circuitSim.connectPins(led0, 1, gnd, 0);
    g_circuitSim.connectPins(p1, 0, r1, 0);
    g_circuitSim.connectPins(r1, 1, led1, 0);
    g_circuitSim.connectPins(led1, 1, gnd, 0);
  } else if (sp.circuitMode == 8) {
    // 9th Sample: Multi-MCU Mixed-Signal Grid:
    // AC Sine -> Transformer -> Bridge Rectifier -> Bulk Cap -> 3 DC Rails
    // (5V, 3.3V, 1.8V)
    // + Decoupling Caps, MOSFET & Zener Level Shifters, and 3 Live MCUs!
    using CT = bopcore::CompType;
    int gnd = g_circuitSim.addComponent(CT::Ground, "GND", 420, 420, 0);
    int acSrc =
        g_circuitSim.addComponent(CT::FuncGen, "12V AC 60Hz", 40, 80, 60.0);
    g_circuitSim.componentsMut().back().param2 = -12.0; // Bipolar 12Vpk AC sine
    int xf = g_circuitSim.addComponent(CT::Transformer, "StepDown 2:1", 150, 80,
                                       0.75);
    int br = g_circuitSim.addComponent(CT::DiodeBridge, "1N4007 Bridge", 270,
                                       80, 0.7);
    int cBulk = g_circuitSim.addComponent(CT::Capacitor, "1000uF Bulk", 390, 80,
                                          1000e-6);

    g_circuitSim.connectPins(acSrc, 0, xf, 0);
    g_circuitSim.connectPins(xf, 1, gnd, 0);
    g_circuitSim.connectPins(xf, 2, br, 0);
    g_circuitSim.connectPins(xf, 3, br, 1);
    g_circuitSim.connectPins(br, 3, gnd, 0);
    g_circuitSim.connectPins(br, 2, cBulk, 0);
    g_circuitSim.connectPins(cBulk, 1, gnd, 0);

    // 3 Regulated DC Rails + 100nF Decoupling Capacitors
    int reg5 = g_circuitSim.addComponent(CT::LinearRegulator, "LM7805 5V", 510,
                                         40, 5.0);
    int cDec5 = g_circuitSim.addComponent(CT::Capacitor, "100nF Dec 5V", 630,
                                          40, 100e-9);
    g_circuitSim.attachDatabaseMetadata(reg5, "LM7805");
    g_circuitSim.connectPins(br, 2, reg5, 0);
    g_circuitSim.connectPins(reg5, 2, gnd, 0);
    g_circuitSim.connectPins(reg5, 1, cDec5, 0);
    g_circuitSim.connectPins(cDec5, 1, gnd, 0);

    int reg33 = g_circuitSim.addComponent(CT::LinearRegulator, "AMS1117 3.3V",
                                          510, 140, 3.3);
    int cDec33 = g_circuitSim.addComponent(CT::Capacitor, "100nF Dec 3.3V", 630,
                                           140, 100e-9);
    g_circuitSim.attachDatabaseMetadata(reg33, "AMS1117-3.3");
    g_circuitSim.connectPins(br, 2, reg33, 0);
    g_circuitSim.connectPins(reg33, 2, gnd, 0);
    g_circuitSim.connectPins(reg33, 1, cDec33, 0);
    g_circuitSim.connectPins(cDec33, 1, gnd, 0);

    int reg18 = g_circuitSim.addComponent(CT::LinearRegulator, "LDO 1.8V", 510,
                                          240, 1.8);
    int cDec18 = g_circuitSim.addComponent(CT::Capacitor, "100nF Dec 1.8V", 630,
                                           240, 100e-9);
    g_circuitSim.connectPins(br, 2, reg18, 0);
    g_circuitSim.connectPins(reg18, 2, gnd, 0);
    g_circuitSim.connectPins(reg18, 1, cDec18, 0);
    g_circuitSim.connectPins(cDec18, 1, gnd, 0);

    // 3 MCU Nodes (MCU#0 STM32F4 @ 3.3V, MCU#1 ATmega328P @ 5.0V, MCU#2
    // ESP32-C3 @ 1.8V)
    g_circuitSim.addMcuNode("stm32f407vg", "STM32F4 (3.3V)", 3.3, -190, 20);
    g_circuitSim.addMcuNode("atmega328p", "ATmega328P (5V)", 5.0, -190, 220);
    g_circuitSim.addMcuNode("esp32c3", "ESP32-C3 (1.8V)", 1.8, -190, 420);

    // MCU#0 (3.3V) Heartbeat LED
    int m0_p0 =
        g_circuitSim.addComponent(CT::McuPin, "STM_GP0", 60, 170, 0, 0, 0);
    g_circuitSim.componentsMut().back().mcuVdd = 3.3;
    int rLed =
        g_circuitSim.addComponent(CT::Resistor, "220 Ohm", 180, 170, 220.0);
    int led = g_circuitSim.addComponent(CT::Led, "3.3V Heartbeat", 300, 170, 0);
    g_circuitSim.connectPins(m0_p0, 0, rLed, 0);
    g_circuitSim.connectPins(rLed, 1, led, 0);
    g_circuitSim.connectPins(led, 1, gnd, 0);

    // 5V <-> 3.3V Bidirectional MOSFET Level Shifter (ATmega328P GPIO1 <->
    // STM32F4 GPIO2)
    int m1_p1 =
        g_circuitSim.addComponent(CT::McuPin, "AVR_GP1_5V", 60, 250, 0, 1, 1);
    g_circuitSim.componentsMut().back().mcuVdd = 5.0;
    int m0_p2 =
        g_circuitSim.addComponent(CT::McuPin, "STM_GP2_3V3", 330, 250, 0, 2, 0);
    g_circuitSim.componentsMut().back().mcuVdd = 3.3;
    int fetLs =
        g_circuitSim.addComponent(CT::NmosFet, "BSS138 LShift", 200, 250, 1.5);
    int rPu5 = g_circuitSim.addComponent(CT::Resistor, "Rpu 10k 5V", 120, 310,
                                         10000.0);
    int rPu3 = g_circuitSim.addComponent(CT::Resistor, "Rpu 10k 3V3", 280, 310,
                                         10000.0);
    g_circuitSim.connectPins(reg33, 1, fetLs, 0); // Gate to 3.3V rail
    g_circuitSim.connectPins(m0_p2, 0, fetLs, 2); // Source to 3.3V side
    g_circuitSim.connectPins(m1_p1, 0, fetLs, 1); // Drain to 5V side
    g_circuitSim.connectPins(reg5, 1, rPu5, 0);
    g_circuitSim.connectPins(rPu5, 1, m1_p1, 0);
    g_circuitSim.connectPins(reg33, 1, rPu3, 0);
    g_circuitSim.connectPins(rPu3, 1, m0_p2, 0);

    // 3.3V -> 1.8V Zener-Clamped Level Shifter (STM32F4 GPIO3 -> ESP32-C3
    // GPIO4)
    int m0_p3 =
        g_circuitSim.addComponent(CT::McuPin, "STM_GP3_3V3", 60, 360, 0, 3, 0);
    g_circuitSim.componentsMut().back().mcuVdd = 3.3;
    int rLim =
        g_circuitSim.addComponent(CT::Resistor, "1k Limit", 180, 360, 1000.0);
    int zClamp =
        g_circuitSim.addComponent(CT::ZenerDiode, "1.8V Clamp", 280, 390, 1.8);
    int m2_p4 =
        g_circuitSim.addComponent(CT::McuPin, "ESP_GP4_1V8", 350, 360, 0, 4, 2);
    g_circuitSim.componentsMut().back().mcuVdd = 1.8;
    g_circuitSim.connectPins(m0_p3, 0, rLim, 0);
    g_circuitSim.connectPins(rLim, 1, m2_p4, 0);
    g_circuitSim.connectPins(zClamp, 1, m2_p4, 0);
    g_circuitSim.connectPins(zClamp, 0, gnd, 0);

    // MCU#2 (1.8V) -> 2N2222 NPN Driver -> 5V Cooling Fan & Buzzer
    int m2_p5 =
        g_circuitSim.addComponent(CT::McuPin, "ESP_GP5_1V8", 440, 360, 0, 5, 2);
    g_circuitSim.componentsMut().back().mcuVdd = 1.8;
    int rBase =
        g_circuitSim.addComponent(CT::Resistor, "1k Base", 530, 360, 1000.0);
    int npn = g_circuitSim.addComponent(CT::NpnTransistor, "2N2222 Driver", 620,
                                        360, 0);
    g_circuitSim.attachDatabaseMetadata(npn, "2N2222");
    int fan = g_circuitSim.addComponent(CT::DcMotor, "5V Fan", 720, 320, 0);
    int buz = g_circuitSim.addComponent(CT::Buzzer, "Status Tone", 720, 400, 0);
    g_circuitSim.connectPins(m2_p5, 0, rBase, 0);
    g_circuitSim.connectPins(rBase, 1, npn, 0);
    g_circuitSim.connectPins(npn, 2, gnd, 0);
    g_circuitSim.connectPins(reg5, 1, fan, 0);
    g_circuitSim.connectPins(fan, 1, npn, 1);
    g_circuitSim.connectPins(reg5, 1, buz, 0);
    g_circuitSim.connectPins(buz, 1, npn, 1);

    // Instantiate & boot secondary MCUs (#1 ATmega328P, #2 ESP32-C3)
    for (const char *extraId : {"atmega328p", "esp32c3"}) {
      auto ee = bopcore::createEngineForMcu(extraId);
      if (ee) {
        ee->attachBridge(&g_bridge);
        ee->reset();
        g_extraDatasheets.push_back(
            bopcore::McuPinDatabase::getDatasheet(extraId));
        g_extraEngines.push_back(std::move(ee));
      }
    }
    if (g_extraEngines.size() >= 2) {
      // Seed active GPIO outputs for visual/electrical demonstration
      g_extraEngines[0]->writeGpioInputMask(0x2ULL, 0x2ULL);
      g_extraEngines[1]->writeGpioInputMask(0x20ULL, 0x20ULL);
    }
  } else {
    g_circuitSim.loadPreset(1);
    int p0 = g_circuitSim.addComponent(bopcore::CompType::McuPin, "GPIO0", 80,
                                       260, 0, 0);
    int r0 = g_circuitSim.addComponent(bopcore::CompType::Resistor, "220 Ohm",
                                       230, 260, 220.0);
    int led = g_circuitSim.addComponent(bopcore::CompType::Led, "Status LED",
                                        380, 260, 0);
    int gnd = g_circuitSim.addComponent(bopcore::CompType::Ground, "GND", 500,
                                        260, 0);
    g_circuitSim.connectPins(p0, 0, r0, 0);
    g_circuitSim.connectPins(r0, 1, led, 0);
    g_circuitSim.connectPins(led, 1, gnd, 0);
  }

  g_project.circuit.bopcktJson = g_circuitSim.toJson();
  if (auto *sf = g_project.activeSource())
    sf->content = sp.code;
  applyLoadedProject(false);
  applyEditorLanguage(static_cast<EditorLang>(sp.editorLang));
  setEditorText(sp.code);
  SendMessageA(g_hwndSampleCombo, CB_SETCURSEL, idx, 0);
  doAssemble();
}

static void doAssemble() {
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
  bopcore::SourceLang sl = editorLangToSourceLang(g_currentLang, src);
  std::string buildSrc = src;
  std::string compilerUsed = g_engine->engineName();
  std::string intelHex;
  std::vector<uint8_t> flatBin;

  std::string out = "Build target '" + g_engine->archSummary() + "' via " +
                    g_engine->engineName() + "\r\n";

  if (sl != bopcore::SourceLang::Asm) {
    if (sl == bopcore::SourceLang::C || sl == bopcore::SourceLang::ArduinoIno) {
      bopcore::CompileOutput co =
          bopcore::CompilerRunner::compileWithBundledToolchain(src, sl,
                                                               g_activeMcuId);
      if (co.usedExternalCompiler) {
        if (co.ok) {
          compilerUsed = co.compilerUsed;
          flatBin = co.flatBinary;
          char cbuf[256];
          std::snprintf(cbuf, sizeof(cbuf),
                        "[Compiler] %s -> OK (%zu bytes, %zu HEX records)\r\n",
                        co.compilerUsed.c_str(), co.flatBinary.size(),
                        co.hexRecords.size());
          out += cbuf;
        } else {
          out += "[Compiler] " + co.compilerUsed +
                 " diagnostics (falling back to BopCore Built-In Engine):\r\n";
          if (!co.stdoutLog.empty()) {
            out += co.stdoutLog;
            if (out.back() != '\n')
              out += "\r\n";
          }
        }
      }
    }
    bopcore::TranspileResult tx =
        bopcore::LangHandler::prepareForExecution(src, sl, g_activeMcuId);
    buildSrc = tx.code;
    out += std::string("Auto-translated ") +
           bopcore::LangHandler::langName(sl) + " -> " +
           bopcore::LangHandler::archName(tx.targetArch) + " ASM\r\n";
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
  g_engine->step();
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
      g_engine->step();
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
    g_engine->step();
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
    g_engine->step();
    if (g_engine->getPC() == target || g_breakpoints.count(g_engine->getPC()))
      break;
  }
  refreshAllDebugViews(true);
}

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
  g_running = true;
  updateStatusBar();
  SetTimer(g_hwndMain, TIMER_RUN, 15, nullptr);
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
  if (g_breakpoints.count(addr))
    g_breakpoints.erase(addr);
  else
    g_breakpoints.insert(addr);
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
// Registers Pane WindowProc
// ============================================================================
static LRESULT CALLBACK RegViewProc(HWND hwnd, UINT msg, WPARAM wParam,
                                    LPARAM lParam) {
  switch (msg) {
  case WM_LBUTTONDOWN: {
    int y = HIWORD(lParam);
    int hdrH = S(22), colH = S(20), rowH = S(18);
    if (y >= hdrH + colH && y < hdrH + colH + rowH) {
      g_coreExpanded = !g_coreExpanded;
      InvalidateRect(hwnd, nullptr, FALSE);
    } else {
      int row = (y - (hdrH + colH)) / rowH;
      if (g_coreExpanded && row == 17) {
        g_cpsrExpanded = !g_cpsrExpanded;
        InvalidateRect(hwnd, nullptr, FALSE);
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

    int hdrH = S(22), colH = S(20), rowH = S(18);
    int splitX = S(112);

    RECT hdr = {0, 0, rc.right, hdrH};
    drawKeilPaneHeader(memDC, hdr, "Registers");

    // Column header
    RECT colHdr = {0, hdrH, rc.right, hdrH + colH};
    HBRUSH chBr = CreateSolidBrush(RGB(242, 244, 248));
    FillRect(memDC, &colHdr, chBr);
    DeleteObject(chBr);
    HPEN gridPen = CreatePen(PS_SOLID, 1, RGB(225, 228, 234));
    HPEN oldPen = static_cast<HPEN>(SelectObject(memDC, gridPen));
    MoveToEx(memDC, 0, hdrH + colH - 1, nullptr);
    LineTo(memDC, rc.right, hdrH + colH - 1);
    MoveToEx(memDC, splitX, hdrH, nullptr);
    LineTo(memDC, splitX, rc.bottom);

    SetBkMode(memDC, TRANSPARENT);
    HFONT oldF = static_cast<HFONT>(SelectObject(memDC, g_fontUi));
    SetTextColor(memDC, RGB(60, 60, 60));
    RECT r1 = {S(6), hdrH, splitX - S(2), hdrH + colH};
    RECT r2 = {splitX + S(6), hdrH, rc.right - S(4), hdrH + colH};
    DrawTextA(memDC, "Register", -1, &r1, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    DrawTextA(memDC, "Value", -1, &r2, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    int y = hdrH + colH;

    auto drawRow = [&](const char *name, const char *val, bool changed,
                       int indent) {
      if (y > rc.bottom)
        return;
      if (changed) {
        RECT hl = {1, y, rc.right - 1, y + rowH};
        HBRUSH hb = CreateSolidBrush(RGB(232, 242, 255));
        FillRect(memDC, &hl, hb);
        DeleteObject(hb);
      }
      MoveToEx(memDC, 0, y + rowH - 1, nullptr);
      LineTo(memDC, rc.right, y + rowH - 1);

      RECT nr = {S(6) + indent, y, splitX - S(4), y + rowH};
      RECT vr = {splitX + S(6), y, rc.right - S(4), y + rowH};
      SelectObject(memDC, g_fontUi);
      SetTextColor(memDC, RGB(20, 20, 20));
      DrawTextA(memDC, name, -1, &nr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

      SelectObject(memDC, g_fontMono);
      SetTextColor(memDC, changed ? RGB(0, 0, 200) : RGB(0, 0, 0));
      DrawTextA(memDC, val, -1, &vr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
      y += rowH;
    };

    // Core node
    drawRow(g_coreExpanded ? "[-] Core" : "[+] Core", "", false, 0);
    if (g_coreExpanded && g_engine) {
      auto regs = g_engine->getRegisters();
      for (const auto &rv : regs) {
        char vbuf[32];
        if (rv.bitWidth <= 8)
          std::snprintf(vbuf, sizeof(vbuf), "0x%02X", rv.value & 0xFFu);
        else if (rv.bitWidth <= 16)
          std::snprintf(vbuf, sizeof(vbuf), "0x%04X", rv.value & 0xFFFFu);
        else
          std::snprintf(vbuf, sizeof(vbuf), "0x%08X", rv.value);
        drawRow(rv.name.c_str(), vbuf, rv.value != rv.prevValue, S(14));
      }

      auto flags = g_engine->getStatusFlags();
      if (!flags.empty()) {
        char cbuf[32];
        std::snprintf(cbuf, sizeof(cbuf), "0x%08X", flags[0].value);
        std::string hdrName =
            std::string(g_cpsrExpanded ? "[-] " : "[+] ") + flags[0].name;
        drawRow(hdrName.c_str(), cbuf, flags[0].value != flags[0].prevValue,
                S(14));
        if (g_cpsrExpanded) {
          for (size_t fi = 1; fi < flags.size(); ++fi) {
            char fb[16];
            std::snprintf(fb, sizeof(fb), "%u", flags[fi].value);
            drawRow(flags[fi].name.c_str(), fb,
                    flags[fi].value != flags[fi].prevValue, S(28));
          }
        }
      }
    }

    SelectObject(memDC, oldF);
    SelectObject(memDC, oldPen);
    DeleteObject(gridPen);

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
// Disassembly Pane WindowProc
// ============================================================================
static LRESULT CALLBACK DisasmViewProc(HWND hwnd, UINT msg, WPARAM wParam,
                                       LPARAM lParam) {
  switch (msg) {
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

      bool isPc = (addr == g_engine->getPC() && !g_engine->isHalted());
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

      SetTextColor(memDC, RGB(110, 110, 110));
      RECT ar = {gutW + S(4), y, gutW + S(96), y + rowH};
      char abuf[16];
      std::snprintf(abuf, sizeof(abuf), "0x%08X", addr);
      DrawTextA(memDC, abuf, -1, &ar, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

      SetTextColor(memDC, RGB(0, 90, 150));
      RECT wr = {gutW + S(98), y, gutW + S(178), y + rowH};
      char wbuf[16];
      std::snprintf(wbuf, sizeof(wbuf), "%08X", word);
      DrawTextA(memDC, wbuf, -1, &wr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

      SetTextColor(memDC, RGB(0, 0, 0));
      RECT dr = {gutW + S(180), y, rc.right - S(4), y + rowH};
      DrawTextA(memDC, dis.c_str(), -1, &dr,
                DT_LEFT | DT_VCENTER | DT_SINGLELINE);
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
    {ID_BUILD_ASM, "Build F7", 148, 66, nullptr},
    {ID_DBG_RESET, "RST", 224, 38, nullptr},
    {ID_DBG_RUN, "Run F5", 264, 58, nullptr},
    {ID_DBG_STOP, "Stop", 324, 44, nullptr},
    {ID_DBG_STEP_INTO, "Step F11", 372, 66, nullptr},
    {ID_DBG_STEP_OVER, "Over F10", 440, 66, nullptr},
    {ID_DBG_STEP_OUT, "Out", 508, 38, nullptr},
    {ID_DBG_TOGGLE_BP, "BP F9", 550, 50, nullptr},
};

static void layoutToolbar() {
  for (auto &b : g_tbBtns) {
    if (b.hwnd) {
      MoveWindow(b.hwnd, S(b.x), S(4), S(b.w), S(26), TRUE);
      SendMessageA(b.hwnd, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontUi),
                   TRUE);
    }
  }
  if (g_hwndSampleCombo) {
    MoveWindow(g_hwndSampleCombo, S(610), S(5), S(250), S(180), TRUE);
    SendMessageA(g_hwndSampleCombo, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_fontUi), TRUE);
  }
  if (g_hwndLangCombo) {
    MoveWindow(g_hwndLangCombo, S(868), S(5), S(118), S(140), TRUE);
    SendMessageA(g_hwndLangCombo, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_fontUi), TRUE);
  }
}

// ============================================================================
// Layout Management (Single-Screen 5-Pane Keil uVision Layout)
// ============================================================================
static void layoutChildren() {
  RECT rc;
  GetClientRect(g_hwndMain, &rc);

  layoutToolbar();

  const int tbH = S(34);
  const int hdrH = S(22);
  const int leftW = S(g_leftPaneW);
  const int botH = S(g_bottomPaneH);
  const int gap = S(3);

  SendMessageA(g_hwndStatus, WM_SIZE, 0, 0);
  RECT stRc;
  GetWindowRect(g_hwndStatus, &stRc);
  int stH = stRc.bottom - stRc.top;

  int availH = std::max(S(200), static_cast<int>(rc.bottom) - tbH - stH);
  int topH = std::max(S(120), availH - botH);
  int botY = tbH + topH;

  // Left: Registers
  MoveWindow(g_hwndRegView, 0, tbH, leftW, topH, TRUE);

  // Center: Source Editor (left) + Disassembly (right)
  int centerX = leftW + gap;
  int centerW = std::max(S(200), static_cast<int>(rc.right) - centerX);
  int edPaneW = static_cast<int>(centerW * g_centerSplit);
  int disX = centerX + edPaneW + gap;
  int disW = std::max(S(150), static_cast<int>(rc.right) - disX);

  // Source pane has hdrH header + full Scintilla editor (with built-in margins)
  MoveWindow(g_hwndEditor, centerX, tbH + hdrH, std::max(S(50), edPaneW),
             topH - hdrH, TRUE);
  MoveWindow(g_hwndDisasm, disX, tbH, disW, topH, TRUE);

  // Bottom: Build Output (left) + Memory 1 (right)
  int botLeftW = static_cast<int>(rc.right * 0.45);
  MoveWindow(g_hwndOutput, 0, botY + hdrH, botLeftW, botH - hdrH, TRUE);

  int memX = botLeftW + gap;
  int memW = std::max(S(150), static_cast<int>(rc.right) - memX);
  MoveWindow(g_hwndMemView, memX, botY, memW, botH, TRUE);
  MoveWindow(g_hwndMemAddr, memX + S(66), botY + hdrH + S(3), S(112), S(20),
             TRUE);
  MoveWindow(g_hwndMemGo, memX + S(182), botY + hdrH + S(2), S(40), S(22),
             TRUE);

  // Status bar parts
  int parts[6] = {std::max(S(160), static_cast<int>(rc.right) - S(560)),
                  std::max(S(280), static_cast<int>(rc.right) - S(405)),
                  std::max(S(380), static_cast<int>(rc.right) - S(290)),
                  std::max(S(460), static_cast<int>(rc.right) - S(190)),
                  std::max(S(540), static_cast<int>(rc.right) - S(90)),
                  -1};
  SendMessageA(g_hwndStatus, SB_SETPARTS, 6, reinterpret_cast<LPARAM>(parts));
  InvalidateRect(g_hwndMain, nullptr, TRUE);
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
  AppendMenuA(hFile, MF_STRING, ID_PROJ_NEW, "New &Project (.bopproj)...");
  AppendMenuA(hFile, MF_STRING, ID_PROJ_OPEN, "Open P&roject (.bopproj)...");
  AppendMenuA(hFile, MF_STRING, ID_PROJ_SAVE, "Save Pro&ject (.bopproj)...");
  AppendMenuA(hFile, MF_STRING, ID_PROJ_IMPORT,
              "&Import Industry Project / Circuit...");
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
              "&Project Manager, Datasheet && Matrix...\tCtrl+Shift+P");
  AppendMenuA(hProj, MF_STRING, ID_BUILD_ASM, "&Build / Assemble\tF7");
  HMENU hSamples = CreatePopupMenu();
  for (int i = 0; i < NUM_SAMPLES; ++i) {
    AppendMenuA(hSamples, MF_STRING, ID_SAMPLE_BASE + i, SAMPLES[i].name);
  }
  AppendMenuA(hProj, MF_POPUP, reinterpret_cast<UINT_PTR>(hSamples),
              "Load &Sample Program");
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
  AppendMenuA(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hDbg), "&Debug");

  HMENU hPer = CreatePopupMenu();
  AppendMenuA(hPer, MF_STRING, ID_PERIPH_CIRCUIT,
              "Interactive &Circuit && MNA Simulator...\tCtrl+Shift+C");
  AppendMenuA(hPer, MF_STRING, ID_PERIPH_SENSORS,
              "Virtual &Sensors && Host Hardware Bridge...\tCtrl+Shift+S");
  AppendMenuA(hPer, MF_STRING, ID_PERIPH_DRIVERS,
              "USB &Driver Hub && COM Ports...\tCtrl+Shift+D");
  AppendMenuA(hPer, MF_SEPARATOR, 0, nullptr);
  AppendMenuA(hPer, MF_STRING, ID_PERIPH_SRAM,
              "Memory: On-Chip &SRAM (0x40000000)");
  AppendMenuA(hPer, MF_STRING, ID_PERIPH_FLASH,
              "Memory: &Flash Code (0x00000000)");
  AppendMenuA(hPer, MF_STRING, ID_PERIPH_GPIO, "Memory: &GPIO0/1 (0xE0028000)");
  AppendMenuA(hPer, MF_STRING, ID_PERIPH_TIMER0,
              "Memory: &Timer 0 (0xE0004000)");
  AppendMenuA(hPer, MF_STRING, ID_PERIPH_BRIDGE_MMIO,
              "Memory: &BopBridge Sensors (0xE0100000)");
  AppendMenuA(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hPer),
              "&Peripherals");

  HMENU hTx = CreatePopupMenu();
  AppendMenuA(hTx, MF_STRING, ID_TX_TARGET_ASM,
              "Translate to Active MCU &Assembly");
  AppendMenuA(hTx, MF_SEPARATOR, 0, nullptr);
  AppendMenuA(hTx, MF_STRING, ID_TX_ARM_ASM, "Translate -> ARMv4T ASM (.s)");
  AppendMenuA(hTx, MF_STRING, ID_TX_8051_ASM,
              "Translate -> Intel 8051 ASM (.asm)");
  AppendMenuA(hTx, MF_STRING, ID_TX_AVR_ASM, "Translate -> AVR8 ASM (.asm)");
  AppendMenuA(hTx, MF_STRING, ID_TX_Z80_ASM,
              "Translate -> Zilog Z80 ASM (.asm)");
  AppendMenuA(hTx, MF_STRING, ID_TX_RISCV_ASM,
              "Translate -> RISC-V RV32 ASM (.s)");
  AppendMenuA(hTx, MF_SEPARATOR, 0, nullptr);
  AppendMenuA(hTx, MF_STRING, ID_TX_C, "Translate -> Embedded &C (.c)");
  AppendMenuA(hTx, MF_STRING, ID_TX_INO, "Translate -> &Arduino (.ino)");
  AppendMenuA(hTx, MF_STRING, ID_TX_PY, "Translate -> Micro&Python (.py)");
  AppendMenuA(hTx, MF_STRING, ID_TX_RUST, "Translate -> Embedded &Rust (.rs)");
  AppendMenuA(hTx, MF_STRING, ID_TX_SPIN,
              "Translate -> Propeller &Spin2 (.spin2)");
  AppendMenuA(hTx, MF_SEPARATOR, 0, nullptr);
  AppendMenuA(hTx, MF_STRING, ID_TX_TOOLCHAINS,
              "Probe Installed &Toolchains...");
  AppendMenuA(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hTx), "&Translate");

  HMENU hLib = CreatePopupMenu();
  AppendMenuA(hLib, MF_STRING, ID_TOOLS_LIBRARY,
              "&Browse MCU Library...\tCtrl+Shift+L");
  AppendMenuA(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hLib), "&Library");

  HMENU hHelp = CreatePopupMenu();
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

  g_hwndSampleCombo = CreateWindowA(
      "COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
      S(610), S(5), S(250), S(180), hwnd,
      reinterpret_cast<HMENU>(ID_CTRL_SAMPLE_COMBO), g_hInst, nullptr);
  SendMessageA(g_hwndSampleCombo, WM_SETFONT,
               reinterpret_cast<WPARAM>(g_fontUi), TRUE);
  for (int i = 0; i < NUM_SAMPLES; ++i) {
    SendMessageA(g_hwndSampleCombo, CB_ADDSTRING, 0,
                 reinterpret_cast<LPARAM>(SAMPLES[i].name));
  }
  SendMessageA(g_hwndSampleCombo, CB_SETCURSEL, 0, 0);

  g_hwndLangCombo = CreateWindowA(
      "COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
      S(868), S(5), S(132), S(200), hwnd,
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
}

// ============================================================================
// Main WindowProc
// ============================================================================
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

    g_hwndRegView = CreateWindowExA(WS_EX_CLIENTEDGE, "KeilRegView", "",
                                    WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hwnd,
                                    nullptr, g_hInst, nullptr);

    g_hwndEditor = CreateWindowExA(
        WS_EX_CLIENTEDGE, "Scintilla", "",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPCHILDREN, 0, 0, 0, 0, hwnd,
        reinterpret_cast<HMENU>(ID_CTRL_EDITOR), g_hInst, nullptr);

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
                                   WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hwnd,
                                   nullptr, g_hInst, nullptr);

    g_hwndOutput = CreateWindowExA(
        WS_EX_CLIENTEDGE, "EDIT", "",
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY |
            ES_AUTOVSCROLL,
        0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(ID_CTRL_OUTPUT), g_hInst,
        nullptr);
    SendMessageA(g_hwndOutput, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontMono),
                 TRUE);

    g_hwndMemView = CreateWindowExA(WS_EX_CLIENTEDGE, "KeilMemView", "",
                                    WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hwnd,
                                    nullptr, g_hInst, nullptr);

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

    g_project =
        bopcore::ProjectManager::createDefault(g_activeMcuId, "LPC2148_Demo");
    g_activeDatasheet = bopcore::McuPinDatabase::getDatasheet(g_activeMcuId);
    g_matrix.configure(g_project.hidMatrix, g_activeDatasheet);
    g_engine = bopcore::createEngineForMcu(g_activeMcuId);
    g_engine->attachBridge(&g_bridge);

    if (!g_startupFilePath.empty()) {
      bopcore::IndustryImportResult ir =
          bopcore::IndustryImporter::importAnyFile(g_startupFilePath);
      if (ir.ok) {
        g_project = std::move(ir.project);
        applyLoadedProject(true);
        return 0;
      }
    }

    loadSampleProject(0);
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

  case WM_SIZE:
    layoutChildren();
    return 0;

  case WM_PAINT: {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);

    const int tbH = S(34);
    const int hdrH = S(22);
    const int leftW = S(g_leftPaneW);
    const int botH = S(g_bottomPaneH);
    const int gap = S(3);

    // Toolbar background
    RECT tb = {0, 0, rc.right, tbH};
    HBRUSH tbBr = CreateSolidBrush(RGB(238, 240, 244));
    FillRect(hdc, &tb, tbBr);
    DeleteObject(tbBr);

    // Draw headers for Editor ("main.s") and Build Output ("Build Output")
    RECT stRc;
    GetWindowRect(g_hwndStatus, &stRc);
    int stH = stRc.bottom - stRc.top;
    int availH = std::max(S(200), static_cast<int>(rc.bottom) - tbH - stH);
    int topH = std::max(S(120), availH - botH);
    int botY = tbH + topH;
    int centerX = leftW + gap;
    int centerW = std::max(S(200), static_cast<int>(rc.right) - centerX);
    int edPaneW = static_cast<int>(centerW * g_centerSplit);
    int botLeftW = static_cast<int>(rc.right * 0.45);

    RECT edHdr = {centerX, tbH, centerX + edPaneW, tbH + hdrH};
    drawKeilPaneHeader(
        hdc, edHdr, g_currentFile.empty() ? "main.s" : g_currentFile.c_str());

    RECT outHdr = {0, botY, botLeftW, botY + hdrH};
    drawKeilPaneHeader(hdc, outHdr, "Build Output");

    EndPaint(hwnd, &ps);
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
    if (wParam == TIMER_RUN && g_running && g_engine) {
      g_bridge.tick(0.015);
      g_matrix.pollHostKeyboard();
      g_matrix.applyMatrixSignalsToMcu(g_engine.get());
      for (int i = 0; i < 15000; ++i) {
        if (!g_engine->step() || g_engine->isHalted()) {
          KillTimer(hwnd, TIMER_RUN);
          g_running = false;
          appendOutput(g_engine->haltReason() + "\r\n");
          break;
        }
        for (auto &ee : g_extraEngines) {
          if (ee && !ee->isHalted())
            ee->step();
        }
        if (g_breakpoints.count(g_engine->getPC())) {
          KillTimer(hwnd, TIMER_RUN);
          g_running = false;
          char bpBuf[64];
          std::snprintf(bpBuf, sizeof(bpBuf), "Breakpoint hit at 0x%08X\r\n",
                        g_engine->getPC());
          appendOutput(bpBuf);
          break;
        }
      }
      {
        std::vector<bopcore::IMcuEngine *> allEng = {g_engine.get()};
        std::vector<bopcore::McuDatasheet> allDs = {g_activeDatasheet};
        for (size_t ei = 0; ei < g_extraEngines.size(); ++ei) {
          allEng.push_back(g_extraEngines[ei].get());
          allDs.push_back(ei < g_extraDatasheets.size() ? g_extraDatasheets[ei]
                                                        : g_activeDatasheet);
        }
        bopcore::PinRouter::syncStepMulti(allEng, allDs, g_circuitSim,
                                          &g_ngspice, &g_bridge, 0.015,
                                          g_project.circuit.bindings);
      }
      std::string u = g_engine->takeUartOutput();
      if (!u.empty()) {
        appendOutput("UART: " + u + "\r\n");
      }
      refreshAllDebugViews(true);
    }
    return 0;

  case WM_NOTIFY: {
    NMHDR *nm = reinterpret_cast<NMHDR *>(lParam);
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

    if (id == ID_CTRL_SAMPLE_COMBO && notif == CBN_SELCHANGE) {
      int sel =
          static_cast<int>(SendMessageA(g_hwndSampleCombo, CB_GETCURSEL, 0, 0));
      if (sel >= 0 && sel < NUM_SAMPLES) {
        loadSampleProject(sel);
      }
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
    if (id >= ID_SAMPLE_BASE && id < ID_SAMPLE_BASE + NUM_SAMPLES) {
      int idx = id - ID_SAMPLE_BASE;
      loadSampleProject(idx);
      return 0;
    }

    switch (id) {
    case ID_FILE_NEW:
      g_currentFile.clear();
      setEditorText("");
      g_breakpoints.clear();
      doAssemble();
      break;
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
      g_project = bopcore::ProjectManager::createDefault(g_activeMcuId,
                                                         "New_BopCore_Project");
      applyLoadedProject(false);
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
    case ID_PROJ_IMPORT: {
      char path[MAX_PATH] = "";
      OPENFILENAMEA ofn{};
      ofn.lStructSize = sizeof(ofn);
      ofn.hwndOwner = hwnd;
      ofn.lpstrFilter =
          "All Electrical & MCU "
          "Files\0*.bopproj;*.uvproj;*.uvprojx;*.ioc;*.ini;*.circ;*.asc;*.net;*"
          ".cir;*.kicad_sch;*.sch;*.dig;*.sim1;*.fzz;*.json;*.hex;*.ihx;*.srec;"
          "*.elf;*.ino;*.c;*.py;*.rs;*.s;*.asm\0All Files (*.*)\0*.*\0";
      ofn.lpstrFile = path;
      ofn.nMaxFile = MAX_PATH;
      ofn.Flags = OFN_FILEMUSTEXIST;
      if (GetOpenFileNameA(&ofn)) {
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
      syncEditorMarkers();
      InvalidateRect(g_hwndDisasm, nullptr, FALSE);
      break;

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
    case ID_PERIPH_CIRCUIT: {
      std::vector<bopcore::IMcuEngine *> extraPtrs;
      for (auto &ee : g_extraEngines)
        extraPtrs.push_back(ee.get());
      bopcore::showCircuitStudioDialog(hwnd, g_hInst, &g_circuitSim,
                                       g_engine.get(), &g_bridge, &g_project,
                                       &g_ngspice, &g_matrix, extraPtrs);
      refreshAllDebugViews(false);
      break;
    }
    case ID_PERIPH_SENSORS:
      bopcore::showSensorBridgeDialog(hwnd, g_hInst, &g_bridge);
      refreshAllDebugViews(false);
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
        g_activeMcuId = sel.mcuId;
        g_project.mcuId = sel.mcuId;
        g_activeDatasheet =
            bopcore::McuPinDatabase::getDatasheet(g_activeMcuId);
        g_project.clockHz = g_activeDatasheet.nominalClockHz;
        g_project.vccMv = g_activeDatasheet.vrefMv;
        g_project.adcBits = g_activeDatasheet.adcResolutionBits;
        g_engine = bopcore::createEngineForMcu(g_activeMcuId);
        g_engine->attachBridge(&g_bridge);
        g_breakpoints.clear();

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

    case ID_HELP_ABOUT:
      MessageBoxA(
          hwnd,
          "BopCore v5.2.0 - Universal Microcontroller Emulator, Compiler & "
          "Circuit IDE\n"
          "by bopcello\n\n"
          "124+ MCUs across 8-bit, 16-bit, 32-bit ARM, Xtensa, RISC-V, "
          "and Automotive/Industrial families, with bundled TinyCC, SDCC, "
          "Arduino CLI, ngspice + XSPICE, .bopproj Project Manager, "
          "Any-to-Any Language Handler, Virtual Sensors, Hardware Bridge, "
          "and Tinkercad-style Circuit Studio.\n\n"
          "Shortcuts:\n"
          "  Ctrl+Shift+P : Project Manager, Datasheet & Matrix\n"
          "  Ctrl+Shift+L : MCU Library Explorer & Downloader\n"
          "  Ctrl+Shift+C : Interactive Circuit & MNA Simulator\n"
          "  Ctrl+Shift+S : Virtual Sensors & Hardware Bridge\n"
          "  Ctrl+Shift+D : USB Driver Hub & COM Ports\n"
          "  F7           : Build / Compile / Assemble\n"
          "  F5 / Esc     : Run / Stop\n"
          "  Ctrl+F5      : Reset CPU\n"
          "  F11 / F10    : Step Into / Step Over\n"
          "  F9           : Toggle Breakpoint",
          "About BopCore", MB_OK | MB_ICONINFORMATION);
      break;
    }
    return 0;
  }

  case WM_DESTROY:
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
      if (tok == "--sample" && (iss >> tok)) {
        g_startupSampleIdx = std::atoi(tok.c_str());
      } else if (tok == "--circuit") {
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
  regClass("KeilRegView", RegViewProc);
  regClass("KeilDisasmView", DisasmViewProc);
  regClass("KeilMemView", MemViewProc);

  int initDpi = queryWindowDpi(nullptr);
  g_dpi = initDpi;
  RECT wa{};
  SystemParametersInfoA(SPI_GETWORKAREA, 0, &wa, 0);
  int winW = std::min(S(1280), static_cast<int>(wa.right - wa.left));
  int winH = std::min(S(780), static_cast<int>(wa.bottom - wa.top));

  g_hwndMain = CreateWindowExA(0, "KeilMainWnd", "main.s [LPC2148] - BopCore",
                               WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                               wa.left + (wa.right - wa.left - winW) / 2,
                               wa.top + (wa.bottom - wa.top - winH) / 2, winW,
                               winH, nullptr, nullptr, hInst, nullptr);

  ShowWindow(g_hwndMain, nCmdShow);
  UpdateWindow(g_hwndMain);

  if (g_startupSampleIdx >= 0 && g_startupSampleIdx < NUM_SAMPLES) {
    loadSampleProject(g_startupSampleIdx);
    if (g_startupRun) {
      PostMessageA(g_hwndMain, WM_COMMAND, ID_BUILD_ASM, 0);
      PostMessageA(g_hwndMain, WM_COMMAND, ID_DBG_RUN, 0);
    }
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
      {FVIRTKEY | FCONTROL, 'N', ID_FILE_NEW},
      {FVIRTKEY | FCONTROL, 'O', ID_FILE_OPEN},
      {FVIRTKEY | FCONTROL, 'S', ID_FILE_SAVE},
      {FVIRTKEY | FCONTROL | FSHIFT, 'L', ID_TOOLS_LIBRARY},
      {FVIRTKEY | FCONTROL | FSHIFT, 'P', ID_PROJ_MANAGER},
      {FVIRTKEY | FCONTROL | FSHIFT, 'C', ID_PERIPH_CIRCUIT},
      {FVIRTKEY | FCONTROL | FSHIFT, 'S', ID_PERIPH_SENSORS},
      {FVIRTKEY | FCONTROL | FSHIFT, 'D', ID_PERIPH_DRIVERS},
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
