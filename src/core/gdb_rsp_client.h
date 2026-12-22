#pragma once
#include <cstdint>
#include <string>

namespace bopcore {

// Lightweight GDB Remote Serial Protocol (RSP) client for Renode, QEMU, simavr & gpsim.
class GdbRspClient {
public:
    GdbRspClient();
    ~GdbRspClient();

    bool connect(const std::string& host, uint16_t port);
    void disconnect();
    bool isConnected() const;

    bool sendRawCommand(const std::string& payload, std::string& outReply);
    bool step(std::string& outReply);
    bool readRegisters(std::string& outHex);
    bool setBreakpoint(uint32_t addr, bool enable);

    static std::string formatPacket(const std::string& payload);
    static uint8_t computeChecksum(const std::string& payload);

private:
    uintptr_t sock_ = static_cast<uintptr_t>(~0ULL);
    bool wsaInit_ = false;
};

} // namespace bopcore

