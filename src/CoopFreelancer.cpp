// CoopFreelancer: links two HITMAN World of Assassination games for Freelancer.
// Uses ZHMModSDK by Orfeas Zafeiris and contributors (GPL-3.0). The campaign
// seed and actor-kill calls follow the SDK's FreelancerSeeder and FreeCam mods.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "CoopFreelancer.h"

#include <cstdio>

#include <Functions.h>
#include <Globals.h>
#include <IconsMaterialDesign.h>
#include <Logging.h>

#include <Glacier/SGameUpdateEvent.h>
#include <Glacier/ZActor.h>
#include <Glacier/ZEvergreenCampaignManager.h>
#include <Glacier/ZGameLoopManager.h>
#include <Glacier/ZHitman5.h>
#include <Glacier/ZModule.h>
#include <Glacier/ZObject.h>
#include <Glacier/ZScene.h>
#include <Glacier/ZSetpieceEntity.h>
#include <Glacier/ZSpatialEntity.h>

using Lock = std::lock_guard<std::recursive_mutex>;

CoopFreelancer::~CoopFreelancer() {
    if (m_Registered) {
        const ZMemberDelegate<CoopFreelancer, void(const SGameUpdateEvent&)> s_Delegate(this, &CoopFreelancer::OnFrameUpdate);
        Globals::GameLoopManager->UnregisterFrameUpdate(s_Delegate, 1, EUpdateMode::eUpdateAlways);
    }
    Lock s_Lock(m_Mutex);
    Stop();
}

void CoopFreelancer::Init() {
    Hooks::ZOnlineVersionConfig_GetConfigHost->AddDetour(this, &CoopFreelancer::OnGetConfigHost);
    Hooks::ZEvergreenCampaignManager_OnGenerate->AddDetour(this, &CoopFreelancer::OnGenerateCampaign);
    Hooks::ZEntitySceneContext_ClearScene->AddDetour(this, &CoopFreelancer::OnClearScene);
}

void CoopFreelancer::OnEngineInitialized() {
    const ZMemberDelegate<CoopFreelancer, void(const SGameUpdateEvent&)> s_Delegate(this, &CoopFreelancer::OnFrameUpdate);
    Globals::GameLoopManager->RegisterFrameUpdate(s_Delegate, 1, EUpdateMode::eUpdateAlways);
    m_Registered = true;
}

double CoopFreelancer::Now() const {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - m_Start).count();
}

void CoopFreelancer::Say(const std::string& p_Text) {
    Logger::Info("[CoopFreelancer] {}", p_Text);
    m_Toasts.push_back({ p_Text, Now() + 6.0 });
    if (m_Toasts.size() > 5) m_Toasts.pop_front();
}

// --- Safety lock -----------------------------------------------------------

DEFINE_PLUGIN_DETOUR(CoopFreelancer, ZString*, OnGetConfigHost, ZOnlineVersionConfig* th, ZString* out) {
    p_Hook->CallOriginal(th, out);

    Lock s_Lock(m_Mutex);
    const std::string s_Host(out->c_str(), out->size());
    if (s_Host != m_ServerSeen)
        Logger::Info("[CoopFreelancer] Game server: {}", s_Host);
    m_ServerSeen = s_Host;
    m_PrivateServer = coop::IsLocalServer(s_Host);

    if (!m_PrivateServer && m_Session) {
        Stop();
        Say("Unlinked: the game is not using your Peacock server.");
    }

    return HookResult<ZString*>(HookAction::Return(), out);
}

// --- Same campaign for both players ----------------------------------------

DEFINE_PLUGIN_DETOUR(CoopFreelancer, ZEvergreenCampaignManager*, OnGenerateCampaign, ZEvergreenCampaignManager* th) {
    Lock s_Lock(m_Mutex);

    if (m_PrivateServer && m_Session) {
        auto& s_SeedEntity = th->m_rSeed.m_entityRef;

        if (m_Session->IsHost()) {
            m_Seed = s_SeedEntity.GetProperty<int>("m_nValue").Get();
            m_HasSeed = true;
            Say("New campaign shared. Your partner can start theirs now.");
        }
        else if (m_Session->Connected() && m_Session->remote.hasSeed) {
            m_Seed = m_Session->remote.seed;
            m_HasSeed = true;
            s_SeedEntity.SignalInputPin("SetValue", ZObjectRef::From(m_Seed));
            Say("Using your partner's campaign.");
        }
        else {
            Say("Not using a shared campaign: the host has to start one first.");
        }
    }

    return { HookAction::Continue() };
}

DEFINE_PLUGIN_DETOUR(CoopFreelancer, void, OnClearScene, ZEntitySceneContext* th, bool p_FullyUnload) {
    Lock s_Lock(m_Mutex);
    m_Watch.Reset();
    if (m_Session) m_Session->local.sceneHash = 0;
    return HookResult<void>(HookAction::Continue());
}

// --- Linking ---------------------------------------------------------------

void CoopFreelancer::Start(bool p_Host) {
    Stop();
    if (!m_PrivateServer) return;

    const std::string s_Code = m_Code;
    if (s_Code.size() < 4) { m_Status = "Pick a join code of at least 4 characters."; return; }
    if (m_Port < 1024 || m_Port > 65535) { m_Status = "Port must be between 1024 and 65535."; return; }

    coop::Endpoint s_Remote = 0;
    if (!p_Host) {
        s_Remote = coop::UdpSocket::ParseAddress(m_Address, static_cast<uint16_t>(m_Port));
        if (!s_Remote) { m_Status = "Type the host's IP address, like 192.168.1.20."; return; }
    }

    std::string s_Error;
    m_Socket = coop::UdpSocket::Open(p_Host ? static_cast<uint16_t>(m_Port) : 0, s_Error);
    if (!m_Socket) { m_Status = s_Error; return; }

    m_HasSeed = false;
    m_Session = std::make_unique<coop::Session>(
        p_Host, s_Code, std::random_device {}(), s_Remote,
        [this](coop::Endpoint p_To, const std::vector<uint8_t>& p_Data) { if (m_Socket) m_Socket->Send(p_To, p_Data); }
    );
    m_Session->local.name = m_Name;
    m_Status = p_Host ? "Waiting for your partner..." : "Connecting...";

    SetSetting("coop", "name", std::string(m_Name));
    SetSetting("coop", "address", std::string(m_Address));
    SetSettingInt("coop", "port", m_Port);
}

void CoopFreelancer::Stop() {
    if (m_Session) m_Session->Goodbye();
    m_Session.reset();
    m_Socket.reset();
    m_Watch.Reset();
    m_WasConnected = false;
    m_Status = "Not linked.";
}

// --- Every frame, on the game thread ----------------------------------------

void CoopFreelancer::ReadGame(std::vector<coop::ActorInfo>& p_Actors, bool p_WithActors) {
    auto& s_Local = m_Session->local;
    s_Local.sceneHash = 0;
    s_Local.hasSeed = m_HasSeed;
    s_Local.seed = m_Seed;

    const auto s_Context = Globals::Hitman5Module->m_pEntitySceneContext;
    if (!s_Context || !s_Context->m_pScene) return;

    const std::string s_Scene(s_Context->m_SceneInitParameters.m_SceneResource.ToStringView());
    if (s_Scene.empty() || s_Scene.find("/Frontend/") != std::string::npos) return;

    auto s_Player = SDK()->GetLocalPlayer();
    if (!s_Player) return;
    const auto s_Spatial = s_Player.m_entityRef.QueryInterface<ZSpatialEntity>();
    if (!s_Spatial) return;

    const auto s_Transform = s_Spatial->GetObjectToWorldMatrix();
    s_Local.pos = { s_Transform.Trans.x, s_Transform.Trans.y, s_Transform.Trans.z };
    s_Local.sceneHash = coop::Hash32(s_Scene);

    if (!p_WithActors) return;

    for (const auto& s_Entry : Globals::ActorManager->m_activatedActors) {
        ZActor* s_Actor = s_Entry.m_pInterfaceRef;
        if (!s_Actor) continue;

        coop::ActorInfo s_Info;
        s_Info.id = s_Actor->m_nActorRuntimeId;
        s_Info.name = std::string(s_Actor->GetActorName().ToStringView()).substr(0, coop::kMaxActorName);
        s_Info.alive = s_Actor->IsAlive();
        s_Info.target = s_Actor->m_bContractTarget;

        if (const auto s_ActorSpatial = s_Entry.m_entityRef.QueryInterface<ZSpatialEntity>()) {
            const auto s_Pos = s_ActorSpatial->GetObjectToWorldMatrix().Trans;
            s_Info.pos = { s_Pos.x, s_Pos.y, s_Pos.z };
        }
        p_Actors.push_back(std::move(s_Info));
    }
}

bool CoopFreelancer::MirrorKill(const std::string& p_Name) {
    std::vector<coop::ActorInfo> s_Actors;
    ReadGame(s_Actors, true);

    const auto s_Match = coop::MatchTarget(s_Actors, p_Name);
    if (!s_Match) return false;

    for (const auto& s_Entry : Globals::ActorManager->m_activatedActors) {
        ZActor* s_Actor = s_Entry.m_pInterfaceRef;
        if (!s_Actor || s_Actor->m_nActorRuntimeId != s_Match->id || !s_Actor->IsAlive()) continue;

        m_Watch.MarkHandled(*s_Match);
        TEntityRef<IItem> s_Item;
        TEntityRef<ZSetpieceEntity> s_Setpiece;
        Functions::ZActor_KillActor->Call(
            s_Actor, s_Item, s_Setpiece, EDamageEvent::eDE_UNDEFINED, EDeathBehavior::eDB_IMPACT_ANIM
        );
        return true;
    }
    return false;
}

void CoopFreelancer::HandleEvent(const coop::Event& p_Event) {
    if (p_Event.type == coop::EventType::Ping) {
        Say(m_Session->remote.name + " needs you!");
        return;
    }

    const std::string s_Who = p_Event.name.empty() ? "a target" : p_Event.name;
    Say(m_Session->remote.name + " eliminated " + s_Who + ".");

    if (!m_ShareKills || p_Event.sceneHash == 0 || p_Event.sceneHash != m_Session->local.sceneHash) return;
    if (!MirrorKill(p_Event.name)) Say("Couldn't find " + s_Who + " in your game, so nothing changed there.");
}

void CoopFreelancer::OnFrameUpdate(const SGameUpdateEvent& p_UpdateEvent) {
    Lock s_Lock(m_Mutex);
    if (!m_Session || !m_Socket) return;
    if (!m_PrivateServer) { Stop(); return; }

    const double s_Now = Now();
    m_Socket->Poll([&](coop::Endpoint p_From, const uint8_t* p_Data, size_t p_Size) {
        m_Session->Receive(s_Now, p_From, p_Data, p_Size);
    });

    std::vector<coop::ActorInfo> s_Actors;
    const bool s_Scan = m_LastScan < 0 || s_Now - m_LastScan >= 0.2;
    if (s_Scan) m_LastScan = s_Now;
    ReadGame(s_Actors, s_Scan);

    if (s_Scan) {
        for (const auto& s_Dead : m_Watch.Update(s_Actors))
            m_Session->PushEvent(coop::EventType::TargetDown, s_Dead.name, s_Dead.pos);
    }

    m_Session->Update(s_Now);

    if (m_Session->Connected() != m_WasConnected) {
        m_WasConnected = m_Session->Connected();
        Say(m_WasConnected ? "Linked with " + m_Session->remote.name + "." : "Lost your partner. Trying to reconnect...");
    }
    while (m_Session) {
        const auto s_Event = m_Session->PopEvent();
        if (!s_Event) break;
        HandleEvent(*s_Event);
    }
    if (!m_Session) return;

    if (m_WasConnected) m_Status = "Linked with " + m_Session->remote.name + ".";
    else if (!m_Session->Problem().empty()) m_Status = m_Session->Problem();
}

// --- Drawing, on the render thread -------------------------------------------

void CoopFreelancer::OnDrawMenu() {
    if (ImGui::Button(ICON_MD_GROUP " CO-OP")) m_ShowWindow = !m_ShowWindow;
}

void CoopFreelancer::OnDrawUI(bool p_HasFocus) {
    Lock s_Lock(m_Mutex);

    if (!m_SettingsLoaded) {
        m_SettingsLoaded = true;
        snprintf(m_Name, sizeof(m_Name), "%s", GetSetting("coop", "name", "Player").c_str());
        snprintf(m_Address, sizeof(m_Address), "%s", GetSetting("coop", "address", "").c_str());
        m_Port = static_cast<int>(GetSettingInt("coop", "port", 47047));
    }

    while (!m_Toasts.empty() && m_Toasts.front().until < Now()) m_Toasts.pop_front();
    if (!m_Toasts.empty()) {
        ImGui::SetNextWindowPos(ImVec2(24.f, 24.f));
        ImGui::SetNextWindowBgAlpha(0.6f);
        ImGui::Begin("##CoopToasts", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
            ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
        for (const auto& s_Toast : m_Toasts) ImGui::TextUnformatted(s_Toast.text.c_str());
        ImGui::End();
    }

    if (!p_HasFocus || !m_ShowWindow) return;

    ImGui::SetNextWindowSize(ImVec2(420.f, 0.f), ImGuiCond_FirstUseEver);
    if (ImGui::Begin(ICON_MD_GROUP " Co-op Freelancer", &m_ShowWindow)) {
        if (!m_PrivateServer) {
            ImGui::TextWrapped("LOCKED to protect your progress.");
            ImGui::TextWrapped("%s", m_ServerSeen.empty()
                ? "The game hasn't contacted a server yet. Start Peacock and go online."
                : "The game is on the official servers. Start Peacock, then reconnect.");
        }
        else {
            ImGui::TextUnformatted("Private server: OK");
            ImGui::TextWrapped("%s", m_Status.c_str());
            ImGui::Separator();

            if (!m_Session) {
                ImGui::InputText("Your name", m_Name, sizeof(m_Name));
                ImGui::InputText("Join code (same for both)", m_Code, sizeof(m_Code));
                ImGui::InputInt("Port", &m_Port, 0);
                if (ImGui::Button("Host")) Start(true);
                ImGui::Separator();
                ImGui::InputText("Host's IP address", m_Address, sizeof(m_Address));
                if (ImGui::Button("Join")) Start(false);
            }
            else {
                if (m_HasSeed) ImGui::Text("Campaign seed: %d", m_Seed);
                else if (m_Session->IsHost()) ImGui::TextWrapped("Start a new Freelancer campaign to share it.");
                else ImGui::TextWrapped(m_Session->remote.hasSeed
                    ? "Campaign received. Start a new Freelancer campaign now."
                    : "Wait for the host to start a new campaign.");
                ImGui::Checkbox("Partner's target kills also count here (experimental)", &m_ShareKills);
                if (ImGui::Button("Call partner")) m_Session->PushEvent(coop::EventType::Ping, "", m_Session->local.pos);
                ImGui::SameLine();
                if (ImGui::Button("Unlink")) Stop();
            }
        }
    }
    ImGui::End();
}

void CoopFreelancer::OnDraw3D(IRenderer* p_Renderer) {
    Lock s_Lock(m_Mutex);
    if (!m_Session || !m_Session->Connected()) return;

    const auto& s_Me = m_Session->local;
    const auto& s_Them = m_Session->remote;
    if (s_Me.sceneHash == 0 || s_Me.sceneHash != s_Them.sceneHash) return;

    const SVector3 s_Feet(s_Them.pos.x, s_Them.pos.y, s_Them.pos.z);
    const SVector3 s_Head(s_Them.pos.x, s_Them.pos.y, s_Them.pos.z + 1.9f);
    const SVector4 s_Color(0.2f, 0.9f, 1.f, 1.f);
    p_Renderer->DrawLine3D(s_Feet, s_Head, s_Color, s_Color);

    SVector2 s_Screen;
    if (p_Renderer->IsPointInsideViewFrustum(s_Head) && p_Renderer->WorldToScreen(s_Head, s_Screen)) {
        char s_Text[64];
        snprintf(s_Text, sizeof(s_Text), "%s  %.0f m", s_Them.name.c_str(), coop::Distance(s_Me.pos, s_Them.pos));
        p_Renderer->DrawText2D(std::string(s_Text), s_Screen, s_Color, 0.f, 0.5f, TextAlignment::Center, TextAlignment::Bottom);
    }
}

DEFINE_ZHM_PLUGIN(CoopFreelancer);
