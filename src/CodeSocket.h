// The network socket under the sync engine. Every datagram starts with a mark
// made from the join code and the mod's version; anything else is dropped
// before the engine sees it.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "coop/Socket.h" // from HITMAN Co-op by Jordan Rodrigues, see vendor/hitman-coop

namespace cofl {

class CodeSocket final : public coop::IDatagramSocket {
public:
    static std::unique_ptr<CodeSocket> Open(uint16_t port, const std::string& code, std::string& error); // port 0 = any
    static bool ParseIp(const std::string& ipv4, uint32_t& out);

    ~CodeSocket() override;
    bool SendTo(const coop::Endpoint& to, const uint8_t* data, size_t size) override;
    int RecvFrom(coop::Endpoint& from, uint8_t* buffer, size_t capacity) override;

    // Datagrams from this mod that carried another code or version.
    // Shared, because the engine deletes the socket when a link ends.
    std::shared_ptr<const uint32_t> WrongCode() const { return m_WrongCode; }

private:
    CodeSocket(uintptr_t s, uint64_t mark) : m_Socket(s), m_Mark(mark) {}
    uintptr_t m_Socket;
    uint64_t m_Mark;
    std::shared_ptr<uint32_t> m_WrongCode = std::make_shared<uint32_t>(0);
};

}
