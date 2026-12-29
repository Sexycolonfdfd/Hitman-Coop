// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <chrono>
#include <deque>
#include <memory>
#include <mutex>
#include <random>
#include <string>
#include <unordered_map>

#include <IPluginInterface.h>

#include "CoopCore.h"
#include "UdpSocket.h"
#ifdef COFL_FAKE_GAME
#include <FakePartnerBody.h>
#else
#include "PartnerBody.h"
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
    DECLARE_PLUGIN_DETOUR(CoopFreelancer, ZString*, OnGetConfigHost, ZOnlineVersionConfig* th, ZString* out);
    DECLARE_PLUGIN_DETOUR(CoopFreelancer, ZEvergreenCampaignManager*, OnGenerateCampaign, ZEvergreenCampaignManager* th);
    DECLARE_PLUGIN_DETOUR(CoopFreelancer, void, OnClearScene, ZEntitySceneContext* th, bool p_FullyUnload);
    DECLARE_PLUGIN_DETOUR(CoopFreelancer, void, OnEventSent, ZAchievementManagerSimple* th, uint32_t p_Index, const ZDynamicObject& p_Event);
    DECLARE_PLUGIN_DETOUR(CoopFreelancer, void, OnSetGameTension, ZKnowledge* th, EGameTension p_Tension);

    void OnFrameUpdate(const SGameUpdateEvent& p_UpdateEvent);
    void Start(bool p_Host);
    void Stop();
    void ReadGame(std::vector<cofl::ActorInfo>& p_Actors, bool p_WithActors);
    void HandleEvent(const cofl::Event& p_Event);
    bool Mirror(const cofl::Event& p_Event, std::string& p_Who);
    void SaveOptions();
    void Say(const std::string& p_Text);
    double Now() const;

    // The game thread and the render thread both use everything below.
    // Recursive because game calls made here can run our own hooks.
    std::recursive_mutex m_Mutex;

    bool m_Registered = false;
    bool m_PrivateServer = false; // safety lock, starts locked
    std::string m_ServerSeen;

    std::unique_ptr<cofl::UdpSocket> m_Socket;
    std::unique_ptr<cofl::Session> m_Session;
    cofl::DownWatch m_Watch;
    PartnerBody m_Body;
    std::unordered_map<uint64_t, ZActor*> m_ActorsById;
    bool m_WasConnected = false;
    double m_LevelSince = -1;    // when our level was first seen running
    bool m_InSafehouse = false;
    double m_LastPoseSend = -1, m_LastSkeletonSend = -1;

    bool m_ShareKills = true;    // options, in the order they are shown
    bool m_ShowPartner = true;
    bool m_CopyMoves = true;
    bool m_ShareAlerts = false;
    double m_LastScan = -1;

    bool m_HasSeed = false;
    int m_Seed = 0;

    struct Toast { std::string text; double until; };
    std::deque<Toast> m_Toasts;
    std::string m_Status = "Not linked.";

    bool m_ShowWindow = false;
    bool m_SettingsLoaded = false;
    char m_Name[cofl::kMaxPlayerName + 1] = "Player";
    char m_Code[33] = "";
    char m_Address[46] = "";
    int m_Port = 47047;

    std::chrono::steady_clock::time_point m_Start = std::chrono::steady_clock::now();
};

DECLARE_ZHM_PLUGIN(CoopFreelancer)
