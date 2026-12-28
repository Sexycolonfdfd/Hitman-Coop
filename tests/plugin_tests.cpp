// Runs two copies of the real plugin against the fake game, over real sockets.
#include <chrono>
#include <deque>
#include <memory>
#include <mutex>
#include <random>
#include <thread>
#include <IPluginInterface.h>
#include "../src/CoopCore.h"
#include "../src/UdpSocket.h"
#define private public
#include "../src/CoopFreelancer.h"
#undef private
#include "../src/CoopFreelancer.cpp"
static int g_Fail = 0, g_Count = 0;
#define CHECK(x) do { ++g_Count; if (!(x)) { ++g_Fail; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)
struct World {
    CoopFreelancer mod; ZEntitySceneContext ctx; ZHitman5Module module { &ctx }; ZActorManager actors; ZHitman5 hitman; ZSpatialEntity me; int seed;
    ZEvergreenCampaignManager camp; std::vector<std::unique_ptr<ZActor>> npc;
    World(const char* name, int s) : seed(s) { ctx.m_SceneInitParameters.m_SceneResource = "assembly:/_pro/scenes/missions/miami/scene.entity"; camp.m_rSeed.m_entityRef.seed = &seed; mod.Init(); mod.OnEngineInitialized();
        snprintf(mod.m_Name, sizeof mod.m_Name, "%s", name); mod.m_SettingsLoaded = true; snprintf(mod.m_Code, sizeof mod.m_Code, "brothers"); snprintf(mod.m_Address, sizeof mod.m_Address, "127.0.0.1"); mod.m_Port = 47111; }
    void Add(const char* n, int id, bool t) { npc.push_back(std::make_unique<ZActor>(ZActor { n, id, t })); auto* a = npc.back().get(); TEntityRef<ZActor> r; r.m_pInterfaceRef = a; r.m_entityRef.sp = &a->sp; actors.m_activatedActors.push_back(r); }
    void Use() { Globals::Hitman5Module = &module; Globals::ActorManager = &actors; SDK()->player.m_pInterfaceRef = &hitman; SDK()->player.m_entityRef.sp = &me; }
    void Frame() { Use(); mod.OnFrameUpdate({}); mod.OnDrawUI(true); }
    void Server(const char* h) { ZOnlineVersionConfig c { h }; ZString out; Hooks::ZOnlineVersionConfig_GetConfigHost->Fire(&mod, &c, &out); CHECK(out.s == h); }
    void Generate() { Hooks::ZEvergreenCampaignManager_OnGenerate->Fire(&mod, &camp); }
};
int main() {
    Hooks::ZOnlineVersionConfig_GetConfigHost->orig = [](ZOnlineVersionConfig* c, ZString* o) { *o = c->host; return o; };
    Globals::GameLoopManager = new ZGameLoopManager;
    World a("Me", 111), b("Bro", 222);
    auto run = [&](double s) { for (int i = 0; i < s * 100; ++i) { a.Frame(); b.Frame(); std::this_thread::sleep_for(std::chrono::milliseconds(10)); } };

    // Locked until a private server is seen, and on the official server
    a.mod.Start(true); CHECK(!a.mod.m_Session);
    a.Server("https://config.hitman.io"); a.mod.Start(true); CHECK(!a.mod.m_Session);
    a.Generate(); CHECK(a.seed == 111);
    a.Server("http://127.0.0.1"); b.Server("http://127.0.0.1");
    a.mod.Start(true); b.mod.Start(false); CHECK(a.mod.m_Session && b.mod.m_Session);
    b.Generate(); CHECK(b.seed == 222); // no host campaign yet: left alone
    run(1); CHECK(a.mod.m_Session->Connected() && b.mod.m_Session->Connected());

    a.Generate(); run(.5); b.Generate(); CHECK(a.seed == 111 && b.seed == 111);

    a.Add("Target One", 5, true); a.Add("Target Two", 6, true); a.Add("Guard", 7, false);
    b.Add("Target One", 50, true); b.Add("Target Two", 60, true); b.Add("Guard", 70, false);
    a.me.p = { 0, 0, 0 }; b.me.p = { 3, 4, 0 }; run(.5);
    IRenderer r; a.mod.OnDraw3D(&r); CHECK(r.texts.size() == 1 && r.texts[0] == "Bro  5 m");

    // Kill sharing off: told, but nothing dies
    a.npc[0]->alive = false; run(.6); CHECK(b.npc[0]->alive && Functions::ZActor_KillActor->calls == 0);
    // Kill sharing on both ways: exactly one mirrored kill, no echo, civilians untouched
    a.mod.m_ShareKills = b.mod.m_ShareKills = true;
    b.npc[1]->alive = false; run(1); CHECK(!a.npc[1]->alive && a.npc[2]->alive && b.npc[2]->alive && Functions::ZActor_KillActor->calls == 1);
    a.npc[2]->alive = false; run(.6); CHECK(b.npc[2]->alive);

    // Different level: no marker
    b.ctx.m_SceneInitParameters.m_SceneResource = "assembly:/_pro/scenes/other.entity"; run(.3); r.texts.clear(); a.mod.OnDraw3D(&r); CHECK(r.texts.empty());
    // Switching to the official server unlinks at once
    a.Server("https://config.hitman.io"); CHECK(!a.mod.m_Session && !a.mod.m_Socket);
    run(.3); CHECK(b.mod.m_Session && !b.mod.m_Session->Connected());
    std::printf("%d checks, %d failed\n", g_Count, g_Fail); return g_Fail != 0;
}
