// The safety lock, helpers and the join-code socket.
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>
#include "../src/CodeSocket.h"
#include "../src/CoopCore.h"
using namespace cofl;
static int g_Fail = 0, g_Count = 0;
#define CHECK(x) do { ++g_Count; if (!(x)) { ++g_Fail; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)
int main() {
    for (auto s : { "127.0.0.1", "https://127.0.0.1", "http://127.0.0.1:80/x", "LOCALHOST", "http://[::1]:80", "127.0.0.2" }) CHECK(IsLocalServer(s));
    for (auto s : { "", "https://", "config.hitman.io", "https://config.hitman.io", "127.0.0.1.evil.com", "https://127.0.0.1@config.hitman.io",
                    "https://config.hitman.io/127.0.0.1", "localhost.hitman.io", "8.8.8.8", "127.0.0", "127.0.0.1.", "127.0.0.999", "1270.0.0.1" }) CHECK(!IsLocalServer(s));
    CHECK(IsSafehouse("assembly:/_PRO/Scenes/Missions/Snug/scene.entity")); CHECK(!IsSafehouse("assembly:/_pro/scenes/missions/miami/scene.entity"));
    CHECK(ParseSeed("-2147483648") == -2147483648LL && ParseSeed("0") == 0 && ParseSeed("77") == 77);
    for (auto s : { "", "x", "12x", "2147483648", "99999999999", "123456789012345" }) CHECK(!ParseSeed(s));
    CHECK(JsonString(R"({"Name":"Kill","Value":{"ActorName":"A \"B\" C","IsTarget":true}})", "ActorName") == "A \"B\" C");
    CHECK(JsonString(R"({"Name":"Kill"})", "ActorName").empty() && JsonString(R"({"Name":"Ki)", "Name").empty() && JsonString(R"({"Name":5})", "Name").empty());

    std::string err; uint32_t ip = 0;
    CHECK(CodeSocket::ParseIp("127.0.0.1", ip) && ip == 0x7F000001); CHECK(!CodeSocket::ParseIp("nope", ip) && !CodeSocket::ParseIp("1.2.3", ip) && !CodeSocket::ParseIp("", ip));
    auto host = CodeSocket::Open(47222, "brothers", err), good = CodeSocket::Open(0, "brothers", err), bad = CodeSocket::Open(0, "strangers", err);
    CHECK(host && good && bad); CHECK(!CodeSocket::Open(47222, "x", err) && !err.empty());
    coop::Endpoint to; to.ip = 0x7F000001; to.port = 47222; coop::Endpoint from; uint8_t buf[1500], msg[1200];
    for (size_t i = 0; i < sizeof msg; ++i) msg[i] = (uint8_t)(i * 7);
    CHECK(host->RecvFrom(from, buf, sizeof buf) == -1);
    CHECK(bad->SendTo(to, msg, 50)); CHECK(good->SendTo(to, msg, 1200)); std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK(host->RecvFrom(from, buf, sizeof buf) == 1200 && !std::memcmp(buf, msg, 1200) && *host->WrongCode() == 1);
    CHECK(host->SendTo(from, msg, 3)); std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK(good->RecvFrom(from, buf, sizeof buf) == 3 && from.port == 47222); CHECK(host->RecvFrom(from, buf, sizeof buf) == -1);
    CHECK(good->SendTo(to, msg, 1200)); std::this_thread::sleep_for(std::chrono::milliseconds(20)); CHECK(host->RecvFrom(from, buf, 100) == -1); // too big for the buffer: dropped
    CHECK(!good->SendTo(to, msg, 5000));
    CHECK(!good->SendTo(coop::Endpoint::Relay(3), msg, 5));
    std::printf("%d checks, %d failed\n", g_Count, g_Fail); return g_Fail != 0;
}
