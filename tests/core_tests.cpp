#include <cstdio>
#include <random>
#include <thread>
#include <limits>
#include "../src/CoopCore.h"
#include "../src/UdpSocket.h"
using namespace cofl;
static Event Ev(EventType t, std::string n) { Event e; e.type = t; e.name = std::move(n); return e; }
static int g_Fail = 0, g_Count = 0;
#define CHECK(x) do { ++g_Count; if (!(x)) { ++g_Fail; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

struct Net { // fake network with loss, duplication and reordering
    struct M { double at; Endpoint from, to; std::vector<uint8_t> d; };
    std::vector<M> q; std::mt19937 rng{7}; double loss = 0, now = 0;
    void Send(Endpoint from, Endpoint to, std::vector<uint8_t> d) {
        std::uniform_real_distribution<double> u(0, 1);
        for (int c = 0; c < (loss > 0 && u(rng) < .2 ? 2 : 1); ++c)
            if (u(rng) >= loss) q.push_back({ now + .01 + (loss > 0 ? u(rng) * .2 : 0), from, to, d });
    }
    void Run(std::map<Endpoint, Session*> s, double secs) {
        for (double end = now + secs; now < end; now += .016) {
            for (auto& [e, x] : s) x->Update(now);
            auto p = std::move(q); q.clear();
            for (auto& m : p) if (m.at > now) q.push_back(m); else if (s.count(m.to)) s[m.to]->Receive(now, m.from, m.d.data(), m.d.size());
        }
    }
};

int main() {
    // Safety lock
    for (auto s : { "127.0.0.1", "https://127.0.0.1", "http://127.0.0.1:80/x", "LOCALHOST", "http://[::1]:80", "127.0.0.2" }) CHECK(IsLocalServer(s));
    for (auto s : { "", "https://", "config.hitman.io", "https://config.hitman.io", "127.0.0.1.evil.com", "https://127.0.0.1@config.hitman.io",
                    "https://config.hitman.io/127.0.0.1", "localhost.hitman.io", "8.8.8.8", "127.0.0", "127.0.0.1.", "127.0.0.999", "1270.0.0.1" }) CHECK(!IsLocalServer(s));

    // Malformed input: truncation, trailing bytes, random noise, NaN
    Packet p; p.session = 5; p.state.name = "Bro"; { auto e = Ev(EventType::Killed, "Mr X"); e.id = 1; e.entityId = 77; e.target = true; p.events.push_back(e); } p.state.outfit = { "12345678-1234-1234-1234-123456789abc", 2, 3 };
    auto b = Encode(p); Packet o;
    CHECK(Decode(b.data(), b.size(), o) == DecodeError::None && o.events.at(0).name == "Mr X" && o.state.name == "Bro" && o.events[0].entityId == 77 && o.events[0].target && o.state.outfit == p.state.outfit);
    for (size_t i = 0; i < b.size(); ++i) CHECK(Decode(b.data(), i, o) != DecodeError::None);
    auto t = b; t.push_back(0); CHECK(Decode(t.data(), t.size(), o) == DecodeError::Malformed);
    p.state.xf.pos.x = std::numeric_limits<float>::quiet_NaN(); auto nn = Encode(p); CHECK(Decode(nn.data(), nn.size(), o) == DecodeError::Malformed);
    std::mt19937 rng(1);
    for (int i = 0; i < 200000; ++i) { auto f = b; for (int k = 0; k < 4; ++k) f[6 + rng() % (f.size() - 6)] = (uint8_t)rng(); f.resize(6 + rng() % (f.size() - 5)); Decode(f.data(), f.size(), o); }
    { Packet big; big.session = 1; big.state.name = std::string(99, 'a'); big.state.outfit.id = std::string(36, 'a'); for (int i = 0; i < 20; ++i) big.events.push_back(Ev(EventType::Ping, std::string(99, 'b'))); CHECK(Encode(big).size() <= kMaxPacket); }

    // Join, share seed, 40% packet loss, events exactly once and in order
    {
        Net n; n.loss = .4;
        Session h(true, "abc", 11, 0, [&](Endpoint e, auto& d) { n.Send(1, e, d); });
        Session g(false, "abc", 22, 1, [&](Endpoint e, auto& d) { n.Send(2, e, d); });
        h.local.hasSeed = true; h.local.seed = -12345; g.local.xf.pos = { 4, 5, 6 };
        CHECK(!h.PushEvent(Ev(EventType::Ping, "")));
        n.Run({ {1, &h}, {2, &g} }, 5);
        CHECK(h.Connected() && g.Connected());
        CHECK(g.remote.hasSeed && g.remote.seed == -12345 && h.remote.xf.pos.y == 5);
        for (int i = 0; i < 30; ++i) CHECK(h.PushEvent(Ev(EventType::Killed, "T" + std::to_string(i))));
        for (int i = 0; i < 30; ++i) CHECK(g.PushEvent(Ev(EventType::Killed, "G" + std::to_string(i))));
        n.Run({ {1, &h}, {2, &g} }, 30);
        for (int i = 0; i < 30; ++i) { auto e = g.PopEvent(); CHECK(e && e->name == "T" + std::to_string(i)); }
        for (int i = 0; i < 30; ++i) { auto e = h.PopEvent(); CHECK(e && e->name == "G" + std::to_string(i)); }
        CHECK(!g.PopEvent() && !h.PopEvent() && h.Pending() == 0 && g.Pending() == 0);

        // Guest crashes, comes back as a new session from a new port
        Session g2(false, "abc", 33, 1, [&](Endpoint e, auto& d) { n.Send(3, e, d); });
        n.Run({ {1, &h}, {3, &g2} }, 1); CHECK(h.remote.xf.pos.y == 5);
        n.Run({ {1, &h}, {3, &g2} }, 12); CHECK(h.Connected() && g2.Connected());
        CHECK(h.PushEvent(Ev(EventType::Killed, "again")));
        n.Run({ {1, &h}, {3, &g2} }, 5); auto e = g2.PopEvent(); CHECK(e && e->name == "again");

        // Stranger can't take the slot while the partner is connected
        Session bad(false, "abc", 44, 1, [&](Endpoint x, auto& d) { n.Send(4, x, d); });
        n.Run({ {1, &h}, {3, &g2}, {4, &bad} }, 3); CHECK(!bad.Connected() && h.Connected() && g2.Connected());
        n.loss = 0; g2.Goodbye(); n.Run({ {1, &h} }, 1); CHECK(!h.Connected());
    }
    { // wrong code, and both hosting
        Net n; Session h(true, "abc", 1, 0, [&](Endpoint e, auto& d) { n.Send(1, e, d); });
        Session g(false, "xyz", 2, 1, [&](Endpoint e, auto& d) { n.Send(2, e, d); });
        n.Run({ {1, &h}, {2, &g} }, 3); CHECK(!h.Connected() && !g.Connected() && !h.Problem().empty());
    }
    { // timeout then recovery of the same session
        Net n; Session h(true, "a", 1, 0, [&](Endpoint e, auto& d) { n.Send(1, e, d); });
        Session g(false, "a", 2, 1, [&](Endpoint e, auto& d) { n.Send(2, e, d); });
        n.Run({ {1, &h}, {2, &g} }, 1); CHECK(h.Connected());
        n.loss = 1.1; n.Run({ {1, &h}, {2, &g} }, 7); CHECK(!h.Connected() && !g.Connected());
        n.loss = 0; n.Run({ {1, &h}, {2, &g} }, 1); CHECK(h.Connected() && g.Connected());
    }
    { // kills and knock-outs
        auto A = [](uint64_t k, const char* n, bool down = false, bool target = false, uint64_t id = 0) { ActorInfo a; a.key = k; a.name = n; a.down = down; a.target = target; a.entityId = id; return a; };
        DownWatch w; std::vector<ActorInfo> v { A(1, "Guard A"), A(2, "John Doe"), A(3, "John Doe"), A(4, "Boss", false, true), A(5, "Old body", true), A(6, "Actor") };
        CHECK(w.Update(0, v).empty());
        v[0].down = true; w.NoteEvent(1, true, "Guard A"); auto d = w.Update(1.1, v);
        CHECK(d.size() == 1 && d[0].knockedOut && d[0].actor.name == "Guard A"); CHECK(w.Update(1.3, v).empty());
        w.NoteEvent(5, false, "Guard A"); d = w.Update(5.1, v); CHECK(d.size() == 1 && !d[0].knockedOut); CHECK(w.Update(5.3, v).empty());
        v[1].down = true; CHECK(w.Update(6, v).empty()); w.NoteEvent(6.2, false, "John Doe"); d = w.Update(6.3, v); // event after the fall
        CHECK(d.size() == 1 && !d[0].knockedOut && d[0].actor.key == 2);
        v[5].down = true; for (double t = 7; t < 15; t += .2) CHECK(w.Update(t, v).empty());                      // no event: scripted
        v[3].down = true; v[3].target = false; CHECK(w.Update(20, v).empty()); d = w.Update(22.5, v); CHECK(d.size() == 1 && d[0].actor.name == "Boss" && d[0].actor.target);
        v[2].down = true; w.NoteEvent(30, true, "John Doe"); d = w.Update(30, v); CHECK(d.size() == 1 && d[0].knockedOut);
        w.NoteEvent(31, false, "John Doe"); CHECK(w.Update(31, v).empty());                                        // shared name: no guess
        v[0].down = false; w.Update(40, v); v[0].down = true; w.NoteEvent(41, true, "Guard A"); CHECK(w.Update(41, v).size() == 1); // woke up, down again
        std::vector<ActorInfo> u { A(9, "M") }; DownWatch x; x.Update(0, u); x.MarkHandled(u[0]); u[0].down = true; x.NoteEvent(1, false, "M"); CHECK(x.Update(1, u).empty()); // no echo

        auto E = [](const char* n, uint64_t id) { auto e = Ev(EventType::Killed, n); e.entityId = id; return e; };
        std::vector<ActorInfo> m { A(1, "S", false, false, 10), A(2, "S", false, false, 11), A(3, "U", false, false, 12), A(4, "D", true, false, 13), A(5, "D", false, false, 14) };
        CHECK(MatchActor(m, E("S", 11))->key == 2); CHECK(!MatchActor(m, E("S", 0))); CHECK(MatchActor(m, E("U", 0))->key == 3);
        CHECK(MatchActor(m, E("U", 99))->key == 3); CHECK(!MatchActor(m, E("D", 13))); CHECK(!MatchActor(m, E("", 0))); CHECK(!MatchActor(m, E("Z", 10)));
        CHECK(JsonString(R"({"Name":"Kill","Value":{"ActorName":"A \"B\" C","IsTarget":true}})", "ActorName") == "A \"B\" C");
        CHECK(JsonString(R"({"Name":"Kill"})", "ActorName").empty() && JsonString(R"({"Name":"Ki)", "Name").empty() && JsonString(R"({"Name":5})", "Name").empty());
    }
    { // body movement, skeleton and alert streams
        Net n; Session h(true, "a", 1, 0, [&](Endpoint e, auto& d) { n.Send(1, e, d); });
        Session g(false, "a", 2, 1, [&](Endpoint e, auto& d) { CHECK(d.size() <= kMaxPacket); n.Send(2, e, d); });
        Pose got; uint32_t gotMs = 0; std::vector<int16_t> sk; std::vector<Alert> al;
        h.onPose = [&](double, uint32_t t, const Pose& p) { gotMs = t; got = p; }; h.onSkeleton = [&](auto& s) { sk = s; }; h.onAlerts = [&](double, auto& a) { al = a; };
        Pose ps; ps.rotations.resize(kMaxBones); ps.rotations[3] = coop::Normalize({ .1f, .2f, -.3f, .9f }); ps.pelvisPos = { 0, 0, 1 };
        g.SendPose(5, ps); n.Run({ {1, &h}, {2, &g} }, .001); CHECK(gotMs == 0); // not linked yet
        n.Run({ {1, &h}, {2, &g} }, 1);
        std::vector<int16_t> parents(231); for (int i = 0; i < 231; ++i) parents[i] = (int16_t)(i - 1);
        g.SendPose(7, ps); g.SendSkeleton(parents); g.SendAlerts({ { 42, 3 } }); n.Run({ {1, &h}, {2, &g} }, .1);
        CHECK(gotMs == 7 && got.rotations.size() == kMaxBones && coop::AngleBetween(got.rotations[3], ps.rotations[3]) < .01f && got.pelvisPos.z == 1);
        CHECK(sk == parents); CHECK(al.size() == 1 && al[0].entityId == 42 && al[0].level == 3);
        sk.clear(); parents[5] = 9; g.SendSkeleton(parents); n.Run({ {1, &h}, {2, &g} }, .1); CHECK(sk.empty()); // loops refused
        for (int k = 2; k <= 4; ++k) for (int i = 0; i < 20000; ++i) { Writer w = Begin({ (Kind)k, 1, 1 }); size_t len = rng() % 1100; while (len--) w.data.push_back((uint8_t)rng());
            Reader r(w.data.data(), w.data.size()); Header hh; DecodeHeader(r, w.data.size(), hh); uint32_t t2; Pose p2; std::vector<int16_t> s2; std::vector<Alert> a2;
            if (k == 2) DecodePose(r, t2, p2); else if (k == 3) DecodeSkeleton(r, s2); else DecodeAlerts(r, a2); }
    }
    { // real sockets on this machine
        std::string err; auto hs = UdpSocket::Open(47047, err), gs = UdpSocket::Open(0, err); CHECK(hs && gs);
        CHECK(!UdpSocket::Open(47047, err) && !err.empty());
        CHECK(!UdpSocket::ParseAddress("nope", 1) && !UdpSocket::ParseAddress("1.2.3", 1));
        Session h(true, "r", 1, 0, [&](Endpoint e, auto& d) { hs->Send(e, d); });
        Session g(false, "r", 2, UdpSocket::ParseAddress("127.0.0.1", 47047), [&](Endpoint e, auto& d) { gs->Send(e, d); });
        for (double t = 0; t < 1; t += .02) {
            h.Update(t); g.Update(t);
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            hs->Poll([&](Endpoint e, const uint8_t* d, size_t n) { h.Receive(t, e, d, n); });
            gs->Poll([&](Endpoint e, const uint8_t* d, size_t n) { g.Receive(t, e, d, n); });
            if (t > .5 && t < .52) g.PushEvent(Ev(EventType::Killed, "Sock"));
        }
        CHECK(h.Connected() && g.Connected()); auto e = h.PopEvent(); CHECK(e && e->name == "Sock");
    }
    std::printf("%d checks, %d failed\n", g_Count, g_Fail);
    return g_Fail != 0;
}
