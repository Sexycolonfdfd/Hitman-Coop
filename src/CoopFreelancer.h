// CoopFreelancer. Its sync engine is HITMAN Co-op by Jordan Rodrigues
// (https://github.com/JordanRodrigues021/hitman-coop), GPL-3.0 with additional terms, see
// vendor/hitman-coop/LICENSE. This is not the official HITMAN Co-op and is not made, supported
// or endorsed by Jordan Rodrigues. The way the engine is connected to the game here follows its
// HitmanCoop.cpp, Copyright (C) 2026 Jordan Rodrigues; changed for CoopFreelancer, December 2026.
#pragma once

#include <atomic>
#include <memory>
#include <mutex>
#include <string>

#include <IPluginInterface.h>

#include "CodeSocket.h"
#include "CoopCore.h"
#ifdef COFL_FAKE_GAME
#include <FakeEngine.h>
#else
#include "SdkWorld.h"
#include "coop/GameEvents.h"
#include "coop/Session.h"

class ZAchievementManagerSimple;
class ZDynamicObject;
class IBaseCharacter;
class ZKnowledge;
struct SHitInfo;
#endif

class CoopFreelancer : public IPluginInterface {
public:
    ~CoopFreelancer() override;
    void Init() override;
    void OnEngineInitialized() override;
    void OnDrawMenu() override;
    void OnDrawUI(bool p_HasFocus) override;
    void OnDraw3D(IRenderer* p_Renderer) override;

private:
    // Ours: the safety lock and the shared campaign
    DECLARE_PLUGIN_DETOUR(CoopFreelancer, ZString*, OnGetConfigHost, ZOnlineVersionConfig* th, ZString* out);
    DECLARE_PLUGIN_DETOUR(CoopFreelancer, ZEvergreenCampaignManager*, OnGenerateCampaign, ZEvergreenCampaignManager* th);
    // What the engine needs to hear from the game
    DECLARE_PLUGIN_DETOUR(CoopFreelancer, bool, OnLoadScene, ZEntitySceneContext* th, SSceneInitParameters& p_Parameters);
    DECLARE_PLUGIN_DETOUR(CoopFreelancer, void, OnClearScene, ZEntitySceneContext* th, bool p_FullyUnload);
    DECLARE_PLUGIN_DETOUR(CoopFreelancer, void, OnDeleteEntity, ZEntityManager* th, const ZEntityRef& p_Entity, const SExternalReferences& p_Refs);
    DECLARE_PLUGIN_DETOUR(CoopFreelancer, bool, OnSignalOutputPin, ZEntityRef p_Entity, uint32_t p_PinId, const ZObjectRef& p_Data);
    DECLARE_PLUGIN_DETOUR(CoopFreelancer, bool, OnActorHit, IBaseCharacter* th, const SHitInfo& p_Hit);
    DECLARE_PLUGIN_DETOUR(CoopFreelancer, bool, OnFireProjectiles, ZHM5ItemWeapon* th, bool p_MayStartSound);
    DECLARE_PLUGIN_DETOUR(CoopFreelancer, void, OnActorSetOutfit, ZActor* th, TEntityRef<ZGlobalOutfitKit> p_Outfit, int32_t p_Charset,
        int32_t p_Variation, bool p_Nude);
    DECLARE_PLUGIN_DETOUR(CoopFreelancer, void, OnSetGameTension, ZKnowledge* th, EGameTension p_Tension);
    DECLARE_PLUGIN_DETOUR(CoopFreelancer, void, OnEventSent, ZAchievementManagerSimple* th, uint32_t p_Index, const ZDynamicObject& p_Event);
    DECLARE_PLUGIN_DETOUR(CoopFreelancer, void, OnSetGameState, ZLevelManager* th, ZLevelManager::EGameState p_State);
    DECLARE_PLUGIN_DETOUR(CoopFreelancer, bool, OnTryOpenMenu, ZGameUIManagerEntity* th, EGameUIMenu p_Menu, bool p_Force);

    void OnFrameUpdate(const SGameUpdateEvent& p_UpdateEvent);
    void Start(bool p_Host);
    void Stop(const std::string& p_Why);
    void TickSession(double p_Now, float p_Dt);
    void UpdateLoading(double p_Now, double p_FrameGap);
    bool OnPartnerMessage(const std::string& p_Name, const std::string& p_Text);
    void SendSeed();
    void Say(const std::string& p_Text) { m_World.Notify(p_Text); }
    static double Now();

    // The game thread, the render thread and some of the hooks use everything below.
    // Recursive because game calls made here can run our own hooks.
    std::recursive_mutex m_Mutex;

    bool m_Registered = false;
    bool m_PrivateServer = false; // safety lock, starts locked
    std::string m_ServerSeen;
    std::string m_Missing;        // engine parts this game version lacks: co-op stays off

    SdkWorld m_World;
    std::unique_ptr<coop::Session> m_Session;
    std::shared_ptr<const uint32_t> m_WrongCode; // datagrams that came with another join code
    coop::SessionStatus m_Status;
    coop::GameEvents::Tally m_Tally;

    bool m_Host = false;
    bool m_WasConnected = false;
    double m_RetryAt = -1;
    std::string m_Message = "Not linked.";
    std::string m_MyAddress, m_MyTailscale;

    bool m_HasSeed = false;      // host: ours; joining: the partner's
    int m_Seed = 0;

    double m_LastFrame = 0;
    std::string m_StoppedBy; // what has our game stopped, for the log
    bool m_BusyTold = false;
    double m_BusyToldAt = 0, m_SmoothSince = 0;
    std::atomic<int> m_LevelState { -1 };
    int m_LevelStateTold = -1;
    std::atomic<int> m_LastMenu { -1 };
    std::string m_PartnerHeld;

    std::atomic<bool> m_PauseTogether { true };
    std::atomic<bool> m_IgnorePartnerKills { false };
    std::atomic<bool> m_SafehouseTogether { false };

    bool m_ShowWindow = false;
    bool m_SettingsLoaded = false;
    char m_Name[25] = "Player";
    char m_Code[33] = "";
    char m_Address[46] = "";
    int m_Port = 47047;
};

DECLARE_ZHM_PLUGIN(CoopFreelancer)
