#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <initguid.h>
#include <setupapi.h>
#include <devguid.h>

#include "usb_driver_hub.h"

#include <algorithm>
#include <cctype>

namespace bopcore {

namespace {

std::string upStr(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return s;
}

std::string getDevProp(HDEVINFO hDev, SP_DEVINFO_DATA* did, DWORD prop) {
    char buf[512]{};
    if (SetupDiGetDeviceRegistryPropertyA(hDev, did, prop, nullptr,
                                          reinterpret_cast<PBYTE>(buf), sizeof(buf), nullptr)) {
        return buf;
    }
    return "";
}

} // namespace

std::string UsbDriverHub::classifyVidPid(const std::string& hwId) {
    std::string u = upStr(hwId);
    if (u.find("VID_0403") != std::string::npos) return "FTDI USB-UART/I2C/SPI (VCP / WinUSB)";
    if (u.find("VID_10C4") != std::string::npos) return "Silicon Labs CP210x USB-UART";
    if (u.find("VID_1A86") != std::string::npos) return "WCH CH340/CH341 USB-UART/I2C";
    if (u.find("VID_0483") != std::string::npos) return "STMicroelectronics ST-Link / DFU";
    if (u.find("VID_2E8A") != std::string::npos) return "Raspberry Pi RP2040/RP2350 Pico";
    if (u.find("VID_303A") != std::string::npos) return "Espressif ESP32-S2/S3/C3 USB-JTAG";
    if (u.find("VID_2341") != std::string::npos) return "Arduino CDC-ACM Board";
    if (u.find("VID_1366") != std::string::npos) return "SEGGER J-Link";
    if (u.find("VID_04D8") != std::string::npos) return "Microchip PICkit / MCP2221";
    return "Generic USB / Inbox Driver";
}

std::vector<UsbDeviceInfo> UsbDriverHub::scanConnectedDevices() {
    std::vector<UsbDeviceInfo> out;
    const GUID* classes[] = {&GUID_DEVCLASS_PORTS, &GUID_DEVCLASS_USB};
    for (const GUID* g : classes) {
        HDEVINFO hDev = SetupDiGetClassDevsA(g, nullptr, nullptr, DIGCF_PRESENT);
        if (hDev == INVALID_HANDLE_VALUE) continue;

        SP_DEVINFO_DATA did{};
        did.cbSize = sizeof(did);
        for (DWORD i = 0; SetupDiEnumDeviceInfo(hDev, i, &did); ++i) {
            std::string name = getDevProp(hDev, &did, SPDRP_FRIENDLYNAME);
            if (name.empty()) name = getDevProp(hDev, &did, SPDRP_DEVICEDESC);
            std::string hwId = getDevProp(hDev, &did, SPDRP_HARDWAREID);
            if (name.empty() && hwId.empty()) continue;

            UsbDeviceInfo info;
            info.friendlyName = name;
            info.hardwareId = hwId;
            size_t vp = upStr(hwId).find("VID_");
            if (vp != std::string::npos && vp + 17 <= hwId.size()) {
                info.vidPid = hwId.substr(vp, 17);
            }
            size_t comPos = name.find("(COM");
            if (comPos != std::string::npos) {
                size_t endP = name.find(')', comPos);
                if (endP != std::string::npos) {
                    info.comPort = name.substr(comPos + 1, endP - comPos - 1);
                }
            }
            info.driverHint = classifyVidPid(hwId);
            out.push_back(info);
        }
        SetupDiDestroyDeviceInfoList(hDev);
    }
    return out;
}

std::vector<std::string> UsbDriverHub::scanComPorts() {
    std::vector<std::string> ports;
    for (const auto& d : scanConnectedDevices()) {
        if (!d.comPort.empty()) ports.push_back(d.comPort + " - " + d.friendlyName);
    }
    return ports;
}

std::string UsbDriverHub::driverDirectory() {
    char exePath[MAX_PATH]{};
    GetModuleFileNameA(nullptr, exePath, MAX_PATH);
    std::string p(exePath);
    size_t sl = p.find_last_of("\\/");
    if (sl != std::string::npos) p = p.substr(0, sl);
    return p + "\\Drivers";
}

} // namespace bopcore

