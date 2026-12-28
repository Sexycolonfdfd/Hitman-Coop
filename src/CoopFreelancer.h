// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <chrono>
#include <deque>
#include <memory>
#include <mutex>
#include <random>
#include <string>

#include <IPluginInterface.h>

#include "CoopCore.h"
#include "UdpSocket.h"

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

    void OnFrameUpdate(const SGameUpdateEvent& p_UpdateEvent);
    void Start(bool p_Host);
    void Stop();
    void ReadGame(std::vector<coop::ActorInfo>& p_Actors, bool p_WithActors);
    void HandleEvent(const coop::Event& p_Event);
    bool MirrorKill(const std::string& p_Name);
    void Say(const std::string& p_Text);
    double Now() const;

    // The game thread and the render thread both use everything below.
    // Recursive because game calls made here can run our own hooks.
    std::recursive_mutex m_Mutex;

    bool m_Registered = false;
    bool m_PrivateServer = false; // safety lock, starts locked
    std::string m_ServerSeen;

    std::unique_ptr<coop::UdpSocket> m_Socket;
    std::unique_ptr<coop::Session> m_Session;
    coop::TargetWatch m_Watch;
    bool m_WasConnected = false;
    bool m_ShareKills = false;
    double m_LastScan = -1;

    bool m_HasSeed = false;
    int m_Seed = 0;

    struct Toast { std::string text; double until; };
    std::deque<Toast> m_Toasts;
    std::string m_Status = "Not linked.";

    bool m_ShowWindow = false;
    bool m_SettingsLoaded = false;
    char m_Name[coop::kMaxPlayerName + 1] = "Player";
    char m_Code[33] = "";
    char m_Address[46] = "";
    int m_Port = 47047;

    std::chrono::steady_clock::time_point m_Start = std::chrono::steady_clock::now();
};

DECLARE_ZHM_PLUGIN(CoopFreelancer)
