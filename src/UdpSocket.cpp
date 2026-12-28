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
#include "UdpSocket.h"

namespace coop {
static sockaddr_in ToAddr(Endpoint e) {
    sockaddr_in a {};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(static_cast<uint32_t>(e >> 16));
    a.sin_port = htons(static_cast<uint16_t>(e & 0xFFFF));
    return a;
}

std::unique_ptr<UdpSocket> UdpSocket::Open(uint16_t port, std::string& error) {
#ifdef _WIN32
    static const bool s_Started = [] { WSADATA d; return WSAStartup(MAKEWORD(2, 2), &d) == 0; }();
    if (!s_Started) { error = "Windows networking could not start."; return nullptr; }
#endif
    const SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) { error = "Could not open a network socket."; return nullptr; }
    const auto addr = ToAddr(port);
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
    return std::unique_ptr<UdpSocket>(new UdpSocket(static_cast<uintptr_t>(s)));
}

UdpSocket::~UdpSocket() { closesocket(static_cast<SOCKET>(m_Socket)); }

Endpoint UdpSocket::ParseAddress(const std::string& ipv4, uint16_t port) {
    in_addr a {};
    if (inet_pton(AF_INET, ipv4.c_str(), &a) != 1 || a.s_addr == 0) return 0;
    return (static_cast<Endpoint>(ntohl(a.s_addr)) << 16) | port;
}

void UdpSocket::Send(Endpoint to, const std::vector<uint8_t>& data) {
    const auto addr = ToAddr(to);
    sendto(static_cast<SOCKET>(m_Socket), reinterpret_cast<const char*>(data.data()), static_cast<int>(data.size()), 0,
           reinterpret_cast<const sockaddr*>(&addr), sizeof(addr));
}

void UdpSocket::Poll(const std::function<void(Endpoint, const uint8_t*, size_t)>& onPacket) {
    uint8_t buf[kMaxPacket + 1];
    for (int i = 0; i < 64; ++i) { // bounded, so a flood can't freeze the game
        sockaddr_in from {};
        SockLen len = sizeof(from);
        const auto n = recvfrom(static_cast<SOCKET>(m_Socket), reinterpret_cast<char*>(buf), sizeof(buf), 0,
                                reinterpret_cast<sockaddr*>(&from), &len);
        if (n <= 0) return;
        onPacket((static_cast<Endpoint>(ntohl(from.sin_addr.s_addr)) << 16) | ntohs(from.sin_port), buf, static_cast<size_t>(n));
    }
}
}
