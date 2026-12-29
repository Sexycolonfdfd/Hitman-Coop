// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mstcpip.h>
using SockLen = int;
#ifndef SIO_UDP_CONNRESET // missing from some Windows SDK setups
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using SOCKET = int;
using SockLen = socklen_t;
#define INVALID_SOCKET (-1)
#define closesocket close
#endif

#include "CodeSocket.h"

#include <cstring>

#include "CoopCore.h"

namespace cofl {
namespace {
constexpr uint32_t kTag = 0x4C464F43; // "COFL"
constexpr size_t kHead = 12;          // tag, then the mark
constexpr size_t kMax = 2048;

sockaddr_in ToAddr(uint32_t ip, uint16_t port) {
    sockaddr_in a {};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(ip);
    a.sin_port = htons(port);
    return a;
}
}

std::unique_ptr<CodeSocket> CodeSocket::Open(uint16_t port, const std::string& code, std::string& error) {
#ifdef _WIN32
    static const bool s_Started = [] { WSADATA d; return WSAStartup(MAKEWORD(2, 2), &d) == 0; }();
    if (!s_Started) { error = "Windows networking could not start."; return nullptr; }
#endif
    const SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) { error = "Could not open a network socket."; return nullptr; }
    int size = 1 << 20; // the NPC stream comes in bursts
    setsockopt(s, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&size), sizeof(size));
    setsockopt(s, SOL_SOCKET, SO_SNDBUF, reinterpret_cast<const char*>(&size), sizeof(size));
    const auto addr = ToAddr(0, port);
    if (bind(s, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0) {
        closesocket(s);
        error = "Port " + std::to_string(port) + " is already in use.";
        return nullptr;
    }
#ifdef _WIN32
    u_long nonBlocking = 1;
    ioctlsocket(s, FIONBIO, &nonBlocking);
    // Without this, a "port closed" reply makes the next receive call fail.
    BOOL report = FALSE;
    DWORD bytes = 0;
    WSAIoctl(s, SIO_UDP_CONNRESET, &report, sizeof(report), nullptr, 0, &bytes, nullptr, nullptr);
#else
    fcntl(s, F_SETFL, O_NONBLOCK);
#endif
    return std::unique_ptr<CodeSocket>(new CodeSocket(static_cast<uintptr_t>(s), Hash64(std::string(kVersion) + "|" + code)));
}

CodeSocket::~CodeSocket() { closesocket(static_cast<SOCKET>(m_Socket)); }

bool CodeSocket::ParseIp(const std::string& ipv4, uint32_t& out) {
    in_addr a {};
    if (inet_pton(AF_INET, ipv4.c_str(), &a) != 1 || a.s_addr == 0) return false;
    out = ntohl(a.s_addr);
    return true;
}

bool CodeSocket::SendTo(const coop::Endpoint& to, const uint8_t* data, size_t size) {
    if (size > kMax - kHead || to.IsRelay() || to.IsSteam()) return false;
    uint8_t buf[kMax];
    std::memcpy(buf, &kTag, 4);
    std::memcpy(buf + 4, &m_Mark, 8);
    std::memcpy(buf + kHead, data, size);
    const auto addr = ToAddr(to.ip, to.port);
    return sendto(static_cast<SOCKET>(m_Socket), reinterpret_cast<const char*>(buf), static_cast<int>(size + kHead), 0,
                  reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) == static_cast<int>(size + kHead);
}

int CodeSocket::RecvFrom(coop::Endpoint& from, uint8_t* buffer, size_t capacity) {
    uint8_t buf[kMax];
    for (int i = 0; i < 64; ++i) { // bounded, so a flood of junk can't hold the game up
        sockaddr_in addr {};
        SockLen len = sizeof(addr);
        const auto n = recvfrom(static_cast<SOCKET>(m_Socket), reinterpret_cast<char*>(buf), sizeof(buf), 0,
                                reinterpret_cast<sockaddr*>(&addr), &len);
        if (n < 0) return -1;
        const size_t size = static_cast<size_t>(n);
        if (size < kHead || std::memcmp(buf, &kTag, 4) != 0) continue;
        if (std::memcmp(buf + 4, &m_Mark, 8) != 0) { ++*m_WrongCode; continue; }
        if (size - kHead > capacity) continue;
        std::memcpy(buffer, buf + kHead, size - kHead);
        from = {};
        from.ip = ntohl(addr.sin_addr.s_addr);
        from.port = ntohs(addr.sin_port);
        return static_cast<int>(size - kHead);
    }
    return -1;
}
}
