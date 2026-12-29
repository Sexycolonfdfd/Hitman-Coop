// CoopFreelancer: links two HITMAN World of Assassination games for Freelancer.
// The partner's character and the kill/knock-out handling are based on
// HITMAN Co-op by Jordan Rodrigues (see PartnerBody.h and vendor/hitman-coop).
// Uses ZHMModSDK by Orfeas Zafeiris and contributors (GPL-3.0). The campaign
// seed and actor-kill calls follow the SDK's FreelancerSeeder and FreeCam mods.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "CoopFreelancer.h"

#include <cstdio>
#include <vector>

#include <Functions.h>
#include <Globals.h>
#include <IconsMaterialDesign.h>
#include <Logging.h>

#include <Glacier/SGameUpdateEvent.h>
#include <Glacier/ZActor.h>
#include <Glacier/ZApplicationEngineWin32.h>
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
    m_Body.Uninstall();
}

void CoopFreelancer::Init() {
    Hooks::ZOnlineVersionConfig_GetConfigHost->AddDetour(this, &CoopFreelancer::OnGetConfigHost);
    Hooks::ZEvergreenCampaignManager_OnGenerate->AddDetour(this, &CoopFreelancer::OnGenerateCampaign);
    Hooks::ZEntitySceneContext_ClearScene->AddDetour(this, &CoopFreelancer::OnClearScene);
    Hooks::ZAchievementManagerSimple_OnEventSent->AddDetour(this, &CoopFreelancer::OnEventSent);
    Hooks::ZKnowledge_SetGameTension->AddDetour(this, &CoopFreelancer::OnSetGameTension);

    m_Body.say = [this](const std::string& p_Text) { Say(p_Text); };
    m_Body.trace = [](const std::string& p_Text) { Logger::Info("[CoopFreelancer] {}", p_Text); };
    m_Body.Install();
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
    m_PrivateServer = cofl::IsLocalServer(s_Host);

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
    m_ActorsById.clear();
    m_Body.SceneCleared();
    m_LevelSince = -1;
    if (m_Session) m_Session->local.sceneHash = 0;
    return HookResult<void>(HookAction::Continue());
}

// The game's own Kill and Pacify events tell a murder from a knock-out.
DEFINE_PLUGIN_DETOUR(CoopFreelancer, void, OnEventSent, ZAchievementManagerSimple* th, uint32_t p_Index, const ZDynamicObject& p_Event) {
    Lock s_Lock(m_Mutex);
    if (m_Session) {
        ZString s_Text;
        Functions::ZDynamicObject_ToString->Call(const_cast<ZDynamicObject*>(&p_Event), s_Text);
        const std::string s_Json(s_Text.c_str(), s_Text.size());
        const std::string s_Name = cofl::JsonString(s_Json, "Name");
        if (s_Name == "Kill" || s_Name == "Pacify")
            m_Watch.NoteEvent(Now(), s_Name == "Pacify", cofl::JsonString(s_Json, "ActorName"));
    }
    return HookResult<void>(HookAction::Continue());
}

// Runs on the game's AI threads, so it takes no lock and touches nothing of ours.
DEFINE_PLUGIN_DETOUR(CoopFreelancer, void, OnSetGameTension, ZKnowledge* th, EGameTension p_Tension) {
    const auto s_Allowed = static_cast<EGameTension>(PartnerBody::AdjustAlert(th, static_cast<int32_t>(p_Tension)));
    if (s_Allowed == p_Tension) return HookResult<void>(HookAction::Continue());
    p_Hook->CallOriginal(th, s_Allowed);
    return HookResult<void>(HookAction::Return());
}

// --- Linking ---------------------------------------------------------------

void CoopFreelancer::Start(bool p_Host) {
    Stop();
    if (!m_PrivateServer) return;

    const std::string s_Code = m_Code;
    if (s_Code.size() < 4) { m_Status = "Pick a join code of at least 4 characters."; return; }
    if (m_Port < 1024 || m_Port > 65535) { m_Status = "Port must be between 1024 and 65535."; return; }

    cofl::Endpoint s_Remote = 0;
    if (!p_Host) {
        s_Remote = cofl::UdpSocket::ParseAddress(m_Address, static_cast<uint16_t>(m_Port));
        if (!s_Remote) { m_Status = "Type the host's IP address, like 192.168.1.20."; return; }
    }

    std::string s_Error;
    m_Socket = cofl::UdpSocket::Open(p_Host ? static_cast<uint16_t>(m_Port) : 0, s_Error);
    if (!m_Socket) { m_Status = s_Error; return; }

    m_HasSeed = false;
    m_Session = std::make_unique<cofl::Session>(
        p_Host, s_Code, std::random_device {}(), s_Remote,
        [this](cofl::Endpoint p_To, const std::vector<uint8_t>& p_Data) { if (m_Socket) m_Socket->Send(p_To, p_Data); }
    );
    m_Session->local.name = m_Name;
    m_Session->onPose = [this](double p_Now, uint32_t p_Ms, const coop::Pose& p_Pose) { m_Body.PushPose(p_Now, p_Ms, p_Pose); };
    m_Session->onSkeleton = [this](const std::vector<int16_t>& p_Parents) { m_Body.SetSkeleton(p_Parents); };
    m_Session->onAlerts = [this](double, const std::vector<cofl::Alert>& p_Alerts) {
        if (m_ShareAlerts && m_Session->local.sceneHash && m_Session->local.sceneHash == m_Session->remote.sceneHash)
            m_Body.ApplyAlerts(m_ActorsById, p_Alerts);
    };
    m_Status = p_Host ? "Waiting for your partner..." : "Connecting...";

    SetSetting("coop", "name", std::string(m_Name));
    SetSetting("coop", "address", std::string(m_Address));
    SetSettingInt("coop", "port", m_Port);
}

void CoopFreelancer::SaveOptions() {
    SetSettingBool("coop", "share_kills", m_ShareKills);
    SetSettingBool("coop", "show_partner", m_ShowPartner);
    SetSettingBool("coop", "copy_moves", m_CopyMoves);
    SetSettingBool("coop", "share_alerts", m_ShareAlerts);
}

void CoopFreelancer::Stop() {
    if (m_Session) m_Session->Goodbye();
    m_Session.reset();
    m_Socket.reset();
    m_Watch.Reset();
    m_Body.ForgetPartner(); // hidden on the next frame
    m_WasConnected = false;
    m_Status = "Not linked.";
}

// --- Every frame, on the game thread ----------------------------------------

void CoopFreelancer::ReadGame(std::vector<cofl::ActorInfo>& p_Actors, bool p_WithActors) {
    auto& s_Local = m_Session->local;
    const double s_Now = Now();
    s_Local.sceneHash = 0;
    s_Local.hasSeed = m_HasSeed;
    s_Local.seed = m_Seed;
    s_Local.timeMs = static_cast<uint32_t>(static_cast<uint64_t>(s_Now * 1000.0));

    const auto s_Context = Globals::Hitman5Module->m_pEntitySceneContext;
    if (!s_Context || !s_Context->m_pScene || !*Globals::ApplicationEngineWin32 || !(*Globals::ApplicationEngineWin32)->m_bSceneLoaded) {
        m_LevelSince = -1;
        return;
    }

    const std::string s_Scene(s_Context->m_SceneInitParameters.m_SceneResource.ToStringView());
    if (s_Scene.empty() || s_Scene.find("/Frontend/") != std::string::npos) return;
    m_InSafehouse = s_Scene.find("/snug/") != std::string::npos || s_Scene.find("/Snug/") != std::string::npos;

    auto s_Player = SDK()->GetLocalPlayer();
    if (!s_Player) return;
    const auto s_Spatial = s_Player.m_entityRef.QueryInterface<ZSpatialEntity>();
    if (!s_Spatial) return;

    const auto s_Transform = s_Spatial->GetObjectToWorldMatrix();
    s_Local.xf.pos = { s_Transform.Trans.x, s_Transform.Trans.y, s_Transform.Trans.z };
    s_Local.xf.rot = PartnerBody::Rotation(s_Transform);
    s_Local.sceneHash = cofl::Hash32(s_Scene);
    if (m_LevelSince < 0) m_LevelSince = s_Now;
    if (!m_Body.LocalOutfit(s_Local.outfit)) s_Local.outfit = {};

    if (!p_WithActors) return;

    // An id shared by several NPCs (one template used twice) says nothing, so it is left out.
    std::unordered_map<uint64_t, int> s_Ids;
    const auto IdOf = [](const TEntityRef<ZActor>& p_Ref) -> uint64_t {
        return p_Ref.m_entityRef && p_Ref.m_entityRef->GetType() ? p_Ref.m_entityRef->GetType()->m_nEntityID : 0;
    };
    for (const auto& s_Entry : Globals::ActorManager->m_activatedActors)
        if (s_Entry.m_pInterfaceRef && !m_Body.IsBody(s_Entry.m_pInterfaceRef)) ++s_Ids[IdOf(s_Entry)];

    m_ActorsById.clear();
    for (const auto& s_Entry : Globals::ActorManager->m_activatedActors) {
        ZActor* s_Actor = s_Entry.m_pInterfaceRef;
        // Disabled ones are waiting to enter the level: not dead, just not here yet.
        if (!s_Actor || m_Body.IsBody(s_Actor) || !s_Actor->m_bEnabled) continue;

        cofl::ActorInfo s_Info;
        s_Info.key = reinterpret_cast<uint64_t>(s_Actor);
        s_Info.entityId = IdOf(s_Entry);
        if (s_Ids[s_Info.entityId] > 1) s_Info.entityId = 0;
        s_Info.name = std::string(s_Actor->m_sActorName.c_str(), s_Actor->m_sActorName.size()).substr(0, cofl::kMaxActorName);
        s_Info.pacified = s_Actor->IsPacified();
        s_Info.down = s_Info.pacified || s_Actor->IsDead();
        s_Info.target = s_Actor->m_bContractTarget;
        if (s_Info.entityId) m_ActorsById[s_Info.entityId] = s_Actor;
        p_Actors.push_back(std::move(s_Info));
    }
}

// Does to our copy of an NPC what the partner did to theirs.
bool CoopFreelancer::Mirror(const cofl::Event& p_Event, std::string& p_Who) {
    std::vector<cofl::ActorInfo> s_Actors;
    ReadGame(s_Actors, true);
    const auto s_Match = cofl::MatchActor(s_Actors, p_Event);
    if (!s_Match) return false;

    auto* s_Actor = reinterpret_cast<ZActor*>(s_Match->key);
    const ZString s_Shown = s_Actor->GetActorName();
    if (s_Shown.size()) p_Who = std::string(s_Shown.c_str(), s_Shown.size());

    m_Watch.MarkHandled(*s_Match);
    if (p_Event.type == cofl::EventType::KnockedOut) return m_Body.KnockOut(s_Actor);

    TEntityRef<IItem> s_Item;
    TEntityRef<ZSetpieceEntity> s_Setpiece;
    Functions::ZActor_KillActor->Call(
        s_Actor, s_Item, s_Setpiece, EDamageEvent::eDE_UNDEFINED, EDeathBehavior::eDB_IMPACT_ANIM
    );
    return true;
}

void CoopFreelancer::HandleEvent(const cofl::Event& p_Event) {
    const std::string s_Partner = m_Session->remote.name;
    if (p_Event.type == cofl::EventType::Ping) {
        Say(s_Partner + " needs you!");
        return;
    }

    std::string s_Who = p_Event.name.empty() || p_Event.name == "John Doe" || p_Event.name == "Jane Doe" ? "someone" : p_Event.name;
    const bool s_SameLevel = p_Event.sceneHash != 0 && p_Event.sceneHash == m_Session->local.sceneHash;
    const bool s_Done = m_ShareKills && s_SameLevel && Mirror(p_Event, s_Who);

    Say(s_Partner + (p_Event.type == cofl::EventType::KnockedOut ? " knocked out " : p_Event.target ? " eliminated target " : " killed ") + s_Who + ".");
    if (m_ShareKills && s_SameLevel && !s_Done && p_Event.target)
        Say("That target couldn't be matched in your game, so nothing changed there.");
}

void CoopFreelancer::OnFrameUpdate(const SGameUpdateEvent& p_UpdateEvent) {
    Lock s_Lock(m_Mutex);
    const double s_Now = Now();
    if (!m_Session || !m_Socket || !m_PrivateServer) {
        if (m_Session) Stop();
        if (m_LevelSince >= 0) m_Body.Frame(s_Now, true, false, false); // hides the partner
        return;
    }

    std::vector<cofl::ActorInfo> s_Actors;
    const bool s_Scan = m_LastScan < 0 || s_Now - m_LastScan >= 0.2;
    if (s_Scan) m_LastScan = s_Now;
    ReadGame(s_Actors, s_Scan);

    m_Socket->Poll([&](cofl::Endpoint p_From, const uint8_t* p_Data, size_t p_Size) {
        m_Session->Receive(s_Now, p_From, p_Data, p_Size);
    });

    const auto& s_Me = m_Session->local;
    const auto& s_Them = m_Session->remote;
    const bool s_Together = m_Session->Connected() && s_Me.sceneHash != 0 && s_Me.sceneHash == s_Them.sceneHash && !m_InSafehouse;

    if (s_Scan) {
        for (const auto& s_Down : m_Watch.Update(s_Now, s_Actors)) {
            cofl::Event s_Event;
            s_Event.type = s_Down.knockedOut ? cofl::EventType::KnockedOut : cofl::EventType::Killed;
            s_Event.entityId = s_Down.actor.entityId;
            s_Event.target = s_Down.actor.target;
            s_Event.name = s_Down.actor.name;
            m_Session->PushEvent(std::move(s_Event));
        }
        if (s_Together && m_ShareAlerts) m_Session->SendAlerts(m_Body.CollectAlerts(m_ActorsById));
    }

    if (s_Together) {
        coop::Pose s_Pose;
        if (s_Now - m_LastPoseSend >= cofl::kSendInterval && m_Body.LocalPose(s_Pose)) {
            m_LastPoseSend = s_Now;
            m_Session->SendPose(s_Me.timeMs, s_Pose);
        }
        std::vector<int16_t> s_Parents;
        if (s_Now - m_LastSkeletonSend >= 1.0 && m_Body.LocalSkeleton(s_Parents)) {
            m_LastSkeletonSend = s_Now;
            m_Session->SendSkeleton(s_Parents);
        }
        m_Body.SetName(s_Them.name);
        m_Body.SetOutfit(s_Them.outfit);
        m_Body.PushTransform(s_Now, s_Them.timeMs, s_Them.xf);
    }

    m_Session->Update(s_Now);
    m_Body.Frame(s_Now, m_LevelSince >= 0 && s_Now - m_LevelSince > 3.0, s_Together && m_ShowPartner, m_CopyMoves);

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
        m_ShareKills = GetSettingBool("coop", "share_kills", true);
        m_ShowPartner = GetSettingBool("coop", "show_partner", true);
        m_CopyMoves = GetSettingBool("coop", "copy_moves", true);
        m_ShareAlerts = GetSettingBool("coop", "share_alerts", false);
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
                bool s_Changed = ImGui::Checkbox("Partner's kills and knock-outs happen here too", &m_ShareKills);
                s_Changed |= ImGui::Checkbox("Show partner's character", &m_ShowPartner);
                s_Changed |= ImGui::Checkbox("Copy partner's exact movements", &m_CopyMoves);
                s_Changed |= ImGui::Checkbox("Share guard alerts (experimental)", &m_ShareAlerts);
                if (s_Changed) SaveOptions();
                if (ImGui::Button("Call partner")) m_Session->PushEvent({ .type = cofl::EventType::Ping });
                ImGui::SameLine();
                if (ImGui::Button("Unlink")) Stop();
            }
        }
        ImGui::Separator();
        ImGui::TextDisabled("v0.2 - based in part on HITMAN Co-op by Jordan Rodrigues");
        ImGui::TextDisabled("github.com/JordanRodrigues021/hitman-coop (not the official mod)");
    }
    ImGui::End();
}

void CoopFreelancer::OnDraw3D(IRenderer* p_Renderer) {
    Lock s_Lock(m_Mutex);
    if (!m_Session || !m_Session->Connected()) return;

    const auto& s_Me = m_Session->local;
    const auto& s_Them = m_Session->remote;
    if (s_Me.sceneHash == 0 || s_Me.sceneHash != s_Them.sceneHash) return;

    const SVector3 s_Feet(s_Them.xf.pos.x, s_Them.xf.pos.y, s_Them.xf.pos.z);
    const SVector3 s_Head(s_Them.xf.pos.x, s_Them.xf.pos.y, s_Them.xf.pos.z + 1.9f);
    const SVector4 s_Color(0.2f, 0.9f, 1.f, 1.f);
    if (!m_Body.Shown()) p_Renderer->DrawLine3D(s_Feet, s_Head, s_Color, s_Color);

    SVector2 s_Screen;
    if (p_Renderer->IsPointInsideViewFrustum(s_Head) && p_Renderer->WorldToScreen(s_Head, s_Screen)) {
        char s_Text[64];
        snprintf(s_Text, sizeof(s_Text), "%s  %.0f m", s_Them.name.c_str(), coop::Distance(s_Me.xf.pos, s_Them.xf.pos));
        p_Renderer->DrawText2D(std::string(s_Text), s_Screen, s_Color, 0.f, 0.5f, TextAlignment::Center, TextAlignment::Bottom);
    }
}

DEFINE_ZHM_PLUGIN(CoopFreelancer);
