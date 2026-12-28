#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>

#include "project_panel.h"
#include "../circuit/circuit_importer.h"
#include "../core/industry_importer.h"
#include "../core/pin_router.h"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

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
    IDC_PM_CLOSE_BTN,
    IDC_PM_STATUS,
    IDC_PM_KEY_BASE = 7100 // +0..15 for 4x4 virtual matrix keypad
};

struct PmState {
    BopProject* project = nullptr;
    CircuitSimulator* sim = nullptr;
    KeyboardMatrix* matrix = nullptr;
    IMcuEngine* engine = nullptr;
    McuDatasheet ds;
    ProjectDialogResult res;

    HWND hwnd = nullptr;
    HWND hSummary = nullptr;
    HWND hPinList = nullptr;
    HWND hUrlEdit = nullptr;
    HWND hMatCheck = nullptr;
    HWND hStatus = nullptr;
    HWND hKeyBtns[16]{};
    HFONT hFont = nullptr;
    HFONT hFontMono = nullptr;
    bool done = false;
};

void refreshPmView(PmState* st) {
    if (!st || !st->project) return;
    st->ds = McuPinDatabase::getDatasheet(st->project->mcuId);
    const auto* src = st->project->activeSource();
    bool cacheValid = ProjectManager::isFirmwareCacheValid(*st->project);

    std::ostringstream ss;
    ss << "Project: " << st->project->name
       << (st->project->filePath.empty() ? "  (Unsaved)" : ("  [" + st->project->filePath + "]")) << "\r\n"
       << "MCU: " << st->ds.name << " (" << st->ds.vendor << ", " << st->ds.packageName << ")  |  "
       << "Clock: " << (st->ds.nominalClockHz / 1000000.0) << " MHz  |  "
       << "ADC: " << st->ds.adcResolutionBits << "-bit @ " << (st->ds.adcMaxSampleRateHz / 1000u) << " kSPS\r\n"
       << "Source: " << (src ? src->name : "-") << " (" << (src ? src->lang : "-") << ")  |  "
       << "Firmware Cache: " << (cacheValid ? "VALID (Zero-Rebuild Ready)" : "STALE / Needs F7 Build") << "\r\n"
       << "Datasheet: " << st->ds.sourceAttribution << "  |  "
       << "Circuit: " << st->project->circuit.format << " (" << st->sim->components().size() << " parts)";
    SetWindowTextA(st->hSummary, ss.str().c_str());

    ListView_DeleteAllItems(st->hPinList);
    for (size_t i = 0; i < st->ds.pins.size(); ++i) {
        const auto& p = st->ds.pins[i];
        LVITEMA it{};
        it.mask = LVIF_TEXT;
        it.iItem = static_cast<int>(i);
        char physBuf[16];
        std::snprintf(physBuf, sizeof(physBuf), "%d", p.physicalPin);
        it.pszText = physBuf;
        ListView_InsertItem(st->hPinList, &it);

        ListView_SetItemText(st->hPinList, static_cast<int>(i), 1, const_cast<char*>(p.name.c_str()));
        ListView_SetItemText(st->hPinList, static_cast<int>(i), 2, const_cast<char*>(p.aliases.c_str()));
        std::string caps = p.capSummary();
        ListView_SetItemText(st->hPinList, static_cast<int>(i), 3, const_cast<char*>(caps.c_str()));
        std::string adcStr = (p.adcChannel >= 0) ? (std::to_string(p.adcBits) + "b / " + std::to_string(p.adcMaxSampleRateHz / 1000u) + "kSPS") : "-";
        ListView_SetItemText(st->hPinList, static_cast<int>(i), 4, const_cast<char*>(adcStr.c_str()));
        ListView_SetItemText(st->hPinList, static_cast<int>(i), 5, const_cast<char*>(p.is5VTolerant ? "5V" : "3.3V"));
    }

    auto urls = McuPinDatabase::suggestOpenSourceUrls(st->project->mcuId);
    if (!urls.empty()) {
        SetWindowTextA(st->hUrlEdit, urls[0].url.c_str());
    }

    SendMessageA(st->hMatCheck, BM_SETCHECK, st->project->hidMatrix.enabled ? BST_CHECKED : BST_UNCHECKED, 0);
    for (int i = 0; i < 16; ++i) {
        int r = i / 4, c = i % 4;
        std::string lbl = "K";
        for (const auto& k : st->project->hidMatrix.keys) {
            if (k.row == r && k.col == c) { lbl = k.label; break; }
        }
        bool down = st->matrix && st->matrix->isKeyPressed(r, c);
        std::string txt = down ? ("[" + lbl + "]") : lbl;
        SetWindowTextA(st->hKeyBtns[i], txt.c_str());
    }
}

LRESULT CALLBACK PmDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<PmState*>(GetWindowLongPtrA(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_CREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTA*>(lParam);
        st = reinterpret_cast<PmState*>(cs->lpCreateParams);
        st->hwnd = hwnd;
        SetWindowLongPtrA(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
        st->hFont = CreateFontA(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                CLEARTYPE_QUALITY, DEFAULT_PITCH, "Segoe UI");
        st->hFontMono = CreateFontA(-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                    DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                    CLEARTYPE_QUALITY, FIXED_PITCH, "Consolas");
        auto setF = [&](HWND h, bool mono = false) {
            SendMessageA(h, WM_SETFONT, reinterpret_cast<WPARAM>(mono ? st->hFontMono : st->hFont), TRUE);
        };

        st->hSummary = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "",
                                       WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY,
                                       12, 10, 880, 74, hwnd, reinterpret_cast<HMENU>(IDC_PM_SUMMARY), nullptr, nullptr);
        setF(st->hSummary, true);

        HWND bImpInd = CreateWindowA("BUTTON", "Import Industry Project / Circuit...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                     12, 92, 230, 26, hwnd, reinterpret_cast<HMENU>(IDC_PM_IMPORT_IND_BTN), nullptr, nullptr); setF(bImpInd);
        HWND bSav = CreateWindowA("BUTTON", "Save .bopproj", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                  248, 92, 110, 26, hwnd, reinterpret_cast<HMENU>(IDC_PM_SAVE_BOPPROJ_BTN), nullptr, nullptr); setF(bSav);
        HWND bExp = CreateWindowA("BUTTON", "Export SPICE / KiCad / Wokwi...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                  364, 92, 210, 26, hwnd, reinterpret_cast<HMENU>(IDC_PM_EXPORT_SPICE_BTN), nullptr, nullptr); setF(bExp);
        HWND bImpDs = CreateWindowA("BUTTON", "Import Datasheet (.svd/.xml/.atdf/.csv)", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                    580, 92, 230, 26, hwnd, reinterpret_cast<HMENU>(IDC_PM_IMPORT_DS_BTN), nullptr, nullptr); setF(bImpDs);
        HWND bCls = CreateWindowA("BUTTON", "Close", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                                  816, 92, 76, 26, hwnd, reinterpret_cast<HMENU>(IDC_PM_CLOSE_BTN), nullptr, nullptr); setF(bCls);

        // Datasheet URL bar
        HWND lblUrl = CreateWindowA("STATIC", "Download Pinout/SVD URL:", WS_CHILD | WS_VISIBLE,
                                    12, 128, 155, 20, hwnd, nullptr, nullptr, nullptr); setF(lblUrl);
        st->hUrlEdit = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "",
                                       WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                       170, 125, 600, 23, hwnd, reinterpret_cast<HMENU>(IDC_PM_URL_EDIT), nullptr, nullptr); setF(st->hUrlEdit, true);
        HWND bDl = CreateWindowA("BUTTON", "Download & Apply", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                 776, 124, 116, 25, hwnd, reinterpret_cast<HMENU>(IDC_PM_DL_URL_BTN), nullptr, nullptr); setF(bDl);

        // Pinout & Datasheet ListView (left 640px)
        st->hPinList = CreateWindowExA(WS_EX_CLIENTEDGE, WC_LISTVIEWA, "",
                                       WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL,
                                       12, 158, 636, 310, hwnd, reinterpret_cast<HMENU>(IDC_PM_PIN_LIST), nullptr, nullptr);
        ListView_SetExtendedListViewStyle(st->hPinList, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
        setF(st->hPinList);
        const char* cols[] = {"Pin", "Name", "Aliases", "Capabilities", "ADC Spec", "Tol"};
        int widths[] = {40, 74, 128, 224, 110, 48};
        for (int i = 0; i < 6; ++i) {
            LVCOLUMNA c{};
            c.mask = LVCF_TEXT | LVCF_WIDTH;
            c.pszText = const_cast<char*>(cols[i]);
            c.cx = widths[i];
            ListView_InsertColumn(st->hPinList, i, &c);
        }

        // Right pane: Keyboard Matrix Virtual Keypad (4x4)
        st->hMatCheck = CreateWindowA("BUTTON", "Enable 4x4 Keyboard Matrix",
                                      WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                                      662, 158, 230, 22, hwnd, reinterpret_cast<HMENU>(IDC_PM_MATRIX_ENABLE), nullptr, nullptr);
        setF(st->hMatCheck);

        HWND lblMat = CreateWindowA("STATIC", "Click keys to toggle matrix crosspoint\r\n(Rows P0.0..3 -> Cols P0.4..7):",
                                    WS_CHILD | WS_VISIBLE, 662, 184, 230, 34, hwnd, nullptr, nullptr, nullptr);
        setF(lblMat);

        for (int i = 0; i < 16; ++i) {
            int r = i / 4, c = i % 4;
            st->hKeyBtns[i] = CreateWindowA("BUTTON", "K", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                            662 + c * 56, 224 + r * 48, 52, 42, hwnd,
                                            reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PM_KEY_BASE + i)), nullptr, nullptr);
            setF(st->hKeyBtns[i]);
        }

        st->hStatus = CreateWindowA("STATIC", "Ready.", WS_CHILD | WS_VISIBLE,
                                    12, 476, 880, 20, hwnd, reinterpret_cast<HMENU>(IDC_PM_STATUS), nullptr, nullptr);
        setF(st->hStatus);

        refreshPmView(st);
        return 0;
    }
    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (id >= IDC_PM_KEY_BASE && id < IDC_PM_KEY_BASE + 16 && st->matrix) {
            int idx = id - IDC_PM_KEY_BASE;
            int r = idx / 4, c = idx % 4;
            bool next = !st->matrix->isKeyPressed(r, c);
            st->matrix->setKeyPressed(r, c, next);
            if (st->engine) st->matrix->applyMatrixSignalsToMcu(st->engine);
            refreshPmView(st);
            char msgBuf[96];
            std::snprintf(msgBuf, sizeof(msgBuf), "Matrix (%d,%d) %s -> applied signal to MCU input pins.", r, c, next ? "PRESSED" : "RELEASED");
            SetWindowTextA(st->hStatus, msgBuf);
            return 0;
        }
        if (id == IDC_PM_MATRIX_ENABLE && st->project && st->matrix) {
            bool en = SendMessageA(st->hMatCheck, BM_GETCHECK, 0, 0) == BST_CHECKED;
            st->project->hidMatrix.enabled = en;
            st->matrix->configure(st->project->hidMatrix, st->ds);
            st->res.projectModified = true;
            SetWindowTextA(st->hStatus, en ? "Keyboard Matrix enabled & coupled to MCU pins." : "Keyboard Matrix disabled.");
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
            ofn.lpstrFilter = "Datasheet / Pinout (*.svd;*.xml;*.atdf;*.json;*.csv)\0*.svd;*.xml;*.atdf;*.json;*.csv\0All Files (*.*)\0*.*\0";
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
                "All Electrical & MCU Files\0*.bopproj;*.uvproj;*.uvprojx;*.ioc;*.ini;*.circ;*.asc;*.net;*.cir;*.kicad_sch;*.sch;*.dig;*.sim1;*.fzz;*.json;*.hex;*.ihx;*.srec;*.elf;*.ino;*.c;*.py;*.rs;*.s;*.asm\0All Files (*.*)\0*.*\0";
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
            ofn.lpstrFilter = "BopCore Project (*.bopproj)\0*.bopproj\0All Files (*.*)\0*.*\0";
            ofn.lpstrFile = path;
            ofn.nMaxFile = MAX_PATH;
            ofn.lpstrDefExt = "bopproj";
            ofn.Flags = OFN_OVERWRITEPROMPT;
            if (GetSaveFileNameA(&ofn)) {
                if (st->sim) st->project->circuit.bopcktJson = st->sim->toJson();
                std::string err;
                if (ProjectManager::saveProject(*st->project, path, err)) {
                    st->res.projectModified = true;
                    refreshPmView(st);
                    SetWindowTextA(st->hStatus, (std::string("Saved .bopproj -> ") + path).c_str());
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
            ofn.lpstrFilter = "SPICE Netlist (*.cir)\0*.cir\0KiCad Netlist (*.net)\0*.net\0Wokwi Diagram (*.json)\0*.json\0";
            ofn.lpstrFile = path;
            ofn.nMaxFile = MAX_PATH;
            ofn.lpstrDefExt = "cir";
            ofn.Flags = OFN_OVERWRITEPROMPT;
            if (GetSaveFileNameA(&ofn)) {
                std::string sp(path);
                std::string outStr;
                if (sp.find(".net") != std::string::npos) outStr = CircuitImporter::exportKicadNetlist(*st->sim, st->project->name);
                else if (sp.find(".json") != std::string::npos) outStr = CircuitImporter::exportWokwiDiagramJson(*st->sim, st->project->mcuId);
                else outStr = CircuitImporter::exportSpiceNetlist(*st->sim, st->project->circuit.bindings, st->project->name);
                std::ofstream f(path, std::ios::binary | std::ios::trunc);
                f.write(outStr.data(), static_cast<std::streamsize>(outStr.size()));
                SetWindowTextA(st->hStatus, (std::string("Exported -> ") + path).c_str());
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
        if (st->hFont) DeleteObject(st->hFont);
        if (st->hFontMono) DeleteObject(st->hFontMono);
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

} // namespace

ProjectDialogResult showProjectManagerDialog(HWND parent,
                                             HINSTANCE hInst,
                                             BopProject* project,
                                             CircuitSimulator* circuitSim,
                                             KeyboardMatrix* matrix,
                                             IMcuEngine* engine) {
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
    int w = 920, h = 545;
    EnableWindow(parent, FALSE);
    HWND hwnd = CreateWindowExA(WS_EX_DLGMODALFRAME, "BopCoreProjectMgrDlg",
                                "BopCore - Project Manager (.bopproj), Pinout Datasheet & Matrix Studio",
                                WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                                pr.left + ((pr.right - pr.left) - w) / 2,
                                pr.top + ((pr.bottom - pr.top) - h) / 2,
                                w, h, parent, nullptr, hInst, &st);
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

