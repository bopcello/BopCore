#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_set>
#include <vector>

#include "arm_asm.h"
#include "arm_cpu.h"
#include "samples.h"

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

  ID_LANG_ASM = 1450,
  ID_LANG_C,
  ID_LANG_MAKEFILE,
  ID_LANG_TEXT,

  ID_HELP_ABOUT = 1501,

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

enum EditorLang { LANG_ASM = 0, LANG_C = 1, LANG_MAKEFILE = 2, LANG_TEXT = 3 };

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

static ArmCpu g_cpu;
static AsmResult g_asm;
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
  } else if (lang == LANG_MAKEFILE) {
    sci(SCI_SETILEXER, 0, reinterpret_cast<LPARAM>(g_createLexer("makefile")));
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
  if (ext == "c" || ext == "h" || ext == "cpp" || ext == "hpp" || ext == "cc")
    return LANG_C;
  if (ext == "s" || ext == "asm" || ext == "inc" || ext == "a51")
    return LANG_ASM;
  if (ext == "mk" || ext == "ld" || ext == "sct" ||
      path.find("Makefile") != std::string::npos)
    return LANG_MAKEFILE;
  return LANG_ASM;
}

static void syncEditorMarkers() {
  if (!g_hwndEditor)
    return;
  sci(SCI_MARKERDELETEALL, MARK_BREAKPOINT, 0);
  sci(SCI_MARKERDELETEALL, MARK_PC_ARROW, 0);
  sci(SCI_MARKERDELETEALL, MARK_PC_LINE, 0);

  for (uint32_t addr : g_breakpoints) {
    auto it = g_asm.addrToLine.find(addr);
    if (it != g_asm.addrToLine.end()) {
      sci(SCI_MARKERADD, it->second - 1, MARK_BREAKPOINT);
    }
  }
  if (!g_cpu.state.halted) {
    auto it = g_asm.addrToLine.find(g_cpu.state.r[15]);
    if (it != g_asm.addrToLine.end()) {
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
  const char *stateStr =
      g_running
          ? "Running..."
          : (g_cpu.state.halted ? g_cpu.state.haltReason.c_str() : "Ready");
  SendMessageA(g_hwndStatus, SB_SETTEXTA, 0,
               reinterpret_cast<LPARAM>(stateStr));
  SendMessageA(g_hwndStatus, SB_SETTEXTA, 1,
               reinterpret_cast<LPARAM>("LPC2148 (ARM7TDMI-S)"));

  char buf[64];
  std::snprintf(buf, sizeof(buf), "PC: 0x%08X", g_cpu.state.r[15]);
  SendMessageA(g_hwndStatus, SB_SETTEXTA, 2, reinterpret_cast<LPARAM>(buf));

  std::snprintf(buf, sizeof(buf), "States: %llu",
                static_cast<unsigned long long>(g_cpu.state.cycles));
  SendMessageA(g_hwndStatus, SB_SETTEXTA, 3, reinterpret_cast<LPARAM>(buf));

  double sec = static_cast<double>(g_cpu.state.cycles) / 60000000.0;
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
  if (ensurePcVisible && !g_asm.codeAddrs.empty()) {
    uint32_t pc = g_cpu.state.r[15];
    auto it =
        std::lower_bound(g_asm.codeAddrs.begin(), g_asm.codeAddrs.end(), pc);
    if (it != g_asm.codeAddrs.end()) {
      int idx = static_cast<int>(it - g_asm.codeAddrs.begin());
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
static void doAssemble() {
  if (g_running) {
    KillTimer(g_hwndMain, TIMER_RUN);
    g_running = false;
  }
  std::string src = getEditorText();
  g_asm = ArmAssembler::assemble(src, g_cpu.mem);
  g_cpu.state.reset();
  g_cpu.state.r[15] = g_asm.entryPoint;
  g_cpu.state.prev_r[15] = g_asm.entryPoint;

  std::string out = "Build target 'LPC2148'\r\nassembling main.s...\r\n";
  int errs = 0, warns = 0;
  for (const auto &m : g_asm.messages) {
    char lineBuf[512];
    std::snprintf(lineBuf, sizeof(lineBuf), "main.s(%d): %s: %s\r\n", m.line,
                  m.isError ? "error" : "warning", m.text.c_str());
    out += lineBuf;
    if (m.isError)
      errs++;
    else
      warns++;
  }
  char summary[256];
  std::snprintf(summary, sizeof(summary),
                "\"LPC2148\" - %d Error(s), %d Warning(s). Code: %u bytes, "
                "Data: %u bytes, Entry: 0x%08X\r\n",
                errs, warns, g_asm.codeSize, g_asm.dataSize, g_asm.entryPoint);
  out += summary;
  setOutputText(out);

  g_disasmScroll = 0;
  refreshAllDebugViews(true);
}

static void doReset() {
  if (g_running) {
    KillTimer(g_hwndMain, TIMER_RUN);
    g_running = false;
  }
  g_cpu.reset();
  g_cpu.state.r[15] = g_asm.entryPoint;
  g_cpu.state.prev_r[15] = g_asm.entryPoint;
  appendOutput("CPU Reset (PC = 0x00000000, SP = 0x40008000).\r\n");
  refreshAllDebugViews(true);
}

static void doStepInto() {
  if (g_running || !g_asm.success)
    return;
  if (g_cpu.state.halted) {
    appendOutput("CPU is halted. Press Reset (Ctrl+F5) to restart.\r\n");
    return;
  }
  std::string prevUart = g_cpu.mem.uartOutput;
  g_cpu.step();
  if (g_cpu.mem.uartOutput.size() > prevUart.size()) {
    appendOutput("UART0: " + g_cpu.mem.uartOutput.substr(prevUart.size()) +
                 "\r\n");
  }
  if (g_cpu.state.halted) {
    appendOutput(g_cpu.state.haltReason + "\r\n");
  }
  refreshAllDebugViews(true);
}

static void doStepOver() {
  if (g_running || !g_asm.success || g_cpu.state.halted)
    return;
  uint32_t pc = g_cpu.state.r[15];
  uint32_t instr = g_cpu.mem.read32(pc);
  // If BL instruction, run until PC == pc + 4
  if ((instr & 0x0F000000u) == 0x0B000000u) {
    uint32_t retAddr = pc + 4;
    for (int i = 0; i < 200000 && !g_cpu.state.halted; ++i) {
      g_cpu.step();
      if (g_cpu.state.r[15] == retAddr ||
          g_breakpoints.count(g_cpu.state.r[15]))
        break;
    }
    refreshAllDebugViews(true);
  } else {
    doStepInto();
  }
}

static void doStepOut() {
  if (g_running || !g_asm.success || g_cpu.state.halted)
    return;
  uint32_t targetLr = g_cpu.state.r[14];
  for (int i = 0; i < 200000 && !g_cpu.state.halted; ++i) {
    g_cpu.step();
    if (g_cpu.state.r[15] == targetLr || g_breakpoints.count(g_cpu.state.r[15]))
      break;
  }
  refreshAllDebugViews(true);
}

static void doRunToCursor() {
  if (g_running || !g_asm.success || g_cpu.state.halted)
    return;
  int line = getEditorCurrentLine();
  auto it = g_asm.lineToAddr.find(line);
  if (it == g_asm.lineToAddr.end())
    return;
  uint32_t target = it->second;
  for (int i = 0; i < 500000 && !g_cpu.state.halted; ++i) {
    g_cpu.step();
    if (g_cpu.state.r[15] == target || g_breakpoints.count(g_cpu.state.r[15]))
      break;
  }
  refreshAllDebugViews(true);
}

static void doRun() {
  if (g_running || !g_asm.success)
    return;
  if (g_cpu.state.halted) {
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
  auto it = g_asm.lineToAddr.find(line);
  if (it != g_asm.lineToAddr.end()) {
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
    if (g_coreExpanded) {
      const char *regNames[16] = {
          "R0", "R1", "R2",  "R3",  "R4",  "R5",       "R6",       "R7",
          "R8", "R9", "R10", "R11", "R12", "R13 (SP)", "R14 (LR)", "R15 (PC)"};
      for (int i = 0; i < 16; ++i) {
        char vbuf[32];
        std::snprintf(vbuf, sizeof(vbuf), "0x%08X", g_cpu.state.r[i]);
        bool chg = (g_cpu.state.r[i] != g_cpu.state.prev_r[i]);
        drawRow(regNames[i], vbuf, chg, S(14));
      }
      char cbuf[32];
      std::snprintf(cbuf, sizeof(cbuf), "0x%08X", g_cpu.state.cpsr);
      bool cpsrChg = (g_cpu.state.cpsr != g_cpu.state.prev_cpsr);
      drawRow(g_cpsrExpanded ? "[-] CPSR" : "[+] CPSR", cbuf, cpsrChg, S(14));

      if (g_cpsrExpanded) {
        auto flagBit = [&](const char *fn, int bit) {
          uint32_t cur = (g_cpu.state.cpsr >> bit) & 1;
          uint32_t prv = (g_cpu.state.prev_cpsr >> bit) & 1;
          char fb[8];
          std::snprintf(fb, sizeof(fb), "%u", cur);
          drawRow(fn, fb, cur != prv, S(28));
        };
        flagBit("N", 31);
        flagBit("Z", 30);
        flagBit("C", 29);
        flagBit("V", 28);
        flagBit("Q", 27);
        flagBit("I", 7);
        flagBit("F", 6);
        flagBit("T", 5);

        char mb[32];
        uint32_t m = g_cpu.state.mode();
        const char *mname = (m == 0x10)   ? "0x10 (User)"
                            : (m == 0x13) ? "0x13 (SVC)"
                                          : "0x1F (Sys)";
        std::snprintf(mb, sizeof(mb), "%s", mname);
        drawRow("Mode", mb,
                (g_cpu.state.cpsr & 0x1F) != (g_cpu.state.prev_cpsr & 0x1F),
                28);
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
      if (row >= 0 && row < static_cast<int>(g_asm.codeAddrs.size())) {
        toggleBreakpointAtAddr(g_asm.codeAddrs[static_cast<size_t>(row)]);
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
    int total = static_cast<int>(g_asm.codeAddrs.size());

    for (int i = 0; i < visRows; ++i) {
      int idx = g_disasmScroll + i;
      if (idx >= total)
        break;
      uint32_t addr = g_asm.codeAddrs[static_cast<size_t>(idx)];
      uint32_t word = g_cpu.mem.read32(addr);
      int y = hdrH + i * rowH;

      bool isPc = (addr == g_cpu.state.r[15] && !g_cpu.state.halted);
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

      std::string dis = ArmCpu::disassemble(addr, word);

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
        uint8_t val = g_cpu.mem.read8(a);
        bool changed = false;
        if (a >= Lpc2148Memory::SRAM_BASE &&
            a < Lpc2148Memory::SRAM_BASE + Lpc2148Memory::SRAM_SIZE) {
          changed = (val != g_cpu.mem.prevSram[a - Lpc2148Memory::SRAM_BASE]);
        }
        char bb[4];
        std::snprintf(bb, sizeof(bb), "%02X", val);
        SetTextColor(memDC, changed ? RGB(200, 0, 0) : RGB(0, 0, 0));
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
  AppendMenuA(hFile, MF_STRING, ID_FILE_NEW, "&New\tCtrl+N");
  AppendMenuA(hFile, MF_STRING, ID_FILE_OPEN, "&Open...\tCtrl+O");
  AppendMenuA(hFile, MF_STRING, ID_FILE_SAVE, "&Save\tCtrl+S");
  AppendMenuA(hFile, MF_STRING, ID_FILE_SAVEAS, "Save &As...");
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
  AppendMenuA(hPer, MF_STRING, ID_PERIPH_SRAM,
              "Memory: On-Chip &SRAM (0x40000000)");
  AppendMenuA(hPer, MF_STRING, ID_PERIPH_FLASH,
              "Memory: &Flash Code (0x00000000)");
  AppendMenuA(hPer, MF_STRING, ID_PERIPH_GPIO, "Memory: &GPIO0/1 (0xE0028000)");
  AppendMenuA(hPer, MF_STRING, ID_PERIPH_TIMER0,
              "Memory: &Timer 0 (0xE0004000)");
  AppendMenuA(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hPer),
              "&Peripherals");

  HMENU hHelp = CreatePopupMenu();
  AppendMenuA(hHelp, MF_STRING, ID_HELP_ABOUT, "&About LPC2148 uVision...");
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
      S(868), S(5), S(118), S(140), hwnd,
      reinterpret_cast<HMENU>(ID_CTRL_LANG_COMBO), g_hInst, nullptr);
  SendMessageA(g_hwndLangCombo, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontUi),
               TRUE);
  SendMessageA(g_hwndLangCombo, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>("ARM ASM (.s)"));
  SendMessageA(g_hwndLangCombo, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>("C / C++ (.c)"));
  SendMessageA(g_hwndLangCombo, CB_ADDSTRING, 0,
               reinterpret_cast<LPARAM>("Linker / Make"));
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

    setEditorText(SAMPLES[0].code);
    doAssemble();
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

  case WM_TIMER:
    if (wParam == TIMER_RUN && g_running) {
      std::string prevUart = g_cpu.mem.uartOutput;
      for (int i = 0; i < 15000; ++i) {
        if (!g_cpu.step() || g_cpu.state.halted) {
          KillTimer(hwnd, TIMER_RUN);
          g_running = false;
          appendOutput(g_cpu.state.haltReason + "\r\n");
          break;
        }
        if (g_breakpoints.count(g_cpu.state.r[15])) {
          KillTimer(hwnd, TIMER_RUN);
          g_running = false;
          char bpBuf[64];
          std::snprintf(bpBuf, sizeof(bpBuf), "Breakpoint hit at 0x%08X\r\n",
                        g_cpu.state.r[15]);
          appendOutput(bpBuf);
          break;
        }
      }
      if (g_cpu.mem.uartOutput.size() > prevUart.size()) {
        appendOutput("UART0: " + g_cpu.mem.uartOutput.substr(prevUart.size()) +
                     "\r\n");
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
        auto it = g_asm.lineToAddr.find(line1);
        if (it != g_asm.lineToAddr.end()) {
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
      if (sel >= 0 && sel <= 3) {
        applyEditorLanguage(static_cast<EditorLang>(sel));
      }
      return 0;
    }

    if (id == ID_CTRL_SAMPLE_COMBO && notif == CBN_SELCHANGE) {
      int sel =
          static_cast<int>(SendMessageA(g_hwndSampleCombo, CB_GETCURSEL, 0, 0));
      if (sel >= 0 && sel < NUM_SAMPLES) {
        setEditorText(SAMPLES[sel].code);
        g_breakpoints.clear();
        doAssemble();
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
      SendMessageA(g_hwndSampleCombo, CB_SETCURSEL, idx, 0);
      setEditorText(SAMPLES[idx].code);
      g_breakpoints.clear();
      doAssemble();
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

    case ID_HELP_ABOUT:
      MessageBoxA(hwnd,
                  "LPC2148 uVision Single-Screen Simulator\n"
                  "ARM7TDMI-S (ARMv4T) Assembler, Emulator & Debugger\n\n"
                  "Shortcuts:\n"
                  "  F7       : Build / Assemble\n"
                  "  F5       : Run\n"
                  "  Esc      : Stop\n"
                  "  Ctrl+F5  : Reset CPU\n"
                  "  F11      : Step Into\n"
                  "  F10      : Step Over\n"
                  "  Ctrl+F11 : Step Out\n"
                  "  F9       : Toggle Breakpoint",
                  "About LPC2148 uVision", MB_OK | MB_ICONINFORMATION);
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
int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int nCmdShow) {
  enableDpiAwareness();
  g_hInst = hInst;
  INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_BAR_CLASSES};
  InitCommonControlsEx(&icc);

  // Load embedded Scintilla editor + Lexilla syntax highlighter DLLs
  g_hScintilla = LoadLibraryA("Scintilla.dll");
  g_hLexilla = LoadLibraryA("Lexilla.dll");
  if (!g_hScintilla || !g_hLexilla) {
    MessageBoxA(
        nullptr,
        "Failed to load Scintilla.dll or Lexilla.dll.\n"
        "Keep both DLL files in the same folder as LPC2148_uVision.exe.",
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

  g_hwndMain =
      CreateWindowExA(0, "KeilMainWnd", "main.s - LPC2148 uVision Simulator",
                      WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                      wa.left + (wa.right - wa.left - winW) / 2,
                      wa.top + (wa.bottom - wa.top - winH) / 2, winW, winH,
                      nullptr, nullptr, hInst, nullptr);

  ShowWindow(g_hwndMain, nCmdShow);
  UpdateWindow(g_hwndMain);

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
