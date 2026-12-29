// A small stand-in for the sync engine, for testing our own plugin code around it. It links two
// copies over our real socket and passes messages; it shares no NPCs. Not the real engine.
#pragma once
#include <cstring>
#include <deque>
#include <memory>
#include <unordered_map>
#include "coop/Math.h"
#include "coop/Socket.h"
#include "IPluginInterface.h"
struct SdkWorld;
namespace coop {
enum LoadStage { LoadStage_None, LoadStage_Clearing, LoadStage_Loading, LoadStage_Preparing, LoadStage_Activating };
struct SceneDesc { std::string scene; std::vector<std::string> bricks; std::string codename; static bool IsMachineBrick(const std::string& b) { return b.find("cores") != std::string::npos; } };
struct MsgPlayerState { uint8_t menu = 0; std::string heldItem; };
enum class SessionState { Idle, Listening, Connecting, Connected, Failed };
struct SessionStatus { SessionState state = SessionState::Idle; std::string message, peerName; bool synced = false, peerPaused = false, peerStateKnown = false; MsgPlayerState peerState; size_t npcsTracked = 0; };
struct SessionConfig { std::string playerName, modVersion; };
namespace GameEvents { struct Takedown {}; struct Tally { MsgPlayerState s; void Reset() {} bool Add(const std::string&, const std::string&) { return true; } const MsgPlayerState& State() const { return s; } };
  inline bool ReadTakedown(const std::string& n, const std::string&, Takedown&) { return n == "Kill" || n == "Pacify"; } inline std::string EncodeTakedown(const Takedown&) { return "T"; } }
inline std::string LocalLanAddress() { return ""; } inline std::string LocalTailscaleAddress() { return ""; }
struct Session {
    Session(SdkWorld& w, SessionConfig c) : world(w), cfg(c) {}
    void Host(std::unique_ptr<IDatagramSocket> s) { sock = std::move(s); st.state = SessionState::Listening; }
    void Join(std::unique_ptr<IDatagramSocket> s, const Endpoint& e, double) { sock = std::move(s); peer = e; st.state = SessionState::Connecting; }
    void Leave(const std::string&, double) { left = true; } bool Active() const { return !left; } bool Synced() const { return st.synced; } SessionStatus Status() const { return st; }
    void OnLocalSceneLoaded() {} void OnLocalSceneUnloaded() {} void NotifyBusy(double, int s, uint8_t = 0, const std::string& = {}) { busy = s; } void SetLocalPlayerState(const MsgPlayerState& s) { told = s; } MsgPlayerState told;
    void SendMissionEvent(const std::string& n, const std::string& j) { if (st.state == SessionState::Connected) out.push_back(n + "|" + j); }
    void ClaimNpc(uint64_t id, double, double = 3, const char* = "") { claims.push_back(id); }
    bool RedirectFor(const SceneDesc&, SceneDesc& o) const { if (redirect.scene.empty()) return false; o = redirect; return true; }
    void Tick(double, float);
    SdkWorld& world; SessionConfig cfg; std::unique_ptr<IDatagramSocket> sock; Endpoint peer; SessionStatus st; bool left = false; int busy = 0; std::deque<std::string> out; std::vector<uint64_t> claims; SceneDesc redirect;
};
}
#include "../../src/Campaign.h"
namespace Campaign { inline std::optional<Roll> Read(ZEvergreenCampaignManager* m) { return Parse(ToText({ m->m_rSeed.m_entityRef.template GetProperty<int>("").Get(), { m->rank, 0, 1, 0, 6, 1, 1 } })); } inline bool Running(ZEvergreenCampaignManager* m) { return m->running; }
inline Borrowed::Borrowed(ZEvergreenCampaignManager* m, const Roll& r) : m_Manager(m) { m->borrowedRank = r.numbers[0]; } inline Borrowed::~Borrowed() { m_Manager->borrowedRank = -1; } }
namespace Money { constexpr int c_Most = 9999999; inline int has = -1; inline int Get() { return has; } inline bool Set(int n) { if (has < 0) return false; has = n; return true; } inline std::string Describe() { return has < 0 ? "none" : "one"; } }
struct Trainer { std::atomic<bool> ghostPeople { false }, ghostCameras { false }, ammo { false }, health { false }, aim { false }, oneHit { false }, showTargets { false };
    struct Target { ZActor* actor = nullptr; std::string name; float x = 0, y = 0, z = 0, distance = 0; bool out = false; };
    int applied = 0; void Apply() { ++applied; } void Forget() {} static inline std::vector<Target> targets; static inline std::vector<ZActor*> killed; static inline bool ours = true; static inline int weak = 0;
    static std::vector<Target> FindTargets() { return targets; } static void Kill(ZActor* a) { killed.push_back(a); std::erase_if(targets, [&](auto& t) { return t.actor == a; }); } static bool IsOurs(const ZHM5ItemWeapon*) { return ours; } static void NextHitKills(ZActor*) { ++weak; } };
struct SdkWorld {
    int regrouped = 0; bool RegroupToPartner(std::string&) { ++regrouped; return true; }
    enum class ToastKind { Info, Partner, Chat, Warning }; struct Toast { std::string text; double time; };
    std::function<bool(const std::string&, const std::string&)> m_EventHook; std::vector<Toast> toasts; std::vector<std::string> engineEvents; coop::SceneDesc scene; bool in = false, pause = true, partnerKill = false, isPartner = false; int cleared = 0, noted = 0; double now = 0; std::vector<uint64_t> named;
    bool sounds = true; void SetSounds(bool p) { sounds = p; } void SetTrace(std::function<void(const std::string&)>) {} void NotifyAs(ToastKind, const std::string& t) { toasts.push_back({ t, now }); } void Notify(const std::string& t) { NotifyAs(ToastKind::Info, t); } std::vector<Toast> CopyToasts() const { return toasts; }
    bool onlyPeople = false; void SetOnlyPeople(bool p) { onlyPeople = p; } bool OnlyPeople() const { return onlyPeople; } void* root = nullptr; int rootGone = 0; bool IsClearedRoot(const ZEntityRef& e) const { return root && e.m_pObj == root; } void OnRootDeleting() { root = nullptr; ++rootGone; }
    static bool IsMissionScene(const std::string& s) { return s.find("frontend") == std::string::npos; }
    void OnSceneLoading(const coop::SceneDesc& s) { scene = s; entered = IsMissionScene(s.scene); in = false; } bool entered = false; bool UpdateSceneState() { if (entered && !in) { in = true; return true; } return false; }
    void OnSceneCleared() { ++cleared; in = entered = false; } bool IsInScene() const { return in; } coop::SceneDesc CurrentScene() const { return scene; }
    bool IsPartnerActor(const void*) const { return isPartner; } bool HitByOurPlayer(const void*) const { return true; } uint64_t NpcIdOf(ZActor*) const { return 5; } void OnOwnShot() {} void OnActorOutfitSet(ZActor*, ZGlobalOutfitKit*, int, int, bool) {}
    bool IsPartnerKillEvent(const std::string&, bool = false) const { return partnerKill; } void AddPartnerKillKey(const std::string&, const std::string&) {} void NotePacified(const std::string&, bool) { ++noted; } std::vector<uint64_t> NpcsNamedIn(const std::string&) const { return named; }
    std::string LocalHeldItem() const { return ""; } std::vector<uint64_t> TakeNoiseClaims() { return {}; } void SetPartnerName(const std::string&) {} std::vector<std::pair<std::string, std::string>> TakeOutgoingEvents() { return {}; } void SetClock(double n) { now = n; } void SetPauseTogether(bool p) { pause = p; }
    void UpdateMarks() {} void UpdatePartnerGlow(bool) {} void UpdatePeerAlerts() {} void UpdatePauseCap() {} void SetPartnerHeldItem(const std::string&) {} int poses = 0; void UpdatePoses() { ++poses; } bool GetPartnerPosition(coop::Vec3& p) const { p = { 3, 4, 0 }; return true; } bool GetLocalAvatar(coop::Transform&) const { return true; }
    void OnPeerMissionEvent(const std::string& n, const std::string& j) { if (!m_EventHook(n, j)) engineEvents.push_back(n); }
};
inline void coop::Session::Tick(double, float) {
    uint8_t b[1500]; Endpoint f; int n;
    while ((n = sock->RecvFrom(f, b, sizeof b)) >= 0) { peer = f; std::string m((char*)b, n); if (m[0] == 'H') { st.peerName = m.substr(1); st.state = SessionState::Connected; } else { auto p = m.find('|'); world.OnPeerMissionEvent(m.substr(1, p - 1), m.substr(p + 1)); } }
    st.synced = st.state == SessionState::Connected && world.IsInScene();
    if (!peer.port) return; std::string h = "H" + cfg.playerName; sock->SendTo(peer, (const uint8_t*)h.data(), h.size());
    while (!out.empty()) { std::string m = "E" + out.front(); out.pop_front(); sock->SendTo(peer, (const uint8_t*)m.data(), m.size()); }
}
namespace CoopLog { inline void SetGameClock(double (*)()) {} inline void Open(const std::string&, const std::string&) {} inline void Info(const char*, const std::string&) {} inline void Error(const char*, const std::string&) {} }
namespace BlackBox { inline void SetClock(double (*)()) {} } namespace PoseHook { inline void Uninstall() {} } namespace GamePause { inline std::string by; inline int64_t ticks = -1; inline bool MenuOpen() { return !by.empty(); } inline std::string StoppedBy() { return by; } inline void NoteGameTime(int64_t t, double) { ticks = t; } }
namespace CrashGuards { inline int floor = 0; inline bool standIn = false; inline int Install() { return 0; } inline int Count() { return 0; } inline std::string Report() { return ""; } inline void Uninstall() {} inline bool IsStandInKnowledge(const void*) { return standIn; } inline int32_t AlertFloor(const void*) { return floor; } }
namespace WorldScript { enum ValueKind : int { Value_None, Value_Bool = 2, Value_Other = -1 }; inline ValueKind KindOf(const char*) { return Value_None; } inline void SetShared(bool) {} inline void OnOutputPin(void*, uint32_t, ValueKind, uint32_t, const char*) {} }
