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
#include <unordered_map>
#include <FakePartnerBody.h>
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
    void Add(const char* n, uint64_t id, bool t) { npc.push_back(std::make_unique<ZActor>()); npc.back()->m_sActorName = n; npc.back()->ent.t.m_nEntityID = id; npc.back()->m_bContractTarget = t; auto* a = npc.back().get(); TEntityRef<ZActor> r; r.m_pInterfaceRef = a; r.m_entityRef.sp = &a->sp; r.m_entityRef.ent = &a->ent; actors.m_activatedActors.push_back(r); }
    void Use() { Globals::Hitman5Module = &module; Globals::ActorManager = &actors; SDK()->player.m_pInterfaceRef = &hitman; SDK()->player.m_entityRef.sp = &me; }
    void Frame() { Use(); mod.OnFrameUpdate({}); mod.OnDrawUI(true); }
    void Server(const char* h) { ZOnlineVersionConfig c { h }; ZString out; Hooks::ZOnlineVersionConfig_GetConfigHost->Fire(&mod, &c, &out); CHECK(out.s == h); }
    void GameEvent(const char* e, const char* who) { ZAchievementManagerSimple m; ZDynamicObject o { std::string("{\"Name\":\"") + e + "\",\"Value\":{\"ActorName\":\"" + who + "\"}}" }; Hooks::ZAchievementManagerSimple_OnEventSent->Fire(&mod, &m, 0u, o); }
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

    for (World* w : { &a, &b }) { w->Add("Target One", 5, true); w->Add("Target Two", 6, true); w->Add("Guard", 7, false); w->Add("John Doe", 8, false); w->Add("John Doe", 9, false); w->Add("Twin", 10, false); w->Add("Twin", 10, false); w->Add("Cook", 11, false); }
    a.me.p = { 0, 0, 0 }; b.me.p = { 3, 4, 0 }; run(3.5);
    IRenderer r; a.mod.OnDraw3D(&r); CHECK(r.texts.size() == 1 && r.texts[0] == "Bro  5 m");
    CHECK(a.mod.m_Body.shown && b.mod.m_Body.shown && a.mod.m_Body.at.pos.y == 4 && a.mod.m_Body.poses > 40 && a.mod.m_Body.skeleton.size() == 3 && a.mod.m_Body.wearing.variation == 2);
    a.mod.m_ShowPartner = false; run(.1); CHECK(!a.mod.m_Body.shown); a.mod.m_ShowPartner = true;

    auto& kills = Functions::ZActor_KillActor->calls;
    // Kill sharing off: told, but nothing dies
    b.mod.m_ShareKills = false; a.npc[0]->dead = true; a.GameEvent("Kill", "Target One"); run(.6); CHECK(!b.npc[0]->dead && kills == 0); b.mod.m_ShareKills = true;
    // A target, both ways, no echo
    b.npc[1]->dead = true; b.GameEvent("Kill", "Target Two"); run(1); CHECK(a.npc[1]->dead && kills == 1);
    // A guard knocked out stays a knock-out
    a.npc[2]->dead = true; a.GameEvent("Pacify", "Guard"); run(1); CHECK(b.npc[2]->dead && kills == 1 && PartnerBody::knockOuts == 1);
    // The right John Doe of two, by id
    a.npc[4]->dead = true; a.GameEvent("Kill", "John Doe"); run(1); CHECK(b.npc[4]->dead && !b.npc[3]->dead && kills == 2);
    // Two that can't be told apart: nothing happens
    a.npc[5]->dead = true; a.GameEvent("Kill", "Twin"); run(1); CHECK(!b.npc[5]->dead && !b.npc[6]->dead && kills == 2);
    // Went down with no kill event (scripted): not shared
    a.npc[7]->dead = true; run(3.5); CHECK(!b.npc[7]->dead && kills == 2);
    // Guard alerts are off until switched on
    CHECK(b.mod.m_Body.alerts == 0); a.mod.m_ShareAlerts = b.mod.m_ShareAlerts = true; run(.5); CHECK(b.mod.m_Body.alerts > 0);

    // Different level: no marker
    b.ctx.m_SceneInitParameters.m_SceneResource = "assembly:/_pro/scenes/other.entity"; run(.3); r.texts.clear(); a.mod.OnDraw3D(&r); CHECK(r.texts.empty() && !a.mod.m_Body.shown);
    // The safehouse: nobody is spawned there
    for (World* w : { &a, &b }) w->ctx.m_SceneInitParameters.m_SceneResource = "assembly:/_pro/scenes/missions/snug/scene.entity"; run(.3); CHECK(!a.mod.m_Body.shown);
    // Switching to the official server unlinks at once
    a.Server("https://config.hitman.io"); CHECK(!a.mod.m_Session && !a.mod.m_Socket);
    run(.3); CHECK(b.mod.m_Session && !b.mod.m_Session->Connected());
    std::printf("%d checks, %d failed\n", g_Count, g_Fail); return g_Fail != 0;
}
