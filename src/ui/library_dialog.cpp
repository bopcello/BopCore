#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>

#include "library_dialog.h"
#include "../core/pack_manager.h"
#include "../core/pin_database.h"

#include <sstream>
#include <vector>

namespace bopcore {

namespace {

enum {
    IDC_LIB_SEARCH = 4001,
    IDC_LIB_ARCH,
    IDC_LIB_TIER,
    IDC_LIB_LIST,
    IDC_LIB_DETAILS,
    IDC_LIB_DOWNLOAD,
    IDC_LIB_IMPORT_DS,
    IDC_LIB_LOAD,
    IDC_LIB_OPEN_CACHE,
    IDC_LIB_CLOSE,
    IDC_LIB_STATUS
};

struct LibDialogState {
    HWND hwnd = nullptr;
    HWND hSearch = nullptr;
    HWND hArch = nullptr;
    HWND hTier = nullptr;
    HWND hList = nullptr;
    HWND hDetails = nullptr;
    HWND hStatus = nullptr;
    HWND hBtnDownload = nullptr;
    HWND hBtnImportDs = nullptr;
    HWND hBtnLoad = nullptr;
    const char* acceptBtnText = nullptr;
    HFONT hFont = nullptr;
    HFONT hFontBold = nullptr;
    std::vector<const McuEntry*> filtered;
    const McuEntry* selected = nullptr;
    LibrarySelection result;
    bool done = false;
};

void updateDetails(LibDialogState* st) {
    if (!st->selected) {
        SetWindowTextA(st->hDetails, "Select a microcontroller from the list to inspect its architecture, peripherals, emulation tier, and pack status.");
        EnableWindow(st->hBtnDownload, FALSE);
        EnableWindow(st->hBtnImportDs, FALSE);
        EnableWindow(st->hBtnLoad, FALSE);
        return;
    }
    const McuEntry& m = *st->selected;
    bool cached = PackManager::isCached(m.id);
    McuDatasheet ds = McuPinDatabase::getDatasheet(m.id);
    std::ostringstream ss;
    ss << m.name << "  (" << m.vendor << " - " << m.family << ", " << ds.packageName << ")\r\n"
       << "Core: " << m.core << " (" << m.bitWidth << "-bit)   |   Clock: " << m.clockMHz
       << " MHz   |   Flash: " << m.flashKB << " KB   |   SRAM: " << m.sramKB << " KB\r\n"
       << "Pins: " << ds.pins.size() << "   |   VCC: " << (ds.vccMinMv / 1000.0) << ".." << (ds.vccMaxMv / 1000.0)
       << "V   |   ADC: " << ds.adcResolutionBits << "-bit @ " << (ds.adcMaxSampleRateHz / 1000u)
       << " kSPS   |   DAC: " << ds.dacResolutionBits << "-bit\r\n"
       << "Emulation: " << McuCatalog::tierLabel(m.tier) << "   |   Engine: " << m.engine
       << " (" << m.engineLicense << ")\r\n"
       << "Peripherals: " << m.peripherals << "\r\n"
       << "Datasheet Source: " << ds.sourceAttribution << "   |   Cache: " << (cached ? "CACHED OFFLINE" : "Not downloaded") << "\r\n"
       << "Notes: " << m.notes;
    SetWindowTextA(st->hDetails, ss.str().c_str());
    EnableWindow(st->hBtnDownload, TRUE);
    EnableWindow(st->hBtnImportDs, TRUE);
    EnableWindow(st->hBtnLoad, TRUE);
}

void refreshList(LibDialogState* st) {
    char qbuf[256]{};
    GetWindowTextA(st->hSearch, qbuf, sizeof(qbuf));
    int archIdx = static_cast<int>(SendMessageA(st->hArch, CB_GETCURSEL, 0, 0));
    int tierIdx = static_cast<int>(SendMessageA(st->hTier, CB_GETCURSEL, 0, 0));
    if (archIdx < 0) archIdx = 0;
    if (tierIdx < 0) tierIdx = 0;

    st->filtered = McuCatalog::filter(qbuf, static_cast<ArchGroup>(archIdx), static_cast<EmulationTier>(tierIdx));
    ListView_DeleteAllItems(st->hList);

    for (size_t i = 0; i < st->filtered.size(); ++i) {
        const McuEntry* m = st->filtered[i];
        LVITEMA item{};
        item.mask = LVIF_TEXT;
        item.iItem = static_cast<int>(i);
        item.pszText = const_cast<char*>(m->name.c_str());
        ListView_InsertItem(st->hList, &item);

        ListView_SetItemText(st->hList, static_cast<int>(i), 1, const_cast<char*>(m->vendor.c_str()));
        ListView_SetItemText(st->hList, static_cast<int>(i), 2, const_cast<char*>(m->core.c_str()));
        std::string mem = std::to_string(m->flashKB) + "K / " + std::to_string(m->sramKB) + "K";
        ListView_SetItemText(st->hList, static_cast<int>(i), 3, const_cast<char*>(mem.c_str()));
        ListView_SetItemText(st->hList, static_cast<int>(i), 4, const_cast<char*>(McuCatalog::tierShort(m->tier)));
        ListView_SetItemText(st->hList, static_cast<int>(i), 5, const_cast<char*>(m->engine.c_str()));
        const char* status = (m->id == "lpc2148" || m->id == "lpc2129")
                                 ? "Built-in"
                                 : (PackManager::isCached(m->id) ? "Cached" : "Available");
        ListView_SetItemText(st->hList, static_cast<int>(i), 6, const_cast<char*>(status));
    }

    std::string stText = "Showing " + std::to_string(st->filtered.size()) + " of " +
                         std::to_string(McuCatalog::all().size()) + " microcontrollers.";
    SetWindowTextA(st->hStatus, stText.c_str());
    st->selected = st->filtered.empty() ? nullptr : st->filtered[0];
    if (!st->filtered.empty()) {
        ListView_SetItemState(st->hList, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    }
    updateDetails(st);
}

LRESULT CALLBACK LibDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<LibDialogState*>(GetWindowLongPtrA(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_CREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTA*>(lParam);
        st = reinterpret_cast<LibDialogState*>(cs->lpCreateParams);
        st->hwnd = hwnd;
        SetWindowLongPtrA(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));

        st->hFont = CreateFontA(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                CLEARTYPE_QUALITY, DEFAULT_PITCH, "Segoe UI");
        st->hFontBold = CreateFontA(-14, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                    DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                    CLEARTYPE_QUALITY, DEFAULT_PITCH, "Segoe UI");

        auto setF = [&](HWND h, bool bold = false) {
            SendMessageA(h, WM_SETFONT, reinterpret_cast<WPARAM>(bold ? st->hFontBold : st->hFont), TRUE);
        };

        HWND lbl = CreateWindowA("STATIC", "Search (part, alias, vendor, core, peripheral):",
                                 WS_CHILD | WS_VISIBLE, 14, 12, 320, 18, hwnd, nullptr, nullptr, nullptr);
        setF(lbl);
        st->hSearch = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "",
                                      WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                      14, 32, 360, 24, hwnd, reinterpret_cast<HMENU>(IDC_LIB_SEARCH), nullptr, nullptr);
        setF(st->hSearch);

        HWND lblA = CreateWindowA("STATIC", "Architecture:", WS_CHILD | WS_VISIBLE,
                                  386, 12, 120, 18, hwnd, nullptr, nullptr, nullptr);
        setF(lblA);
        st->hArch = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
                                  386, 32, 190, 220, hwnd, reinterpret_cast<HMENU>(IDC_LIB_ARCH), nullptr, nullptr);
        setF(st->hArch);
        for (int i = 0; i <= 5; ++i) {
            SendMessageA(st->hArch, CB_ADDSTRING, 0,
                         reinterpret_cast<LPARAM>(McuCatalog::archLabel(static_cast<ArchGroup>(i))));
        }
        SendMessageA(st->hArch, CB_SETCURSEL, 0, 0);

        HWND lblT = CreateWindowA("STATIC", "Emulation Tier:", WS_CHILD | WS_VISIBLE,
                                  588, 12, 120, 18, hwnd, nullptr, nullptr, nullptr);
        setF(lblT);
        st->hTier = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
                                  588, 32, 190, 200, hwnd, reinterpret_cast<HMENU>(IDC_LIB_TIER), nullptr, nullptr);
        setF(st->hTier);
        for (int i = 0; i <= 3; ++i) {
            SendMessageA(st->hTier, CB_ADDSTRING, 0,
                         reinterpret_cast<LPARAM>(McuCatalog::tierLabel(static_cast<EmulationTier>(i))));
        }
        SendMessageA(st->hTier, CB_SETCURSEL, 0, 0);

        st->hList = CreateWindowExA(WS_EX_CLIENTEDGE, WC_LISTVIEWA, "",
                                    WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                                    14, 68, 860, 310, hwnd, reinterpret_cast<HMENU>(IDC_LIB_LIST), nullptr, nullptr);
        setF(st->hList);
        ListView_SetExtendedListViewStyle(st->hList, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);

        const char* cols[] = {"Part Name", "Vendor", "Core", "Flash / RAM", "Tier", "Engine", "Status"};
        const int widths[] = {175, 130, 145, 105, 65, 130, 82};
        for (int i = 0; i < 7; ++i) {
            LVCOLUMNA c{};
            c.mask = LVCF_TEXT | LVCF_WIDTH;
            c.pszText = const_cast<char*>(cols[i]);
            c.cx = widths[i];
            ListView_InsertColumn(st->hList, i, &c);
        }

        st->hDetails = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "",
                                       WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY | WS_VSCROLL,
                                       14, 388, 860, 108, hwnd, reinterpret_cast<HMENU>(IDC_LIB_DETAILS), nullptr, nullptr);
        setF(st->hDetails);

        st->hStatus = CreateWindowA("STATIC", "", WS_CHILD | WS_VISIBLE,
                                    14, 512, 265, 22, hwnd, reinterpret_cast<HMENU>(IDC_LIB_STATUS), nullptr, nullptr);
        setF(st->hStatus);

        st->hBtnDownload = CreateWindowA("BUTTON", "Download SVD/Pack", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                         284, 506, 145, 30, hwnd, reinterpret_cast<HMENU>(IDC_LIB_DOWNLOAD), nullptr, nullptr);
        setF(st->hBtnDownload);

        st->hBtnImportDs = CreateWindowA("BUTTON", "Import Datasheet...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                         435, 506, 145, 30, hwnd, reinterpret_cast<HMENU>(IDC_LIB_IMPORT_DS), nullptr, nullptr);
        setF(st->hBtnImportDs);

        st->hBtnLoad = CreateWindowA("BUTTON",
                                     st->acceptBtnText ? st->acceptBtnText : "Use MCU & Load Template",
                                     WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                                     588, 506, 190, 30, hwnd, reinterpret_cast<HMENU>(IDC_LIB_LOAD), nullptr, nullptr);
        setF(st->hBtnLoad, true);

        HWND btnClose = CreateWindowA("BUTTON", "Close", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                      786, 506, 88, 30, hwnd, reinterpret_cast<HMENU>(IDC_LIB_CLOSE), nullptr, nullptr);
        setF(btnClose);

        refreshList(st);
        return 0;
    }

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        int code = HIWORD(wParam);
        if (id == IDC_LIB_SEARCH && code == EN_CHANGE) {
            refreshList(st);
        } else if ((id == IDC_LIB_ARCH || id == IDC_LIB_TIER) && code == CBN_SELCHANGE) {
            refreshList(st);
        } else if (id == IDC_LIB_DOWNLOAD && st->selected) {
            SetWindowTextA(st->hStatus, "Downloading pack & verifying SHA-256...");
            UpdateWindow(st->hStatus);
            PackResult pr = PackManager::downloadPack(*st->selected, true);
            SetWindowTextA(st->hStatus, pr.message.c_str());
            refreshList(st);
        } else if (id == IDC_LIB_IMPORT_DS && st->selected) {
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
                McuPinDatabase::importFromFile(st->selected->id, path, msg);
                SetWindowTextA(st->hStatus, msg.c_str());
                updateDetails(st);
            }
        } else if (id == IDC_LIB_LOAD && st->selected) {
            st->result.accepted = true;
            st->result.loadTemplate = true;
            st->result.mcuId = st->selected->id;
            st->result.templateCode = McuCatalog::generateStarterTemplate(*st->selected);
            st->result.templateExt = st->selected->starterExt;
            st->result.langHint = st->selected->defaultLang;
            st->done = true;
            DestroyWindow(hwnd);
        } else if (id == IDC_LIB_CLOSE) {
            st->done = true;
            DestroyWindow(hwnd);
        }
        return 0;
    }

    case WM_NOTIFY: {
        auto* nm = reinterpret_cast<NMHDR*>(lParam);
        if (nm->idFrom == IDC_LIB_LIST && nm->code == LVN_ITEMCHANGED) {
            auto* lv = reinterpret_cast<NMLISTVIEW*>(lParam);
            if ((lv->uNewState & LVIS_SELECTED) && lv->iItem >= 0 &&
                static_cast<size_t>(lv->iItem) < st->filtered.size()) {
                st->selected = st->filtered[lv->iItem];
                updateDetails(st);
            }
        } else if (nm->idFrom == IDC_LIB_LIST && nm->code == NM_DBLCLK && st->selected) {
            SendMessageA(hwnd, WM_COMMAND, IDC_LIB_LOAD, 0);
        }
        return 0;
    }

    case WM_CLOSE:
        st->done = true;
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        if (st->hFont) DeleteObject(st->hFont);
        if (st->hFontBold) DeleteObject(st->hFontBold);
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

} // namespace

LibrarySelection showLibraryExplorerDialog(HWND parent, HINSTANCE hInst, const std::string&,
                                           const char* dialogTitle,
                                           const char* acceptBtnText) {
    static bool registered = false;
    if (!registered) {
        WNDCLASSA wc{};
        wc.lpfnWndProc = LibDlgProc;
        wc.hInstance = hInst;
        wc.lpszClassName = "BopCoreLibraryDlg";
        wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        wc.hIcon = LoadIconA(hInst, MAKEINTRESOURCEA(1));
        RegisterClassA(&wc);
        registered = true;
    }

    LibDialogState st;
    st.acceptBtnText = acceptBtnText;
    int w = 904, h = 588;
    RECT pr{};
    GetWindowRect(parent, &pr);
    int x = pr.left + ((pr.right - pr.left) - w) / 2;
    int y = pr.top + ((pr.bottom - pr.top) - h) / 2;

    EnableWindow(parent, FALSE);
    HWND hwnd = CreateWindowExA(WS_EX_DLGMODALFRAME, "BopCoreLibraryDlg",
                                dialogTitle ? dialogTitle : "BopCore - Universal MCU Library Explorer & Downloader",
                                WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                                x, y, w, h, parent, nullptr, hInst, &st);
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    MSG msg;
    while (!st.done && GetMessageA(&msg, nullptr, 0, 0)) {
        if (!IsDialogMessageA(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
    }

    EnableWindow(parent, TRUE);
    SetForegroundWindow(parent);
    return st.result;
}

} // namespace bopcore

