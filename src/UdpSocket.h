// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "CoopCore.h"

namespace cofl {
class UdpSocket {
public:
    static std::unique_ptr<UdpSocket> Open(uint16_t port, std::string& error); // port 0 = any
    static Endpoint ParseAddress(const std::string& ipv4, uint16_t port);      // 0 = invalid
    ~UdpSocket();
    void Send(Endpoint to, const std::vector<uint8_t>& data);
    void Poll(const std::function<void(Endpoint, const uint8_t*, size_t)>& onPacket);
private:
    explicit UdpSocket(uintptr_t s) : m_Socket(s) {}
    uintptr_t m_Socket;
};
}
