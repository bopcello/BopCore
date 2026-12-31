#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <commctrl.h>
#include <commdlg.h>

#include "../circuit/circuit_importer.h"
#include "../core/industry_importer.h"
#include "../core/pin_router.h"
#include "project_panel.h"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace bopcore {

namespace {

enum {
  IDC_PM_SUMMARY = 7001,
  IDC_PM_PIN_LIST,
  IDC_PM_URL_EDIT,
  IDC_PM_DL_URL_BTN,
  IDC_PM_IMPORT_DS_BTN,
  IDC_PM_IMPORT_IND_BTN,
  IDC_PM_SAVE_BOPPROJ_BTN,
  IDC_PM_EXPORT_SPICE_BTN,
  IDC_PM_MATRIX_ENABLE,
  IDC_PM_INPUT_MODE,
  IDC_PM_MIDI_DEV,
  IDC_PM_MAT_ROWS,
  IDC_PM_MAT_COLS,
  IDC_PM_MAT_DIODE,
  IDC_PM_APPLY_MAT_BTN,
  IDC_PM_KEY_LIST,
  IDC_PM_CAPTURE_KEY_BTN,
  IDC_PM_ADD_KEY_BTN,
  IDC_PM_REMOVE_KEY_BTN,
  IDC_PM_CLEAR_KEY_BTN,
  IDC_PM_CLOSE_BTN,
  IDC_PM_STATUS,
  IDT_PM_POLL = 7201
};

struct PmState {
  BopProject *project = nullptr;
  CircuitSimulator *sim = nullptr;
  KeyboardMatrix *matrix = nullptr;
  IMcuEngine *engine = nullptr;
  McuDatasheet ds;
  ProjectDialogResult res;

  HWND hwnd = nullptr;
  HWND hSummary = nullptr;
  HWND hPinList = nullptr;
  HWND hUrlEdit = nullptr;
  HWND hMatCheck = nullptr;
  HWND hModeCombo = nullptr;
  HWND hMidiCombo = nullptr;
  HWND hRowsEdit = nullptr;
  HWND hColsEdit = nullptr;
  HWND hDiodeCombo = nullptr;
  HWND hKeyList = nullptr;
  HWND hCaptureBtn = nullptr;
  HWND hStatus = nullptr;
  HFONT hFont = nullptr;
  HFONT hFontMono = nullptr;
  bool done = false;
  bool capturing = false;
  int captureTargetIdx = -1;
};

int modeToComboIdx(const std::string &mode) {
  if (mode == "custom_matrix")
    return 1;
  if (mode == "preset_sat75")
    return 2;
  if (mode == "preset_broccoli")
    return 3;
  if (mode == "preset_skyway96")
    return 4;
  return 0; // direct
}

void populateKeyList(PmState *st) {
  if (!st || !st->project)
    return;
  const auto &hm = st->project->hidMatrix;
  ListView_DeleteAllItems(st->hKeyList);
  for (size_t i = 0; i < hm.keys.size(); ++i) {
    const auto &k = hm.keys[i];
    LVITEMA it{};
    it.mask = LVIF_TEXT;
    it.iItem = static_cast<int>(i);
    it.pszText = const_cast<char *>(k.label.c_str());
    ListView_InsertItem(st->hKeyList, &it);

    std::string target;
    if (hm.mode == "direct") {
      target = k.directPin.empty() ? "-" : k.directPin;
    } else {
      target = "R" + std::to_string(k.row) + "C" + std::to_string(k.col);
    }
    ListView_SetItemText(st->hKeyList, static_cast<int>(i), 1,
                         const_cast<char *>(target.c_str()));

    std::string keyName = KeyboardMatrix::vkToName(k.hostVk);
    if (k.midiNote >= 0) {
      if (keyName == "-")
        keyName = "MIDI " + KeyboardMatrix::midiNoteToName(k.midiNote);
      else
        keyName += " / " + KeyboardMatrix::midiNoteToName(k.midiNote);
    }
    ListView_SetItemText(st->hKeyList, static_cast<int>(i), 2,
                         const_cast<char *>(keyName.c_str()));

    bool down = st->matrix && st->matrix->isMappingPressed(i);
    ListView_SetItemText(st->hKeyList, static_cast<int>(i), 3,
                         const_cast<char *>(down ? "ON" : "."));
  }
}

void refreshPmView(PmState *st) {
  if (!st || !st->project)
    return;
  st->ds = McuPinDatabase::getDatasheet(st->project->mcuId);
  const auto *src = st->project->activeSource();
  bool cacheValid = ProjectManager::isFirmwareCacheValid(*st->project);

  std::ostringstream ss;
  ss << "Project: " << st->project->name
     << (st->project->filePath.empty() ? "  (Unsaved)"
                                       : ("  [" + st->project->filePath + "]"))
     << "\r\n"
     << "MCU: " << st->ds.name << " (" << st->ds.vendor << ", "
     << st->ds.packageName << ")  |  "
     << "Clock: " << (st->ds.nominalClockHz / 1000000.0) << " MHz  |  "
     << "ADC: " << st->ds.adcResolutionBits << "-bit @ "
     << (st->ds.adcMaxSampleRateHz / 1000u) << " kSPS\r\n"
     << "Source: " << (src ? src->name : "-") << " (" << (src ? src->lang : "-")
     << ")  |  "
     << "Cache: " << (cacheValid ? "Valid" : "Needs build") << "\r\n"
     << "Datasheet: " << st->ds.sourceAttribution << "  |  "
     << "Circuit: " << st->project->circuit.format << " ("
     << st->sim->components().size() << " parts)";
  SetWindowTextA(st->hSummary, ss.str().c_str());

  ListView_DeleteAllItems(st->hPinList);
  for (size_t i = 0; i < st->ds.pins.size(); ++i) {
    const auto &p = st->ds.pins[i];
    LVITEMA it{};
    it.mask = LVIF_TEXT;
    it.iItem = static_cast<int>(i);
    char physBuf[16];
    std::snprintf(physBuf, sizeof(physBuf), "%d", p.physicalPin);
    it.pszText = physBuf;
    ListView_InsertItem(st->hPinList, &it);

    ListView_SetItemText(st->hPinList, static_cast<int>(i), 1,
                         const_cast<char *>(p.name.c_str()));
    ListView_SetItemText(st->hPinList, static_cast<int>(i), 2,
                         const_cast<char *>(p.aliases.c_str()));
    std::string caps = p.capSummary();
    ListView_SetItemText(st->hPinList, static_cast<int>(i), 3,
                         const_cast<char *>(caps.c_str()));
    std::string adcStr =
        (p.adcChannel >= 0)
            ? (std::to_string(p.adcBits) + "b / " +
               std::to_string(p.adcMaxSampleRateHz / 1000u) + "kSPS")
            : "-";
    ListView_SetItemText(st->hPinList, static_cast<int>(i), 4,
                         const_cast<char *>(adcStr.c_str()));
    ListView_SetItemText(st->hPinList, static_cast<int>(i), 5,
                         const_cast<char *>(p.is5VTolerant ? "5V" : "3.3V"));
  }

  auto urls = McuPinDatabase::suggestOpenSourceUrls(st->project->mcuId);
  if (!urls.empty()) {
    SetWindowTextA(st->hUrlEdit, urls[0].url.c_str());
  }

  const auto &hm = st->project->hidMatrix;
  SendMessageA(st->hMatCheck, BM_SETCHECK,
               hm.enabled ? BST_CHECKED : BST_UNCHECKED, 0);
  SendMessageA(st->hModeCombo, CB_SETCURSEL, modeToComboIdx(hm.mode), 0);

  char buf[16];
  std::snprintf(buf, sizeof(buf), "%d", hm.rows);
  SetWindowTextA(st->hRowsEdit, buf);
  std::snprintf(buf, sizeof(buf), "%d", hm.cols);
  SetWindowTextA(st->hColsEdit, buf);
  int diodeSel =
      (hm.diodeDir == "ROW2COL") ? 1 : (hm.diodeDir == "NONE" ? 2 : 0);
  SendMessageA(st->hDiodeCombo, CB_SETCURSEL, diodeSel, 0);

  populateKeyList(st);
}

LRESULT CALLBACK PmDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  auto *st =
      reinterpret_cast<PmState *>(GetWindowLongPtrA(hwnd, GWLP_USERDATA));
  switch (msg) {
  case WM_CREATE: {
    auto *cs = reinterpret_cast<CREATESTRUCTA *>(lParam);
    st = reinterpret_cast<PmState *>(cs->lpCreateParams);
    st->hwnd = hwnd;
    SetWindowLongPtrA(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
    st->hFont =
        CreateFontA(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                    DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                    CLEARTYPE_QUALITY, DEFAULT_PITCH, "Segoe UI");
    st->hFontMono =
        CreateFontA(-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                    DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                    CLEARTYPE_QUALITY, FIXED_PITCH, "Consolas");
    auto setF = [&](HWND h, bool mono = false) {
      SendMessageA(h, WM_SETFONT,
                   reinterpret_cast<WPARAM>(mono ? st->hFontMono : st->hFont),
                   TRUE);
    };

    st->hSummary = CreateWindowExA(
        WS_EX_CLIENTEDGE, "EDIT", "",
        WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY, 12, 10, 960, 74,
        hwnd, reinterpret_cast<HMENU>(IDC_PM_SUMMARY), nullptr, nullptr);
    setF(st->hSummary, true);

    HWND bImpInd = CreateWindowA(
        "BUTTON", "Import...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 12, 92,
        110, 26, hwnd, reinterpret_cast<HMENU>(IDC_PM_IMPORT_IND_BTN), nullptr,
        nullptr);
    setF(bImpInd);
    HWND bSav = CreateWindowA(
        "BUTTON", "Save...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 128, 92,
        100, 26, hwnd, reinterpret_cast<HMENU>(IDC_PM_SAVE_BOPPROJ_BTN),
        nullptr, nullptr);
    setF(bSav);
    HWND bExp = CreateWindowA(
        "BUTTON", "Export...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 234, 92,
        105, 26, hwnd, reinterpret_cast<HMENU>(IDC_PM_EXPORT_SPICE_BTN),
        nullptr, nullptr);
    setF(bExp);
    HWND bImpDs = CreateWindowA(
        "BUTTON", "Import Datasheet...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        345, 92, 150, 26, hwnd, reinterpret_cast<HMENU>(IDC_PM_IMPORT_DS_BTN),
        nullptr, nullptr);
    setF(bImpDs);
    HWND bCls = CreateWindowA(
        "BUTTON", "Close", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, 896, 92,
        76, 26, hwnd, reinterpret_cast<HMENU>(IDC_PM_CLOSE_BTN), nullptr,
        nullptr);
    setF(bCls);

    // Datasheet URL bar
    HWND lblUrl =
        CreateWindowA("STATIC", "Datasheet URL:", WS_CHILD | WS_VISIBLE, 12,
                      128, 120, 20, hwnd, nullptr, nullptr, nullptr);
    setF(lblUrl);
    st->hUrlEdit = CreateWindowExA(
        WS_EX_CLIENTEDGE, "EDIT", "", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
        138, 125, 712, 23, hwnd, reinterpret_cast<HMENU>(IDC_PM_URL_EDIT),
        nullptr, nullptr);
    setF(st->hUrlEdit, true);
    HWND bDl = CreateWindowA(
        "BUTTON", "Download", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 856, 124,
        116, 25, hwnd, reinterpret_cast<HMENU>(IDC_PM_DL_URL_BTN), nullptr,
        nullptr);
    setF(bDl);

    // Pinout & Datasheet ListView (left 596px)
    st->hPinList = CreateWindowExA(
        WS_EX_CLIENTEDGE, WC_LISTVIEWA, "",
        WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL, 12, 158, 596, 336,
        hwnd, reinterpret_cast<HMENU>(IDC_PM_PIN_LIST), nullptr, nullptr);
    ListView_SetExtendedListViewStyle(st->hPinList,
                                      LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    setF(st->hPinList);
    const char *cols[] = {"Pin",          "Name",     "Aliases",
                          "Capabilities", "ADC Spec", "Tol"};
    int widths[] = {40, 72, 118, 208, 108, 44};
    for (int i = 0; i < 6; ++i) {
      LVCOLUMNA c{};
      c.mask = LVCF_TEXT | LVCF_WIDTH;
      c.pszText = const_cast<char *>(cols[i]);
      c.cx = widths[i];
      ListView_InsertColumn(st->hPinList, i, &c);
    }

    // Right pane: Direct Host Key / MIDI / Custom Matrix Controller
    int rx = 620;
    int rw = 352;
    st->hMatCheck = CreateWindowA(
        "BUTTON", "Enable Host Key / MIDI Input to MCU",
        WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, rx, 158, rw, 22, hwnd,
        reinterpret_cast<HMENU>(IDC_PM_MATRIX_ENABLE), nullptr, nullptr);
    setF(st->hMatCheck);

    HWND lblMode =
        CreateWindowA("STATIC", "Mode / PCB Preset:", WS_CHILD | WS_VISIBLE, rx,
                      184, 124, 20, hwnd, nullptr, nullptr, nullptr);
    setF(lblMode);
    st->hModeCombo = CreateWindowA(
        "COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, rx + 124, 180,
        rw - 124, 200, hwnd, reinterpret_cast<HMENU>(IDC_PM_INPUT_MODE),
        nullptr, nullptr);
    setF(st->hModeCombo);
    SendMessageA(st->hModeCombo, CB_ADDSTRING, 0,
                 reinterpret_cast<LPARAM>("Direct Host Input (1:1 GPIO)"));
    SendMessageA(st->hModeCombo, CB_ADDSTRING, 0,
                 reinterpret_cast<LPARAM>("Custom Assigned Matrix"));
    SendMessageA(
        st->hModeCombo, CB_ADDSTRING, 0,
        reinterpret_cast<LPARAM>("Satisfaction75 Rev2 (5x15 COL2ROW)"));
    SendMessageA(st->hModeCombo, CB_ADDSTRING, 0,
                 reinterpret_cast<LPARAM>("Broccoli Board (9x10 COL2ROW)"));
    SendMessageA(st->hModeCombo, CB_ADDSTRING, 0,
                 reinterpret_cast<LPARAM>("SKYWAY-96 (6x19 COL2ROW)"));

    HWND lblMidi =
        CreateWindowA("STATIC", "MIDI Input:", WS_CHILD | WS_VISIBLE, rx, 212,
                      82, 20, hwnd, nullptr, nullptr, nullptr);
    setF(lblMidi);
    st->hMidiCombo = CreateWindowA(
        "COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, rx + 82, 208,
        rw - 82, 180, hwnd, reinterpret_cast<HMENU>(IDC_PM_MIDI_DEV), nullptr,
        nullptr);
    setF(st->hMidiCombo);
    SendMessageA(st->hMidiCombo, CB_ADDSTRING, 0,
                 reinterpret_cast<LPARAM>("(None)"));
    auto midiDevs = KeyboardMatrix::listMidiInputDevices();
    for (const auto &dn : midiDevs) {
      SendMessageA(st->hMidiCombo, CB_ADDSTRING, 0,
                   reinterpret_cast<LPARAM>(dn.c_str()));
    }
    int selMidi = 0;
    if (st->project && st->project->hidMatrix.midiDeviceIdx >= 0 &&
        st->project->hidMatrix.midiDeviceIdx <
            static_cast<int>(midiDevs.size()))
      selMidi = st->project->hidMatrix.midiDeviceIdx + 1;
    SendMessageA(st->hMidiCombo, CB_SETCURSEL, selMidi, 0);

    // Custom Matrix dimensions row
    HWND lblR = CreateWindowA("STATIC", "R:", WS_CHILD | WS_VISIBLE, rx, 240,
                              18, 20, hwnd, nullptr, nullptr, nullptr);
    setF(lblR);
    st->hRowsEdit = CreateWindowExA(
        WS_EX_CLIENTEDGE, "EDIT", "4", WS_CHILD | WS_VISIBLE | ES_NUMBER,
        rx + 20, 237, 36, 22, hwnd, reinterpret_cast<HMENU>(IDC_PM_MAT_ROWS),
        nullptr, nullptr);
    setF(st->hRowsEdit, true);
    HWND lblC = CreateWindowA("STATIC", "C:", WS_CHILD | WS_VISIBLE, rx + 64,
                              240, 18, 20, hwnd, nullptr, nullptr, nullptr);
    setF(lblC);
    st->hColsEdit = CreateWindowExA(
        WS_EX_CLIENTEDGE, "EDIT", "4", WS_CHILD | WS_VISIBLE | ES_NUMBER,
        rx + 84, 237, 36, 22, hwnd, reinterpret_cast<HMENU>(IDC_PM_MAT_COLS),
        nullptr, nullptr);
    setF(st->hColsEdit, true);
    st->hDiodeCombo = CreateWindowA(
        "COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, rx + 128, 237,
        114, 140, hwnd, reinterpret_cast<HMENU>(IDC_PM_MAT_DIODE), nullptr,
        nullptr);
    setF(st->hDiodeCombo);
    SendMessageA(st->hDiodeCombo, CB_ADDSTRING, 0,
                 reinterpret_cast<LPARAM>("COL2ROW"));
    SendMessageA(st->hDiodeCombo, CB_ADDSTRING, 0,
                 reinterpret_cast<LPARAM>("ROW2COL"));
    SendMessageA(st->hDiodeCombo, CB_ADDSTRING, 0,
                 reinterpret_cast<LPARAM>("NONE"));
    HWND bApplyMat = CreateWindowA(
        "BUTTON", "Apply", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, rx + 250, 236,
        102, 24, hwnd, reinterpret_cast<HMENU>(IDC_PM_APPLY_MAT_BTN), nullptr,
        nullptr);
    setF(bApplyMat);

    // Key / MIDI Mapping ListView
    st->hKeyList = CreateWindowExA(
        WS_EX_CLIENTEDGE, WC_LISTVIEWA, "",
        WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL, rx, 266, rw, 196,
        hwnd, reinterpret_cast<HMENU>(IDC_PM_KEY_LIST), nullptr, nullptr);
    ListView_SetExtendedListViewStyle(st->hKeyList,
                                      LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    setF(st->hKeyList, true);
    const char *kcols[] = {"Label", "Pin/RC", "Host Key/MIDI", "State"};
    int kwidths[] = {68, 74, 152, 50};
    for (int i = 0; i < 4; ++i) {
      LVCOLUMNA c{};
      c.mask = LVCF_TEXT | LVCF_WIDTH;
      c.pszText = const_cast<char *>(kcols[i]);
      c.cx = kwidths[i];
      ListView_InsertColumn(st->hKeyList, i, &c);
    }

    st->hCaptureBtn = CreateWindowA(
        "BUTTON", "Capture Key", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, rx, 468,
        98, 26, hwnd, reinterpret_cast<HMENU>(IDC_PM_CAPTURE_KEY_BTN), nullptr,
        nullptr);
    setF(st->hCaptureBtn);
    HWND bAdd = CreateWindowA(
        "BUTTON", "Add", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, rx + 104, 468,
        74, 26, hwnd, reinterpret_cast<HMENU>(IDC_PM_ADD_KEY_BTN), nullptr,
        nullptr);
    setF(bAdd);
    HWND bRem = CreateWindowA(
        "BUTTON", "Remove", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, rx + 184,
        468, 80, 26, hwnd, reinterpret_cast<HMENU>(IDC_PM_REMOVE_KEY_BTN),
        nullptr, nullptr);
    setF(bRem);
    HWND bClr = CreateWindowA(
        "BUTTON", "Clear", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, rx + 270, 468,
        82, 26, hwnd, reinterpret_cast<HMENU>(IDC_PM_CLEAR_KEY_BTN), nullptr,
        nullptr);
    setF(bClr);

    st->hStatus =
        CreateWindowA("STATIC",
                      "Direct host keyboard/MIDI input ready. Select a PCB "
                      "preset or bind custom keys.",
                      WS_CHILD | WS_VISIBLE, 12, 502, 960, 20, hwnd,
                      reinterpret_cast<HMENU>(IDC_PM_STATUS), nullptr, nullptr);
    setF(st->hStatus);

    refreshPmView(st);
    SetTimer(hwnd, IDT_PM_POLL, 60, nullptr);
    return 0;
  }
  case WM_TIMER: {
    if (wParam == IDT_PM_POLL && st && st->project && st->matrix) {
      if (st->capturing && st->captureTargetIdx >= 0 &&
          st->captureTargetIdx <
              static_cast<int>(st->project->hidMatrix.keys.size())) {
        int vk = KeyboardMatrix::pollAnyPressedHostVk();
        int midi = st->matrix->lastMidiNote();
        auto &km = st->project->hidMatrix
                       .keys[static_cast<size_t>(st->captureTargetIdx)];
        if (vk > 0) {
          km.hostVk = vk;
          if (km.label == "NEW" || km.label.empty())
            km.label = KeyboardMatrix::vkToName(vk);
          st->capturing = false;
          SetWindowTextA(st->hCaptureBtn, "Capture Key");
          st->matrix->configure(st->project->hidMatrix, st->ds);
          st->res.projectModified = true;
          populateKeyList(st);
          SetWindowTextA(
              st->hStatus,
              ("Bound host key: " + KeyboardMatrix::vkToName(vk)).c_str());
        } else if (midi >= 0 && st->matrix->isMidiNoteDown(midi)) {
          km.midiNote = midi;
          if (km.label == "NEW" || km.label.empty())
            km.label = KeyboardMatrix::midiNoteToName(midi);
          st->capturing = false;
          SetWindowTextA(st->hCaptureBtn, "Capture Key");
          st->matrix->configure(st->project->hidMatrix, st->ds);
          st->res.projectModified = true;
          populateKeyList(st);
          SetWindowTextA(st->hStatus, ("Bound MIDI note: " +
                                       KeyboardMatrix::midiNoteToName(midi))
                                          .c_str());
        }
      } else if (st->project->hidMatrix.enabled) {
        st->matrix->pollHostKeyboard();
        if (st->engine)
          st->matrix->applyMatrixSignalsToMcu(st->engine);
        for (size_t i = 0; i < st->project->hidMatrix.keys.size(); ++i) {
          bool down = st->matrix->isMappingPressed(i);
          ListView_SetItemText(st->hKeyList, static_cast<int>(i), 3,
                               const_cast<char *>(down ? "ON" : "."));
        }
      }
    }
    return 0;
  }
  case WM_COMMAND: {
    int id = LOWORD(wParam);
    int code = HIWORD(wParam);
    if (id == IDC_PM_MATRIX_ENABLE && st->project && st->matrix) {
      bool en = SendMessageA(st->hMatCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;
      st->project->hidMatrix.enabled = en;
      st->matrix->configure(st->project->hidMatrix, st->ds);
      st->res.projectModified = true;
      SetWindowTextA(st->hStatus,
                     en ? "Host Key/MIDI input enabled & coupled to MCU pins."
                        : "Host Key/MIDI input disabled.");
      return 0;
    }
    if (id == IDC_PM_INPUT_MODE && code == CBN_SELCHANGE && st->project &&
        st->matrix) {
      int sel =
          static_cast<int>(SendMessageA(st->hModeCombo, CB_GETCURSEL, 0, 0));
      bool wasEn = st->project->hidMatrix.enabled;
      int wasMidi = st->project->hidMatrix.midiDeviceIdx;
      if (sel == 0)
        st->project->hidMatrix =
            KeyboardMatrix::createDirectHostPreset(st->project->mcuId);
      else if (sel == 1) {
        char rb[16]{}, cb[16]{};
        GetWindowTextA(st->hRowsEdit, rb, sizeof(rb));
        GetWindowTextA(st->hColsEdit, cb, sizeof(cb));
        int r = std::atoi(rb), c = std::atoi(cb);
        if (r < 1)
          r = 4;
        if (c < 1)
          c = 4;
        st->project->hidMatrix =
            KeyboardMatrix::createCustomMatrixPreset(st->project->mcuId, r, c);
      } else if (sel == 2)
        st->project->hidMatrix =
            KeyboardMatrix::createSatisfaction75Preset(st->project->mcuId);
      else if (sel == 3)
        st->project->hidMatrix =
            KeyboardMatrix::createBroccoliBoardPreset(st->project->mcuId);
      else if (sel == 4)
        st->project->hidMatrix =
            KeyboardMatrix::createSkyway96Preset(st->project->mcuId);
      st->project->hidMatrix.enabled = wasEn;
      st->project->hidMatrix.midiDeviceIdx = wasMidi;
      st->matrix->configure(st->project->hidMatrix, st->ds);
      st->res.projectModified = true;
      refreshPmView(st);
      SetWindowTextA(
          st->hStatus,
          ("Loaded preset: " + st->project->hidMatrix.presetName).c_str());
      return 0;
    }
    if (id == IDC_PM_MIDI_DEV && code == CBN_SELCHANGE && st->project &&
        st->matrix) {
      int sel =
          static_cast<int>(SendMessageA(st->hMidiCombo, CB_GETCURSEL, 0, 0));
      st->project->hidMatrix.midiDeviceIdx = (sel <= 0) ? -1 : (sel - 1);
      st->matrix->configure(st->project->hidMatrix, st->ds);
      st->res.projectModified = true;
      SetWindowTextA(st->hStatus, (sel <= 0) ? "MIDI input disabled."
                                             : "MIDI input device connected.");
      return 0;
    }
    if (id == IDC_PM_APPLY_MAT_BTN && st->project && st->matrix) {
      char rb[16]{}, cb[16]{};
      GetWindowTextA(st->hRowsEdit, rb, sizeof(rb));
      GetWindowTextA(st->hColsEdit, cb, sizeof(cb));
      int r = std::max(1, std::min(16, std::atoi(rb)));
      int c = std::max(1, std::min(24, std::atoi(cb)));
      int dsel =
          static_cast<int>(SendMessageA(st->hDiodeCombo, CB_GETCURSEL, 0, 0));
      const char *dd =
          (dsel == 1) ? "ROW2COL" : (dsel == 2 ? "NONE" : "COL2ROW");
      st->project->hidMatrix.rows = r;
      st->project->hidMatrix.cols = c;
      st->project->hidMatrix.diodeDir = dd;
      if (st->project->hidMatrix.mode == "direct") {
        st->project->hidMatrix.mode = "custom_matrix";
      }
      auto gp = st->ds.gpioPins();
      st->project->hidMatrix.rowPins.clear();
      st->project->hidMatrix.colPins.clear();
      for (int i = 0; i < r; ++i) {
        st->project->hidMatrix.rowPins.push_back(
            static_cast<size_t>(i) < gp.size()
                ? gp[static_cast<size_t>(i)]->name
                : ("GPIO" + std::to_string(i)));
      }
      for (int i = 0; i < c; ++i) {
        size_t idx = static_cast<size_t>(r + i);
        st->project->hidMatrix.colPins.push_back(
            idx < gp.size() ? gp[idx]->name : ("GPIO" + std::to_string(r + i)));
      }
      st->matrix->configure(st->project->hidMatrix, st->ds);
      st->res.projectModified = true;
      refreshPmView(st);
      SetWindowTextA(st->hStatus,
                     ("Applied custom matrix " + std::to_string(r) + "x" +
                      std::to_string(c) + " " + dd)
                         .c_str());
      return 0;
    }
    if (id == IDC_PM_CAPTURE_KEY_BTN && st->project) {
      int sel = ListView_GetNextItem(st->hKeyList, -1, LVNI_SELECTED);
      if (sel < 0) {
        SetWindowTextA(st->hStatus,
                       "Select a mapping row first, then click Capture Key.");
        return 0;
      }
      st->capturing = !st->capturing;
      st->captureTargetIdx = sel;
      SetWindowTextA(st->hCaptureBtn,
                     st->capturing ? "Listening..." : "Capture Key");
      SetWindowTextA(st->hStatus,
                     st->capturing
                         ? "Press any host keyboard key or MIDI note to bind..."
                         : "Capture cancelled.");
      return 0;
    }
    if (id == IDC_PM_ADD_KEY_BTN && st->project && st->matrix) {
      MatrixKeyMapping km;
      int n = static_cast<int>(st->project->hidMatrix.keys.size());
      km.row = (st->project->hidMatrix.cols > 0)
                   ? (n / st->project->hidMatrix.cols) %
                         std::max(1, st->project->hidMatrix.rows)
                   : 0;
      km.col = (st->project->hidMatrix.cols > 0)
                   ? (n % st->project->hidMatrix.cols)
                   : n;
      km.label = "NEW";
      auto gp = st->ds.gpioPins();
      if (static_cast<size_t>(n) < gp.size())
        km.directPin = gp[static_cast<size_t>(n)]->name;
      else
        km.directPin = "GPIO" + std::to_string(n);
      st->project->hidMatrix.keys.push_back(std::move(km));
      st->matrix->configure(st->project->hidMatrix, st->ds);
      st->res.projectModified = true;
      populateKeyList(st);
      int last = static_cast<int>(st->project->hidMatrix.keys.size()) - 1;
      ListView_SetItemState(st->hKeyList, last, LVIS_SELECTED | LVIS_FOCUSED,
                            LVIS_SELECTED | LVIS_FOCUSED);
      SetWindowTextA(st->hStatus,
                     "Added mapping row. Click Capture Key to bind.");
      return 0;
    }
    if (id == IDC_PM_REMOVE_KEY_BTN && st->project && st->matrix) {
      int sel = ListView_GetNextItem(st->hKeyList, -1, LVNI_SELECTED);
      if (sel >= 0 &&
          sel < static_cast<int>(st->project->hidMatrix.keys.size())) {
        st->project->hidMatrix.keys.erase(st->project->hidMatrix.keys.begin() +
                                          sel);
        st->matrix->configure(st->project->hidMatrix, st->ds);
        st->res.projectModified = true;
        populateKeyList(st);
        SetWindowTextA(st->hStatus, "Removed selected mapping.");
      }
      return 0;
    }
    if (id == IDC_PM_CLEAR_KEY_BTN && st->project && st->matrix) {
      st->project->hidMatrix.keys.clear();
      st->matrix->configure(st->project->hidMatrix, st->ds);
      st->res.projectModified = true;
      populateKeyList(st);
      SetWindowTextA(st->hStatus, "Cleared all key/MIDI mappings.");
      return 0;
    }
    if (id == IDC_PM_DL_URL_BTN && st->project) {
      char ubuf[1024]{};
      GetWindowTextA(st->hUrlEdit, ubuf, sizeof(ubuf));
      std::string msg;
      if (McuPinDatabase::downloadDatasheetUrl(st->project->mcuId, ubuf, msg)) {
        st->res.datasheetUpdated = true;
        refreshPmView(st);
      }
      SetWindowTextA(st->hStatus, msg.c_str());
      return 0;
    }
    if (id == IDC_PM_IMPORT_DS_BTN && st->project) {
      char path[MAX_PATH] = "";
      OPENFILENAMEA ofn{};
      ofn.lStructSize = sizeof(ofn);
      ofn.hwndOwner = hwnd;
      ofn.lpstrFilter = "Datasheet / Pinout "
                        "(*.svd;*.xml;*.atdf;*.json;*.csv)\0*.svd;*.xml;*.atdf;"
                        "*.json;*.csv\0All Files (*.*)\0*.*\0";
      ofn.lpstrFile = path;
      ofn.nMaxFile = MAX_PATH;
      ofn.Flags = OFN_FILEMUSTEXIST;
      if (GetOpenFileNameA(&ofn)) {
        std::string msg;
        if (McuPinDatabase::importFromFile(st->project->mcuId, path, msg)) {
          st->res.datasheetUpdated = true;
          refreshPmView(st);
        }
        SetWindowTextA(st->hStatus, msg.c_str());
      }
      return 0;
    }
    if (id == IDC_PM_IMPORT_IND_BTN && st->project) {
      char path[MAX_PATH] = "";
      OPENFILENAMEA ofn{};
      ofn.lStructSize = sizeof(ofn);
      ofn.hwndOwner = hwnd;
      ofn.lpstrFilter =
          "Project "
          "(*.bopproj;*.uvproj;*.uvprojx;*.ioc;platformio.ini;configurations."
          "xml)\0*.bopproj;*.uvproj;*.uvprojx;*.ioc;platformio.ini;"
          "configurations.xml\0"
          "Circuit "
          "(*.bopckt;*.circ;*.asc;*.net;*.cir;*.sp;*.spice;*.kicad_sch;*.sch;*."
          "dig;*.sim1;*.fzz;*.json;*.cjs)\0*.bopckt;*.circ;*.asc;*.net;*.cir;*."
          "sp;*.spice;*.kicad_sch;*.sch;*.dig;*.sim1;*.fzz;*.json;*.cjs\0"
          "Code "
          "(*.c;*.cpp;*.ino;*.py;*.rs;*.s;*.asm;*.h)\0*.c;*.cpp;*.ino;*.py;*."
          "rs;*.s;*.asm;*.h\0"
          "Firmware "
          "(*.hex;*.ihx;*.srec;*.s19;*.elf;*.bin)\0*.hex;*.ihx;*.srec;*.s19;*."
          "elf;*.bin\0"
          "Config "
          "(*.dts;*.overlay;*.ini;*.json;*.xml)\0*.dts;*.overlay;*.ini;*.json;*"
          ".xml\0"
          "All Files (*.*)\0*.*\0";
      ofn.lpstrTitle = "Import";
      ofn.lpstrFile = path;
      ofn.nMaxFile = MAX_PATH;
      ofn.Flags = OFN_FILEMUSTEXIST;
      if (GetOpenFileNameA(&ofn)) {
        IndustryImportResult ir = IndustryImporter::importAnyFile(path);
        if (ir.ok) {
          *st->project = std::move(ir.project);
          if (!st->project->circuit.bopcktJson.empty() && st->sim) {
            st->sim->fromJson(st->project->circuit.bopcktJson);
          }
          st->res.loadedNewProject = true;
          st->res.projectModified = true;
          refreshPmView(st);
        }
        SetWindowTextA(st->hStatus, ir.summary.c_str());
      }
      return 0;
    }
    if (id == IDC_PM_SAVE_BOPPROJ_BTN && st->project) {
      char path[MAX_PATH] = "project.bopproj";
      if (!st->project->filePath.empty()) {
        std::snprintf(path, sizeof(path), "%s", st->project->filePath.c_str());
      }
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
        if (st->sim)
          st->project->circuit.bopcktJson = st->sim->toJson();
        std::string err;
        if (ProjectManager::saveProject(*st->project, path, err)) {
          st->res.projectModified = true;
          refreshPmView(st);
          SetWindowTextA(st->hStatus,
                         (std::string("Saved .bopproj -> ") + path).c_str());
        } else {
          SetWindowTextA(st->hStatus, err.c_str());
        }
      }
      return 0;
    }
    if (id == IDC_PM_EXPORT_SPICE_BTN && st->project && st->sim) {
      char path[MAX_PATH] = "circuit.cir";
      OPENFILENAMEA ofn{};
      ofn.lStructSize = sizeof(ofn);
      ofn.hwndOwner = hwnd;
      ofn.lpstrFilter = "SPICE Netlist (*.cir)\0*.cir\0KiCad Netlist "
                        "(*.net)\0*.net\0Wokwi Diagram (*.json)\0*.json\0";
      ofn.lpstrFile = path;
      ofn.nMaxFile = MAX_PATH;
      ofn.lpstrDefExt = "cir";
      ofn.Flags = OFN_OVERWRITEPROMPT;
      if (GetSaveFileNameA(&ofn)) {
        std::string sp(path);
        std::string outStr;
        if (sp.find(".net") != std::string::npos)
          outStr =
              CircuitImporter::exportKicadNetlist(*st->sim, st->project->name);
        else if (sp.find(".json") != std::string::npos)
          outStr = CircuitImporter::exportWokwiDiagramJson(*st->sim,
                                                           st->project->mcuId);
        else
          outStr = CircuitImporter::exportSpiceNetlist(
              *st->sim, st->project->circuit.bindings, st->project->name);
        std::ofstream f(path, std::ios::binary | std::ios::trunc);
        f.write(outStr.data(), static_cast<std::streamsize>(outStr.size()));
        SetWindowTextA(st->hStatus,
                       (std::string("Exported -> ") + path).c_str());
      }
      return 0;
    }
    if (id == IDC_PM_CLOSE_BTN) {
      st->done = true;
      DestroyWindow(hwnd);
      return 0;
    }
    break;
  }
  case WM_CLOSE:
    st->done = true;
    DestroyWindow(hwnd);
    return 0;
  case WM_DESTROY:
    KillTimer(hwnd, IDT_PM_POLL);
    if (st->hFont)
      DeleteObject(st->hFont);
    if (st->hFontMono)
      DeleteObject(st->hFontMono);
    return 0;
  }
  return DefWindowProcA(hwnd, msg, wParam, lParam);
}

} // namespace

ProjectDialogResult showProjectManagerDialog(HWND parent, HINSTANCE hInst,
                                             BopProject *project,
                                             CircuitSimulator *circuitSim,
                                             KeyboardMatrix *matrix,
                                             IMcuEngine *engine) {
  static bool reg = false;
  if (!reg) {
    WNDCLASSA wc{};
    wc.lpfnWndProc = PmDlgProc;
    wc.hInstance = hInst;
    wc.lpszClassName = "BopCoreProjectMgrDlg";
    wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.hIcon = LoadIconA(hInst, MAKEINTRESOURCEA(1));
    RegisterClassA(&wc);
    reg = true;
  }

  PmState st;
  st.project = project;
  st.sim = circuitSim;
  st.matrix = matrix;
  st.engine = engine;

  RECT pr{};
  GetWindowRect(parent, &pr);
  int w = 1000, h = 570;
  EnableWindow(parent, FALSE);
  HWND hwnd = CreateWindowExA(WS_EX_DLGMODALFRAME, "BopCoreProjectMgrDlg",
                              "BopCore - Project Manager",
                              WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                              pr.left + ((pr.right - pr.left) - w) / 2,
                              pr.top + ((pr.bottom - pr.top) - h) / 2, w, h,
                              parent, nullptr, hInst, &st);
  ShowWindow(hwnd, SW_SHOW);
  MSG msg;
  while (!st.done && GetMessageA(&msg, nullptr, 0, 0)) {
    if (!IsDialogMessageA(hwnd, &msg)) {
      TranslateMessage(&msg);
      DispatchMessageA(&msg);
    }
  }
  EnableWindow(parent, TRUE);
  SetForegroundWindow(parent);
  return st.res;
}

} // namespace bopcore
