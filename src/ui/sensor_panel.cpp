#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>

#include "sensor_panel.h"
#include "../bridge/usb_driver_hub.h"

#include <cmath>
#include <sstream>

namespace bopcore {

namespace {

// ============================================================================
// Sensors & Host Hardware Bridge Studio Dialog
// ============================================================================
enum {
    IDC_SENS_WAVE = 5001,
    IDC_SENS_TEMP,
    IDC_SENS_HUM,
    IDC_SENS_IR,
    IDC_SENS_TOF,
    IDC_SENS_LUX,
    IDC_SENS_POT,
    IDC_SENS_TEMP_VAL,
    IDC_SENS_HUM_VAL,
    IDC_SENS_IR_VAL,
    IDC_SENS_TOF_VAL,
    IDC_SENS_LUX_VAL,
    IDC_SENS_POT_VAL,
    IDC_SENS_MIC_BTN,
    IDC_SENS_DAC_BTN,
    IDC_SENS_TONE_BTN,
    IDC_SENS_CAM_BTN,
    IDC_SENS_WIFI_BTN,
    IDC_SENS_WIFI_INET,
    IDC_SENS_BLE_BTN,
    IDC_SENS_IR_REMOTE,
    IDC_SENS_LOG,
    IDC_SENS_CLOSE,
    TIMER_SENS_POLL = 5099
};

struct SensorDlgState {
    BridgeManager* bridge = nullptr;
    HWND hwnd = nullptr;
    HWND hWave = nullptr;
    HWND sTemp = nullptr, sHum = nullptr, sIr = nullptr, sTof = nullptr, sLux = nullptr, sPot = nullptr;
    HWND vTemp = nullptr, vHum = nullptr, vIr = nullptr, vTof = nullptr, vLux = nullptr, vPot = nullptr;
    HWND chkWifiInet = nullptr;
    HWND hLog = nullptr;
    HFONT hFont = nullptr;
    bool done = false;
    bool updating = false;
};

void syncSlidersFromBridge(SensorDlgState* st) {
    if (!st->bridge) return;
    st->updating = true;
    SensorSnapshot s = st->bridge->snapshot();
    SendMessageA(st->sTemp, TBM_SETPOS, TRUE, static_cast<LPARAM>(s.tempC + 40.0));
    SendMessageA(st->sHum, TBM_SETPOS, TRUE, static_cast<LPARAM>(s.humidityPct));
    SendMessageA(st->sIr, TBM_SETPOS, TRUE, static_cast<LPARAM>(s.irProximity));
    SendMessageA(st->sTof, TBM_SETPOS, TRUE, static_cast<LPARAM>(s.tofDistanceMm));
    SendMessageA(st->sLux, TBM_SETPOS, TRUE, static_cast<LPARAM>(s.lightLux));
    SendMessageA(st->sPot, TBM_SETPOS, TRUE, static_cast<LPARAM>(s.potMv));

    char b[64];
    std::snprintf(b, sizeof(b), "%.1f C", s.tempC); SetWindowTextA(st->vTemp, b);
    std::snprintf(b, sizeof(b), "%.1f %%", s.humidityPct); SetWindowTextA(st->vHum, b);
    std::snprintf(b, sizeof(b), "%u", s.irProximity); SetWindowTextA(st->vIr, b);
    std::snprintf(b, sizeof(b), "%u mm", s.tofDistanceMm); SetWindowTextA(st->vTof, b);
    std::snprintf(b, sizeof(b), "%u lx", s.lightLux); SetWindowTextA(st->vLux, b);
    std::snprintf(b, sizeof(b), "%u mV (ADC:%u)", s.potMv, s.micAdc); SetWindowTextA(st->vPot, b);
    st->updating = false;
}

void pushSlidersToBridge(SensorDlgState* st) {
    if (st->updating || !st->bridge) return;
    SensorSnapshot s = st->bridge->snapshot();
    s.tempC = static_cast<double>(SendMessageA(st->sTemp, TBM_GETPOS, 0, 0)) - 40.0;
    s.humidityPct = static_cast<double>(SendMessageA(st->sHum, TBM_GETPOS, 0, 0));
    s.irProximity = static_cast<uint32_t>(SendMessageA(st->sIr, TBM_GETPOS, 0, 0));
    s.tofDistanceMm = static_cast<uint32_t>(SendMessageA(st->sTof, TBM_GETPOS, 0, 0));
    s.lightLux = static_cast<uint32_t>(SendMessageA(st->sLux, TBM_GETPOS, 0, 0));
    s.potMv = static_cast<uint32_t>(SendMessageA(st->sPot, TBM_GETPOS, 0, 0));
    s.wifiAllowedInternet = (SendMessageA(st->chkWifiInet, BM_GETCHECK, 0, 0) == BST_CHECKED);
    st->bridge->setManualValues(s);
    syncSlidersFromBridge(st);
}

LRESULT CALLBACK SensorDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<SensorDlgState*>(GetWindowLongPtrA(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_CREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTA*>(lParam);
        st = reinterpret_cast<SensorDlgState*>(cs->lpCreateParams);
        st->hwnd = hwnd;
        SetWindowLongPtrA(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
        st->hFont = CreateFontA(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                CLEARTYPE_QUALITY, DEFAULT_PITCH, "Segoe UI");
        auto setF = [&](HWND h) { SendMessageA(h, WM_SETFONT, reinterpret_cast<WPARAM>(st->hFont), TRUE); };

        HWND lW = CreateWindowA("STATIC", "Virtual Sensor Waveform Mode:", WS_CHILD | WS_VISIBLE, 14, 14, 210, 20, hwnd, nullptr, nullptr, nullptr); setF(lW);
        st->hWave = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 226, 10, 170, 160, hwnd, reinterpret_cast<HMENU>(IDC_SENS_WAVE), nullptr, nullptr); setF(st->hWave);
        const char* modes[] = {"Manual Sliders", "Sine Wave", "Triangle Wave", "Square Wave", "Random Noise"};
        for (const char* m : modes) SendMessageA(st->hWave, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(m));
        SendMessageA(st->hWave, CB_SETCURSEL, static_cast<int>(st->bridge->snapshot().waveMode), 0);

        auto addSlider = [&](const char* title, int y, int idS, int idV, int minR, int maxR, HWND& outS, HWND& outV) {
            HWND lbl = CreateWindowA("STATIC", title, WS_CHILD | WS_VISIBLE, 14, y + 4, 145, 20, hwnd, nullptr, nullptr, nullptr); setF(lbl);
            outS = CreateWindowA(TRACKBAR_CLASSA, "", WS_CHILD | WS_VISIBLE | TBS_AUTOTICKS, 165, y, 310, 28, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(idS)), nullptr, nullptr);
            SendMessageA(outS, TBM_SETRANGE, TRUE, MAKELPARAM(minR, maxR));
            outV = CreateWindowA("STATIC", "-", WS_CHILD | WS_VISIBLE, 485, y + 4, 145, 20, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(idV)), nullptr, nullptr); setF(outV);
        };

        addSlider("Temperature (-40..125 C):", 48, IDC_SENS_TEMP, IDC_SENS_TEMP_VAL, 0, 165, st->sTemp, st->vTemp);
        addSlider("Humidity (0..100 %):", 82, IDC_SENS_HUM, IDC_SENS_HUM_VAL, 0, 100, st->sHum, st->vHum);
        addSlider("IR Proximity (0..1023):", 116, IDC_SENS_IR, IDC_SENS_IR_VAL, 0, 1023, st->sIr, st->vIr);
        addSlider("ToF Distance (20..4000):", 150, IDC_SENS_TOF, IDC_SENS_TOF_VAL, 20, 4000, st->sTof, st->vTof);
        addSlider("Ambient Light (Lux):", 184, IDC_SENS_LUX, IDC_SENS_LUX_VAL, 0, 2000, st->sLux, st->vLux);
        addSlider("Analog Pot / ADC (mV):", 218, IDC_SENS_POT, IDC_SENS_POT_VAL, 0, 3300, st->sPot, st->vPot);

        HWND bMic = CreateWindowA("BUTTON", "Toggle Mic -> ADC", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 14, 260, 145, 28, hwnd, reinterpret_cast<HMENU>(IDC_SENS_MIC_BTN), nullptr, nullptr); setF(bMic);
        HWND bDac = CreateWindowA("BUTTON", "Toggle DAC -> Speaker", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 168, 260, 165, 28, hwnd, reinterpret_cast<HMENU>(IDC_SENS_DAC_BTN), nullptr, nullptr); setF(bDac);
        HWND bTone = CreateWindowA("BUTTON", "Test 440Hz DAC Tone", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 342, 260, 150, 28, hwnd, reinterpret_cast<HMENU>(IDC_SENS_TONE_BTN), nullptr, nullptr); setF(bTone);
        HWND bIr = CreateWindowA("BUTTON", "Send IR NEC Key", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 500, 260, 130, 28, hwnd, reinterpret_cast<HMENU>(IDC_SENS_IR_REMOTE), nullptr, nullptr); setF(bIr);

        HWND bCam = CreateWindowA("BUTTON", "Probe Webcam -> CSI", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 14, 296, 145, 28, hwnd, reinterpret_cast<HMENU>(IDC_SENS_CAM_BTN), nullptr, nullptr); setF(bCam);
        HWND bWifi = CreateWindowA("BUTTON", "Probe Wi-Fi Socket", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 168, 296, 145, 28, hwnd, reinterpret_cast<HMENU>(IDC_SENS_WIFI_BTN), nullptr, nullptr); setF(bWifi);
        st->chkWifiInet = CreateWindowA("BUTTON", "Allow Internet", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 322, 300, 115, 20, hwnd, reinterpret_cast<HMENU>(IDC_SENS_WIFI_INET), nullptr, nullptr); setF(st->chkWifiInet);
        if (st->bridge->snapshot().wifiAllowedInternet) SendMessageA(st->chkWifiInet, BM_SETCHECK, BST_CHECKED, 0);
        HWND bBle = CreateWindowA("BUTTON", "Scan Bluetooth / BLE", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 444, 296, 186, 28, hwnd, reinterpret_cast<HMENU>(IDC_SENS_BLE_BTN), nullptr, nullptr); setF(bBle);

        st->hLog = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT",
                                   "Bridge MMIO mapped at 0xE0100000 (0x00=Temp, 0x04=Hum, 0x08=IR, 0x10=ToF, 0x28=Pot, 0x2C=MicADC, 0x30=DAC, 0x34=Cam, 0x38=Keys, 0x3C=WiFi, 0x40=BLE).",
                                   WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY | WS_VSCROLL,
                                   14, 336, 616, 86, hwnd, reinterpret_cast<HMENU>(IDC_SENS_LOG), nullptr, nullptr);
        setF(st->hLog);

        HWND bClose = CreateWindowA("BUTTON", "Close", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, 540, 430, 90, 28, hwnd, reinterpret_cast<HMENU>(IDC_SENS_CLOSE), nullptr, nullptr); setF(bClose);

        syncSlidersFromBridge(st);
        SetTimer(hwnd, TIMER_SENS_POLL, 150, nullptr);
        return 0;
    }
    case WM_TIMER:
        if (wParam == TIMER_SENS_POLL && st->bridge) {
            st->bridge->tick(0.15);
            syncSlidersFromBridge(st);
        }
        return 0;
    case WM_HSCROLL:
        pushSlidersToBridge(st);
        return 0;
    case WM_COMMAND: {
        int id = LOWORD(wParam);
        int code = HIWORD(wParam);
        if (id == IDC_SENS_WAVE && code == CBN_SELCHANGE) {
            int sel = static_cast<int>(SendMessageA(st->hWave, CB_GETCURSEL, 0, 0));
            st->bridge->setWaveMode(static_cast<WaveMode>(std::max(0, sel)));
        } else if (id == IDC_SENS_WIFI_INET) {
            pushSlidersToBridge(st);
        } else if (id == IDC_SENS_MIC_BTN) {
            bool next = !st->bridge->snapshot().micEnabled;
            SetWindowTextA(st->hLog, st->bridge->setMicEnabled(next).c_str());
        } else if (id == IDC_SENS_DAC_BTN) {
            bool next = !st->bridge->snapshot().dacSpeakerEnabled;
            SetWindowTextA(st->hLog, st->bridge->setDacSpeakerEnabled(next).c_str());
        } else if (id == IDC_SENS_TONE_BTN) {
            if (!st->bridge->snapshot().dacSpeakerEnabled) {
                st->bridge->setDacSpeakerEnabled(true);
            }
            for (int i = 0; i < 512; ++i) {
                double s = 2048.0 + 1800.0 * std::sin(2.0 * 3.14159265 * 440.0 * i / 16000.0);
                st->bridge->writeDacSample(static_cast<uint32_t>(s));
            }
            SetWindowTextA(st->hLog, "Sent 440 Hz sine burst through DAC -> host speakers.");
        } else if (id == IDC_SENS_IR_REMOTE) {
            st->bridge->triggerIrRemoteButton(0x00FFA25D);
            SetWindowTextA(st->hLog, "Injected NEC IR Remote Power button (0x00FFA25D) at bridge 0x0C.");
        } else if (id == IDC_SENS_CAM_BTN) {
            SetWindowTextA(st->hLog, st->bridge->probeCamera().c_str());
        } else if (id == IDC_SENS_WIFI_BTN) {
            pushSlidersToBridge(st);
            std::string host = st->bridge->snapshot().wifiAllowedInternet ? "example.com" : "127.0.0.1";
            SetWindowTextA(st->hLog, st->bridge->probeWifi(host, 80).c_str());
        } else if (id == IDC_SENS_BLE_BTN) {
            SetWindowTextA(st->hLog, st->bridge->scanBluetooth().c_str());
        } else if (id == IDC_SENS_CLOSE) {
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
        KillTimer(hwnd, TIMER_SENS_POLL);
        if (st->hFont) DeleteObject(st->hFont);
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

// ============================================================================
// USB & Serial Driver Hub Dialog
// ============================================================================
enum {
    IDC_DRV_LIST = 5201,
    IDC_DRV_REFRESH,
    IDC_DRV_INSTALL,
    IDC_DRV_OPEN,
    IDC_DRV_CLOSE
};

struct DriverDlgState {
    HWND hwnd = nullptr;
    HWND hList = nullptr;
    HFONT hFont = nullptr;
    bool done = false;
};

void populateDriverList(DriverDlgState* st) {
    ListView_DeleteAllItems(st->hList);
    auto devs = UsbDriverHub::scanConnectedDevices();
    for (size_t i = 0; i < devs.size(); ++i) {
        LVITEMA it{};
        it.mask = LVIF_TEXT;
        it.iItem = static_cast<int>(i);
        it.pszText = const_cast<char*>(devs[i].friendlyName.c_str());
        ListView_InsertItem(st->hList, &it);
        ListView_SetItemText(st->hList, static_cast<int>(i), 1, const_cast<char*>(devs[i].vidPid.c_str()));
        ListView_SetItemText(st->hList, static_cast<int>(i), 2, const_cast<char*>(devs[i].comPort.c_str()));
        ListView_SetItemText(st->hList, static_cast<int>(i), 3, const_cast<char*>(devs[i].driverHint.c_str()));
    }
}

LRESULT CALLBACK DriverDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<DriverDlgState*>(GetWindowLongPtrA(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_CREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTA*>(lParam);
        st = reinterpret_cast<DriverDlgState*>(cs->lpCreateParams);
        st->hwnd = hwnd;
        SetWindowLongPtrA(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
        st->hFont = CreateFontA(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                CLEARTYPE_QUALITY, DEFAULT_PITCH, "Segoe UI");
        auto setF = [&](HWND h) { SendMessageA(h, WM_SETFONT, reinterpret_cast<WPARAM>(st->hFont), TRUE); };

        HWND hdr = CreateWindowA("STATIC", "Connected Windows USB, Sensor & Serial Ports (Auto-Detects FTDI, CP210x, CH340, ST-Link, RP2040, ESP32, Arduino):",
                                 WS_CHILD | WS_VISIBLE, 14, 12, 760, 20, hwnd, nullptr, nullptr, nullptr);
        setF(hdr);

        st->hList = CreateWindowExA(WS_EX_CLIENTEDGE, WC_LISTVIEWA, "",
                                    WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL,
                                    14, 38, 760, 320, hwnd, reinterpret_cast<HMENU>(IDC_DRV_LIST), nullptr, nullptr);
        setF(st->hList);
        ListView_SetExtendedListViewStyle(st->hList, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
        const char* cols[] = {"Device Name", "VID / PID", "COM Port", "Driver / Bridge Recommendation"};
        const int widths[] = {270, 140, 80, 250};
        for (int i = 0; i < 4; ++i) {
            LVCOLUMNA c{};
            c.mask = LVCF_TEXT | LVCF_WIDTH;
            c.pszText = const_cast<char*>(cols[i]);
            c.cx = widths[i];
            ListView_InsertColumn(st->hList, i, &c);
        }

        HWND bRef = CreateWindowA("BUTTON", "Refresh Devices", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 14, 372, 130, 30, hwnd, reinterpret_cast<HMENU>(IDC_DRV_REFRESH), nullptr, nullptr); setF(bRef);
        HWND bInst = CreateWindowA("BUTTON", "Run USB Driver Helper", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 154, 372, 175, 30, hwnd, reinterpret_cast<HMENU>(IDC_DRV_INSTALL), nullptr, nullptr); setF(bInst);
        HWND bOpen = CreateWindowA("BUTTON", "Open Drivers Folder", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 338, 372, 155, 30, hwnd, reinterpret_cast<HMENU>(IDC_DRV_OPEN), nullptr, nullptr); setF(bOpen);
        HWND bClose = CreateWindowA("BUTTON", "Close", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, 686, 372, 88, 30, hwnd, reinterpret_cast<HMENU>(IDC_DRV_CLOSE), nullptr, nullptr); setF(bClose);

        populateDriverList(st);
        return 0;
    }
    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (id == IDC_DRV_REFRESH) {
            populateDriverList(st);
        } else if (id == IDC_DRV_INSTALL) {
            std::string dir = UsbDriverHub::driverDirectory();
            std::string ps1 = dir + "\\install_usb_drivers.ps1";
            if (GetFileAttributesA(ps1.c_str()) == INVALID_FILE_ATTRIBUTES) {
                ps1 = "windows\\drivers\\install_usb_drivers.ps1";
            }
            std::string args = "-NoExit -ExecutionPolicy Bypass -File \"" + ps1 + "\"";
            ShellExecuteA(hwnd, "open", "powershell.exe", args.c_str(), nullptr, SW_SHOW);
        } else if (id == IDC_DRV_OPEN) {
            std::string dir = UsbDriverHub::driverDirectory();
            if (GetFileAttributesA(dir.c_str()) == INVALID_FILE_ATTRIBUTES) dir = "windows\\drivers";
            ShellExecuteA(hwnd, "explore", dir.c_str(), nullptr, nullptr, SW_SHOW);
        } else if (id == IDC_DRV_CLOSE) {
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
        if (st->hFont) DeleteObject(st->hFont);
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

} // namespace

void showSensorBridgeDialog(HWND parent, HINSTANCE hInst, BridgeManager* bridge) {
    static bool reg = false;
    if (!reg) {
        WNDCLASSA wc{};
        wc.lpfnWndProc = SensorDlgProc;
        wc.hInstance = hInst;
        wc.lpszClassName = "BopCoreSensorDlg";
        wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        wc.hIcon = LoadIconA(hInst, MAKEINTRESOURCEA(1));
        RegisterClassA(&wc);
        reg = true;
    }
    SensorDlgState st;
    st.bridge = bridge;
    RECT pr{};
    GetWindowRect(parent, &pr);
    int w = 660, h = 505;
    EnableWindow(parent, FALSE);
    HWND hwnd = CreateWindowExA(WS_EX_DLGMODALFRAME, "BopCoreSensorDlg",
                                "BopCore - Virtual Sensors & Host Hardware Bridge Studio",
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

void showDriverHubDialog(HWND parent, HINSTANCE hInst) {
    static bool reg = false;
    if (!reg) {
        WNDCLASSA wc{};
        wc.lpfnWndProc = DriverDlgProc;
        wc.hInstance = hInst;
        wc.lpszClassName = "BopCoreDriverDlg";
        wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        wc.hIcon = LoadIconA(hInst, MAKEINTRESOURCEA(1));
        RegisterClassA(&wc);
        reg = true;
    }
    DriverDlgState st;
    RECT pr{};
    GetWindowRect(parent, &pr);
    int w = 804, h = 454;
    EnableWindow(parent, FALSE);
    HWND hwnd = CreateWindowExA(WS_EX_DLGMODALFRAME, "BopCoreDriverDlg",
                                "BopCore - Windows USB Sensor & MCU Driver Hub",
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

