#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>

#include "gdb_rsp_client.h"

#include <cstdio>
#include <sstream>

namespace bopcore {

GdbRspClient::GdbRspClient() {
    WSADATA wsa{};
    wsaInit_ = (WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
}

GdbRspClient::~GdbRspClient() {
    disconnect();
    if (wsaInit_) WSACleanup();
}

uint8_t GdbRspClient::computeChecksum(const std::string& payload) {
    unsigned int sum = 0;
    for (unsigned char c : payload) sum = (sum + c) & 0xFFu;
    return static_cast<uint8_t>(sum);
}

std::string GdbRspClient::formatPacket(const std::string& payload) {
    char chk[3]{};
    std::snprintf(chk, sizeof(chk), "%02x", computeChecksum(payload));
    return "$" + payload + "#" + chk;
}

bool GdbRspClient::isConnected() const {
    return static_cast<SOCKET>(sock_) != INVALID_SOCKET;
}

bool GdbRspClient::connect(const std::string& host, uint16_t port) {
    disconnect();
    if (!wsaInit_) return false;

    SOCKET s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return false;

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    inet_pton(AF_INET, host.c_str(), &addr.sin_addr);

    if (::connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        closesocket(s);
        return false;
    }
    sock_ = static_cast<uintptr_t>(s);
    return true;
}

void GdbRspClient::disconnect() {
    if (isConnected()) {
        closesocket(static_cast<SOCKET>(sock_));
        sock_ = static_cast<uintptr_t>(INVALID_SOCKET);
    }
}

bool GdbRspClient::sendRawCommand(const std::string& payload, std::string& outReply) {
    if (!isConnected()) return false;
    std::string pkt = formatPacket(payload);
    SOCKET s = static_cast<SOCKET>(sock_);
    if (::send(s, pkt.c_str(), static_cast<int>(pkt.size()), 0) != static_cast<int>(pkt.size())) {
        return false;
    }

    outReply.clear();
    char ch = 0;
    bool inPacket = false;
    int checksumLeft = 0;
    while (::recv(s, &ch, 1, 0) == 1) {
        if (!inPacket) {
            if (ch == '$') inPacket = true;
            continue;
        }
        if (checksumLeft > 0) {
            if (--checksumLeft == 0) break;
            continue;
        }
        if (ch == '#') {
            checksumLeft = 2;
            continue;
        }
        outReply.push_back(ch);
    }
    ::send(s, "+", 1, 0);
    return true;
}

bool GdbRspClient::step(std::string& outReply) {
    return sendRawCommand("s", outReply);
}

bool GdbRspClient::readRegisters(std::string& outHex) {
    return sendRawCommand("g", outHex);
}

bool GdbRspClient::setBreakpoint(uint32_t addr, bool enable) {
    std::ostringstream ss;
    ss << (enable ? "Z0," : "z0,") << std::hex << addr << ",2";
    std::string reply;
    return sendRawCommand(ss.str(), reply) && reply == "OK";
}

} // namespace bopcore

