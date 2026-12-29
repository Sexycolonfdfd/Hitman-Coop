// Tiny stand-in for HITMAN + ZHMModSDK, used only by the tests. Not the real game.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>
struct ZString { std::string s; ZString() = default; ZString(const char* c) : s(c) {} ZString(const std::string& c) : s(c) {} const char* c_str() const { return s.c_str(); } uint32_t size() const { return (uint32_t)s.size(); } };
struct SVector2 { float x = 0, y = 0; }; struct SVector3 { float x, y, z; SVector3(float a = 0, float b = 0, float c = 0) : x(a), y(b), z(c) {} }; struct SVector4 { float x, y, z, w; };
enum class TextAlignment { Left, Center, Right, Top, Middle, Bottom };
struct IRenderer { std::vector<std::string> texts; bool WorldToScreen(const SVector3&, SVector2&) { return true; } bool IsPointInsideViewFrustum(const SVector3&) const { return true; }
  void DrawText2D(const ZString& t, const SVector2&, const SVector4&, float, float, TextAlignment, TextAlignment) { texts.push_back(t.s); } };
struct HookAction { struct Return {}; struct Continue {}; };
template <class T> struct HookResult { T v {}; bool has; HookResult(HookAction::Return, T t) : v(t), has(true) {} HookResult(HookAction::Continue) : has(false) {} };
template <> struct HookResult<void> { bool has; HookResult(HookAction::Return) : has(true) {} HookResult(HookAction::Continue) : has(false) {} };
template <class F> struct Hook;
template <class R, class... A> struct Hook<R(A...)> { using D = HookResult<R> (*)(void*, Hook*, A...); std::map<void*, D> d; std::function<R(A...)> orig;
  template <class C> void AddDetour(C* c, D f) { d[c] = f; } R CallOriginal(A... a) { if (orig) return orig(a...); return R(); } std::function<R(A...)> call; R Call(A... a) { if (call) return call(a...); return R(); } bool Fire(void* who, A... a) { return d.at(who)(who, this, a...).has; } };
#define DECLARE_PLUGIN_DETOUR(C, R, N, ...) template <class... A> static HookResult<R> N(void* c, Hook<R(A...)>* h, A... a) { return static_cast<C*>(c)->N##_I(h, a...); } template <class H> HookResult<R> N##_I(H* p_Hook, __VA_ARGS__)
#define DEFINE_PLUGIN_DETOUR(C, R, N, ...) template <class H> HookResult<R> C::N##_I(H* p_Hook, __VA_ARGS__)
#define DECLARE_ZHM_PLUGIN(X)
#define DEFINE_ZHM_PLUGIN(X) static_assert(true)
struct ZOnlineVersionConfig { std::string host; };
struct FakeTypeInfo { const char* pszTypeName = ""; }; struct FakeTypeID { FakeTypeInfo* GetTypeInfo() const { return nullptr; } };
struct ZObjectRef { int v = 0; static ZObjectRef From(int i) { return { i }; } bool IsEmpty() const { return true; } FakeTypeID* GetTypeID() const { return nullptr; } const void* GetData() const { return nullptr; } };
struct FakeProp { int v; int Get() const { return v; } };
struct ZEntityRef { void* m_pObj = nullptr; int* seed = nullptr; template <class T> FakeProp GetProperty(const char*) const { return { *seed }; } void SignalInputPin(const char*, const ZObjectRef& o) const { *seed = o.v; } bool operator==(const ZEntityRef& o) const { return m_pObj == o.m_pObj; } };
template <class T> struct TEntityRef { ZEntityRef m_entityRef; T* m_pInterfaceRef = nullptr; operator bool() const { return m_pInterfaceRef; } };
struct ZEvergreenCampaignManager { TEntityRef<int> m_rSeed; int rank = 1; bool running = false; int borrowedRank = -1; };
struct IBaseCharacter {}; struct ZActor : IBaseCharacter {}; struct SHitInfo {}; struct IFirearm { int cap = 8; int GetMagazineCapacity() const { return cap; } }; struct ZHM5ItemWeapon : IFirearm { ZEntityRef m_pOwner; uint16_t m_nBulletsFired = 0, m_nBulletsToFire = 1; float m_fPrecisionFactor = 1; }; struct ZSecuritySystemCameraManager {}; struct ZSecuritySystemCamera {}; struct ZHM5WeaponRecoilController { SVector2 m_vRecoil { 1, 1 }; }; struct ZGlobalOutfitKit {}; struct ZHitman5 {}; struct ZGameUIManagerEntity {}; struct ZAchievementManagerSimple {}; struct ZKnowledge {};
enum class EGameTension { EGT_Undefined, EGT_Ambient, EGT_Agitated, EGT_Searching }; enum class EGameUIMenu { eUIMenu_PauseMenu = 1 };
struct ZDynamicObject { std::string json; };
struct ZLevelManager { enum class EGameState { EGS_Disabled, EGS_PreloadAssets, EGS_WaitingForLoadVideo, EGS_Precaching, EGS_Preparing, EGS_WaitingForPrecache, EGS_LoadSaveGame, EGS_Activating, EGS_ActivatedStart, EGS_Activated, EGS_Playing, EGS_Deactivating }; };
struct SSceneInitParameters { ZString m_SceneResource; std::vector<ZString> m_aAdditionalBrickResources; ZString m_CodeNameHint; };
struct ZEntitySceneContext {}; struct ZEntityManager {}; struct SExternalReferences {}; struct ZRuntimeResourceID { static ZRuntimeResourceID FromString(const std::string&) { return {}; } };
struct ZGameTime { int64_t m_nTicks = 0; }; struct SGameUpdateEvent { ZGameTime m_GameTimeDelta; }; enum class EUpdateMode { eUpdateAlways };
template <class C, class F> struct ZMemberDelegate { template <class M> ZMemberDelegate(C*, M) {} };
struct ZGameLoopManager { template <class D> void RegisterFrameUpdate(const D&, int, EUpdateMode) {} template <class D> void UnregisterFrameUpdate(const D&, int, EUpdateMode) {} };
struct ZApplicationEngineWin32 { bool m_bSceneLoaded = true; };
struct Globals { static inline ZApplicationEngineWin32* app = new ZApplicationEngineWin32; static inline ZApplicationEngineWin32** ApplicationEngineWin32 = &app; static inline ZGameLoopManager* GameLoopManager = new ZGameLoopManager; };
#define H(N, ...) static inline auto* N = new Hook<__VA_ARGS__>
struct Hooks { H(ZOnlineVersionConfig_GetConfigHost, ZString*(ZOnlineVersionConfig*, ZString*)); H(ZEvergreenCampaignManager_OnGenerate, ZEvergreenCampaignManager*(ZEvergreenCampaignManager*)); H(ZEntitySceneContext_LoadScene, bool(ZEntitySceneContext*, SSceneInitParameters&));
  H(ZEntitySceneContext_ClearScene, void(ZEntitySceneContext*, bool)); H(ZEntityManager_DeleteEntity, void(ZEntityManager*, const ZEntityRef&, const SExternalReferences&)); H(ZSecuritySystemCameraManager_OnFrameUpdate, void(ZSecuritySystemCameraManager*, const SGameUpdateEvent&)); H(ZSecuritySystemCamera_FrameUpdate, void(ZSecuritySystemCamera*, const SGameUpdateEvent&)); H(ZHM5ItemWeapon_SetBulletsInMagazine, void(IFirearm*, int32_t)); H(ZHM5WeaponRecoilController_RecoilWeapon, void(ZHM5WeaponRecoilController*, const TEntityRef<ZHM5ItemWeapon>&)); H(SignalOutputPin, bool(ZEntityRef, uint32_t, const ZObjectRef&)); H(ZActor_YouGotHit, bool(IBaseCharacter*, const SHitInfo&)); H(ZHM5ItemWeapon_FireProjectiles, bool(ZHM5ItemWeapon*, bool));
  H(ZActor_SetOutfit, void(ZActor*, TEntityRef<ZGlobalOutfitKit>, int32_t, int32_t, bool)); H(ZKnowledge_SetGameTension, void(ZKnowledge*, EGameTension)); H(ZAchievementManagerSimple_OnEventSent, void(ZAchievementManagerSimple*, uint32_t, const ZDynamicObject&));
  H(ZLevelManager_SetGameState, void(ZLevelManager*, ZLevelManager::EGameState)); H(ZGameUIManagerEntity_TryOpenMenu, bool(ZGameUIManagerEntity*, EGameUIMenu, bool)); };
#undef H
struct FakeToString { void Call(ZDynamicObject* o, ZString& s) { s = o->json; } }; struct Functions { static inline FakeToString* ZDynamicObject_ToString = new FakeToString; };
struct FakeSdk { std::vector<uint32_t> chunks { 1 }; int mounted = 0; TEntityRef<ZHitman5> GetLocalPlayer() { return {}; } const std::vector<uint32_t>& GetChunkIndicesForRuntimeResourceId(const ZRuntimeResourceID&) { return chunks; } bool IsChunkMounted(uint32_t) { return false; } void MountChunk(uint32_t) { ++mounted; } };
inline FakeSdk* SDK() { static FakeSdk s; return &s; }
struct IPluginInterface { virtual ~IPluginInterface() = default; virtual void Init() {} virtual void OnEngineInitialized() {} virtual void OnDrawUI(bool) {} virtual void OnDraw3D(IRenderer*) {} virtual void OnDrawMenu() {}
  void SetSetting(ZString, ZString, ZString) {} void SetSettingInt(ZString, ZString, int64_t) {} void SetSettingBool(ZString, ZString, bool) {} ZString GetSetting(ZString, ZString, ZString d) { return d; } bool GetSettingBool(ZString, ZString, bool d) { return d; } int64_t GetSettingInt(ZString, ZString, int64_t d) { return d; } };
struct ImVec2 { float x, y; };
enum { ImGuiWindowFlags_NoDecoration = 1, ImGuiWindowFlags_NoInputs = 2, ImGuiWindowFlags_AlwaysAutoResize = 4, ImGuiWindowFlags_NoSavedSettings = 8, ImGuiWindowFlags_NoFocusOnAppearing = 16, ImGuiCond_FirstUseEver = 1 };
namespace ImGui { inline bool Button(const char*) { return false; } inline void SetNextWindowPos(ImVec2) {} inline void SetNextWindowBgAlpha(float) {} inline void SetNextWindowSize(ImVec2, int) {}
  inline bool Begin(const char*, bool*, int = 0) { return true; } inline void End() {} inline void TextUnformatted(const char*) {} template <class... A> void TextWrapped(const char*, A...) {} template <class... A> void TextDisabled(const char*, A...) {} template <class... A> void Text(const char*, A...) {}
  inline void Separator() {} inline void SameLine() {} inline bool InputText(const char*, char*, size_t) { return false; } inline bool InputInt(const char*, int*, int) { return false; } inline bool Checkbox(const char*, bool*) { return false; } }
#define ICON_MD_GROUP ""
#define ICON_MD_TUNE ""
