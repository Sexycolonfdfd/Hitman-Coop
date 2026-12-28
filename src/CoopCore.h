// CoopFreelancer core: protocol, session, safety lock and target tracking.
// No game or OS dependencies, so all of it can be tested outside HITMAN.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace coop {

constexpr uint32_t kMagic = 0x4F433248; // "H2CO"
constexpr uint16_t kProtocolVersion = 1;
constexpr double kSendInterval = 0.05;  // 20 packets a second
constexpr double kPeerTimeout = 5.0;
constexpr size_t kMaxPacket = 1200;
constexpr size_t kMaxPlayerName = 24;
constexpr size_t kMaxActorName = 64;
constexpr size_t kMaxEventsPerPacket = 8;
constexpr size_t kMaxOutbox = 64;

struct Vec3 { float x = 0, y = 0, z = 0; };

inline float Distance(const Vec3& a, const Vec3& b) {
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

inline uint32_t Hash32(std::string_view s) {
    uint32_t h = 2166136261u;
    for (unsigned char c : s) { h ^= c; h *= 16777619u; }
    return h;
}

inline uint64_t Hash64(std::string_view s) {
    uint64_t h = 14695981039346656037ull;
    for (unsigned char c : s) { h ^= c; h *= 1099511628211ull; }
    return h;
}

// ---------------------------------------------------------------------------
// Safety lock: true only when the game's online host is this PC. Anything
// unknown, empty or public counts as "not private", so the lock fails closed.
// ---------------------------------------------------------------------------
inline bool IsLocalServer(std::string_view url) {
    std::string s;
    for (char c : url) s += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (const auto p = s.find("://"); p != std::string::npos) s = s.substr(p + 3);
    s = s.substr(0, s.find_first_of("/?#"));
    if (s.find('@') != std::string::npos) return false;
    if (s.rfind("[::1]", 0) == 0) return s.size() == 5 || s[5] == ':';
    s = s.substr(0, s.find(':'));
    if (s == "localhost") return true;

    int parts = 0;
    size_t i = 0;
    int first = -1;
    while (i <= s.size()) {
        const size_t dot = std::min(s.find('.', i), s.size());
        const std::string part = s.substr(i, dot - i);
        if (part.empty() || part.size() > 3) return false;
        int v = 0;
        for (char c : part) {
            if (c < '0' || c > '9') return false;
            v = v * 10 + (c - '0');
        }
        if (v > 255) return false;
        if (parts == 0) first = v;
        ++parts;
        i = dot + 1;
    }
    return parts == 4 && first == 127;
}

// ---------------------------------------------------------------------------
// Bounds-checked byte reader / writer (little endian on every platform we run)
// ---------------------------------------------------------------------------
class Writer {
public:
    template <class T> void Put(T v) {
        const auto* p = reinterpret_cast<const uint8_t*>(&v);
        data.insert(data.end(), p, p + sizeof(T));
    }
    void PutString(std::string_view s, size_t max) {
        s = s.substr(0, std::min(s.size(), max));
        Put<uint8_t>(static_cast<uint8_t>(s.size()));
        data.insert(data.end(), s.begin(), s.end());
    }
    std::vector<uint8_t> data;
};

class Reader {
public:
    Reader(const uint8_t* p, size_t n) : m_P(p), m_N(n) {}
    template <class T> T Get() {
        T v {};
        if (!m_Ok || m_N - m_Pos < sizeof(T)) { m_Ok = false; return v; }
        std::memcpy(&v, m_P + m_Pos, sizeof(T));
        m_Pos += sizeof(T);
        return v;
    }
    std::string GetString(size_t max) {
        const size_t n = Get<uint8_t>();
        if (!m_Ok || n > max || m_N - m_Pos < n) { m_Ok = false; return {}; }
        std::string s(reinterpret_cast<const char*>(m_P + m_Pos), n);
        m_Pos += n;
        // Never pass control characters on to the UI or the log.
        for (char& c : s) if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F) c = '?';
        return s;
    }
    Vec3 GetVec() {
        Vec3 v;
        v.x = Get<float>(); v.y = Get<float>(); v.z = Get<float>();
        if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) m_Ok = false;
        return v;
    }
    bool Done() const { return m_Ok && m_Pos == m_N; }
    bool Ok() const { return m_Ok; }
private:
    const uint8_t* m_P;
    size_t m_N;
    size_t m_Pos = 0;
    bool m_Ok = true;
};

enum class EventType : uint8_t { TargetDown = 1, Ping = 2 };

struct Event {
    uint32_t id = 0;
    EventType type = EventType::Ping;
    uint32_t sceneHash = 0;
    std::string name;
    Vec3 pos;
};

struct PlayerState {
    std::string name = "Player";
    uint32_t sceneHash = 0;   // 0 = not in a level
    Vec3 pos;
    bool hasSeed = false;
    int32_t seed = 0;
};

struct Packet {
    uint64_t codeHash = 0;
    uint32_t session = 0;
    uint32_t ackSession = 0;
    uint32_t seq = 0;
    uint32_t ackEvent = 0;
    bool isHost = false;
    bool goodbye = false;
    PlayerState state;
    std::vector<Event> events;
};

inline std::vector<uint8_t> Encode(const Packet& p) {
    Writer w;
    w.Put(kMagic);
    w.Put(kProtocolVersion);
    w.Put(p.codeHash);
    w.Put(p.session);
    w.Put(p.ackSession);
    w.Put(p.seq);
    w.Put(p.ackEvent);
    w.Put<uint8_t>((p.isHost ? 1 : 0) | (p.goodbye ? 2 : 0) | (p.state.hasSeed ? 4 : 0));
    w.PutString(p.state.name, kMaxPlayerName);
    w.Put(p.state.sceneHash);
    w.Put(p.state.pos.x); w.Put(p.state.pos.y); w.Put(p.state.pos.z);
    w.Put(p.state.seed);
    const size_t n = std::min(p.events.size(), kMaxEventsPerPacket);
    w.Put<uint8_t>(static_cast<uint8_t>(n));
    for (size_t i = 0; i < n; ++i) {
        const auto& e = p.events[i];
        w.Put(e.id);
        w.Put(static_cast<uint8_t>(e.type));
        w.Put(e.sceneHash);
        w.PutString(e.name, kMaxActorName);
        w.Put(e.pos.x); w.Put(e.pos.y); w.Put(e.pos.z);
    }
    return std::move(w.data);
}

enum class DecodeError { None, NotOurs, WrongVersion, Malformed };

inline DecodeError Decode(const uint8_t* data, size_t size, Packet& out) {
    if (size > kMaxPacket) return DecodeError::Malformed;
    Reader r(data, size);
    if (r.Get<uint32_t>() != kMagic) return DecodeError::NotOurs;
    if (r.Get<uint16_t>() != kProtocolVersion) return r.Ok() ? DecodeError::WrongVersion : DecodeError::Malformed;
    Packet p;
    p.codeHash = r.Get<uint64_t>();
    p.session = r.Get<uint32_t>();
    p.ackSession = r.Get<uint32_t>();
    p.seq = r.Get<uint32_t>();
    p.ackEvent = r.Get<uint32_t>();
    const uint8_t flags = r.Get<uint8_t>();
    p.isHost = flags & 1;
    p.goodbye = flags & 2;
    p.state.hasSeed = flags & 4;
    p.state.name = r.GetString(kMaxPlayerName);
    p.state.sceneHash = r.Get<uint32_t>();
    p.state.pos = r.GetVec();
    p.state.seed = r.Get<int32_t>();
    const size_t n = r.Get<uint8_t>();
    if (!r.Ok() || n > kMaxEventsPerPacket || p.session == 0) return DecodeError::Malformed;
    for (size_t i = 0; i < n; ++i) {
        Event e;
        e.id = r.Get<uint32_t>();
        const auto type = r.Get<uint8_t>();
        if (type != 1 && type != 2) return DecodeError::Malformed;
        e.type = static_cast<EventType>(type);
        e.sceneHash = r.Get<uint32_t>();
        e.name = r.GetString(kMaxActorName);
        e.pos = r.GetVec();
        p.events.push_back(std::move(e));
    }
    if (!r.Done()) return DecodeError::Malformed;
    out = std::move(p);
    return DecodeError::None;
}

// ---------------------------------------------------------------------------
// Two-player session. State goes out unreliably 20 times a second; events are
// repeated in every packet until the other side confirms them, so they arrive
// exactly once and in order even over a bad connection.
// ---------------------------------------------------------------------------
using Endpoint = uint64_t; // (IPv4 << 16) | port, 0 = none

class Session {
public:
    using SendFn = std::function<void(Endpoint, const std::vector<uint8_t>&)>;

    Session(bool host, std::string_view code, uint32_t sessionId, Endpoint remote, SendFn send)
        : m_Host(host), m_Code(Hash64(code)), m_Session(sessionId ? sessionId : 1),
          m_Peer(host ? 0 : remote), m_Send(std::move(send)) {}

    PlayerState local;

    bool PushEvent(EventType type, std::string name, Vec3 pos) {
        if (!m_Connected || m_Outbox.size() >= kMaxOutbox) return false;
        m_Outbox.push_back({ m_NextEvent++, type, local.sceneHash, std::move(name), pos });
        return true;
    }

    std::optional<Event> PopEvent() {
        if (m_Inbox.empty()) return std::nullopt;
        Event e = std::move(m_Inbox.front());
        m_Inbox.pop_front();
        return e;
    }

    void Receive(double now, Endpoint from, const uint8_t* data, size_t size) {
        Packet p;
        const auto err = Decode(data, size, p);
        if (err == DecodeError::NotOurs || err == DecodeError::Malformed) return;
        if (!m_Host && from != m_Peer) return;
        if (err == DecodeError::WrongVersion) { m_Problem = "The other player has a different mod version."; return; }
        if (p.codeHash != m_Code) { m_Problem = "The join codes don't match."; return; }
        if (p.isHost == m_Host) { m_Problem = "One of you must host and the other must join."; return; }
        if (p.session == m_Retired) return; // late packet from a finished session

        const bool alive = m_LastHeard >= 0 && now - m_LastHeard < kPeerTimeout;
        if (m_PeerSession != 0 && p.session != m_PeerSession) {
            if (alive && from != m_Peer) { m_Problem = "Someone else tried to join."; return; }
        }
        if (p.session != m_PeerSession) StartPeer(p.session);
        else if (static_cast<int32_t>(p.seq - m_LastSeq) <= 0) return; // old or repeated

        if (p.goodbye) {
            m_Retired = m_PeerSession;
            m_PeerSession = 0;
            m_LastHeard = -1;
            m_Connected = false;
            if (m_Host) m_Peer = 0;
            return;
        }

        m_Peer = from;
        m_LastSeq = p.seq;
        m_LastHeard = now;
        remote = p.state;

        if (p.ackSession == m_Session) {
            m_Connected = true;
            m_Problem.clear();
            while (!m_Outbox.empty() && m_Outbox.front().id <= p.ackEvent) m_Outbox.pop_front();
        }
        for (auto& e : p.events) {
            if (e.id != m_LastEvent + 1) continue;
            m_LastEvent = e.id;
            m_Inbox.push_back(std::move(e));
        }
    }

    void Update(double now) {
        if (m_LastHeard >= 0 && now - m_LastHeard >= kPeerTimeout) m_Connected = false;
        if (m_Peer == 0 || (m_LastSend >= 0 && now - m_LastSend < kSendInterval)) return;
        m_LastSend = now;
        SendPacket(false);
    }

    void Goodbye() {
        if (m_Peer != 0) for (int i = 0; i < 3; ++i) SendPacket(true);
        m_Connected = false;
    }

    bool Connected() const { return m_Connected; }
    bool IsHost() const { return m_Host; }
    const std::string& Problem() const { return m_Problem; }
    size_t Pending() const { return m_Outbox.size(); }

    PlayerState remote;

private:
    void StartPeer(uint32_t session) {
        if (m_PeerSession != 0) m_Retired = m_PeerSession;
        m_PeerSession = session;
        m_LastSeq = 0;
        m_LastEvent = 0;
        m_NextEvent = 1;
        m_Outbox.clear();
        m_Connected = false;
    }

    void SendPacket(bool goodbye) {
        Packet p;
        p.codeHash = m_Code;
        p.session = m_Session;
        p.ackSession = m_PeerSession;
        p.seq = ++m_Seq;
        p.ackEvent = m_LastEvent;
        p.isHost = m_Host;
        p.goodbye = goodbye;
        p.state = local;
        for (const auto& e : m_Outbox) {
            if (p.events.size() == kMaxEventsPerPacket) break;
            p.events.push_back(e);
        }
        m_Send(m_Peer, Encode(p));
    }

    bool m_Host;
    uint64_t m_Code;
    uint32_t m_Session;
    Endpoint m_Peer;
    SendFn m_Send;
    uint32_t m_PeerSession = 0, m_Retired = 0;
    uint32_t m_Seq = 0, m_LastSeq = 0, m_NextEvent = 1, m_LastEvent = 0;
    double m_LastHeard = -1, m_LastSend = -1;
    bool m_Connected = false;
    std::string m_Problem;
    std::deque<Event> m_Outbox, m_Inbox;
};

// ---------------------------------------------------------------------------
// Watches targets and reports each one dying exactly once.
// ---------------------------------------------------------------------------
struct ActorInfo {
    int64_t id = 0;
    std::string name;
    bool alive = true;
    bool target = false;
    Vec3 pos;
};

class TargetWatch {
public:
    void Reset() { m_Seen.clear(); }

    std::vector<ActorInfo> Update(const std::vector<ActorInfo>& actors) {
        std::vector<ActorInfo> died;
        for (const auto& a : actors) {
            auto it = m_Seen.find(a.id);
            if (it == m_Seen.end()) {
                // Start watching living targets only, so bodies already present never count.
                if (a.target && a.alive) m_Seen[a.id] = { a.name, true };
                continue;
            }
            // Runtime ids can be reused for a different NPC.
            if (it->second.name != a.name) { m_Seen.erase(it); continue; }
            if (it->second.alive && !a.alive) {
                it->second.alive = false;
                died.push_back(a);
            }
        }
        return died;
    }

    // Call before mirroring a partner's kill so it isn't sent straight back.
    void MarkHandled(const ActorInfo& a) { m_Seen[a.id] = { a.name, false }; }

private:
    struct Entry { std::string name; bool alive; };
    std::map<int64_t, Entry> m_Seen;
};

// Finds the one living target a partner's kill refers to. Refuses to guess:
// no match, or more than one, returns nullopt.
inline std::optional<ActorInfo> MatchTarget(const std::vector<ActorInfo>& actors, const std::string& name) {
    if (name.empty()) return std::nullopt;
    std::optional<ActorInfo> hit;
    for (const auto& a : actors) {
        if (!a.target || !a.alive || a.name != name) continue;
        if (hit) return std::nullopt;
        hit = a;
    }
    return hit;
}

} // namespace coop
