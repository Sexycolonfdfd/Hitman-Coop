// Runs two copies of our plugin against a fake game and a fake engine, over the real socket.
#include <atomic>
#include <chrono>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <IPluginInterface.h>
#include <FakeEngine.h>
#include "../src/CodeSocket.h"
#include "../src/CoopCore.h"
#define private public
#include "../src/CoopFreelancer.h"
#undef private
#include "../src/CoopFreelancer.cpp"
static int g_Fail = 0, g_Count = 0;
#define CHECK(x) do { ++g_Count; if (!(x)) { ++g_Fail; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)
struct P {
    CoopFreelancer mod; int seed; ZEvergreenCampaignManager camp; ZEntitySceneContext ctx;
    P(const char* n, int s) : seed(s) { camp.m_rSeed.m_entityRef.seed = &seed; mod.Init(); mod.OnEngineInitialized(); mod.OnDrawUI(false); snprintf(mod.m_Name, 25, "%s", n); snprintf(mod.m_Code, 33, "brothers"); snprintf(mod.m_Address, 46, "127.0.0.1"); mod.m_Port = 47333; }
    void Server(const char* h) { ZOnlineVersionConfig c { h }; ZString o; Hooks::ZOnlineVersionConfig_GetConfigHost->Fire(&mod, &c, &o); CHECK(o.s == h); }
    void Generate() { Hooks::ZEvergreenCampaignManager_OnGenerate->Fire(&mod, &camp); }
    SSceneInitParameters Load(const char* s, std::vector<ZString> b = {}) { SSceneInitParameters p { s, b, "code" }; Hooks::ZEntitySceneContext_LoadScene->Fire(&mod, &ctx, p); return p; }
    bool Event(const char* e) { ZAchievementManagerSimple m; ZDynamicObject o { std::string("{\"Name\":\"") + e + "\"}" }; return Hooks::ZAchievementManagerSimple_OnEventSent->Fire(&mod, &m, 0u, o); }
    bool Linked() { return mod.m_Status.state == coop::SessionState::Connected; }
};
int main() {
    Hooks::ZOnlineVersionConfig_GetConfigHost->orig = [](ZOnlineVersionConfig* c, ZString* o) { *o = c->host; return o; };
    P a("Me", 111), b("Bro", 222);
    auto run = [&](double s) { for (int i = 0; i < s * 100; ++i) { a.mod.OnFrameUpdate({}); b.mod.OnFrameUpdate({}); a.mod.OnDrawUI(true); std::this_thread::sleep_for(std::chrono::milliseconds(10)); } };

    a.mod.Start(true); CHECK(!a.mod.m_Session);                                  // locked before any server is seen
    a.Server("https://config.hitman.io"); a.mod.Start(true); CHECK(!a.mod.m_Session); run(.05); CHECK(a.mod.m_World.poses == 0); // and on the official one
    a.Generate(); CHECK(a.seed == 111);
    a.Server("http://127.0.0.1"); b.Server("http://127.0.0.1");
    snprintf(b.mod.m_Code, 33, "abc"); b.mod.Start(false); CHECK(!b.mod.m_Session); // code too short
    a.mod.Start(true); snprintf(b.mod.m_Code, 33, "wrong one"); b.mod.Start(false); run(.3);
    CHECK(!a.Linked() && !b.Linked() && a.mod.m_Message.find("don't match") != std::string::npos);
    snprintf(b.mod.m_Code, 33, "brothers"); b.mod.Start(false); b.Generate(); CHECK(b.seed == 222); // host has no campaign yet
    run(.3); CHECK(a.Linked() && b.Linked() && b.mod.m_Status.peerName == "Me");
    // The board: the same roll for both, whoever is first, with the host's rank borrowed and given back
    int boardSeed = 0, boardRank = 0, made = 0;
    Hooks::ZEvergreenCampaignManager_OnGenerate->orig = [&](ZEvergreenCampaignManager* c) { boardSeed = *c->m_rSeed.m_entityRef.seed; boardRank = c->borrowedRank; ++made; if (made == 1) Hooks::ZEvergreenCampaignManager_OnGenerate->Fire(&b.mod, c); return c; };
    Hooks::ZEvergreenCampaignManager_OnGenerate->call = [&](ZEvergreenCampaignManager* c) { Hooks::ZEvergreenCampaignManager_OnGenerate->Fire(&b.mod, c); return c; };
    a.camp.rank = 3; b.camp.rank = 1;
    a.Generate(); CHECK(a.seed == 111); run(.5); CHECK(made == 0); // told, but not swapped under them at once
    run(1); CHECK(made == 1 && boardSeed == 111 && boardRank == 3 && b.seed == 111 && b.camp.rank == 1 && b.camp.borrowedRank == -1);
    run(1.5); CHECK(made == 1); b.Generate(); CHECK(made == 2 && boardRank == 3);
    a.seed = 500; a.Generate(); GamePause::by = "UI_Menus"; run(1.5); CHECK(made == 2); GamePause::by = ""; run(1.5); CHECK(made == 3 && boardSeed == 500); // not while a menu is open
    b.camp.running = true; a.seed = 111; a.Generate(); run(1.5); CHECK(made == 3 && b.mod.m_World.toasts.back().text.find("give up yours") != std::string::npos); b.camp.running = false; run(1.3); CHECK(made == 4 && boardSeed == 111);
    CHECK(!Campaign::Parse("5") && !Campaign::Parse("1 2 3 2 0 1 0 1") && !Campaign::Parse("1 2 0 1 0 1 0 1 9") && !Campaign::Parse("") && Campaign::Parse("-7 2 0 1 0 1 0 1")->seed == -7);
    // Campaign again after the partner relinks
    b.mod.Stop("x"); CHECK(!b.mod.m_Roll); run(.1); a.mod.m_WasConnected = false; b.mod.Start(false); run(.4); CHECK(b.mod.m_Roll && b.mod.m_Roll->seed == 111);
    // The joining side retries by itself, and keeps the campaign
    b.mod.m_Session->st.state = coop::SessionState::Failed; b.mod.m_Session->sock = cofl::CodeSocket::Open(0, "zzzz", b.mod.m_Message); run(.1); CHECK(b.mod.m_RetryAt > 0); b.mod.m_RetryAt = 1; run(.4); CHECK(b.Linked() && b.mod.m_Roll->seed == 111);

    b.mod.m_Session->SendMissionEvent("Cofl_Call", ""); b.mod.m_Session->SendMissionEvent("Coop_Kill", "x"); run(.2);
    CHECK(a.mod.m_World.toasts.back().text == "Bro needs you!"); CHECK(a.mod.m_World.engineEvents.size() == 1 && a.mod.m_World.engineEvents[0] == "Coop_Kill");
    b.mod.m_Session->SendMissionEvent("Cofl_Roll", "5 1 0 1 0 1 0 1"); run(.1); CHECK(a.mod.m_Roll->seed == 111); // only the host decides the campaign

    CHECK(!a.mod.m_World.sounds && !b.mod.m_World.sounds); // no Windows alert sound on notices
    // Levels: joined in the host's version, our own PC's parts kept; the safehouse never shared
    b.mod.m_Session->redirect = { "miami_host", { "targets_a", "intel_8cores" }, "h" };
    auto p = b.Load("assembly:/x/miami/mine", { ZString("targets_b"), ZString("intel_4cores") });
    CHECK(p.m_SceneResource.s == "miami_host" && p.m_aAdditionalBrickResources.size() == 2 && p.m_aAdditionalBrickResources[0].s == "targets_a" && p.m_aAdditionalBrickResources[1].s == "intel_4cores");
    CHECK(b.mod.m_Session->busy == 120); run(.1); CHECK(b.mod.m_World.in && b.mod.m_Status.synced);
    p = b.Load("assembly:/_pro/scenes/missions/snug/mine"); CHECK(p.m_SceneResource.s == "assembly:/_pro/scenes/missions/snug/mine"); run(.1); CHECK(!b.mod.m_World.in && !b.mod.m_Status.synced);
    b.mod.m_Session->redirect = { "assembly:/_pro/scenes/missions/snug/host", {}, "" }; p = b.Load("assembly:/x/miami/mine"); CHECK(p.m_SceneResource.s == "assembly:/x/miami/mine"); run(.1); CHECK(b.mod.m_Status.synced);
    Hooks::ZLevelManager_SetGameState->Fire(&b.mod, nullptr, ZLevelManager::EGameState::EGS_Playing); run(.05); CHECK(b.mod.m_Session->busy == 0);

    IRenderer r; b.mod.OnDraw3D(&r); CHECK(r.texts.size() == 1 && r.texts[0] == "Me  5 m");
    // Hits and events
    auto& s = *b.mod.m_Session; s.claims.clear(); ZActor npc; SHitInfo hit; CHECK(!Hooks::ZActor_YouGotHit->Fire(&b.mod, &npc, hit)); CHECK(s.claims.size() == 1);
    b.mod.m_World.isPartner = true; CHECK(Hooks::ZActor_YouGotHit->Fire(&b.mod, &npc, hit)); b.mod.m_World.isPartner = false; // the partner can't be hurt
    b.mod.m_World.named = { 9 }; b.Event("Investigate"); CHECK(s.claims.back() == 9); size_t n = s.claims.size(); b.Event("BodyFound"); CHECK(s.claims.size() == n);
    s.out.clear(); b.Event("Kill"); CHECK(s.out.size() == 1 && b.mod.m_World.noted == 1);
    b.mod.m_World.partnerKill = true; CHECK(!b.Event("Kill") && s.out.size() == 1); CHECK(b.mod.m_World.noted == 2); b.Event("Pacify"); CHECK(b.mod.m_World.noted == 2); b.mod.m_IgnorePartnerKills = true; CHECK(b.Event("Kill")); b.mod.m_World.partnerKill = false; CHECK(!b.Event("Kill"));
    // Alert levels
    ZKnowledge k; int got = -1; Hooks::ZKnowledge_SetGameTension->orig = [&](ZKnowledge*, EGameTension t) { got = (int)t; };
    auto T = [&](EGameTension t) { return Hooks::ZKnowledge_SetGameTension->Fire(&b.mod, &k, t); };
    CHECK(!T(EGameTension::EGT_Searching)); CrashGuards::floor = 3; CHECK(T(EGameTension::EGT_Ambient) && got == 3); CrashGuards::floor = 0; CrashGuards::standIn = true; CHECK(T(EGameTension::EGT_Searching) && got == 1); CHECK(!T(EGameTension::EGT_Undefined)); CrashGuards::standIn = false;
    // Anything that stops our game (a photo, not only a menu) is told, and the clock is watched
    b.mod.OnFrameUpdate({ { 7 } }); CHECK(GamePause::ticks == 7); CHECK(b.mod.m_Session->told.menu == 0); GamePause::by = "Photo"; run(.05); CHECK(b.mod.m_StoppedBy == "Photo" && b.mod.m_Session->told.menu > 0); GamePause::by.clear(); run(.05); CHECK(b.mod.m_StoppedBy.empty() && b.mod.m_Session->told.menu == 0);
    b.mod.m_PauseTogether = false; run(.05); CHECK(!b.mod.m_World.pause);

    // The level's root being deleted: once, and only for the root
    { int x = 0, y = 0; ZEntityManager em; SExternalReferences refs; auto& w = b.mod.m_World; w.root = &x; ZEntityRef other { &y }, root { &x };
      CHECK(!Hooks::ZEntityManager_DeleteEntity->Fire(&b.mod, &em, other, refs) && w.rootGone == 0);
      CHECK(!Hooks::ZEntityManager_DeleteEntity->Fire(&b.mod, &em, root, refs) && w.rootGone == 1);
      Hooks::ZEntityManager_DeleteEntity->Fire(&b.mod, &em, root, refs); CHECK(w.rootGone == 1); }
    // The safehouse together, only when asked for: people only, no pausing for each other, our own level loaded
    b.mod.m_PauseTogether = true; run(.05); CHECK(b.mod.m_World.pause && !b.mod.m_World.onlyPeople);
    b.mod.m_SafehouseTogether = true; p = b.Load("assembly:/_pro/scenes/missions/snug/mine", { ZString("night") });
    CHECK(p.m_SceneResource.s == "assembly:/_pro/scenes/missions/snug/mine" && p.m_aAdditionalBrickResources.size() == 1);
    run(.1); CHECK(b.mod.m_World.in && b.mod.m_World.onlyPeople && !b.mod.m_World.pause && b.mod.m_World.scene.bricks.empty());
    b.mod.m_Session->redirect = {}; b.Load("assembly:/x/miami/mine"); run(.1); CHECK(b.mod.m_World.in && !b.mod.m_World.onlyPeople && b.mod.m_World.pause);
    b.mod.m_SafehouseTogether = false; b.Load("assembly:/_pro/scenes/missions/snug/mine"); run(.1); CHECK(!b.mod.m_World.in && !b.mod.m_World.onlyPeople);

    // Money: only when the game has it loaded, once per ask, never with the lock closed
    { auto& m = b.mod; m.m_MoneyAsked = 500; run(.05); CHECK(Money::has == -1 && m.m_MoneyAsked == -1 && m.m_Money == -1);
      Money::has = 100; run(.6); CHECK(m.m_Money == 100); m.m_MoneyAsked = 5000; run(.05); CHECK(Money::has == 5000 && m.m_Money == 5000 && m.m_MoneyAsked == -1);
      m.m_InSafehouse = true; m.m_MoneyAsked = 9000; run(.05); CHECK(Money::has == 9000); Money::has = 50; run(.6); CHECK(Money::has == 9000); // given up a campaign
      b.mod.m_MoneyKept = -1; m.m_InSafehouse = false; m.m_MoneyAsked = 5000; run(.05); Money::has = 4000; run(.6); CHECK(Money::has == 4000); Money::has = 5000; // spent in a mission
      m.m_PrivateServer = false; m.m_MoneyAsked = 7; m.UpdateMoney(1e9); CHECK(Money::has == 5000 && m.m_Money == -1 && m.m_MoneyAsked == -1); m.m_PrivateServer = true;
      m.m_ShowTrainer = true; run(.6); m.OnDrawUI(true); m.m_ShowTrainer = false; }

    // Trainer: off until ticked, only in a mission, never with the lock closed
    { auto& m = b.mod; auto& t = m.m_Trainer; ZSecuritySystemCamera cam; ZSecuritySystemCameraManager cams; SGameUpdateEvent ev; ZHM5ItemWeapon gun; ZHM5WeaponRecoilController rc; TEntityRef<ZHM5ItemWeapon> gr; int mag = -1;
      Hooks::ZHM5ItemWeapon_SetBulletsInMagazine->orig = [&](IFirearm*, int32_t n) { mag = n; };
      auto Cam = [&] { return Hooks::ZSecuritySystemCamera_FrameUpdate->Fire(&m, &cam, ev) && Hooks::ZSecuritySystemCameraManager_OnFrameUpdate->Fire(&m, &cams, ev); }; auto Shoot = [&](int n) { return Hooks::ZHM5ItemWeapon_SetBulletsInMagazine->Fire(&m, &gun, n); };
      t.ghostCameras = t.ammo = t.aim = t.oneHit = true; run(.05); CHECK(!m.m_TrainerOn && !Cam() && !Shoot(3)); // the safehouse
      b.Load("assembly:/x/miami/mine"); run(.2); CHECK(m.m_TrainerOn && t.applied > 0 && Cam());
      CHECK(Shoot(3) && mag == 8); CHECK(!Shoot(8)); Trainer::ours = false; CHECK(!Shoot(3)); Trainer::ours = true;
      CHECK(Hooks::ZHM5WeaponRecoilController_RecoilWeapon->Fire(&m, &rc, gr) && rc.m_vRecoil.x == 0);
      ZActor n1, n2, n3; SHitInfo h; Hooks::ZActor_YouGotHit->Fire(&m, &n1, h); CHECK(Trainer::weak == 1);
      Trainer::targets = { { &n1, "far", 0, 0, 0, 90 }, { &n2, "near", 0, 0, 0, 5 } }; run(.2); CHECK(m.m_Targets.size() == 2 && m.m_Targets[0].actor == &n2);
      auto& cl = m.m_Session->claims; cl.clear(); m.m_KillAsked = &n3; run(.05); CHECK(Trainer::killed.empty()); // not in the level: nobody
      m.m_KillAsked = &n1; run(.05); CHECK(Trainer::killed.size() == 1 && Trainer::killed[0] == &n1 && cl.size() == 1 && !m.m_KillAsked);
      m.m_KillAll = true; run(.05); CHECK(Trainer::killed.size() == 2 && !m.m_KillAll); m.m_GoToPartner = true; run(.05); CHECK(m.m_World.regrouped == 1);
      t.showTargets = true; Trainer::targets = { { &n2, "t", 0, 0, 0, 5 } }; run(.2); IRenderer r2; m.OnDraw3D(&r2); CHECK(r2.texts.size() == 2);
      m.m_World.isPartner = true; run(.2); CHECK(m.m_Targets.empty()); m.m_World.isPartner = false;
      m.m_ShowTrainer = true; m.OnDrawUI(true);
      b.Server("https://config.hitman.io"); run(.05); CHECK(!m.m_TrainerOn && !Cam() && !Shoot(3)); }

    a.Server("https://config.hitman.io"); CHECK(!a.mod.m_Session );     // official servers: unlinks at once
    std::printf("%d checks, %d failed\n", g_Count, g_Fail); return g_Fail != 0;
}
