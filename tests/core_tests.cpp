#include <cstdio>
#include <random>
#include <thread>
#include <limits>
#include "../src/CoopCore.h"
#include "../src/UdpSocket.h"
using namespace coop;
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
    Packet p; p.session = 5; p.state.name = "Bro"; p.events.push_back({ 1, EventType::TargetDown, 9, "Mr X", { 1, 2, 3 } });
    auto b = Encode(p); Packet o;
    CHECK(Decode(b.data(), b.size(), o) == DecodeError::None && o.events.at(0).name == "Mr X" && o.state.name == "Bro");
    for (size_t i = 0; i < b.size(); ++i) CHECK(Decode(b.data(), i, o) != DecodeError::None);
    auto t = b; t.push_back(0); CHECK(Decode(t.data(), t.size(), o) == DecodeError::Malformed);
    p.state.pos.x = std::numeric_limits<float>::quiet_NaN(); auto nn = Encode(p); CHECK(Decode(nn.data(), nn.size(), o) == DecodeError::Malformed);
    std::mt19937 rng(1);
    for (int i = 0; i < 200000; ++i) { auto f = b; for (int k = 0; k < 4; ++k) f[6 + rng() % (f.size() - 6)] = (uint8_t)rng(); f.resize(6 + rng() % (f.size() - 5)); Decode(f.data(), f.size(), o); }
    { Packet big; big.session = 1; big.state.name = std::string(99, 'a'); for (int i = 0; i < 20; ++i) big.events.push_back({ 1, EventType::Ping, 0, std::string(99, 'b'), {} }); CHECK(Encode(big).size() <= kMaxPacket); }

    // Join, share seed, 40% packet loss, events exactly once and in order
    {
        Net n; n.loss = .4;
        Session h(true, "abc", 11, 0, [&](Endpoint e, auto& d) { n.Send(1, e, d); });
        Session g(false, "abc", 22, 1, [&](Endpoint e, auto& d) { n.Send(2, e, d); });
        h.local.hasSeed = true; h.local.seed = -12345; g.local.pos = { 4, 5, 6 };
        CHECK(!h.PushEvent(EventType::Ping, "", {}));
        n.Run({ {1, &h}, {2, &g} }, 5);
        CHECK(h.Connected() && g.Connected());
        CHECK(g.remote.hasSeed && g.remote.seed == -12345 && h.remote.pos.y == 5);
        for (int i = 0; i < 30; ++i) CHECK(h.PushEvent(EventType::TargetDown, "T" + std::to_string(i), {}));
        for (int i = 0; i < 30; ++i) CHECK(g.PushEvent(EventType::TargetDown, "G" + std::to_string(i), {}));
        n.Run({ {1, &h}, {2, &g} }, 30);
        for (int i = 0; i < 30; ++i) { auto e = g.PopEvent(); CHECK(e && e->name == "T" + std::to_string(i)); }
        for (int i = 0; i < 30; ++i) { auto e = h.PopEvent(); CHECK(e && e->name == "G" + std::to_string(i)); }
        CHECK(!g.PopEvent() && !h.PopEvent() && h.Pending() == 0 && g.Pending() == 0);

        // Guest crashes, comes back as a new session from a new port
        Session g2(false, "abc", 33, 1, [&](Endpoint e, auto& d) { n.Send(3, e, d); });
        n.Run({ {1, &h}, {3, &g2} }, 1); CHECK(h.remote.pos.y == 5);
        n.Run({ {1, &h}, {3, &g2} }, 12); CHECK(h.Connected() && g2.Connected());
        CHECK(h.PushEvent(EventType::TargetDown, "again", {}));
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
    { // target tracking
        TargetWatch w; std::vector<ActorInfo> a { {1, "A", true, true, {}}, {2, "B", true, false, {}}, {3, "C", false, true, {}} };
        CHECK(w.Update(a).empty());
        a[1].alive = false; CHECK(w.Update(a).empty());            // civilian
        a[0].alive = false; a[0].target = false;                    // flag cleared on death still counts
        auto d = w.Update(a); CHECK(d.size() == 1 && d[0].name == "A"); CHECK(w.Update(a).empty());
        a[0] = { 1, "New", true, true, {} }; w.Update(a); CHECK(w.Update(a).empty()); a[0].alive = false; CHECK(w.Update(a).size() == 1);
        ActorInfo m { 9, "M", true, true, {} }; std::vector<ActorInfo> v { m }; w.Update(v);
        CHECK(MatchTarget(v, "M") && !MatchTarget(v, "Z") && !MatchTarget(v, ""));
        w.MarkHandled(m); v[0].alive = false; CHECK(w.Update(v).empty()); // no echo
        std::vector<ActorInfo> two { {1, "S", true, true, {}}, {2, "S", true, true, {}} }; CHECK(!MatchTarget(two, "S"));
        CHECK(!MatchTarget({ {1, "S", true, false, {}} }, "S"));    // never a non-target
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
            if (t > .5 && t < .52) g.PushEvent(EventType::TargetDown, "Sock", {});
        }
        CHECK(h.Connected() && g.Connected()); auto e = h.PopEvent(); CHECK(e && e->name == "Sock");
    }
    std::printf("%d checks, %d failed\n", g_Count, g_Fail);
    return g_Fail != 0;
}
