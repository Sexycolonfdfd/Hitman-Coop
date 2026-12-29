// Based on HITMAN Co-op by Jordan Rodrigues. Official: https://github.com/JordanRodrigues021/hitman-coop
// Copyright (C) 2026 Jordan Rodrigues. GPL-3.0 with additional terms, see vendor/hitman-coop/LICENSE.
// Changed for CoopFreelancer, December 2026: cut down from SdkWorld to the partner's stand-in, knock-outs
// and guard alerts. Not the official HITMAN Co-op; not made, supported or endorsed by Jordan Rodrigues.
#pragma once

#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "coop/Interpolation.h"
#include "coop/Math.h"

#include <Glacier/ZEntity.h> // EntityFactory.h needs these three first
#include <Glacier/ZObject.h>
#include <Glacier/ZResource.h>
#include <Glacier/EntityFactory.h>
#include <Glacier/Enums.h>
#include <Glacier/ZMath.h>

#include "CoopCore.h"
#include "PartnerPuppet.h"
#include "PoseHook.h"

class ZActor;
class ZGlobalOutfitKit;

// The partner's character in our game: an NPC the game spawns, wearing their
// disguise, put where they are and posed like them. Game thread only.
class PartnerBody {
public:
    std::function<void(const std::string&)> say;   // shown to the player
    std::function<void(const std::string&)> trace; // log only

    void Install();
    void Uninstall();
    void SceneCleared();

    static coop::Quat Rotation(const SMatrix& p_Matrix);

    // Our own 47, to send to the partner.
    bool LocalOutfit(cofl::Outfit& p_Out) const;
    bool LocalPose(coop::Pose& p_Out);
    bool LocalSkeleton(std::vector<int16_t>& p_Out);

    // What the partner sent.
    void PushTransform(double p_Now, uint32_t p_TimeMs, const coop::Transform& p_Xf) { m_Moves.Push(p_Now, p_TimeMs, p_Xf); }
    void PushPose(double p_Now, uint32_t p_TimeMs, const coop::Pose& p_Pose) { m_Poses.Push(p_Now, p_TimeMs, p_Pose); }
    void SetSkeleton(const std::vector<int16_t>& p_Parents);
    void SetOutfit(const cofl::Outfit& p_Outfit);
    void SetName(const std::string& p_Name) { m_Name = p_Name; }
    void ForgetPartner();

    // Once a frame. p_InLevel: our level has run a few seconds. p_Show: the partner is in it too.
    void Frame(double p_Now, bool p_InLevel, bool p_Show, bool p_CopyMoves);

    bool Shown() const { return m_Actor && !m_Hidden; }
    bool IsBody(const void* p_Actor) const { return p_Actor && p_Actor == m_Actor; }
    bool KnockOut(ZActor* p_Actor);

    // Guards alert in one game are made watchful in the other.
    using ActorsById = std::unordered_map<uint64_t, ZActor*>;
    std::vector<cofl::Alert> CollectAlerts(const ActorsById& p_Actors) const;
    void ApplyAlerts(const ActorsById& p_Actors, const std::vector<cofl::Alert>& p_Alerts);
    // The alert level an NPC may have when the game wants p_Wanted. Any thread.
    static int32_t AdjustAlert(const void* p_Knowledge, int32_t p_Wanted);

private:
    struct QnFactories {
        TResourcePtr<ZTemplateEntityBlueprintFactory> blueprint;
        TResourcePtr<ZTemplateEntityFactory> factory;
        bool loaded = false;
    };

    void Place(const coop::Transform& p_Xf);
    void Hide();
    bool Spawn(const coop::Transform& p_Xf);
    void GuardAi();
    ZEntityRef SpawnQn(const char* p_Json, const char* p_Name, QnFactories& p_Keep);
    const TEntityRef<ZGlobalOutfitKit>* FindKit(const std::string& p_Id) const;
    std::string KitId(ZGlobalOutfitKit* p_Kit) const;
    cofl::Outfit WearableOutfit(const cofl::Outfit& p_Wanted);
    void ApplyOutfit();
    void ResetRig(double p_CheckIn);
    void CheckSkeleton();
    void ShowPose(const coop::Pose& p_Pose);
    void UpdatePoseHook();
    bool Posed() const { return m_Now - m_PoseTime < 2.0; }
    void Trace(const std::string& p_Text) const { if (trace) trace(p_Text); }

    double m_Now = 0.0;
    std::string m_Name = "Partner";
    coop::SnapshotBuffer m_Moves { 0.1 };
    coop::PoseBuffer m_Poses { 0.1 };

    ZEntityRef m_Entity;
    ZActor* m_Actor = nullptr;
    bool m_Hidden = false;
    bool m_Failed = false;
    double m_ShownAt = 0.0;
    double m_WaitSince = -1.0;

    TResourcePtr<ZTemplateEntityFactory> m_Template;
    bool m_TemplateRequested = false;
    double m_TemplateAt = 0.0;
    QnFactories m_AiFactories, m_UnseenFactories;
    ZEntityRef m_Ai, m_Unseen;

    cofl::Outfit m_Outfit;
    cofl::Outfit m_Civilian;
    double m_CivilianAt = -100.0;
    bool m_ToldCivilian = false;
    mutable std::unordered_map<const void*, std::string> m_KitIds;

    PartnerPuppet m_Puppet;
    bool m_PuppetFailed = false;
    double m_PuppetSince = -1.0;
    coop::Vec3 m_LastPos {};
    coop::Vec3 m_Velocity {};
    double m_LastPosAt = 0.0;

    bool m_HookFailed = false;
    double m_PoseTime = -100.0;
    std::vector<PoseHook::Bone> m_LocalBones, m_RemoteBones;
    std::vector<int16_t> m_LocalParents;
    const void* m_LocalRig = nullptr;
    uint32_t m_LocalRigBones = 0;
    std::vector<int32_t> m_RemoteParents;
    int m_Rig = 0; // 0: skeletons not matched yet, 1: matched
    double m_RigCheckAt = 0.0, m_RigReadyAt = 0.0, m_RigHiddenSince = -1.0;
    bool m_RigHidden = false;
    int m_Rematches = 0;
    const void* m_RigBody = nullptr;
    const void* m_RigAnimator = nullptr;
    const void* m_RigSkeleton = nullptr;
    uint32_t m_RigBones = 0;

    std::unordered_map<uint64_t, int32_t> m_Raised;
};
