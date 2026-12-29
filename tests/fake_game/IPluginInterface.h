// Tiny stand-in for HITMAN + ZHMModSDK, used only by the tests. Not the real game.
#pragma once
#include <cstdio>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>
#include <cstdint>
struct ZString { std::string s; ZString() = default; ZString(const char* c) : s(c) {} ZString(const std::string& c) : s(c) {}
  const char* c_str() const { return s.c_str(); } uint32_t size() const { return (uint32_t)s.size(); } std::string_view ToStringView() const { return s; } };
struct SVector2 { float x = 0, y = 0; };
struct SVector3 { float x, y, z; SVector3(float a = 0, float b = 0, float c = 0) : x(a), y(b), z(c) {} };
struct SVector4 { float x, y, z, w; };
struct SMatrix { SVector3 Trans; };
enum class TextAlignment { Left, Center, Right, Top, Middle, Bottom };
struct IRenderer { std::vector<std::string> texts; void DrawLine3D(const SVector3&, const SVector3&, const SVector4&, const SVector4&) {}
  bool WorldToScreen(const SVector3&, SVector2&) { return true; } bool IsPointInsideViewFrustum(const SVector3&) const { return true; }
  void DrawText2D(const ZString& t, const SVector2&, const SVector4&, float, float, TextAlignment, TextAlignment) { texts.push_back(t.s); } };
struct HookAction { struct Return {}; struct Continue {}; };
template <class T> struct HookResult { T v {}; bool has; HookResult(HookAction::Return, T t) : v(t), has(true) {} HookResult(HookAction::Continue) : has(false) {} };
template <> struct HookResult<void> { bool has; HookResult(HookAction::Return) : has(true) {} HookResult(HookAction::Continue) : has(false) {} };
template <class F> struct Hook;
template <class R, class... A> struct Hook<R(A...)> { using D = HookResult<R> (*)(void*, Hook*, A...); std::map<void*, D> d; std::function<R(A...)> orig;
  template <class C> void AddDetour(C* c, D f) { d[c] = f; } R CallOriginal(A... a) { return orig(a...); }
  void Fire(void* who, A... a) { d.at(who)(who, this, a...); } };
#define DECLARE_PLUGIN_DETOUR(C, R, N, ...) template <class... A> static HookResult<R> N(void* c, Hook<R(A...)>* h, A... a) { return static_cast<C*>(c)->N##_I(h, a...); } HookResult<R> N##_I(Hook<R(__VA_ARGS__)>* p_Hook, __VA_ARGS__)
#define DEFINE_PLUGIN_DETOUR(C, R, N, ...) HookResult<R> C::N##_I(Hook<R(FAKE_TYPES_##N)>* p_Hook, __VA_ARGS__)
#define FAKE_TYPES_OnGetConfigHost ZOnlineVersionConfig*, ZString*
#define FAKE_TYPES_OnGenerateCampaign ZEvergreenCampaignManager*
#define FAKE_TYPES_OnClearScene ZEntitySceneContext*, bool
#define FAKE_TYPES_OnEventSent ZAchievementManagerSimple*, uint32_t, const ZDynamicObject&
#define FAKE_TYPES_OnSetGameTension ZKnowledge*, EGameTension
#define DECLARE_ZHM_PLUGIN(X)
#define DEFINE_ZHM_PLUGIN(X) static_assert(true)
struct ZAchievementManagerSimple {}; struct ZKnowledge {}; enum class EGameTension { EGT_Undefined, EGT_Ambient }; struct ZDynamicObject { std::string json; };
struct ZOnlineVersionConfig { std::string host; };
struct ZObjectRef { int v; static ZObjectRef From(int i) { return { i }; } };
struct ZSpatialEntity { SVector3 p; SMatrix GetObjectToWorldMatrix() const { return { p }; } };
struct FakeProp { int v; int Get() const { return v; } };
struct FakeType { uint64_t m_nEntityID = 0; }; struct FakeEnt { FakeType t; FakeType* GetType() { return &t; } };
struct ZEntityRef { ZSpatialEntity* sp = nullptr; FakeEnt* ent = nullptr; explicit operator bool() const { return sp || ent; } FakeEnt* operator->() const { return ent; } int* seed = nullptr; template <class T> T* QueryInterface() const { return sp; }
  template <class T> FakeProp GetProperty(const char*) const { return { *seed }; } void SignalInputPin(const char*, const ZObjectRef& o) const { *seed = o.v; } };
template <class T> struct TEntityRef { ZEntityRef m_entityRef; T* m_pInterfaceRef = nullptr; operator bool() const { return m_pInterfaceRef; } };
struct ZEvergreenCampaignManager { TEntityRef<int> m_rSeed; };
struct ZHitman5 {}; struct IItem {}; struct ZSetpieceEntity {};
enum class EDamageEvent { eDE_UNDEFINED }; enum class EDeathBehavior { eDB_IMPACT_ANIM };
struct ZActor { ZString m_sActorName; FakeEnt ent; bool m_bContractTarget; bool dead = false; bool m_bEnabled = true; ZSpatialEntity sp; ZString GetActorName() const { return m_sActorName; } bool IsDead() { return dead; } bool IsPacified() { return false; } };
struct SInit { ZString m_SceneResource; };
struct ZEntitySceneContext { bool m_pScene = true; SInit m_SceneInitParameters; };
struct ZHitman5Module { ZEntitySceneContext* m_pEntitySceneContext; };
struct ZActorManager { std::vector<TEntityRef<ZActor>> m_activatedActors; };
struct SGameUpdateEvent {}; enum class EUpdateMode { eUpdateAlways };
template <class C, class F> struct ZMemberDelegate { template <class M> ZMemberDelegate(C*, M) {} };
struct ZGameLoopManager { template <class D> void RegisterFrameUpdate(const D&, int, EUpdateMode) {} template <class D> void UnregisterFrameUpdate(const D&, int, EUpdateMode) {} };
struct ZApplicationEngineWin32 { bool m_bSceneLoaded = true; };
struct Globals { static inline ZApplicationEngineWin32* app = new ZApplicationEngineWin32; static inline ZApplicationEngineWin32** ApplicationEngineWin32 = &app; static inline ZGameLoopManager* GameLoopManager; static inline ZHitman5Module* Hitman5Module; static inline ZActorManager* ActorManager; };
struct Hooks { static inline auto* ZOnlineVersionConfig_GetConfigHost = new Hook<ZString*(ZOnlineVersionConfig*, ZString*)>;
  static inline auto* ZEvergreenCampaignManager_OnGenerate = new Hook<ZEvergreenCampaignManager*(ZEvergreenCampaignManager*)>;
  static inline auto* ZEntitySceneContext_ClearScene = new Hook<void(ZEntitySceneContext*, bool)>;
  static inline auto* ZAchievementManagerSimple_OnEventSent = new Hook<void(ZAchievementManagerSimple*, uint32_t, const ZDynamicObject&)>;
  static inline auto* ZKnowledge_SetGameTension = new Hook<void(ZKnowledge*, EGameTension)>; };
struct FakeKill { int calls = 0; void Call(ZActor* a, TEntityRef<IItem>, TEntityRef<ZSetpieceEntity>, EDamageEvent, EDeathBehavior) { ++calls; a->dead = true; } };
struct FakeToString { void Call(ZDynamicObject* o, ZString& s) { s = o->json; } };
struct Functions { static inline FakeToString* ZDynamicObject_ToString = new FakeToString; static inline FakeKill* ZActor_KillActor = new FakeKill; };
struct FakeSdk { TEntityRef<ZHitman5> player; TEntityRef<ZHitman5> GetLocalPlayer() { return player; } };
inline FakeSdk* SDK() { static FakeSdk s; return &s; }
struct IPluginInterface { virtual ~IPluginInterface() = default; virtual void Init() {} virtual void OnEngineInitialized() {} virtual void OnDrawUI(bool) {} virtual void OnDraw3D(IRenderer*) {} virtual void OnDrawMenu() {}
  void SetSetting(ZString, ZString, ZString) {} void SetSettingInt(ZString, ZString, int64_t) {} ZString GetSetting(ZString, ZString, ZString d) { return d; } void SetSettingBool(ZString, ZString, bool) {} bool GetSettingBool(ZString, ZString, bool d) { return d; } int64_t GetSettingInt(ZString, ZString, int64_t d) { return d; } };
struct Logger { template <class... A> static void Info(const char*, A&&...) {} };
struct ImVec2 { float x, y; };
enum { ImGuiWindowFlags_NoDecoration = 1, ImGuiWindowFlags_NoInputs = 2, ImGuiWindowFlags_AlwaysAutoResize = 4, ImGuiWindowFlags_NoSavedSettings = 8, ImGuiWindowFlags_NoFocusOnAppearing = 16, ImGuiCond_FirstUseEver = 1 };
namespace ImGui { inline bool Button(const char*) { return false; } inline void SetNextWindowPos(ImVec2) {} inline void SetNextWindowBgAlpha(float) {} inline void SetNextWindowSize(ImVec2, int) {}
  inline bool Begin(const char*, bool*, int = 0) { return true; } inline void End() {} inline void TextUnformatted(const char*) {} template <class... A> void TextWrapped(const char*, A...) {} template <class... A> void TextDisabled(const char*, A...) {} template <class... A> void Text(const char*, A...) {}
  inline void Separator() {} inline void SameLine() {} inline bool InputText(const char*, char*, size_t) { return false; } inline bool InputInt(const char*, int*, int) { return false; } inline bool Checkbox(const char*, bool*) { return false; } }
#define ICON_MD_GROUP ""
