// CoopFreelancer. Its sync engine is HITMAN Co-op by Jordan Rodrigues
// (https://github.com/JordanRodrigues021/hitman-coop), GPL-3.0 with additional terms, see
// vendor/hitman-coop/LICENSE. This is not the official HITMAN Co-op and is not made, supported
// or endorsed by Jordan Rodrigues. The way the engine is connected to the game here follows its
// HitmanCoop.cpp, Copyright (C) 2026 Jordan Rodrigues; changed for CoopFreelancer, December 2026.
//
// Also uses ZHMModSDK by Orfeas Zafeiris and contributors (GPL-3.0); the campaign seed follows
// its FreelancerSeeder mod.
#include "CoopFreelancer.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <exception>
#include <unordered_set>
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
#include <Glacier/ZItem.h>
#include <Glacier/ZLevelManager.h>
#include <Glacier/ZModule.h>
#include <Glacier/ZObject.h>
#include <Glacier/ZScene.h>
#include <Glacier/ZSpatialEntity.h>

#ifndef COFL_FAKE_GAME
#include "BlackBox.h"
#include "CrashGuards.h"
#include "GamePause.h"
#include "Log.h"
#include "PoseHook.h"
#include "WorldScript.h"
#endif

using Lock = std::lock_guard<std::recursive_mutex>;

namespace {
std::string Text(const ZString& p_String) { return std::string(p_String.c_str(), p_String.size()); }

std::string LogFolder() {
#ifdef COFL_FAKE_GAME
    return "/tmp/";
#else
    char s_Exe[MAX_PATH] {};
    GetModuleFileNameA(nullptr, s_Exe, MAX_PATH);
    std::string s_Path(s_Exe);
    return s_Path.substr(0, s_Path.find_last_of("\\/") + 1) + "mods\\";
#endif
}

// Parts of the game the engine can't work without. If this game version lacks one, co-op stays off.
std::string MissingParts() {
    std::string s_Missing;
#ifndef COFL_FAKE_GAME
    const auto Need = [&](bool p_Found, const char* p_Name) { if (!p_Found) s_Missing += (s_Missing.empty() ? "" : ", ") + std::string(p_Name); };
    Need(Globals::GameLoopManager != nullptr, "game loop");
    Need(Globals::TypeRegistry && *Globals::TypeRegistry, "type registry");
    Need(Globals::Hitman5Module != nullptr, "game module");
    Need(Globals::ActorManager != nullptr, "actor manager");
    Need(Globals::EntityManager != nullptr, "entity manager");
    Need(Globals::ResourceManager != nullptr, "resource manager");
    Need(Globals::ResourceContainer && *Globals::ResourceContainer, "resource container");
    Need(Globals::ContentKitManager != nullptr, "content kits");
    Need(Functions::ZEntityManager_NewEntity->Exists(), "entity spawning");
    Need(Functions::ZActor_SetOutfit->Exists(), "outfits");
    Need(Functions::ZActor_KillActor->Exists(), "NPC deaths");
    Need(Functions::ZDynamicObject_ToString->Exists(), "mission events");
#endif
    return s_Missing;
}
}

double CoopFreelancer::Now() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

CoopFreelancer::~CoopFreelancer() {
    if (m_Registered) {
        const ZMemberDelegate<CoopFreelancer, void(const SGameUpdateEvent&)> s_Delegate(this, &CoopFreelancer::OnFrameUpdate);
        Globals::GameLoopManager->UnregisterFrameUpdate(s_Delegate, 1, EUpdateMode::eUpdateAlways);
    }
    Lock s_Lock(m_Mutex);
    Stop("Game closing");
    PoseHook::Uninstall();
    CrashGuards::Uninstall();
}

void CoopFreelancer::Init() {
    CoopLog::SetGameClock(&CoopFreelancer::Now);
    BlackBox::SetClock(&CoopFreelancer::Now);
    CoopLog::Open(LogFolder() + "CoopFreelancer.log", LogFolder() + "CoopFreelancer-previous.log");
    CoopLog::Info("start", std::string("CoopFreelancer v") + cofl::kVersion + ", sync engine: HITMAN Co-op by Jordan Rodrigues");

    const int s_Patches = CrashGuards::Install();
    CoopLog::Info("start", "game patches " + std::to_string(s_Patches) + " of " + std::to_string(CrashGuards::Count()) + ": " + CrashGuards::Report());

    m_World.SetSounds(false); // it plays Windows' own alert sound on every notice
    m_World.SetTrace([](const std::string& p_Text) { CoopLog::Info("world", p_Text); });
    m_World.m_EventHook = [this](const std::string& p_Name, const std::string& p_Text) { return OnPartnerMessage(p_Name, p_Text); };
    WorldScript::SetShared(true);

    Hooks::ZOnlineVersionConfig_GetConfigHost->AddDetour(this, &CoopFreelancer::OnGetConfigHost);
    Hooks::ZEvergreenCampaignManager_OnGenerate->AddDetour(this, &CoopFreelancer::OnGenerateCampaign);
    Hooks::ZEntitySceneContext_LoadScene->AddDetour(this, &CoopFreelancer::OnLoadScene);
    Hooks::ZEntitySceneContext_ClearScene->AddDetour(this, &CoopFreelancer::OnClearScene);
    Hooks::ZEntityManager_DeleteEntity->AddDetour(this, &CoopFreelancer::OnDeleteEntity);
    Hooks::ZSecuritySystemCameraManager_OnFrameUpdate->AddDetour(this, &CoopFreelancer::OnCamerasUpdate);
    Hooks::ZSecuritySystemCamera_FrameUpdate->AddDetour(this, &CoopFreelancer::OnCameraUpdate);
    Hooks::ZHM5ItemWeapon_SetBulletsInMagazine->AddDetour(this, &CoopFreelancer::OnSetBullets);
    Hooks::ZHM5WeaponRecoilController_RecoilWeapon->AddDetour(this, &CoopFreelancer::OnRecoil);
    Hooks::SignalOutputPin->AddDetour(this, &CoopFreelancer::OnSignalOutputPin);
    Hooks::ZActor_YouGotHit->AddDetour(this, &CoopFreelancer::OnActorHit);
    Hooks::ZHM5ItemWeapon_FireProjectiles->AddDetour(this, &CoopFreelancer::OnFireProjectiles);
    Hooks::ZActor_SetOutfit->AddDetour(this, &CoopFreelancer::OnActorSetOutfit);
    Hooks::ZKnowledge_SetGameTension->AddDetour(this, &CoopFreelancer::OnSetGameTension);
    Hooks::ZAchievementManagerSimple_OnEventSent->AddDetour(this, &CoopFreelancer::OnEventSent);
    Hooks::ZLevelManager_SetGameState->AddDetour(this, &CoopFreelancer::OnSetGameState);
    Hooks::ZGameUIManagerEntity_TryOpenMenu->AddDetour(this, &CoopFreelancer::OnTryOpenMenu);
}

void CoopFreelancer::OnEngineInitialized() {
    m_Missing = MissingParts();
    if (!m_Missing.empty()) CoopLog::Error("start", "co-op stays off, this game version lacks: " + m_Missing);
    if (!Globals::GameLoopManager) return;

    const ZMemberDelegate<CoopFreelancer, void(const SGameUpdateEvent&)> s_Delegate(this, &CoopFreelancer::OnFrameUpdate);
    Globals::GameLoopManager->RegisterFrameUpdate(s_Delegate, 1, EUpdateMode::eUpdateAlways);
    m_Registered = true;
}

// --- Safety lock -----------------------------------------------------------

DEFINE_PLUGIN_DETOUR(CoopFreelancer, ZString*, OnGetConfigHost, ZOnlineVersionConfig* th, ZString* out) {
    p_Hook->CallOriginal(th, out);

    Lock s_Lock(m_Mutex);
    const std::string s_Host = Text(*out);
    if (s_Host != m_ServerSeen) CoopLog::Info("lock", "game server: " + s_Host);
    m_ServerSeen = s_Host;
    m_PrivateServer = cofl::IsLocalServer(s_Host);

    if (!m_PrivateServer && m_Session) {
        Stop("The game left the private server");
        Say("Unlinked: the game is not using your Peacock server.");
    }
    return HookResult<ZString*>(HookAction::Return(), out);
}

// --- Same campaign for both players ----------------------------------------

// The host's board is told to the partner as it is made. The joining game makes its own from the same roll:
// at once if it is here already, or again when it arrives, since both often come back to the safehouse
// together and either can be first.
DEFINE_PLUGIN_DETOUR(CoopFreelancer, ZEvergreenCampaignManager*, OnGenerateCampaign, ZEvergreenCampaignManager* th) {
    Lock s_Lock(m_Mutex);
    // Setting the seed below can make the game roll again from inside: that one just goes ahead.
    if (m_Rolling || !m_PrivateServer) return { HookAction::Continue() };

    const auto s_Mine = Campaign::Read(th);
    CoopLog::Info("campaign", std::string("board made (") + (!m_Session ? "not linked" : m_Host ? "host" : "joined") + "), our own roll: " +
        (s_Mine ? Campaign::ToText(*s_Mine) : "couldn't be read"));
    m_Manager = th;

    if (!m_Session || m_Host) {
        m_UsedRoll = s_Mine;
        if (s_Mine) {
            m_OwnRoll = s_Mine;
            SetSetting("coop", "last_roll", Campaign::ToText(*s_Mine)); // for a partner who links after a restart
            if (m_Session) {
                m_Roll = s_Mine;
                SendRoll();
                Say("New campaigns shared with your partner.");
            }
        }
        return { HookAction::Continue() };
    }

    if (!m_Roll) {
        m_UsedRoll = s_Mine;
        Say("Your own campaigns for now. They change to the host's as soon as the host has some.");
        return { HookAction::Continue() };
    }

    m_Rolling = true;
    ZEvergreenCampaignManager* s_Result = nullptr;
    {
        const Campaign::Borrowed s_Borrowed(th, *m_Roll);
        if (!s_Mine || s_Mine->seed != m_Roll->seed) th->m_rSeed.m_entityRef.SignalInputPin("SetValue", ZObjectRef::From(static_cast<int>(m_Roll->seed)));
        s_Result = p_Hook->CallOriginal(th);
    }
    m_Rolling = false;
    m_UsedRoll = m_Roll;
    CoopLog::Info("campaign", "board made from the host's roll: " + Campaign::ToText(*m_Roll));
    Say("You have the host's campaigns.");
    return HookResult<ZEvergreenCampaignManager*>(HookAction::Return(), s_Result);
}

void CoopFreelancer::SendRoll() {
    if (m_Session && m_Host && m_Roll) m_Session->SendMissionEvent("Cofl_Roll", Campaign::ToText(*m_Roll));
}

// The host's roll came after our board was made: made again, once nothing is open that could be showing it.
void CoopFreelancer::UpdateCampaign(double p_Now) {
    if (!m_Session || m_Host || !m_PrivateServer || !m_Manager || !m_Roll || !m_UsedRoll || *m_UsedRoll == *m_Roll) {
        m_RemakeAt = -1;
        return;
    }
    if (Campaign::Running(m_Manager)) {
        if (m_ToldRoll != m_Roll) {
            m_ToldRoll = m_Roll;
            CoopLog::Info("campaign", "the host's board differs, but a campaign is already picked here");
            Say("The host has different campaigns. To match, give up yours and pick the same one as the host.");
        }
        return;
    }
    if (!GamePause::StoppedBy().empty()) { m_RemakeAt = -1; return; }
    if (m_RemakeAt < 0) m_RemakeAt = p_Now + 1.0;
    if (p_Now < m_RemakeAt) return;
    m_RemakeAt = -1;
    CoopLog::Info("campaign", "making the board again for the host's roll");
    Hooks::ZEvergreenCampaignManager_OnGenerate->Call(m_Manager); // comes back to the hook above
    if (m_UsedRoll != m_Roll) m_UsedRoll = m_Roll; // never more than one try per roll
}

// Messages of our own, sent among the engine's. True when it was one.
bool CoopFreelancer::OnPartnerMessage(const std::string& p_Name, const std::string& p_Text) {
    if (p_Name == "Cofl_Roll") {
        if (const auto s_Roll = Campaign::Parse(p_Text); s_Roll && !m_Host) {
            CoopLog::Info("campaign", "the host's roll: " + Campaign::ToText(*s_Roll));
            m_Roll = s_Roll;
        }
        return true;
    }
    if (p_Name == "Cofl_Call") {
        m_World.NotifyAs(SdkWorld::ToastKind::Warning, m_Status.peerName + " needs you!");
        return true;
    }
    return false;
}

// --- Linking ---------------------------------------------------------------

void CoopFreelancer::Start(bool p_Host) {
    if (!m_PrivateServer || !m_Missing.empty()) return;
    Stop("Starting a new session");

    const std::string s_Code = m_Code;
    if (s_Code.size() < 4) { m_Message = "Pick a join code of at least 4 characters."; return; }
    if (m_Port < 1024 || m_Port > 65535) { m_Message = "Port must be between 1024 and 65535."; return; }

    coop::Endpoint s_Remote;
    s_Remote.port = static_cast<uint16_t>(m_Port);
    if (!p_Host && !cofl::CodeSocket::ParseIp(m_Address, s_Remote.ip)) { m_Message = "Type the host's IP address, like 192.168.1.20."; return; }

    std::string s_Error;
    auto s_Socket = cofl::CodeSocket::Open(p_Host ? static_cast<uint16_t>(m_Port) : 0, s_Code, s_Error);
    if (!s_Socket) { m_Message = s_Error; return; }

    coop::SessionConfig s_Config;
    s_Config.playerName = m_Name[0] ? m_Name : "Player";
    s_Config.modVersion = cofl::kVersion;

    m_Host = p_Host;
    if (p_Host) m_Roll = m_OwnRoll;
    m_WrongCode = s_Socket->WrongCode();
    m_Session = std::make_unique<coop::Session>(m_World, s_Config);
    if (p_Host) m_Session->Host(std::move(s_Socket));
    else m_Session->Join(std::move(s_Socket), s_Remote, Now());
    m_Message = p_Host ? "Waiting for your partner..." : "Connecting...";
}

void CoopFreelancer::Stop(const std::string& p_Why) {
    if (m_Session) {
        // Puts the partner's NPCs back in our game's hands and takes their character away.
        try { if (m_Session->Active()) m_Session->Leave(p_Why, Now()); }
        catch (const std::exception&) {}
    }
    m_Session.reset();
    m_WrongCode.reset();
    m_Status = {};
    m_WasConnected = false;
    m_Roll.reset();
    m_RetryAt = -1;
    m_BusyTold = false;
    m_Message = "Not linked.";
}

// --- What the engine hears from the game ---------------------------------------

DEFINE_PLUGIN_DETOUR(CoopFreelancer, bool, OnLoadScene, ZEntitySceneContext* th, SSceneInitParameters& p_Parameters) {
    Lock s_Lock(m_Mutex);

    coop::SceneDesc s_Scene;
    s_Scene.scene = Text(p_Parameters.m_SceneResource);
    s_Scene.codename = Text(p_Parameters.m_CodeNameHint);
    for (const auto& s_Brick : p_Parameters.m_aAdditionalBrickResources) s_Scene.bricks.push_back(Text(s_Brick));

    const bool s_Safehouse = cofl::IsSafehouse(s_Scene.scene);
    coop::SceneDesc s_Theirs;

    // Joining a level where the host already is: load exactly their version of it (same targets
    // and people). Never to another location, and never their safehouse.
    if (m_Session && !s_Safehouse && SdkWorld::IsMissionScene(s_Scene.scene) && m_Session->RedirectFor(s_Scene, s_Theirs) &&
        !cofl::IsSafehouse(s_Theirs.scene)) {
        std::string s_Lower = s_Theirs.scene;
        for (char& c : s_Lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        const auto& s_Chunks = SDK()->GetChunkIndicesForRuntimeResourceId(ZRuntimeResourceID::FromString("[" + s_Lower + "].pc_entitytype"));

        if (s_Chunks.size() == 0) Say("Your game doesn't have the host's version of this level, so you stay in yours.");
        else {
            for (const uint32_t s_Chunk : s_Chunks)
                if (!SDK()->IsChunkMounted(s_Chunk)) SDK()->MountChunk(s_Chunk);

            // The host's level parts, but our own PC's performance ones.
            std::vector<std::string> s_Bricks;
            for (const auto& s_Brick : s_Theirs.bricks) if (!coop::SceneDesc::IsMachineBrick(s_Brick)) s_Bricks.push_back(s_Brick);
            for (const auto& s_Brick : s_Scene.bricks) if (coop::SceneDesc::IsMachineBrick(s_Brick)) s_Bricks.push_back(s_Brick);
            s_Theirs.bricks = s_Bricks;

            p_Parameters.m_SceneResource = ZString(s_Theirs.scene);
            p_Parameters.m_aAdditionalBrickResources.clear();
            for (const auto& s_Brick : s_Theirs.bricks) p_Parameters.m_aAdditionalBrickResources.push_back(ZString(s_Brick));
            p_Parameters.m_CodeNameHint = ZString(s_Theirs.codename);
            s_Scene = s_Theirs;
            Say("Loading the same version of the level as " + m_Status.peerName + ".");
        }
    }

    std::string s_List;
    for (const auto& s_Brick : s_Scene.bricks) s_List += (s_List.empty() ? "" : ", ") + s_Brick;
    CoopLog::Info("scene", "loading " + s_Scene.scene + " with: " + (s_List.empty() ? "nothing extra" : s_List));

    if (m_Session) { // the load may stall our game: the partner waits instead of timing us out
        m_Session->NotifyBusy(Now(), 120, coop::LoadStage_Loading, s_Scene.scene);
        m_BusyTold = true;
        m_BusyToldAt = Now();
    }

    // Each player's safehouse is their own. It is passed on as if it were a menu, so nothing in it is
    // shared; or, when the player asks for it, as a level where the partner is only seen walking around.
    m_InSafehouse = s_Safehouse;
    const bool s_Together = s_Safehouse && m_SafehouseTogether;
    m_World.SetOnlyPeople(s_Together);
    if (s_Safehouse) s_Scene = { s_Together ? "assembly:/_pro/scenes/missions/snug/together.entity" : "assembly:/_pro/scenes/frontend/safehouse.entity", {}, "" };
    m_World.OnSceneLoading(s_Scene);
    return HookResult<bool>(HookAction::Continue());
}

DEFINE_PLUGIN_DETOUR(CoopFreelancer, void, OnClearScene, ZEntitySceneContext* th, bool p_FullyUnload) {
    Lock s_Lock(m_Mutex);
    if (m_Session) {
        if (m_World.IsInScene()) m_Session->OnLocalSceneUnloaded();
        m_Session->NotifyBusy(Now(), 90, coop::LoadStage_Clearing, m_World.CurrentScene().scene);
        m_BusyTold = true;
        m_BusyToldAt = Now();
    }
    CoopLog::Info("scene", p_FullyUnload ? "clearing the level (1)" : "clearing the level (0)");
    m_TrainerOn = false;
    m_Trainer.Forget();
    m_Targets.clear();
    m_KillAsked = nullptr;
    m_Manager = nullptr;
    m_MoneyKept = -1;
    m_UsedRoll.reset();
    m_World.OnSceneCleared();
    return HookResult<void>(HookAction::Continue());
}

// Every entity deleted one by one, on any thread: only the root of the level being cleared matters.
DEFINE_PLUGIN_DETOUR(CoopFreelancer, void, OnDeleteEntity, ZEntityManager* th, const ZEntityRef& p_Entity, const SExternalReferences& p_Refs) {
    if (m_World.IsClearedRoot(p_Entity)) {
        Lock s_Lock(m_Mutex);
        m_World.OnRootDeleting();
    }
    return HookResult<void>(HookAction::Continue());
}

// Every output pin any entity signals, on any thread: all but the level's interactions are turned
// away at once by WorldScript.
DEFINE_PLUGIN_DETOUR(CoopFreelancer, bool, OnSignalOutputPin, ZEntityRef p_Entity, uint32_t p_PinId, const ZObjectRef& p_Data) {
    const bool s_HasData = !p_Data.IsEmpty();
    const char* s_Type = s_HasData && p_Data.GetTypeID() && p_Data.GetTypeID()->GetTypeInfo() ? p_Data.GetTypeID()->GetTypeInfo()->pszTypeName : nullptr;
    const WorldScript::ValueKind s_Kind = s_HasData ? WorldScript::KindOf(s_Type) : WorldScript::Value_None;
    uint32_t s_Bits = 0;

    if (s_Kind == WorldScript::Value_Bool) s_Bits = p_Data.GetData() && *static_cast<const uint8_t*>(p_Data.GetData()) ? 1 : 0;
    else if (s_Kind != WorldScript::Value_None && s_Kind != WorldScript::Value_Other && p_Data.GetData())
        std::memcpy(&s_Bits, p_Data.GetData(), sizeof(s_Bits));

    WorldScript::OnOutputPin(p_Entity.m_pObj, p_PinId, s_Kind, s_Bits, s_Type);
    return HookResult<bool>(HookAction::Continue());
}

DEFINE_PLUGIN_DETOUR(CoopFreelancer, bool, OnActorHit, IBaseCharacter* th, const SHitInfo& p_Hit) {
    // The partner's character can't be hurt here: their own game decides what happens to them.
    if (m_World.IsPartnerActor(static_cast<ZActor*>(th))) return HookResult<bool>(HookAction::Return(), false);

    // An NPC our 47 hits is run by our game from this moment, so it reacts.
    if (m_World.HitByOurPlayer(&p_Hit)) {
        if (m_TrainerOn && m_Trainer.oneHit) Trainer::NextHitKills(static_cast<ZActor*>(th));
        Lock s_Lock(m_Mutex);
        if (m_Session && m_Status.synced)
            if (const uint64_t s_Id = m_World.NpcIdOf(static_cast<ZActor*>(th)); s_Id != 0) m_Session->ClaimNpc(s_Id, Now());
    }
    return HookResult<bool>(HookAction::Continue());
}

DEFINE_PLUGIN_DETOUR(CoopFreelancer, bool, OnFireProjectiles, ZHM5ItemWeapon* th, bool p_MayStartSound) {
    if (th) {
        const auto s_Local = SDK()->GetLocalPlayer();
        if (s_Local && th->m_pOwner == s_Local.m_entityRef) {
            m_World.OnOwnShot(); // guards in earshot come and look
            if (m_TrainerOn && m_Trainer.aim) {
                const bool s_Fired = p_Hook->CallOriginal(th, p_MayStartSound);
                th->m_fPrecisionFactor = 0.f; // the next shot has no spread
                return HookResult<bool>(HookAction::Return(), s_Fired);
            }
        }
    }
    return HookResult<bool>(HookAction::Continue());
}

// --- Trainer: the game asks, and gets our answer while a cheat is ticked --------

DEFINE_PLUGIN_DETOUR(CoopFreelancer, void, OnCamerasUpdate, ZSecuritySystemCameraManager* th, const SGameUpdateEvent& p_Event) {
    if (m_TrainerOn && m_Trainer.ghostCameras) return HookResult<void>(HookAction::Return());
    return HookResult<void>(HookAction::Continue());
}

DEFINE_PLUGIN_DETOUR(CoopFreelancer, void, OnCameraUpdate, ZSecuritySystemCamera* th, const SGameUpdateEvent& p_Event) {
    if (m_TrainerOn && m_Trainer.ghostCameras) return HookResult<void>(HookAction::Return());
    return HookResult<void>(HookAction::Continue());
}

DEFINE_PLUGIN_DETOUR(CoopFreelancer, void, OnSetBullets, IFirearm* th, int32_t p_Bullets) {
    if (!m_TrainerOn || !m_Trainer.ammo || !th) return HookResult<void>(HookAction::Continue());

    auto* s_Weapon = static_cast<ZHM5ItemWeapon*>(th);
    const int32_t s_Full = th->GetMagazineCapacity();
    if (p_Bullets >= s_Full || !Trainer::IsOurs(s_Weapon)) return HookResult<void>(HookAction::Continue());

    if (s_Weapon->m_nBulletsFired == s_Weapon->m_nBulletsToFire) s_Weapon->m_nBulletsFired = 0;
    p_Hook->CallOriginal(th, s_Full); // always a full magazine, so never a reload either
    return HookResult<void>(HookAction::Return());
}

DEFINE_PLUGIN_DETOUR(CoopFreelancer, void, OnRecoil, ZHM5WeaponRecoilController* th, const TEntityRef<ZHM5ItemWeapon>& p_Weapon) {
    if (!m_TrainerOn || !m_Trainer.aim) return HookResult<void>(HookAction::Continue());
    p_Hook->CallOriginal(th, p_Weapon);
    th->m_vRecoil = SVector2(0.f, 0.f);
    return HookResult<void>(HookAction::Return());
}

DEFINE_PLUGIN_DETOUR(CoopFreelancer, void, OnActorSetOutfit, ZActor* th, TEntityRef<ZGlobalOutfitKit> p_Outfit, int32_t p_Charset,
    int32_t p_Variation, bool p_Nude) {
    m_World.OnActorOutfitSet(th, p_Outfit.m_pInterfaceRef, p_Charset, p_Variation, p_Nude);
    return HookResult<void>(HookAction::Continue());
}

// Runs on the game's AI threads, so it takes no lock.
DEFINE_PLUGIN_DETOUR(CoopFreelancer, void, OnSetGameTension, ZKnowledge* th, EGameTension p_Tension) {
    if (p_Tension == EGameTension::EGT_Undefined) return HookResult<void>(HookAction::Continue());

    EGameTension s_Use = p_Tension;
    if (CrashGuards::IsStandInKnowledge(th)) s_Use = EGameTension::EGT_Ambient; // the partner's character stays calm
    else if (const int32_t s_Floor = CrashGuards::AlertFloor(th); s_Floor > static_cast<int32_t>(p_Tension)) s_Use = static_cast<EGameTension>(s_Floor);

    if (s_Use == p_Tension) return HookResult<void>(HookAction::Continue());
    p_Hook->CallOriginal(th, s_Use);
    return HookResult<void>(HookAction::Return());
}

DEFINE_PLUGIN_DETOUR(CoopFreelancer, void, OnEventSent, ZAchievementManagerSimple* th, uint32_t p_Index, const ZDynamicObject& p_Event) {
    Lock s_Lock(m_Mutex);
    if (!m_Session || !m_Session->Active()) return HookResult<void>(HookAction::Continue());

    ZString s_Data;
    Functions::ZDynamicObject_ToString->Call(const_cast<ZDynamicObject*>(&p_Event), s_Data);
    const std::string s_Json = Text(s_Data);
    const std::string s_Name = cofl::JsonString(s_Json, "Name");
    const bool s_Down = s_Name == "Kill" || s_Name == "Pacify";
    const bool s_Synced = m_Session->Synced();

    static const std::unordered_set<std::string> c_Victim = {
        "Kill", "NoticedKill", "MurderedBodySeen", "DeadBodySeen", "BodyFound", "AccidentBodyFound", "Witnesses", "Pacify", "Noticed_Pacified"
    };

    // About someone who only went down here because the partner took them down in their game.
    if (c_Victim.contains(s_Name) && m_World.IsPartnerKillEvent(s_Json)) {
        // Knocked out by the partner and finished here (or by them): dead either way, and noted as
        // such, or our game went on reporting them as knocked out.
        if (s_Name == "Kill") m_World.NotePacified(s_Json, false);
        if (s_Down) m_World.AddPartnerKillKey(cofl::JsonString(s_Json, "RepositoryId"), s_Json);
        if (m_IgnorePartnerKills) return HookResult<void>(HookAction::Return());
        return HookResult<void>(HookAction::Continue());
    }

    if (s_Down) m_World.NotePacified(s_Json, s_Name == "Pacify");

    // Our game's AI started something with an NPC (looking into a noise, spotting us, feeling
    // sick): our game runs that NPC until it is over, and the partner sees it.
    if (s_Synced && !c_Victim.contains(s_Name)) {
        const std::string s_Why = "is in our game's " + s_Name;
        for (const uint64_t s_Id : m_World.NpcsNamedIn(s_Json)) m_Session->ClaimNpc(s_Id, Now(), 40.0, s_Why.c_str());
    }

    // Told to the partner, unless it only mirrors what they did.
    if (!(s_Down && m_World.IsPartnerKillEvent(s_Json, true))) {
        m_Tally.Add(s_Name, s_Json);
        coop::GameEvents::Takedown s_Takedown;
        if (s_Synced && coop::GameEvents::ReadTakedown(s_Name, s_Json, s_Takedown))
            m_Session->SendMissionEvent("Coop_Kill", coop::GameEvents::EncodeTakedown(s_Takedown));
    }
    return HookResult<void>(HookAction::Continue());
}

// These two may run on other threads: only noted here, acted on in the next frame.
DEFINE_PLUGIN_DETOUR(CoopFreelancer, void, OnSetGameState, ZLevelManager* th, ZLevelManager::EGameState p_State) {
    m_LevelState = static_cast<int>(p_State);
    return HookResult<void>(HookAction::Continue());
}

DEFINE_PLUGIN_DETOUR(CoopFreelancer, bool, OnTryOpenMenu, ZGameUIManagerEntity* th, EGameUIMenu p_Menu, bool p_Force) {
    m_LastMenu = static_cast<int>(p_Menu);
    return HookResult<bool>(HookAction::Continue());
}

// --- Every frame, on the game thread ----------------------------------------

// Only in a level (not the safehouse or menus), and only while the safety lock is open.
void CoopFreelancer::UpdateMoney(double p_Now) {
    if (!m_PrivateServer) { // never on the official servers
        m_Money = -1;
        m_MoneyAsked = m_MoneyKept = -1;
        return;
    }
    if (m_MoneyAsked >= 0) {
        const int s_Before = Money::Get();
        const bool s_Done = s_Before >= 0 && Money::Set(m_MoneyAsked);
        CoopLog::Info("trainer", "money: " + std::to_string(s_Before) + " -> " + std::to_string(m_MoneyAsked) + (s_Done ? "" : " FAILED"));
        if (s_Done && m_InSafehouse) m_MoneyKept = m_MoneyAsked; // in a mission it is spent and earned
        m_MoneyNote = s_Done ? "Done. It shows from your next mission." : "That didn't work. Try it in the safehouse.";
        m_MoneyAsked = -1;
        m_MoneyAt = 0;
    }
    if (p_Now - m_MoneyAt >= 0.5) {
        m_MoneyAt = p_Now;
        m_Money = Money::Get();
        // The safehouse itself still counts with the old amount until the next level, and giving up a campaign
        // there writes that back: ours again.
        if (m_MoneyKept >= 0 && m_Money >= 0 && m_Money != m_MoneyKept) {
            const bool s_Done = Money::Set(m_MoneyKept);
            CoopLog::Info("trainer", "money: the safehouse put " + std::to_string(m_Money) + " back, " + std::to_string(m_MoneyKept) + (s_Done ? " again" : " FAILED"));
            if (s_Done) m_Money = m_MoneyKept;
            else m_MoneyKept = -1;
        }
        // Told once each time it changes, so a log shows why the amount isn't there.
        if (std::string s_Seen = Money::Describe(); s_Seen != m_MoneySeen) {
            CoopLog::Info("trainer", "money: " + s_Seen);
            m_MoneySeen = std::move(s_Seen);
        }
    }
}

void CoopFreelancer::UpdateTrainer(double p_Now) {
    m_TrainerOn = m_PrivateServer && m_World.IsInScene() && !m_World.OnlyPeople();
    if (!m_TrainerOn) {
        m_Trainer.Forget();
        m_Targets.clear();
        m_KillAsked = nullptr;
        m_KillAll = m_GoToPartner = false;
        return;
    }

    m_Trainer.Apply();

    if (p_Now - m_TargetsAt >= 0.1 || m_KillAsked || m_KillAll) {
        m_TargetsAt = p_Now;
        m_Targets = Trainer::FindTargets();
        std::erase_if(m_Targets, [&](const Trainer::Target& t) { return m_World.IsPartnerActor(t.actor); });
        std::sort(m_Targets.begin(), m_Targets.end(), [](const Trainer::Target& a, const Trainer::Target& b) { return a.distance < b.distance; });
    }

    if (m_KillAsked || m_KillAll) {
        for (const auto& s_Target : m_Targets) {
            if (!m_KillAll && s_Target.actor != m_KillAsked) continue; // only someone still in the level
            // Ours from now on, so the partner's game follows and has them dead too.
            if (m_Session && m_Status.synced)
                if (const uint64_t s_Id = m_World.NpcIdOf(s_Target.actor); s_Id != 0) m_Session->ClaimNpc(s_Id, p_Now);
            CoopLog::Info("trainer", "kill: " + s_Target.name + (s_Target.out ? " (knocked out)" : ""));
            Trainer::Kill(s_Target.actor);
        }
        m_KillAsked = nullptr;
        m_KillAll = false;
        m_TargetsAt = 0;
    }

    if (m_GoToPartner) {
        m_GoToPartner = false;
        std::string s_Why;
        if (!m_Session || !m_Status.synced) Say("You're not in the same level as your partner.");
        else if (!m_World.RegroupToPartner(s_Why)) Say("Can't go there: " + s_Why + ".");
    }
}

void CoopFreelancer::DrawTrainer() {
    ImGui::SetNextWindowSize(ImVec2(440.f, 680.f), ImGuiCond_FirstUseEver);
    if (ImGui::Begin(ICON_MD_TUNE " Trainer##2", &m_ShowTrainer)) {
        if (!m_PrivateServer) ImGui::TextWrapped("LOCKED: only works while the game is on your Peacock server.");
        else {
            // Works in the safehouse too, unlike the rest.
            if (m_Money < 0) ImGui::TextWrapped("Freelancer money: go to your safehouse to change it.");
            else {
                ImGui::Text("Freelancer money: %d", m_Money);
                ImGui::InputInt("New amount", &m_MoneyTyped, 1000);
                m_MoneyTyped = std::clamp(m_MoneyTyped, 0, Money::c_Most);
                if (ImGui::Button("Set money")) m_MoneyAsked = m_MoneyTyped;
                if (!m_MoneyNote.empty()) { ImGui::SameLine(); ImGui::TextUnformatted(m_MoneyNote.c_str()); }
            }
            ImGui::Separator();

            const auto Tick = [](const char* p_Label, std::atomic<bool>& p_On) { bool s_On = p_On; if (ImGui::Checkbox(p_Label, &s_On)) p_On = s_On; };
            Tick("Ghost: people can't see you", m_Trainer.ghostPeople);
            Tick("Ghost: cameras off", m_Trainer.ghostCameras);
            Tick("Infinite health", m_Trainer.health);
            Tick("Infinite ammo, no reload", m_Trainer.ammo);
            Tick("Perfect aim (no recoil or spread)", m_Trainer.aim);
            Tick("One-hit kills", m_Trainer.oneHit);
            Tick("See targets through walls", m_Trainer.showTargets);
            ImGui::Separator();

            if (!m_TrainerOn) ImGui::TextWrapped("The cheats start working once you're in a mission.");
            else {
                if (ImGui::Button("Go to partner")) m_GoToPartner = true;
                ImGui::Separator();
                if (m_Targets.empty()) ImGui::TextWrapped("No living targets here.");
                else {
                    if (ImGui::Button("Kill all targets")) m_KillAll = true;
                    for (size_t i = 0; i < m_Targets.size(); ++i) {
                        const auto& s_Target = m_Targets[i];
                        if (ImGui::Button(("Kill##" + std::to_string(i)).c_str())) m_KillAsked = s_Target.actor;
                        ImGui::SameLine();
                        ImGui::Text("%.40s  %.0f m%s", s_Target.name.c_str(), s_Target.distance, s_Target.out ? "  (knocked out)" : "");
                    }
                }
            }
        }
    }
    ImGui::End();
}

// Tells the partner how our loading is going, so they wait instead of dropping us.
void CoopFreelancer::UpdateLoading(double p_Now, double p_FrameGap) {
    if (p_FrameGap > 0.5) m_SmoothSince = p_Now;
    const int s_State = m_LevelState;

    if (s_State != m_LevelStateTold) {
        m_LevelStateTold = s_State;
        using State = ZLevelManager::EGameState;
        int s_Stage = -1;
        switch (static_cast<State>(s_State)) {
            case State::EGS_PreloadAssets:
            case State::EGS_WaitingForLoadVideo:
            case State::EGS_Precaching:
            case State::EGS_WaitingForPrecache: s_Stage = coop::LoadStage_Loading; break;
            case State::EGS_Preparing:
            case State::EGS_LoadSaveGame: s_Stage = coop::LoadStage_Preparing; break;
            case State::EGS_Activating:
            case State::EGS_ActivatedStart:
            case State::EGS_Activated: s_Stage = coop::LoadStage_Activating; break;
            case State::EGS_Playing: s_Stage = coop::LoadStage_None; break;
            case State::EGS_Deactivating: s_Stage = coop::LoadStage_Clearing; break;
            default: break;
        }
        if (s_Stage == coop::LoadStage_None && m_BusyTold) {
            m_BusyTold = false;
            m_Session->NotifyBusy(p_Now, 0);
        }
        else if (s_Stage > 0) {
            m_Session->NotifyBusy(p_Now, 120, static_cast<uint8_t>(s_Stage), m_World.CurrentScene().scene);
            m_BusyTold = true;
            m_BusyToldAt = p_Now;
        }
    }

    // Or over once frames have come smoothly for 2 seconds in a loaded level.
    if (m_BusyTold && p_Now - m_BusyToldAt > 2.0 && p_Now - m_SmoothSince > 2.0 && *Globals::ApplicationEngineWin32 &&
        (*Globals::ApplicationEngineWin32)->m_bSceneLoaded) {
        m_BusyTold = false;
        m_Session->NotifyBusy(p_Now, 0);
    }
}

void CoopFreelancer::TickSession(double p_Now, float p_Dt) {
    coop::MsgPlayerState s_State = m_Tally.State();
    if (m_World.IsInScene() && GamePause::MenuOpen()) s_State.menu = static_cast<uint8_t>(std::clamp(m_LastMenu.load(), 0, 200) + 1);
    s_State.heldItem = m_World.LocalHeldItem();
    m_Session->SetLocalPlayerState(s_State);

    // People in earshot of something our 47 threw or fired are run by our game while they look into it.
    for (const uint64_t s_Id : m_World.TakeNoiseClaims()) m_Session->ClaimNpc(s_Id, p_Now, 30.0, "heard something our 47 threw or fired");

    m_Session->Tick(p_Now, p_Dt);
    m_Status = m_Session->Status();
    m_World.SetPartnerName(m_Status.peerName.empty() ? "Partner" : m_Status.peerName);

    // Things the world itself tells the partner (clothes taken, items dropped), kept until both are in the level.
    if (m_Status.synced)
        for (auto& [s_Name, s_Text] : m_World.TakeOutgoingEvents()) m_Session->SendMissionEvent(s_Name, s_Text);
}

void CoopFreelancer::OnFrameUpdate(const SGameUpdateEvent& p_UpdateEvent) {
    Lock s_Lock(m_Mutex);
    const double s_Now = Now();
    const double s_Gap = m_LastFrame > 0 ? s_Now - m_LastFrame : 0;
    m_LastFrame = s_Now;

    m_World.SetClock(s_Now);

    // Whatever stops our game (a menu, a photo just taken) stops the partner's too.
    GamePause::NoteGameTime(p_UpdateEvent.m_GameTimeDelta.m_nTicks, s_Now);
    if (m_World.IsInScene()) {
        const std::string s_By = GamePause::StoppedBy();
        if (s_By != m_StoppedBy) {
            m_StoppedBy = s_By;
            CoopLog::Info("pause", s_By.empty() ? "our game runs again" : "our game is stopped by: " + s_By);
        }
    }
    const bool s_JustEntered = m_World.UpdateSceneState();
    if (s_JustEntered) m_Tally.Reset();
    UpdateTrainer(s_Now);
    UpdateMoney(s_Now);
    UpdateCampaign(s_Now);

    if (!m_PrivateServer) { // locked: nothing below runs on the official servers
        if (m_Session) Stop("The game left the private server");
        return;
    }

    m_World.SetPauseTogether(m_PauseTogether && !m_World.OnlyPeople()); // the safehouse is full of menus

    if (m_Session) {
        if (s_JustEntered) m_Session->OnLocalSceneLoaded();
        UpdateLoading(s_Now, s_Gap);

        // Whatever goes wrong in the session, the game goes on without it.
        try { TickSession(s_Now, static_cast<float>(std::min(s_Gap, 0.25))); }
        catch (const std::exception& s_Error) {
            CoopLog::Error("session", s_Error.what());
            Stop("Co-op stopped after an error");
            m_Message = "Co-op hit an error and stopped. Host or join again.";
            Say(m_Message);
        }
    }

    if (m_Session) {
        const bool s_Connected = m_Status.state == coop::SessionState::Connected;
        if (s_Connected != m_WasConnected) {
            m_WasConnected = s_Connected;
            if (s_Connected) SendRoll(); // a partner who came back gets the campaign again
        }

        if (s_Connected) m_Message = "Linked with " + m_Status.peerName + ".";
        else if (m_WrongCode && *m_WrongCode > 0) m_Message = "Found the other player, but the join codes or mod versions don't match.";
        else if (!m_Status.message.empty()) m_Message = m_Status.message;

        // The joining player tries again by itself when the link drops or the host isn't up yet.
        if (!m_Host && m_Status.state == coop::SessionState::Failed) {
            if (m_RetryAt < 0) m_RetryAt = s_Now + 5.0;
            else if (s_Now >= m_RetryAt) {
                const auto s_Roll = m_Roll;
                Start(false);
                m_Roll = s_Roll;
            }
        }
        else m_RetryAt = -1;
    }

    m_World.UpdateMarks();
    m_World.UpdatePartnerGlow(true);
    m_World.UpdatePeerAlerts();
    m_World.UpdatePauseCap();

    const std::string s_Held = m_Status.synced && m_Status.peerStateKnown ? m_Status.peerState.heldItem : std::string();
    if (s_Held != m_PartnerHeld) {
        m_PartnerHeld = s_Held;
        m_World.SetPartnerHeldItem(s_Held);
    }
    m_World.UpdatePoses();
}

// --- Drawing, on the render thread -------------------------------------------

void CoopFreelancer::OnDrawMenu() {
    if (ImGui::Button(ICON_MD_GROUP " CO-OP")) m_ShowWindow = !m_ShowWindow;
    if (ImGui::Button(ICON_MD_TUNE " TRAINER")) m_ShowTrainer = !m_ShowTrainer;
}

void CoopFreelancer::OnDrawUI(bool p_HasFocus) {
    Lock s_Lock(m_Mutex);

    if (!m_SettingsLoaded) {
        m_SettingsLoaded = true;
        snprintf(m_Name, sizeof(m_Name), "%s", GetSetting("coop", "name", "Player").c_str());
        if (!m_OwnRoll) m_OwnRoll = Campaign::Parse(Text(GetSetting("coop", "last_roll", "")));
        snprintf(m_Address, sizeof(m_Address), "%s", GetSetting("coop", "address", "").c_str());
        m_Port = static_cast<int>(GetSettingInt("coop", "port", 47047));
        m_PauseTogether = GetSettingBool("coop", "pause_together", true);
        m_IgnorePartnerKills = GetSettingBool("coop", "ignore_partner_kills", false);
        m_SafehouseTogether = GetSettingBool("coop", "safehouse_together", false);
        m_MyAddress = coop::LocalLanAddress();
        m_MyTailscale = coop::LocalTailscaleAddress();
    }

    std::vector<SdkWorld::Toast> s_Show;
    for (const auto& s_Toast : m_World.CopyToasts()) if (Now() - s_Toast.time < 6.0) s_Show.push_back(s_Toast);
    const bool s_Held = m_Session && m_PauseTogether && !m_World.OnlyPeople() && m_Status.synced && m_Status.peerPaused;
    if (!s_Show.empty() || s_Held) {
        ImGui::SetNextWindowPos(ImVec2(24.f, 24.f));
        ImGui::SetNextWindowBgAlpha(0.6f);
        ImGui::Begin("##CoopToasts", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
            ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
        if (s_Held) ImGui::Text("PAUSED by %s", m_Status.peerName.c_str());
        for (const auto& s_Toast : s_Show) ImGui::TextUnformatted(s_Toast.text.c_str());
        ImGui::End();
    }

    if (p_HasFocus && m_ShowTrainer) DrawTrainer();
    if (!p_HasFocus || !m_ShowWindow) return;

    ImGui::SetNextWindowSize(ImVec2(460.f, 0.f), ImGuiCond_FirstUseEver);
    if (ImGui::Begin(ICON_MD_GROUP " Co-op Freelancer", &m_ShowWindow)) {
        if (!m_Missing.empty()) ImGui::TextWrapped("Co-op is off: this game version isn't supported yet (%s).", m_Missing.c_str());
        else if (!m_PrivateServer) {
            ImGui::TextWrapped("LOCKED to protect your progress.");
            ImGui::TextWrapped("%s", m_ServerSeen.empty()
                ? "The game hasn't contacted a server yet. Start Peacock and go online."
                : "The game is on the official servers. Start Peacock, then reconnect.");
        }
        else {
            ImGui::TextUnformatted("Private server: OK");
            ImGui::TextWrapped("%s", m_Message.c_str());
            ImGui::Separator();

            if (!m_Session) {
                ImGui::InputText("Your name", m_Name, sizeof(m_Name));
                ImGui::InputText("Join code (same for both)", m_Code, sizeof(m_Code));
                ImGui::InputInt("Port", &m_Port, 0);
                bool s_Start = false, s_Host = false;
                if (ImGui::Button("Host")) s_Start = s_Host = true;
                if (!m_MyAddress.empty()) ImGui::Text("Your address at home: %s", m_MyAddress.c_str());
                if (!m_MyTailscale.empty()) ImGui::Text("Your Tailscale address: %s", m_MyTailscale.c_str());
                ImGui::Separator();
                ImGui::InputText("Host's IP address", m_Address, sizeof(m_Address));
                if (ImGui::Button("Join")) s_Start = true;
                if (s_Start) {
                    SetSetting("coop", "name", std::string(m_Name));
                    SetSetting("coop", "address", std::string(m_Address));
                    SetSettingInt("coop", "port", m_Port);
                    Start(s_Host);
                }
            }
            else {
                if (m_Host && !m_MyAddress.empty()) ImGui::Text("Your partner joins with: %s", m_MyAddress.c_str());
                if (m_Roll) ImGui::Text("Campaign seed: %d", static_cast<int>(m_Roll->seed));
                else ImGui::TextWrapped("%s", m_Host ? "Start a new Freelancer campaign to share it, or carry on with the one you both have."
                                                      : "For a new campaign, wait for the host to start theirs first.");
                if (m_Status.synced) ImGui::Text("Same level: yes. People shared: %d", static_cast<int>(m_Status.npcsTracked));
                else ImGui::TextWrapped("Same level: not yet. The host should go in first.");
                ImGui::Separator();
                bool s_Pause = m_PauseTogether, s_Ignore = m_IgnorePartnerKills, s_Together = m_SafehouseTogether;
                bool s_Changed = ImGui::Checkbox("Pause together", &s_Pause);
                s_Changed |= ImGui::Checkbox("Don't count partner's kills against me (experimental)", &s_Ignore);
                s_Changed |= ImGui::Checkbox("See each other in the safehouse (test, both tick it)", &s_Together);
                if (s_Changed) {
                    m_PauseTogether = s_Pause;
                    m_IgnorePartnerKills = s_Ignore;
                    m_SafehouseTogether = s_Together; // from the next time the safehouse loads
                    SetSettingBool("coop", "pause_together", s_Pause);
                    SetSettingBool("coop", "ignore_partner_kills", s_Ignore);
                    SetSettingBool("coop", "safehouse_together", s_Together);
                }
                if (ImGui::Button("Call partner")) m_Session->SendMissionEvent("Cofl_Call", "");
                ImGui::SameLine();
                if (ImGui::Button("Unlink")) Stop("Left the session");
            }
        }
        ImGui::Separator();
        ImGui::TextDisabled("v%s - based on HITMAN Co-op by Jordan Rodrigues", cofl::kVersion);
        ImGui::TextDisabled("github.com/JordanRodrigues021/hitman-coop");
        ImGui::TextDisabled("Not the official HITMAN Co-op, and not made or endorsed by him.");
    }
    ImGui::End();
}

void CoopFreelancer::OnDraw3D(IRenderer* p_Renderer) {
    Lock s_Lock(m_Mutex);

    if (m_TrainerOn && m_Trainer.showTargets) {
        for (const auto& s_Target : m_Targets) {
            const SVector3 s_Over(s_Target.x, s_Target.y, s_Target.z + 2.f);
            SVector2 s_Spot;
            if (!p_Renderer->IsPointInsideViewFrustum(s_Over) || !p_Renderer->WorldToScreen(s_Over, s_Spot)) continue;
            char s_Name[80];
            snprintf(s_Name, sizeof(s_Name), "%.40s  %.0f m", s_Target.name.c_str(), s_Target.distance);
            p_Renderer->DrawText2D(std::string(s_Name), s_Spot, SVector4(1.f, 0.3f, 0.3f, 1.f), 0.f, 0.5f, TextAlignment::Center, TextAlignment::Bottom);
        }
    }

    coop::Vec3 s_At;
    coop::Transform s_Me;
    if (!m_Session || !m_Status.synced || !m_World.GetPartnerPosition(s_At) || !m_World.GetLocalAvatar(s_Me)) return;

    const SVector3 s_Head(s_At.x, s_At.y, s_At.z + 2.f);
    SVector2 s_Screen;
    if (p_Renderer->IsPointInsideViewFrustum(s_Head) && p_Renderer->WorldToScreen(s_Head, s_Screen)) {
        char s_Text[64];
        snprintf(s_Text, sizeof(s_Text), "%.32s  %.0f m", m_Status.peerName.c_str(), coop::Distance(s_Me.pos, s_At));
        p_Renderer->DrawText2D(std::string(s_Text), s_Screen, SVector4(0.2f, 0.9f, 1.f, 1.f), 0.f, 0.5f, TextAlignment::Center, TextAlignment::Bottom);
    }
}

DEFINE_ZHM_PLUGIN(CoopFreelancer);
