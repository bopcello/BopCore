#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commdlg.h>

#include "circuit_panel.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>

namespace bopcore {

namespace {

enum {
    IDC_CKT_PRESET = 6001,
    IDC_CKT_ADD_TYPE,
    IDC_CKT_ADD_BTN,
    IDC_CKT_WIRE_BTN,
    IDC_CKT_CLEAR_BTN,
    IDC_CKT_SAVE_BTN,
    IDC_CKT_LOAD_BTN,
    IDC_CKT_CLOSE_BTN,
    IDC_CKT_STATUS,
    TIMER_CKT_STEP = 6099
};

struct CktDlgState {
    CircuitSimulator* sim = nullptr;
    IMcuEngine* engine = nullptr;
    BridgeManager* bridge = nullptr;
    HWND hwnd = nullptr;
    HWND hCanvas = nullptr;
    HWND hPreset = nullptr;
    HWND hAddType = nullptr;
    HWND hStatus = nullptr;
    HFONT hFont = nullptr;
    HFONT hFontMono = nullptr;

    bool wireMode = false;
    int wireStartComp = 0;
    int wireStartPin = 0;
    int draggingComp = 0;
    bool done = false;
};

POINT getPinScreenPos(const CircuitComp& c, int pin) {
    if (c.pinNodes.size() == 1) return {c.x, c.y + 24};
    if (c.pinNodes.size() == 2) return (pin == 0) ? POINT{c.x - 42, c.y} : POINT{c.x + 42, c.y};
    if (c.pinNodes.size() == 3) {
        if (pin == 0) return {c.x - 42, c.y - 14};
        if (pin == 1) return {c.x - 42, c.y + 14};
        return {c.x + 42, c.y};
    }
    return {c.x + pin * 16 - 24, c.y + 28};
}

COLORREF voltageColor(double v) {
    if (v > 3.8) return RGB(220, 38, 38);   // 5V hot red
    if (v > 2.2) return RGB(14, 165, 233);  // 3.3V logic cyan
    if (v > 0.6) return RGB(234, 179, 8);   // mid yellow
    return RGB(34, 197, 94);                // 0V GND green
}

LRESULT CALLBACK CktCanvasProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<CktDlgState*>(GetWindowLongPtrA(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_LBUTTONDOWN: {
        if (!st || !st->sim) return 0;
        int mx = LOWORD(lParam), my = HIWORD(lParam);

        // Check pin hit first if in wireMode
        if (st->wireMode) {
            for (const auto& c : st->sim->components()) {
                for (size_t p = 0; p < c.pinNodes.size(); ++p) {
                    POINT pp = getPinScreenPos(c, static_cast<int>(p));
                    if (std::abs(mx - pp.x) <= 10 && std::abs(my - pp.y) <= 10) {
                        if (st->wireStartComp == 0) {
                            st->wireStartComp = c.id;
                            st->wireStartPin = static_cast<int>(p);
                            SetWindowTextA(st->hStatus, "Wire started - click destination pin.");
                        } else {
                            st->sim->connectPins(st->wireStartComp, st->wireStartPin, c.id, static_cast<int>(p));
                            st->wireStartComp = 0;
                            SetWindowTextA(st->hStatus, "Wire connected!");
                            InvalidateRect(hwnd, nullptr, FALSE);
                        }
                        return 0;
                    }
                }
            }
        }

        // Check component hit (toggle button / increment pot / drag)
        for (auto& c : st->sim->componentsMut()) {
            if (std::abs(mx - c.x) <= 36 && std::abs(my - c.y) <= 24) {
                if (c.type == CompType::PushButton) {
                    st->sim->toggleButton(c.id);
                    SetWindowTextA(st->hStatus, c.closed ? "Switch CLOSED (conducting)" : "Switch OPEN");
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                if (c.type == CompType::Potentiometer) {
                    double next = c.value + 0.2;
                    if (next > 0.95) next = 0.1;
                    st->sim->setPotentiometer(c.id, next);
                    char buf[64];
                    std::snprintf(buf, sizeof(buf), "Potentiometer wiper: %d%%", static_cast<int>(next * 100));
                    SetWindowTextA(st->hStatus, buf);
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                st->draggingComp = c.id;
                SetCapture(hwnd);
                return 0;
            }
        }
        return 0;
    }
    case WM_MOUSEMOVE:
        if (st && st->sim && st->draggingComp != 0 && (wParam & MK_LBUTTON)) {
            int mx = static_cast<int>(static_cast<short>(LOWORD(lParam)));
            int my = static_cast<int>(static_cast<short>(HIWORD(lParam)));
            for (auto& c : st->sim->componentsMut()) {
                if (c.id == st->draggingComp) {
                    c.x = std::clamp(mx, 45, 760);
                    c.y = std::clamp(my, 45, 320);
                    InvalidateRect(hwnd, nullptr, FALSE);
                    break;
                }
            }
        }
        return 0;
    case WM_LBUTTONUP:
        if (st && st->draggingComp != 0) {
            st->draggingComp = 0;
            ReleaseCapture();
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);

        HDC memDC = CreateCompatibleDC(hdc);
        HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
        HGDIOBJ oldBmp = SelectObject(memDC, bmp);

        // Dark engineering grid background (#0F172A)
        HBRUSH bg = CreateSolidBrush(RGB(15, 23, 42));
        FillRect(memDC, &rc, bg);
        DeleteObject(bg);

        HPEN gridPen = CreatePen(PS_SOLID, 1, RGB(30, 41, 59));
        HPEN oldPen = static_cast<HPEN>(SelectObject(memDC, gridPen));
        for (int gx = 0; gx < rc.right; gx += 24) {
            MoveToEx(memDC, gx, 0, nullptr); LineTo(memDC, gx, rc.bottom);
        }
        for (int gy = 0; gy < rc.bottom - 110; gy += 24) {
            MoveToEx(memDC, 0, gy, nullptr); LineTo(memDC, rc.right, gy);
        }
        SelectObject(memDC, oldPen);
        DeleteObject(gridPen);

        if (st && st->sim) {
            SetBkMode(memDC, TRANSPARENT);
            HFONT oldF = static_cast<HFONT>(SelectObject(memDC, st->hFontMono));

            auto findComp = [&](int cid) -> const CircuitComp* {
                for (const auto& c : st->sim->components()) if (c.id == cid) return &c;
                return nullptr;
            };

            // Draw wires colored by live voltage
            for (const auto& w : st->sim->wires()) {
                const CircuitComp* ca = findComp(w.fromCompId);
                const CircuitComp* cb = findComp(w.toCompId);
                if (!ca || !cb) continue;
                POINT pa = getPinScreenPos(*ca, w.fromPin);
                POINT pb = getPinScreenPos(*cb, w.toPin);
                double nv = st->sim->nodeVoltage(w.nodeId);
                HPEN wPen = CreatePen(PS_SOLID, 3, voltageColor(nv));
                HPEN op = static_cast<HPEN>(SelectObject(memDC, wPen));
                MoveToEx(memDC, pa.x, pa.y, nullptr);
                LineTo(memDC, pb.x, pa.y);
                LineTo(memDC, pb.x, pb.y);
                SelectObject(memDC, op);
                DeleteObject(wPen);
            }

            // Draw components
            for (const auto& c : st->sim->components()) {
                RECT box = {c.x - 36, c.y - 20, c.x + 36, c.y + 20};
                COLORREF fill = RGB(30, 41, 59);
                COLORREF edge = RGB(100, 116, 139);
                if (c.type == CompType::Led && c.lastCurrentMa > 1.0) {
                    int glow = std::min(255, static_cast<int>(80 + c.lastCurrentMa * 6));
                    fill = RGB(0, glow / 2, glow);
                    edge = RGB(56, 189, 248);
                } else if (c.type == CompType::PushButton && c.closed) {
                    fill = RGB(22, 101, 52);
                    edge = RGB(74, 222, 128);
                } else if (c.type == CompType::McuPin) {
                    fill = RGB(30, 58, 138);
                    edge = RGB(96, 165, 250);
                }

                HBRUSH cBr = CreateSolidBrush(fill);
                HPEN cPen = CreatePen(PS_SOLID, 2, edge);
                HGDIOBJ ob = SelectObject(memDC, cBr);
                HGDIOBJ op = SelectObject(memDC, cPen);
                RoundRect(memDC, box.left, box.top, box.right, box.bottom, 8, 8);
                SelectObject(memDC, ob);
                SelectObject(memDC, op);
                DeleteObject(cBr);
                DeleteObject(cPen);

                if (c.type == CompType::DcMotor) {
                    int rx = c.x + static_cast<int>(12.0 * std::cos(c.rotorAngle));
                    int ry = c.y + static_cast<int>(12.0 * std::sin(c.rotorAngle));
                    HPEN mPen = CreatePen(PS_SOLID, 2, RGB(250, 204, 21));
                    HPEN omp = static_cast<HPEN>(SelectObject(memDC, mPen));
                    MoveToEx(memDC, c.x, c.y, nullptr);
                    LineTo(memDC, rx, ry);
                    SelectObject(memDC, omp);
                    DeleteObject(mPen);
                }

                SetTextColor(memDC, RGB(226, 232, 240));
                DrawTextA(memDC, c.label.c_str(), -1, &box, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

                char info[48];
                if (c.type == CompType::Led || c.type == CompType::Resistor || c.type == CompType::DcMotor) {
                    std::snprintf(info, sizeof(info), "%.2fV / %.1fmA", c.lastVoltage, c.lastCurrentMa);
                } else {
                    std::snprintf(info, sizeof(info), "%.2fV", c.lastVoltage);
                }
                RECT ir = {c.x - 52, c.y - 36, c.x + 52, c.y - 21};
                SetTextColor(memDC, RGB(148, 163, 184));
                DrawTextA(memDC, info, -1, &ir, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

                // Pins
                for (size_t p = 0; p < c.pinNodes.size(); ++p) {
                    POINT pp = getPinScreenPos(c, static_cast<int>(p));
                    HBRUSH pBr = CreateSolidBrush(RGB(248, 250, 252));
                    HGDIOBJ opb = SelectObject(memDC, pBr);
                    Ellipse(memDC, pp.x - 4, pp.y - 4, pp.x + 5, pp.y + 5);
                    SelectObject(memDC, opb);
                    DeleteObject(pBr);
                }
            }

            // Bottom 2-Channel Live Oscilloscope
            int scopeTop = rc.bottom - 108;
            RECT scRect = {0, scopeTop, rc.right, rc.bottom};
            HBRUSH scBg = CreateSolidBrush(RGB(8, 12, 24));
            FillRect(memDC, &scRect, scBg);
            DeleteObject(scBg);

            HPEN divPen = CreatePen(PS_SOLID, 1, RGB(51, 65, 85));
            HPEN odp = static_cast<HPEN>(SelectObject(memDC, divPen));
            MoveToEx(memDC, 0, scopeTop, nullptr); LineTo(memDC, rc.right, scopeTop);
            SelectObject(memDC, odp);
            DeleteObject(divPen);

            SetTextColor(memDC, RGB(56, 189, 248));
            RECT stt = {10, scopeTop + 4, 420, scopeTop + 20};
            DrawTextA(memDC, "Oscilloscope  CH1: Source/MCU (Cyan)   CH2: Node/Cap (Gold)", -1, &stt, DT_LEFT | DT_SINGLELINE);

            const auto& hist = st->sim->scopeHistory();
            if (hist.size() > 1) {
                auto plotCh = [&](bool ch1, COLORREF col) {
                    HPEN chPen = CreatePen(PS_SOLID, 2, col);
                    HPEN ocp = static_cast<HPEN>(SelectObject(memDC, chPen));
                    for (size_t i = 0; i < hist.size(); ++i) {
                        int sx = 10 + static_cast<int>((static_cast<double>(i) / 160.0) * (rc.right - 20));
                        double v = ch1 ? hist[i].ch1V : hist[i].ch2V;
                        int sy = rc.bottom - 12 - static_cast<int>(std::clamp(v / 5.5, 0.0, 1.0) * 70.0);
                        if (i == 0) MoveToEx(memDC, sx, sy, nullptr);
                        else LineTo(memDC, sx, sy);
                    }
                    SelectObject(memDC, ocp);
                    DeleteObject(chPen);
                };
                plotCh(true, RGB(56, 189, 248));
                plotCh(false, RGB(250, 204, 21));
            }
            SelectObject(memDC, oldF);
        }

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

LRESULT CALLBACK CktDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<CktDlgState*>(GetWindowLongPtrA(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_CREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTA*>(lParam);
        st = reinterpret_cast<CktDlgState*>(cs->lpCreateParams);
        st->hwnd = hwnd;
        SetWindowLongPtrA(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
        st->hFont = CreateFontA(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                CLEARTYPE_QUALITY, DEFAULT_PITCH, "Segoe UI");
        st->hFontMono = CreateFontA(-11, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                    DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                    CLEARTYPE_QUALITY, FIXED_PITCH, "Consolas");
        auto setF = [&](HWND h) { SendMessageA(h, WM_SETFONT, reinterpret_cast<WPARAM>(st->hFont), TRUE); };

        st->hPreset = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
                                    12, 10, 240, 200, hwnd, reinterpret_cast<HMENU>(IDC_CKT_PRESET), nullptr, nullptr);
        setF(st->hPreset);
        for (const auto& p : CircuitSimulator::presetNames()) {
            SendMessageA(st->hPreset, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(p.c_str()));
        }
        SendMessageA(st->hPreset, CB_SETCURSEL, 0, 0);

        st->hAddType = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
                                     258, 10, 120, 220, hwnd, reinterpret_cast<HMENU>(IDC_CKT_ADD_TYPE), nullptr, nullptr);
        setF(st->hAddType);
        const CompType addList[] = {CompType::Resistor, CompType::Led, CompType::Capacitor,
                                    CompType::PushButton, CompType::Potentiometer, CompType::Vcc5V,
                                    CompType::Ground, CompType::McuPin, CompType::DcMotor, CompType::Buzzer,
                                    CompType::LogicAnd, CompType::LogicOr, CompType::LogicXor};
        for (CompType ct : addList) {
            SendMessageA(st->hAddType, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(CircuitSimulator::compTypeName(ct)));
        }
        SendMessageA(st->hAddType, CB_SETCURSEL, 0, 0);

        HWND bAdd = CreateWindowA("BUTTON", "+ Add Part", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 384, 8, 72, 26, hwnd, reinterpret_cast<HMENU>(IDC_CKT_ADD_BTN), nullptr, nullptr); setF(bAdd);
        HWND bWire = CreateWindowA("BUTTON", "Wire Mode", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 462, 8, 72, 26, hwnd, reinterpret_cast<HMENU>(IDC_CKT_WIRE_BTN), nullptr, nullptr); setF(bWire);
        HWND bClr = CreateWindowA("BUTTON", "Clear", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 540, 8, 54, 26, hwnd, reinterpret_cast<HMENU>(IDC_CKT_CLEAR_BTN), nullptr, nullptr); setF(bClr);
        HWND bSav = CreateWindowA("BUTTON", "Save .bopckt", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 600, 8, 82, 26, hwnd, reinterpret_cast<HMENU>(IDC_CKT_SAVE_BTN), nullptr, nullptr); setF(bSav);
        HWND bLoad = CreateWindowA("BUTTON", "Load .bopckt", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 688, 8, 84, 26, hwnd, reinterpret_cast<HMENU>(IDC_CKT_LOAD_BTN), nullptr, nullptr); setF(bLoad);
        HWND bCls = CreateWindowA("BUTTON", "Close", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, 780, 8, 70, 26, hwnd, reinterpret_cast<HMENU>(IDC_CKT_CLOSE_BTN), nullptr, nullptr); setF(bCls);

        st->hCanvas = CreateWindowExA(WS_EX_CLIENTEDGE, "BopCoreCircuitCanvas", "",
                                      WS_CHILD | WS_VISIBLE, 12, 42, 838, 440,
                                      hwnd, nullptr, nullptr, nullptr);
        SetWindowLongPtrA(st->hCanvas, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));

        st->hStatus = CreateWindowA("STATIC", "Tip: Click switches to toggle, drag parts to arrange, or switch presets to explore live MNA physics.",
                                    WS_CHILD | WS_VISIBLE, 12, 488, 838, 20, hwnd, reinterpret_cast<HMENU>(IDC_CKT_STATUS), nullptr, nullptr);
        setF(st->hStatus);

        SetTimer(hwnd, TIMER_CKT_STEP, 33, nullptr);
        return 0;
    }
    case WM_TIMER:
        if (wParam == TIMER_CKT_STEP && st && st->sim) {
            uint32_t gpio = 0xFFu;
            uint32_t dac = 2048;
            if (st->engine) {
                // Read GPIO0 IOPIN0 or general register 0 bitmask
                uint32_t io = st->engine->readMem32(0xE0028000u);
                if (io != 0) gpio = io;
            }
            if (st->bridge) {
                dac = st->bridge->readBridgeReg(0x30);
            }
            st->sim->step(0.033, gpio, dac, st->bridge);
            InvalidateRect(st->hCanvas, nullptr, FALSE);
        }
        return 0;
    case WM_COMMAND: {
        int id = LOWORD(wParam), code = HIWORD(wParam);
        if (id == IDC_CKT_PRESET && code == CBN_SELCHANGE) {
            int sel = static_cast<int>(SendMessageA(st->hPreset, CB_GETCURSEL, 0, 0));
            st->sim->loadPreset(std::max(0, sel));
            InvalidateRect(st->hCanvas, nullptr, FALSE);
        } else if (id == IDC_CKT_ADD_BTN) {
            const CompType addList[] = {CompType::Resistor, CompType::Led, CompType::Capacitor,
                                        CompType::PushButton, CompType::Potentiometer, CompType::Vcc5V,
                                        CompType::Ground, CompType::McuPin, CompType::DcMotor, CompType::Buzzer,
                                        CompType::LogicAnd, CompType::LogicOr, CompType::LogicXor};
            int sel = static_cast<int>(SendMessageA(st->hAddType, CB_GETCURSEL, 0, 0));
            if (sel >= 0 && sel < 13) {
                CompType ct = addList[sel];
                int n = static_cast<int>(st->sim->components().size());
                st->sim->addComponent(ct, "", 120 + (n % 5) * 110, 90 + (n / 5) * 90,
                                      ct == CompType::Capacitor ? 100e-6 : 1000.0);
                InvalidateRect(st->hCanvas, nullptr, FALSE);
            }
        } else if (id == IDC_CKT_WIRE_BTN) {
            st->wireMode = !st->wireMode;
            st->wireStartComp = 0;
            SetWindowTextA(st->hStatus, st->wireMode ? "WIRE MODE ON: Click pin A, then click pin B." : "Wire Mode OFF.");
        } else if (id == IDC_CKT_CLEAR_BTN) {
            st->sim->clear();
            InvalidateRect(st->hCanvas, nullptr, FALSE);
        } else if (id == IDC_CKT_SAVE_BTN) {
            char path[MAX_PATH] = "circuit.bopckt";
            OPENFILENAMEA ofn{};
            ofn.lStructSize = sizeof(ofn);
            ofn.hwndOwner = hwnd;
            ofn.lpstrFilter = "BopCore Circuit (*.bopckt)\0*.bopckt\0All Files (*.*)\0*.*\0";
            ofn.lpstrFile = path;
            ofn.nMaxFile = MAX_PATH;
            ofn.lpstrDefExt = "bopckt";
            ofn.Flags = OFN_OVERWRITEPROMPT;
            if (GetSaveFileNameA(&ofn)) {
                std::ofstream out(path, std::ios::binary | std::ios::trunc);
                out << st->sim->toJson();
                SetWindowTextA(st->hStatus, (std::string("Saved circuit to ") + path).c_str());
            }
        } else if (id == IDC_CKT_LOAD_BTN) {
            char path[MAX_PATH] = "";
            OPENFILENAMEA ofn{};
            ofn.lStructSize = sizeof(ofn);
            ofn.hwndOwner = hwnd;
            ofn.lpstrFilter = "BopCore Circuit (*.bopckt)\0*.bopckt\0All Files (*.*)\0*.*\0";
            ofn.lpstrFile = path;
            ofn.nMaxFile = MAX_PATH;
            ofn.Flags = OFN_FILEMUSTEXIST;
            if (GetOpenFileNameA(&ofn)) {
                std::ifstream in(path, std::ios::binary);
                std::string json((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                if (st->sim->fromJson(json)) {
                    SetWindowTextA(st->hStatus, (std::string("Loaded circuit from ") + path).c_str());
                    InvalidateRect(st->hCanvas, nullptr, FALSE);
                } else {
                    SetWindowTextA(st->hStatus, "Failed to parse .bopckt file.");
                }
            }
        } else if (id == IDC_CKT_CLOSE_BTN) {
            st->done = true;
            DestroyWindow(hwnd);
        }
        return 0;
    }
    case WM_CLOSE:
        st->done = true;
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        KillTimer(hwnd, TIMER_CKT_STEP);
        if (st->hFont) DeleteObject(st->hFont);
        if (st->hFontMono) DeleteObject(st->hFontMono);
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

} // namespace

void showCircuitStudioDialog(HWND parent, HINSTANCE hInst, CircuitSimulator* sim,
                             IMcuEngine* engine, BridgeManager* bridge) {
    static bool reg = false;
    if (!reg) {
        WNDCLASSA wc{};
        wc.lpfnWndProc = CktDlgProc;
        wc.hInstance = hInst;
        wc.lpszClassName = "BopCoreCircuitDlg";
        wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        wc.hIcon = LoadIconA(hInst, MAKEINTRESOURCEA(1));
        RegisterClassA(&wc);

        WNDCLASSA wc2{};
        wc2.lpfnWndProc = CktCanvasProc;
        wc2.hInstance = hInst;
        wc2.lpszClassName = "BopCoreCircuitCanvas";
        wc2.hCursor = LoadCursorA(nullptr, IDC_CROSS);
        RegisterClassA(&wc2);
        reg = true;
    }

    CktDlgState st;
    st.sim = sim;
    st.engine = engine;
    st.bridge = bridge;
    RECT pr{};
    GetWindowRect(parent, &pr);
    int w = 876, h = 552;
    EnableWindow(parent, FALSE);
    HWND hwnd = CreateWindowExA(WS_EX_DLGMODALFRAME, "BopCoreCircuitDlg",
                                "BopCore - Interactive Circuit & MNA Physics Studio",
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
}

} // namespace bopcore

