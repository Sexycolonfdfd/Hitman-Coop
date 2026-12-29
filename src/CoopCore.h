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

#include "coop/Math.h" // from HITMAN Co-op by Jordan Rodrigues, see vendor/hitman-coop

namespace cofl {

constexpr uint32_t kMagic = 0x4F433248; // "H2CO"
constexpr uint16_t kProtocolVersion = 2;
constexpr double kSendInterval = 1.0 / 30.0;
constexpr double kPeerTimeout = 5.0;
constexpr size_t kMaxPacket = 1200;
constexpr size_t kMaxPlayerName = 24;
constexpr size_t kMaxActorName = 64;
constexpr size_t kMaxEventsPerPacket = 8;
constexpr size_t kMaxOutbox = 64;

constexpr size_t kMaxBones = 256;
constexpr size_t kMaxAlerts = 100;

using coop::Distance;
using coop::Pose;
using coop::Transform;
using coop::Vec3;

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
    void PutVec(const Vec3& v) { Put(v.x); Put(v.y); Put(v.z); }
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
    // A unit rotation packed into 32 bits.
    coop::Quat GetQuat() { return coop::UnpackQuat(Get<uint32_t>()); }
    void Fail() { m_Ok = false; }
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

enum class EventType : uint8_t { Killed = 1, Ping = 2, KnockedOut = 3 };

struct Event {
    uint32_t id = 0;
    EventType type = EventType::Ping;
    uint32_t sceneHash = 0;
    uint64_t entityId = 0;    // the NPC's id in the level, the same in both games; 0 = none
    bool target = false;
    std::string name;
    Vec3 pos;
};

struct Outfit {
    std::string id;           // empty = not known
    uint8_t charset = 0, variation = 0;
    bool operator==(const Outfit&) const = default;
};

struct PlayerState {
    std::string name = "Player";
    uint32_t sceneHash = 0;   // 0 = not in a level
    uint32_t timeMs = 0;
    Transform xf;
    Outfit outfit;
    bool hasSeed = false;
    int32_t seed = 0;
};

struct Alert { uint64_t entityId = 0; uint8_t level = 0; };

enum class Kind : uint8_t { State = 1, Pose = 2, Skeleton = 3, Alerts = 4 };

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

struct Header {
    Kind kind = Kind::State;
    uint64_t codeHash = 0;
    uint32_t session = 0;
};

inline Writer Begin(const Header& h) {
    Writer w;
    w.Put(kMagic);
    w.Put(kProtocolVersion);
    w.Put(static_cast<uint8_t>(h.kind));
    w.Put(h.codeHash);
    w.Put(h.session);
    return w;
}

inline std::vector<uint8_t> Encode(const Packet& p) {
    Writer w = Begin({ Kind::State, p.codeHash, p.session });
    w.Put(p.ackSession);
    w.Put(p.seq);
    w.Put(p.ackEvent);
    w.Put<uint8_t>((p.isHost ? 1 : 0) | (p.goodbye ? 2 : 0) | (p.state.hasSeed ? 4 : 0));
    w.PutString(p.state.name, kMaxPlayerName);
    w.Put(p.state.sceneHash);
    w.Put(p.state.timeMs);
    w.PutVec(p.state.xf.pos);
    w.Put(coop::PackQuat(p.state.xf.rot));
    w.PutString(p.state.outfit.id, 36);
    w.Put(p.state.outfit.charset);
    w.Put(p.state.outfit.variation);
    w.Put(p.state.seed);
    const size_t n = std::min(p.events.size(), kMaxEventsPerPacket);
    w.Put<uint8_t>(static_cast<uint8_t>(n));
    for (size_t i = 0; i < n; ++i) {
        const auto& e = p.events[i];
        w.Put(e.id);
        w.Put<uint8_t>(static_cast<uint8_t>(e.type) | (e.target ? 0x80 : 0));
        w.Put(e.sceneHash);
        w.Put(e.entityId);
        w.PutString(e.name, kMaxActorName);
        w.PutVec(e.pos);
    }
    return std::move(w.data);
}

enum class DecodeError { None, NotOurs, WrongVersion, Malformed };

// Reads the part every packet starts with; the reader is left at the body.
inline DecodeError DecodeHeader(Reader& r, size_t size, Header& h) {
    if (size > kMaxPacket) return DecodeError::Malformed;
    if (r.Get<uint32_t>() != kMagic) return DecodeError::NotOurs;
    if (r.Get<uint16_t>() != kProtocolVersion) return r.Ok() ? DecodeError::WrongVersion : DecodeError::Malformed;
    const auto kind = r.Get<uint8_t>();
    h.codeHash = r.Get<uint64_t>();
    h.session = r.Get<uint32_t>();
    if (!r.Ok() || kind < 1 || kind > 4 || h.session == 0) return DecodeError::Malformed;
    h.kind = static_cast<Kind>(kind);
    return DecodeError::None;
}

inline bool DecodeState(Reader& r, const Header& h, Packet& out) {
    Packet p;
    p.codeHash = h.codeHash;
    p.session = h.session;
    p.ackSession = r.Get<uint32_t>();
    p.seq = r.Get<uint32_t>();
    p.ackEvent = r.Get<uint32_t>();
    const uint8_t flags = r.Get<uint8_t>();
    p.isHost = flags & 1;
    p.goodbye = flags & 2;
    p.state.hasSeed = flags & 4;
    p.state.name = r.GetString(kMaxPlayerName);
    p.state.sceneHash = r.Get<uint32_t>();
    p.state.timeMs = r.Get<uint32_t>();
    p.state.xf.pos = r.GetVec();
    p.state.xf.rot = r.GetQuat();
    p.state.outfit.id = r.GetString(36);
    for (char c : p.state.outfit.id) if (!std::isxdigit(static_cast<unsigned char>(c)) && c != '-') r.Fail();
    if (!p.state.outfit.id.empty() && p.state.outfit.id.size() != 36) r.Fail();
    p.state.outfit.charset = r.Get<uint8_t>();
    p.state.outfit.variation = r.Get<uint8_t>();
    p.state.seed = r.Get<int32_t>();
    const size_t n = r.Get<uint8_t>();
    if (!r.Ok() || n > kMaxEventsPerPacket) return false;
    for (size_t i = 0; i < n; ++i) {
        Event e;
        e.id = r.Get<uint32_t>();
        const auto type = r.Get<uint8_t>();
        e.target = type & 0x80;
        if ((type & 0x7F) < 1 || (type & 0x7F) > 3) return false;
        e.type = static_cast<EventType>(type & 0x7F);
        e.sceneHash = r.Get<uint32_t>();
        e.entityId = r.Get<uint64_t>();
        e.name = r.GetString(kMaxActorName);
        e.pos = r.GetVec();
        p.events.push_back(std::move(e));
    }
    if (!r.Done()) return false;
    out = std::move(p);
    return true;
}

inline DecodeError Decode(const uint8_t* data, size_t size, Packet& out) {
    Reader r(data, size);
    Header h;
    if (const auto err = DecodeHeader(r, size, h); err != DecodeError::None) return err;
    return h.kind == Kind::State && DecodeState(r, h, out) ? DecodeError::None : DecodeError::Malformed;
}

inline bool DecodePose(Reader& r, uint32_t& timeMs, Pose& pose) {
    timeMs = r.Get<uint32_t>();
    pose.rootPos = r.GetVec();
    pose.pelvisPos = r.GetVec();
    // Offsets from the character's own origin: a few metres at most.
    if (!r.Ok() || coop::Length(pose.rootPos) > 10.f || coop::Length(pose.pelvisPos) > 10.f) return false;
    const size_t n = r.Get<uint16_t>();
    if (!r.Ok() || n < 2 || n > kMaxBones) return false;
    pose.rotations.resize(n);
    for (auto& q : pose.rotations) q = r.GetQuat();
    return r.Done();
}

// Each bone's parent: -1 for the first, and always an earlier bone for the rest.
inline bool DecodeSkeleton(Reader& r, std::vector<int16_t>& parents) {
    const size_t n = r.Get<uint16_t>();
    if (!r.Ok() || n < 2 || n > kMaxBones) return false;
    parents.resize(n);
    for (size_t i = 0; i < n; ++i) {
        parents[i] = r.Get<int16_t>();
        if (parents[i] < -1 || parents[i] >= static_cast<int>(i)) return false;
    }
    return r.Done() && parents[0] == -1;
}

inline bool DecodeAlerts(Reader& r, std::vector<Alert>& alerts) {
    const size_t n = r.Get<uint8_t>();
    if (!r.Ok() || n > kMaxAlerts) return false;
    for (size_t i = 0; i < n; ++i) {
        Alert a;
        a.entityId = r.Get<uint64_t>();
        a.level = r.Get<uint8_t>();
        alerts.push_back(a);
    }
    return r.Done();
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

    // Streams from the partner, handed over as they arrive (only while linked).
    std::function<void(double now, uint32_t timeMs, const Pose&)> onPose;
    std::function<void(const std::vector<int16_t>&)> onSkeleton;
    std::function<void(double now, const std::vector<Alert>&)> onAlerts;

    bool PushEvent(Event e) {
        if (!m_Connected || m_Outbox.size() >= kMaxOutbox) return false;
        e.id = m_NextEvent++;
        e.sceneHash = local.sceneHash;
        m_Outbox.push_back(std::move(e));
        return true;
    }

    void SendPose(uint32_t timeMs, const Pose& pose) {
        if (!m_Connected || pose.rotations.size() < 2) return;
        Writer w = Begin({ Kind::Pose, m_Code, m_Session });
        w.Put(timeMs);
        w.PutVec(pose.rootPos);
        w.PutVec(pose.pelvisPos);
        const size_t n = std::min(pose.rotations.size(), kMaxBones);
        w.Put(static_cast<uint16_t>(n));
        for (size_t i = 0; i < n; ++i) w.Put(coop::PackQuat(pose.rotations[i]));
        m_Send(m_Peer, w.data);
    }

    void SendSkeleton(const std::vector<int16_t>& parents) {
        if (!m_Connected || parents.size() < 2 || parents.size() > kMaxBones) return;
        Writer w = Begin({ Kind::Skeleton, m_Code, m_Session });
        w.Put(static_cast<uint16_t>(parents.size()));
        for (int16_t p : parents) w.Put(p);
        m_Send(m_Peer, w.data);
    }

    void SendAlerts(const std::vector<Alert>& alerts) {
        if (!m_Connected) return;
        Writer w = Begin({ Kind::Alerts, m_Code, m_Session });
        const size_t n = std::min(alerts.size(), kMaxAlerts);
        w.Put(static_cast<uint8_t>(n));
        for (size_t i = 0; i < n; ++i) { w.Put(alerts[i].entityId); w.Put(alerts[i].level); }
        m_Send(m_Peer, w.data);
    }

    std::optional<Event> PopEvent() {
        if (m_Inbox.empty()) return std::nullopt;
        Event e = std::move(m_Inbox.front());
        m_Inbox.pop_front();
        return e;
    }

    void Receive(double now, Endpoint from, const uint8_t* data, size_t size) {
        Reader r(data, size);
        Header h;
        const auto err = DecodeHeader(r, size, h);
        if (err == DecodeError::NotOurs || err == DecodeError::Malformed) return;
        if (!m_Host && from != m_Peer) return;
        if (err == DecodeError::WrongVersion) { m_Problem = "The other player has a different mod version."; return; }
        if (h.codeHash != m_Code) { m_Problem = "The join codes don't match."; return; }
        if (h.kind != Kind::State) {
            if (m_Connected && h.session == m_PeerSession && from == m_Peer) ReceiveStream(now, h.kind, r);
            return;
        }
        Packet p;
        if (!DecodeState(r, h, p)) return;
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
    void ReceiveStream(double now, Kind kind, Reader& r) {
        if (kind == Kind::Pose) {
            uint32_t t = 0;
            Pose pose;
            if (DecodePose(r, t, pose) && onPose) onPose(now, t, pose);
        }
        else if (kind == Kind::Skeleton) {
            std::vector<int16_t> parents;
            if (DecodeSkeleton(r, parents) && onSkeleton) onSkeleton(parents);
        }
        else {
            std::vector<Alert> alerts;
            if (DecodeAlerts(r, alerts) && onAlerts) onAlerts(now, alerts);
        }
    }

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
// Watches NPCs and reports each one going down once, as a kill or a knock-out.
// The game says a knocked-out NPC is "dead" too, so the two are told apart by
// the Kill and Pacify events it sends, which name the NPC. An NPC that goes
// down without either (scripted, or simply gone) is not reported, unless it
// was a target.
// ---------------------------------------------------------------------------
struct ActorInfo {
    uint64_t key = 0;       // this game's own handle for it
    uint64_t entityId = 0;  // the same in both games; 0 when several NPCs share it
    std::string name;
    bool down = false;
    bool pacified = false;  // when the game itself says so
    bool target = false;
    Vec3 pos;
};

struct Downed { ActorInfo actor; bool knockedOut = false; };

class DownWatch {
public:
    void Reset() { m_Seen.clear(); m_Events.clear(); }

    void NoteEvent(double now, bool knockOut, std::string name) {
        m_Events.push_back({ now, knockOut, std::move(name) });
        if (m_Events.size() > 64) m_Events.pop_front();
    }

    std::vector<Downed> Update(double now, const std::vector<ActorInfo>& actors) {
        while (!m_Events.empty() && now - m_Events.front().at > 8.0) m_Events.pop_front();
        std::map<std::string, int> names;
        for (const auto& a : actors) ++names[a.name];

        std::vector<Downed> out;
        for (const auto& a : actors) {
            auto& e = m_Seen[a.key];
            if (e.state == State::New || e.name != a.name) { // new, or its handle now belongs to another NPC
                e = { a.name, a.down ? State::Dead : State::Up, now, a.target };
                continue;
            }
            e.target = e.target || a.target;
            if (!a.down) {
                e.state = State::Up; // also one that was knocked out and woke up
                continue;
            }
            if (e.state == State::Up) { e.state = State::Pending; e.since = now; }
            if (e.state == State::Pending) {
                if (a.pacified || Take(true, a.name, e.since - 3.0)) {
                    e.state = State::KnockedOut;
                    e.since = now;
                    out.push_back({ a, true });
                }
                else if (Take(false, a.name, e.since - 3.0) || (e.target && now - e.since > 2.0)) {
                    e.state = State::Dead;
                    out.push_back({ a, false });
                }
                else if (now - e.since > 3.0) e.state = State::Dead;
                if (!out.empty() && out.back().actor.key == a.key) out.back().actor.target = e.target;
            }
        }
        // Killed while lying knocked out: only with a name of its own, since the event has no id.
        for (const auto& a : actors) {
            auto& e = m_Seen[a.key];
            if (e.state == State::KnockedOut && names[a.name] == 1 && Take(false, a.name, e.since)) {
                e.state = State::Dead;
                out.push_back({ a, false });
                out.back().actor.target = e.target;
            }
        }
        return out;
    }

    // Call before mirroring what the partner did, so it isn't sent straight back.
    void MarkHandled(const ActorInfo& a) { m_Seen[a.key] = { a.name, State::Dead, 0, a.target }; }

private:
    enum class State { New, Up, Pending, KnockedOut, Dead };
    struct Entry { std::string name; State state = State::New; double since = 0; bool target = false; };
    struct GameEvent { double at; bool knockOut; std::string name; };

    bool Take(bool knockOut, const std::string& name, double since) {
        for (auto it = m_Events.begin(); it != m_Events.end(); ++it) {
            if (it->knockOut != knockOut || it->name != name || it->at < since) continue;
            m_Events.erase(it);
            return true;
        }
        return false;
    }

    std::map<uint64_t, Entry> m_Seen;
    std::deque<GameEvent> m_Events;
};

// Finds the one NPC still up that the partner's event is about: by its id in the
// level, else by a name nobody else up has. Refuses to guess.
inline std::optional<ActorInfo> MatchActor(const std::vector<ActorInfo>& actors, const Event& e) {
    if (e.entityId)
        for (const auto& a : actors)
            if (a.entityId == e.entityId && a.name == e.name)
                return a.down ? std::nullopt : std::optional(a);
    if (e.name.empty()) return std::nullopt;
    std::optional<ActorInfo> hit;
    for (const auto& a : actors) {
        if (a.down || a.name != e.name) continue;
        if (hit) return std::nullopt;
        hit = a;
    }
    return hit;
}

// Reads one string field out of a game event's JSON text.
inline std::string JsonString(const std::string& json, const std::string& key) {
    const std::string k = "\"" + key + "\":";
    size_t p = json.find(k);
    if (p == std::string::npos) return {};
    p += k.size();
    while (p < json.size() && json[p] == ' ') ++p;
    if (p >= json.size() || json[p] != '"') return {};
    std::string out;
    for (++p; p < json.size() && json[p] != '"'; ++p) {
        if (json[p] == '\\' && p + 1 < json.size()) ++p;
        out += json[p];
    }
    return p < json.size() ? out : std::string {};
}

} // namespace cofl
