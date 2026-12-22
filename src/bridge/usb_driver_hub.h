#pragma once
#include <string>
#include <vector>

namespace bopcore {

struct UsbDeviceInfo {
    std::string friendlyName;
    std::string hardwareId;
    std::string vidPid;
    std::string driverHint;
    std::string comPort;
};

class UsbDriverHub {
public:
    static std::vector<UsbDeviceInfo> scanConnectedDevices();
    static std::vector<std::string> scanComPorts();
    static std::string classifyVidPid(const std::string& hwId);
    static std::string driverDirectory();
};

} // namespace bopcore

