// Based on HITMAN Co-op by Jordan Rodrigues. Official: https://github.com/JordanRodrigues021/hitman-coop
// Copyright (C) 2026 Jordan Rodrigues. GPL-3.0 with additional terms, see vendor/hitman-coop/LICENSE.
// Changed for CoopFreelancer, December 2026: cut down from SdkWorld to the partner's stand-in, knock-outs
// and guard alerts. Not the official HITMAN Co-op; not made, supported or endorsed by Jordan Rodrigues.
#include "PartnerBody.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <malloc.h>

#include <Functions.h>
#include <Globals.h>
#include <Hooks.h>
#include <IModSDK.h>
#include <Logging.h>

#include <Glacier/CompileReflection.h>
#include <Glacier/SExternalReferences.h>
#include <Glacier/ZActor.h>
#include <Glacier/ZCollision.h>
#include <Glacier/ZContentKitManager.h>
#include <Glacier/ZEntityManager.h>
#include <Glacier/ZHitman5.h>
#include <Glacier/ZItem.h>
#include <Glacier/ZModule.h>
#include <Glacier/ZObject.h>
#include <Glacier/ZOutfit.h>
#include <Glacier/ZPhysics.h>
#include <Glacier/ZScene.h>
#include <Glacier/ZSetpieceEntity.h>
#include <Glacier/ZSpatialEntity.h>
#include <Glacier/ZTypeRegistry.h>

#include <DirectXMath.h>

#include "CrashGuards.h"
#include "RigScan.h"

namespace {
constexpr const char* c_PartnerAiJson = "{\"tempHash\":\"00C0FFEE4A0D0001\",\"tbluHash\":\"00C0FFEE4A0D0002\",\"rootEntity\":\"feedc00f00000001\",\"entities\":{\"feedc00f00000001\":{\"parent\":null,\"name\":\"HitmanCoopPartnerAi\",\"factory\":\"[modules:/zaimodifieractor.class].pc_entitytype\",\"blueprint\":\"[modules:/zaimodifieractor.class].pc_entityblueprint\",\"properties\":{\"m_nScope\":{\"type\":\"EAIModifierScope\",\"value\":\"AIMS_Override\"},\"m_bIgnoreLowNoise\":{\"type\":\"bool\",\"value\":true},\"m_bIgnoreSillyHitman\":{\"type\":\"bool\",\"value\":true},\"m_bIgnoreAnnoyingHitman\":{\"type\":\"bool\",\"value\":true},\"m_bIgnoreDistractions\":{\"type\":\"bool\",\"value\":true},\"m_bIgnoreAccidents\":{\"type\":\"bool\",\"value\":true},\"m_bIgnoreDeadBodies\":{\"type\":\"bool\",\"value\":true},\"m_bDisableDeadBodySensor\":{\"type\":\"bool\",\"value\":true},\"m_bIgnoreWeapons\":{\"type\":\"bool\",\"value\":true},\"m_bIgnoreTrespassing\":{\"type\":\"bool\",\"value\":true},\"m_bIgnoreLockdown\":{\"type\":\"bool\",\"value\":true},\"m_bDisableHelpCivilian\":{\"type\":\"bool\",\"value\":true},\"m_bNeverSpectate\":{\"type\":\"bool\",\"value\":true},\"m_bDeafAndBlind\":{\"type\":\"bool\",\"value\":true},\"m_bBlockDeadlyThrow\":{\"type\":\"bool\",\"value\":true},\"m_bBlockMelee\":{\"type\":\"bool\",\"value\":true},\"m_bBlockDeath\":{\"type\":\"bool\",\"value\":true},\"m_bSuppressSocialGreeting\":{\"type\":\"bool\",\"value\":true}}}},\"propertyOverrides\":[],\"overrideDeletes\":[],\"pinConnectionOverrides\":[],\"pinConnectionOverrideDeletes\":[],\"externalScenes\":[],\"subType\":\"template\",\"quickEntityVersion\":3.1,\"extraFactoryDependencies\":[],\"extraBlueprintDependencies\":[],\"comments\":[]}";
constexpr const char* c_PartnerUnseenJson = "{\"tempHash\":\"00C0FFEE4A0D0003\",\"tbluHash\":\"00C0FFEE4A0D0004\",\"rootEntity\":\"feedc00f00000002\",\"entities\":{\"feedc00f00000002\":{\"parent\":null,\"name\":\"HitmanCoopPartnerUnseen\",\"factory\":\"[modules:/zactoraiperceptibilitydisable.class].pc_entitytype\",\"blueprint\":\"[modules:/zactoraiperceptibilitydisable.class].pc_entityblueprint\",\"properties\":{\"m_rEnableCondition\":{\"type\":\"SEntityTemplateReference\",\"value\":\"feedc00f00000003\"}}},\"feedc00f00000003\":{\"parent\":\"feedc00f00000002\",\"name\":\"Always\",\"factory\":\"[modules:/zvaluebool.class].pc_entitytype\",\"blueprint\":\"[modules:/zvaluebool.class].pc_entityblueprint\",\"properties\":{\"m_bValue\":{\"type\":\"bool\",\"value\":true}}}},\"propertyOverrides\":[],\"overrideDeletes\":[],\"pinConnectionOverrides\":[],\"pinConnectionOverrideDeletes\":[],\"externalScenes\":[],\"subType\":\"template\",\"quickEntityVersion\":3.1,\"extraFactoryDependencies\":[],\"extraBlueprintDependencies\":[],\"comments\":[]}";

SMatrix ToMatrix(const coop::Transform& p_Xf) {
    const DirectX::XMVECTOR s_Q = DirectX::XMVectorSet(p_Xf.rot.x, p_Xf.rot.y, p_Xf.rot.z, p_Xf.rot.w);
    SMatrix s_Matrix(DirectX::XMMatrixRotationQuaternion(s_Q));
    s_Matrix.Trans = float4(p_Xf.pos.x, p_Xf.pos.y, p_Xf.pos.z, 1.f);
    return s_Matrix;
}

std::string RepositoryIdText(const ZRepositoryID& p_Id) {
    const ZString s_Str = p_Id.ToString();
    std::string s_Text(s_Str.c_str(), s_Str.size());
    return s_Text == "00000000-0000-0000-0000-000000000000" ? std::string() : s_Text;
}

void* AnimatorOf(ZActor* p_Actor) {
    return p_Actor ? p_Actor->m_pMorphemeEntity.m_entityRef.QueryInterface<IBoneAnimator>() : nullptr;
}

void* LocalAnimator() {
    auto s_Player = SDK()->GetLocalPlayer();
    return s_Player ? s_Player.m_pInterfaceRef->m_pMorphemeEntity.m_entityRef.QueryInterface<IBoneAnimator>() : nullptr;
}

bool Down(ZActor* p_Actor) { return p_Actor->IsDead() || p_Actor->IsPacified(); }

// Matches two skeletons' bones by their place in the hierarchy (root to root, then each parent's
// children in order), for target bone -> source bone. 47's skeleton has a bone NPC ones lack (26,
// a child of 14), and everything after it was one index off: limbs got their neighbours' poses.
std::vector<int32_t> MatchBones(const std::vector<int32_t>& p_Source, const std::vector<int32_t>& p_Target) {
    std::vector<int32_t> s_Map(p_Target.size(), -1);
    std::vector<std::vector<int32_t>> s_SourceChildren(p_Source.size());
    std::vector<size_t> s_NextChild(p_Source.size(), 0);

    for (size_t i = 1; i < p_Source.size(); ++i)
        if (p_Source[i] >= 0)
            s_SourceChildren[p_Source[i]].push_back(static_cast<int32_t>(i));

    if (p_Source.empty() || p_Target.empty())
        return s_Map;

    s_Map[0] = 0;

    for (size_t j = 1; j < p_Target.size(); ++j) {
        const int32_t s_Parent = p_Target[j] >= 0 ? s_Map[p_Target[j]] : -1;

        if (s_Parent < 0)
            continue;

        if (auto& s_Next = s_NextChild[s_Parent]; s_Next < s_SourceChildren[s_Parent].size())
            s_Map[j] = s_SourceChildren[s_Parent][s_Next++];
    }

    return s_Map;
}


// An engine struct built from its reflection data, so fields are found by name and the layout
// always matches the running game.
class ReflectedValue {
public:
    explicit ReflectedValue(const char* p_TypeName) {
        STypeID* s_Id = (*Globals::TypeRegistry)->GetTypeID(ZString(std::string_view(p_TypeName)));
        m_Type = s_Id ? s_Id->GetTypeInfo() : nullptr;

        if (!m_Type || !m_Type->IsClass() || !m_Type->m_pTypeFunctions)
            return;

        m_Data = _aligned_malloc(m_Type->m_nTypeSize, std::max<size_t>(16, m_Type->m_nTypeAlignment));
        std::memset(m_Data, 0, m_Type->m_nTypeSize);
        m_Type->m_pTypeFunctions->placementConstruct(m_Data);
    }

    ~ReflectedValue() {
        if (m_Data) {
            m_Type->m_pTypeFunctions->destruct(m_Data);
            _aligned_free(m_Data);
        }
    }

    ReflectedValue(const ReflectedValue&) = delete;
    ReflectedValue& operator=(const ReflectedValue&) = delete;

    bool Valid() const { return m_Data != nullptr; }
    void* Data() const { return m_Data; }

    template <class T>
    bool Set(const char* p_Field, const T& p_Value) {
        const auto* s_Class = reinterpret_cast<const IClassType*>(m_Type);

        for (uint16_t i = 0; m_Data && i < s_Class->m_nProperties; ++i) {
            const auto& s_Property = s_Class->m_pProperties[i];

            if (s_Property.m_pszPropertyName && std::strcmp(s_Property.m_pszPropertyName, p_Field) == 0) {
                const IType* s_FieldType = s_Property.m_propertyInfo.m_Type ? s_Property.m_propertyInfo.m_Type->GetTypeInfo() : nullptr;

                if (!s_FieldType || s_FieldType->m_nTypeSize != sizeof(T))
                    return false;

                std::memcpy(static_cast<uint8_t*>(m_Data) + s_Property.m_propertyInfo.m_nExtraData, &p_Value, sizeof(T));
                return true;
            }
        }

        return false;
    }

private:
    IType* m_Type = nullptr;
    void* m_Data = nullptr;
};
}

coop::Quat PartnerBody::Rotation(const SMatrix& p_Matrix) {
    DirectX::XMVECTOR s_Scale, s_Rot, s_Pos;
    if (!DirectX::XMMatrixDecompose(&s_Scale, &s_Rot, &s_Pos, p_Matrix.DX())) return {};
    DirectX::XMFLOAT4 s_Q;
    DirectX::XMStoreFloat4(&s_Q, s_Rot);
    return coop::Normalize({ s_Q.x, s_Q.y, s_Q.z, s_Q.w });
}

void PartnerBody::Install() {
    const int s_Applied = CrashGuards::Install();
    Trace("Game patches applied: " + std::to_string(s_Applied) + " of " + std::to_string(CrashGuards::Count()) + " (" + CrashGuards::Report() + ")");
}

void PartnerBody::Uninstall() {
    PoseHook::Uninstall();
    CrashGuards::Uninstall();
}

void PartnerBody::ForgetPartner() {
    m_Moves.Clear();
    m_Poses.Clear();
    m_RemoteParents.clear();
    m_RemoteBones.clear();
    m_Outfit = {};
    m_PoseTime = -100.0;
    PoseHook::ClearTargetPose();
}

void PartnerBody::SceneCleared() {
    // The scene owns our entities and frees them. The "unseen" switch is turned off and let go of
    // its actor first: a restart rebuilds the level with it still in, and it read the freed actor.
    if (m_Unseen && m_Unseen.GetEntity()) {
        m_Unseen.GetEntity()->Deactivate(0);
        m_Unseen.SetProperty("m_rActor", TEntityRef<ZActor>());
    }

    CrashGuards::ClearPuppets();
    CrashGuards::SetKnowledge(nullptr);
    m_Puppet.Forget();
    PoseHook::SetSource(nullptr);
    PoseHook::SetTarget(nullptr);
    PoseHook::ClearTargetPose();

    // The loaded factories stay: releasing them freed them under the rebuilt level.
    m_Entity = {};
    m_Ai = {};
    m_Unseen = {};
    m_Actor = nullptr;
    m_Hidden = m_Failed = false;
    m_WaitSince = -1.0;
    m_Civilian = {};
    m_CivilianAt = -100.0;
    m_ToldCivilian = false;
    m_KitIds.clear();
    m_PuppetFailed = false;
    m_PuppetSince = -1.0;
    m_LocalBones.clear();
    m_LocalParents.clear();
    m_LocalRig = nullptr;
    m_LocalRigBones = 0;
    m_RigBody = m_RigAnimator = m_RigSkeleton = nullptr;
    m_RigBones = 0;
    m_RigHidden = false;
    m_RigHiddenSince = -1.0;
    m_Rig = 0;
    m_Raised.clear();
    m_Moves.Clear();
    m_Poses.Clear();
    m_PoseTime = -100.0;
}

// --- Our own 47 --------------------------------------------------------------

const TEntityRef<ZGlobalOutfitKit>* PartnerBody::FindKit(const std::string& p_Id) const {
    if (p_Id.empty()) return nullptr;
    auto& s_Kits = Globals::ContentKitManager->m_repositoryGlobalOutfitKits;
    const auto s_It = s_Kits.find(ZRepositoryID(ZString(p_Id)));
    return s_It == s_Kits.end() ? nullptr : &s_It->second;
}

std::string PartnerBody::KitId(ZGlobalOutfitKit* p_Kit) const {
    if (!p_Kit) return {};
    if (const auto s_It = m_KitIds.find(p_Kit); s_It != m_KitIds.end()) return s_It->second;

    std::string s_Id;
    for (const auto& s_Pair : Globals::ContentKitManager->m_repositoryGlobalOutfitKits) {
        if (s_Pair.second.m_pInterfaceRef == p_Kit) {
            s_Id = RepositoryIdText(s_Pair.first);
            break;
        }
    }
    if (s_Id.empty()) s_Id = RepositoryIdText(p_Kit->m_sId);
    if (s_Id.empty() && p_Kit->m_pParentOutfit.m_pInterfaceRef) s_Id = RepositoryIdText(p_Kit->m_pParentOutfit.m_pInterfaceRef->m_sId);
    if (!s_Id.empty()) m_KitIds[p_Kit] = s_Id;
    return s_Id;
}

bool PartnerBody::LocalOutfit(cofl::Outfit& p_Out) const {
    auto s_Player = SDK()->GetLocalPlayer();
    if (!s_Player || !s_Player.m_pInterfaceRef) return false;
    ZHitman5* s_Hitman = s_Player.m_pInterfaceRef;
    p_Out.id = KitId(s_Hitman->m_rOutfitKit.m_pInterfaceRef);
    p_Out.charset = static_cast<uint8_t>(std::clamp<int>(s_Hitman->m_nOutfitCharset, 0, 255));
    p_Out.variation = static_cast<uint8_t>(std::clamp<int>(s_Hitman->m_nOutfitVariation, 0, 255));
    return !p_Out.id.empty();
}

bool PartnerBody::LocalPose(coop::Pose& p_Out) {
    std::vector<PoseHook::Bone> s_Fresh;
    if (PoseHook::TakeSourcePose(s_Fresh)) m_LocalBones = std::move(s_Fresh);
    if (m_LocalBones.size() < 2) return false;

    p_Out.rotations.resize(m_LocalBones.size());
    for (size_t i = 0; i < m_LocalBones.size(); ++i) {
        const auto& s_R = m_LocalBones[i].rot;
        p_Out.rotations[i] = { s_R[0], s_R[1], s_R[2], s_R[3] };
    }
    p_Out.rootPos = { m_LocalBones[0].pos[0], m_LocalBones[0].pos[1], m_LocalBones[0].pos[2] };
    p_Out.pelvisPos = { m_LocalBones[1].pos[0], m_LocalBones[1].pos[1], m_LocalBones[1].pos[2] };
    return true;
}

bool PartnerBody::LocalSkeleton(std::vector<int16_t>& p_Out) {
    void* s_Ours = LocalAnimator();
    const uint32_t s_Bones = PoseHook::SourceBoneCount();
    if (!s_Ours || s_Bones < 2) return false;

    // Looked for again only when our rig changes (an outfit can bring another).
    const void* s_Rig = *reinterpret_cast<void* const*>(static_cast<const uint8_t*>(s_Ours) + 0x50);
    if (s_Rig != m_LocalRig || s_Bones != m_LocalRigBones) {
        m_LocalRig = s_Rig;
        m_LocalRigBones = s_Bones;
        m_LocalParents.clear();
        const auto s_Found = RigScan::FindParents(s_Ours, s_Bones);
        if (!s_Found.empty())
            for (const int32_t s_Parent : s_Found[0].parents) m_LocalParents.push_back(static_cast<int16_t>(s_Parent));
    }
    p_Out = m_LocalParents;
    return !p_Out.empty();
}

// --- The partner's character ---------------------------------------------------

ZEntityRef PartnerBody::SpawnQn(const char* p_Json, const char* p_Name, QnFactories& p_Keep) {
    // Loaded once and kept for good: released, the entity's data went with them.
    if (!p_Keep.loaded) {
        if (!SDK()->LoadQnEntity(ZString(std::string_view(p_Json)), p_Keep.blueprint, p_Keep.factory)) return {};
        p_Keep.loaded = true;
    }
    ZEntityRef s_Entity;
    Functions::ZEntityManager_NewEntity->Call(Globals::EntityManager, s_Entity, ZString(std::string_view(p_Name)), p_Keep.factory,
        Globals::Hitman5Module->m_pEntitySceneContext->m_pScene.m_entityRef, {}, -1);
    return s_Entity;
}

// Deaf and blind to everything, and unseen by the NPCs here.
void PartnerBody::GuardAi() {
    std::string s_Done;

    if (ZEntityRef s_Ai = SpawnQn(c_PartnerAiJson, "CoopFreelancerAi", m_AiFactories)) {
        if (s_Ai.SetProperty("m_pActor", TEntityRef<IActor>(m_Entity))) {
            s_Ai.GetEntity()->Activate(0);
            const TEntityRef<IActor> s_Actor(m_Entity);
            STypeID* s_Type = (*Globals::TypeRegistry)->GetTypeID(ZString("TEntityRef<IActor>"));

            if (s_Type && s_Type->GetTypeInfo() && s_Type->GetTypeInfo()->m_nTypeSize == sizeof(s_Actor)) {
                ZObjectRef s_Value;
                s_Value.Assign(s_Type, const_cast<TEntityRef<IActor>*>(&s_Actor));
                s_Ai.SignalInputPin(ZString("SetIActor"), s_Value);
            }
            s_Ai.SignalInputPin(ZString("Set"));
            m_Ai = s_Ai;
            s_Done += " deaf-and-blind";
        }
    }

    if (ZEntityRef s_Unseen = SpawnQn(c_PartnerUnseenJson, "CoopFreelancerUnseen", m_UnseenFactories)) {
        if (s_Unseen.SetProperty("m_rActor", TEntityRef<ZActor>(m_Entity))) {
            s_Unseen.GetEntity()->Activate(0);
            m_Unseen = s_Unseen;
            s_Done += " unseen";
        }
    }
    Trace("Partner character AI guards:" + (s_Done.empty() ? std::string(" none") : s_Done));
}

// The partner's disguise. If they wear one of 47's suits, or one this level doesn't have: a local
// outfit instead, because an NPC in one of 47's suits crashes the game when it sees a kill.
cofl::Outfit PartnerBody::WearableOutfit(const cofl::Outfit& p_Wanted) {
    const auto* s_Wanted = FindKit(p_Wanted.id);
    if (s_Wanted && s_Wanted->m_pInterfaceRef && !s_Wanted->m_pInterfaceRef->m_bIsHitmanSuit) return p_Wanted;

    if (m_Civilian.id.empty() && m_Now - m_CivilianAt >= 1.0) {
        m_CivilianAt = m_Now;
        std::unordered_map<ZGlobalOutfitKit*, std::pair<int, ZActor*>> s_Counts;

        for (const auto& s_Entry : Globals::ActorManager->m_activatedActors) {
            ZActor* s_Actor = s_Entry.m_pInterfaceRef;
            ZGlobalOutfitKit* s_Kit = s_Actor ? s_Actor->m_rOutfit.m_pInterfaceRef : nullptr;
            if (!s_Kit || s_Actor == m_Actor || !s_Actor->m_bEnabled || s_Kit->m_bIsHitmanSuit) continue;

            const bool s_IsCivilian = s_Kit->m_eActorType == EActorType::eAT_Civilian && !s_Kit->m_bWeaponsAllowed;
            auto& s_Count = s_Counts[s_Kit];
            s_Count.first += s_IsCivilian ? 1000 : 1;
            s_Count.second = s_Actor;
        }

        int s_Best = -1;
        for (const auto& [s_Kit, s_Count] : s_Counts) {
            // Prefer outfits 47 can wear: those have a version with his head.
            const int s_Score = s_Count.first + (s_Kit->m_bHeroDisguiseAvailable ? 100000 : 0);
            const std::string s_Id = s_Score > s_Best ? KitId(s_Kit) : std::string();
            if (s_Id.empty()) continue;
            s_Best = s_Score;
            m_Civilian = { s_Id, static_cast<uint8_t>(std::clamp<int>(s_Count.second->m_nOutfitCharset, 0, 255)), 0 };
        }
    }
    return m_Civilian;
}

void PartnerBody::SetOutfit(const cofl::Outfit& p_Outfit) {
    if (p_Outfit.id.empty() || p_Outfit == m_Outfit) return;
    m_Outfit = p_Outfit;
    if (m_Actor && m_Actor->m_pAnimatedActor) ApplyOutfit();
}

void PartnerBody::ApplyOutfit() {
    const cofl::Outfit s_Use = WearableOutfit(m_Outfit);
    const auto* s_KitPtr = FindKit(s_Use.id);
    ZGlobalOutfitKit* s_Kit = s_KitPtr ? s_KitPtr->m_pInterfaceRef : nullptr;
    if (!s_Kit || s_Kit->m_bIsHitmanSuit || s_Use.charset >= s_Kit->m_aCharSets.size()) return;

    ZOutfitVariationCollection* s_Collection = s_Kit->m_aCharSets[s_Use.charset].m_pInterfaceRef;
    if (!s_Collection) return;

    auto* s_ActorType = &s_Collection->m_aCharacters[static_cast<size_t>(ECharSetCharacterType::ECSCT_Actor)];
    auto* s_HeroType = &s_Collection->m_aCharacters[static_cast<size_t>(ECharSetCharacterType::ECSCT_HeroA)];

    int s_Variation = s_Use.variation;
    if (s_HeroType->m_pInterfaceRef && s_HeroType->m_pInterfaceRef->m_aVariations.size() > 0 &&
        static_cast<size_t>(s_Variation) >= s_HeroType->m_pInterfaceRef->m_aVariations.size())
        s_Variation = 0;

    // 47's version of the outfit is lent to the NPC version while it is put on, so it has his head.
    std::vector<ZRuntimeResourceID> s_Original;
    if (s_ActorType->m_pInterfaceRef && s_HeroType->m_pInterfaceRef) {
        auto& s_ActorVariations = s_ActorType->m_pInterfaceRef->m_aVariations;
        const auto& s_HeroVariations = s_HeroType->m_pInterfaceRef->m_aVariations;

        for (const auto& s_Item : s_ActorVariations)
            s_Original.push_back(s_Item.m_pInterfaceRef ? s_Item.m_pInterfaceRef->m_Outfit : ZRuntimeResourceID {});
        for (size_t i = 0; i < std::min(s_ActorVariations.size(), s_HeroVariations.size()); ++i)
            if (s_ActorVariations[i].m_pInterfaceRef && s_HeroVariations[i].m_pInterfaceRef)
                s_ActorVariations[i].m_pInterfaceRef->m_Outfit = s_HeroVariations[i].m_pInterfaceRef->m_Outfit;
    }

    Functions::ZActor_SetOutfit->Call(m_Actor, *s_KitPtr, s_Use.charset, s_Variation, false);

    if (!s_Original.empty()) {
        auto& s_ActorVariations = s_ActorType->m_pInterfaceRef->m_aVariations;
        for (size_t i = 0; i < std::min(s_ActorVariations.size(), s_Original.size()); ++i)
            if (s_ActorVariations[i].m_pInterfaceRef) s_ActorVariations[i].m_pInterfaceRef->m_Outfit = s_Original[i];
    }

    if (s_Use.id != m_Outfit.id && !m_ToldCivilian) {
        m_ToldCivilian = true;
        if (say) say(m_Name + " is wearing one of 47's own suits, so they show in a local outfit here.");
    }
    ResetRig(0.5); // matched again for the new body
    m_Rematches = 0;
}

bool PartnerBody::Spawn(const coop::Transform& p_Xf) {
    if (m_WaitSince < 0.0) m_WaitSince = m_Now;
    if (m_Outfit.id.empty() && m_Now - m_WaitSince < 3.0) return false; // theirs is on its way

    // Dressed before it is activated, or it has no body to draw.
    const cofl::Outfit s_Wear = WearableOutfit(m_Outfit);
    const auto* s_Kit = FindKit(s_Wear.id);
    if (!s_Kit || !s_Kit->m_pInterfaceRef || s_Kit->m_pInterfaceRef->m_bIsHitmanSuit) return false;

    if (!m_TemplateRequested) {
        m_TemplateRequested = true;
        m_TemplateAt = m_Now;
        Globals::ResourceManager->LoadResource(m_Template,
            ResId<"[assembly:/templates/gameplay/ai2/actors.template?/npcactor.entitytemplate].pc_entitytype">);
    }
    const auto s_Status = m_Template.m_nResourceIndex.val < 0 ? RESOURCE_STATUS_FAILED : m_Template.GetResourceInfo().status;
    if (s_Status != RESOURCE_STATUS_VALID || !m_Template) {
        if (s_Status == RESOURCE_STATUS_FAILED || m_Now - m_TemplateAt > 20.0) {
            m_Failed = true;
            Trace("The NPC template could not be loaded, so the partner can't be shown.");
        }
        return false;
    }

    ZEntityRef s_Entity;
    SExternalReferences s_ExternalRefs;
    Functions::ZEntityManager_NewEntity->Call(Globals::EntityManager, s_Entity, "CoopFreelancerPartner", m_Template,
        Globals::Hitman5Module->m_pEntitySceneContext->m_pScene.m_entityRef, s_ExternalRefs, -1);
    auto* s_Actor = s_Entity ? s_Entity.QueryInterface<ZActor>() : nullptr;
    if (!s_Actor) {
        m_Failed = true;
        Trace("The game refused to spawn the partner's character.");
        return false;
    }

    s_Actor->m_sActorName = ZString(m_Name);
    s_Actor->m_bStartEnabled = true;
    s_Actor->m_nOutfitCharset = s_Wear.charset;
    s_Actor->m_nOutfitVariation = s_Wear.variation;
    s_Actor->m_OutfitRepositoryID = ZRepositoryID(ZString(s_Wear.id));
    s_Actor->m_eRequiredVoiceVariation = EActorVoiceVariation::eAVV_Undefined;
    s_Actor->m_bDisableBumpAnimations = true;
    s_Actor->m_bWeaponUnholstered = false;
    s_Actor->m_bBlockDisguisePickup = true;
    s_Actor->Activate(0);
    s_Entity.SetProperty("m_eRoomBehaviour", ZSpatialEntity::ERoomBehaviour::ROOM_DYNAMIC);
    if (auto* s_Spatial = s_Entity.QueryInterface<ZSpatialEntity>()) s_Spatial->SetObjectToWorldMatrixFromEditor(ToMatrix(p_Xf));

    m_Entity = s_Entity;
    m_Actor = s_Actor;
    m_ShownAt = m_Now;
    m_RigHidden = false;
    m_RigHiddenSince = -1.0;
    m_RigBody = m_RigAnimator = nullptr;
    CrashGuards::SetActor(s_Actor);
    CrashGuards::SetKnowledge(s_Actor->m_pKnowledge);
    ResetRig(0.5);
    GuardAi();
    ApplyOutfit();
    Trace("Spawned the partner's character in outfit " + s_Wear.id);
    return true;
}

void PartnerBody::Hide() {
    if (!m_Entity || m_Hidden) return;
    // Only made invisible: deleting or moving away the live actor crashed the game.
    PoseHook::SetTarget(nullptr);
    PoseHook::ClearTargetPose();
    m_Hidden = true;
    if (m_Actor && m_Actor->m_pAnimatedActor) m_Entity.SetProperty("m_bVisible", false);
}

void PartnerBody::Place(const coop::Transform& p_Xf) {
    // Speed, smoothed, for the walking fallback.
    if (m_LastPosAt > 0.0 && m_Now > m_LastPosAt) {
        const float s_Dt = static_cast<float>(m_Now - m_LastPosAt);
        const float s_Vx = (p_Xf.pos.x - m_LastPos.x) / s_Dt, s_Vy = (p_Xf.pos.y - m_LastPos.y) / s_Dt;
        const float s_Blend = std::min(1.f, s_Dt / 0.3f);
        if (s_Vx * s_Vx + s_Vy * s_Vy < 225.f) {
            m_Velocity.x += (s_Vx - m_Velocity.x) * s_Blend;
            m_Velocity.y += (s_Vy - m_Velocity.y) * s_Blend;
        }
    }
    m_LastPos = p_Xf.pos;
    m_LastPosAt = m_Now;

    if (!m_Entity) {
        if (m_Failed || !Spawn(p_Xf)) return;
    }

    auto* s_Spatial = m_Entity.QueryInterface<ZSpatialEntity>();
    if (!s_Spatial || !m_Actor->m_pAnimatedActor) return; // still loading, or being torn down

    // Never an enforcer (it would see through our disguise), and no fight or drag prompts on it.
    // The game may set these again, so every frame.
    m_Actor->m_bIsActiveEnforcer = false;
    m_Actor->m_bIsPotentialEnforcer = false;
    m_Actor->m_bIsDynamicEnforcer = false;
    m_Actor->m_bActiveSentry = false;
    m_Actor->m_bUnk38 = true;
    m_Actor->m_bUnk39 = true;
    // Its reasoning runs for its first 2 seconds only: never run, others took it for a dead body.
    CrashGuards::SetKnowledge(m_Actor->m_pKnowledge, m_Now - m_ShownAt < 2.0);

    if (m_Hidden) {
        s_Spatial->SetObjectToWorldMatrixFromEditor(ToMatrix(p_Xf));
        m_Entity.SetProperty("m_bVisible", true);
        m_Hidden = m_RigHidden = false;
        m_ShownAt = m_Now;
    }

    const auto s_At = s_Spatial->GetObjectToWorldMatrix().Trans;
    const coop::Vec3 s_Now { s_At.x, s_At.y, s_At.z };

    if (Posed()) m_Puppet.Pause();
    else if (m_Now - m_ShownAt > 1.5) {
        // No body movement arriving: the game's own AI walks it to where the partner is.
        if (!m_Puppet.Attached() && !m_PuppetFailed) {
            if (m_PuppetSince < 0.0) m_PuppetSince = m_Now;
            const auto s_Trace = [this](const std::string& s) { Trace(s); };
            const auto s_Load = m_Puppet.Request(s_Trace);
            if (s_Load == PartnerPuppet::Load::Ready) m_PuppetFailed = !m_Puppet.Attach(m_Entity, p_Xf, s_Trace);
            else if (s_Load == PartnerPuppet::Load::Failed || m_Now - m_PuppetSince > 15.0) m_PuppetFailed = true;
        }
        if (m_Puppet.Attached()) {
            // Characters face their own -Y; look 10 m ahead at head height.
            DirectX::XMFLOAT3 s_Fwd;
            DirectX::XMStoreFloat3(&s_Fwd, DirectX::XMVector3Rotate(DirectX::XMVectorSet(0.f, -1.f, 0.f, 0.f),
                DirectX::XMVectorSet(p_Xf.rot.x, p_Xf.rot.y, p_Xf.rot.z, p_Xf.rot.w)));
            const coop::Vec3 s_Look { p_Xf.pos.x + 10.f * s_Fwd.x, p_Xf.pos.y + 10.f * s_Fwd.y, p_Xf.pos.z + 1.6f };
            m_Puppet.Resume();
            m_Puppet.Steer(p_Xf, m_Velocity, s_Now, s_Look, m_Now);
            if (coop::Distance(p_Xf.pos, s_Now) > 8.f) s_Spatial->SetObjectToWorldMatrixFromEditor(ToMatrix(p_Xf));
            return;
        }
    }
    s_Spatial->SetObjectToWorldMatrixFromEditor(ToMatrix(p_Xf));
}

// --- Copying the partner's movements ---------------------------------------------

void PartnerBody::ResetRig(double p_CheckIn) {
    PoseHook::ClearTargetPose();
    m_Rig = 0;
    m_RigCheckAt = m_Now + p_CheckIn;
    PoseHook::SetTargetMap({});
    PoseHook::SetTargetMask({});
}

void PartnerBody::SetSkeleton(const std::vector<int16_t>& p_Parents) {
    const std::vector<int32_t> s_New(p_Parents.begin(), p_Parents.end());
    if (s_New == m_RemoteParents) return; // repeated every second in case one got lost
    m_RemoteParents = s_New;
    if (m_Actor) { ResetRig(0.05); m_Rematches = 0; }
}

void PartnerBody::CheckSkeleton() {
    if (!m_Actor || m_Rig != 0 || m_Now < m_RigCheckAt) return;

    // NPC skeletons lack one of 47's bones, so the two are matched bone for bone by their layout.
    const uint32_t s_Bones = PoseHook::TargetBoneCount();
    if (s_Bones > 1 && !m_RemoteParents.empty() && m_RemoteParents.size() == m_RemoteBones.size()) {
        const auto s_Theirs = RigScan::FindParents(AnimatorOf(m_Actor), s_Bones);
        if (!s_Theirs.empty()) {
            PoseHook::SetTargetMap(s_Theirs[0].parents == m_RemoteParents ? std::vector<int32_t> {} : MatchBones(m_RemoteParents, s_Theirs[0].parents));
            m_Rig = 1;
            m_RigReadyAt = m_Now;
            Trace("Skeletons matched (" + std::to_string(s_Bones) + " bones here, " + std::to_string(m_RemoteParents.size()) + " sent)");
        }
    }
}

void PartnerBody::ShowPose(const coop::Pose& p_Pose) {
    m_RemoteBones.resize(p_Pose.rotations.size());
    for (size_t i = 0; i < p_Pose.rotations.size(); ++i) {
        const auto& s_Q = p_Pose.rotations[i];
        m_RemoteBones[i] = { { s_Q.x, s_Q.y, s_Q.z, s_Q.w }, { 0.f, 0.f, 0.f, 0.f } };
    }
    if (m_RemoteBones.size() < 2) return;
    const auto Put = [](PoseHook::Bone& p_Bone, const coop::Vec3& p_Pos) { p_Bone.pos[0] = p_Pos.x; p_Bone.pos[1] = p_Pos.y; p_Bone.pos[2] = p_Pos.z; };
    Put(m_RemoteBones[0], p_Pose.rootPos);
    Put(m_RemoteBones[1], p_Pose.pelvisPos);

    CheckSkeleton();
    const bool s_Matched = m_Rig == 1 && m_RemoteParents.size() == m_RemoteBones.size();
    if (s_Matched) PoseHook::SetTargetPose(m_RemoteBones, false);
    else PoseHook::ClearTargetPose();

    // Hidden until matched, since a new body first shows arms-out. After 3 seconds it is shown anyway.
    if (m_Entity && !m_Hidden && m_Actor->m_pAnimatedActor) {
        bool s_Ready = s_Matched && m_Now - m_RigReadyAt > 0.1;
        if (s_Ready) m_RigHiddenSince = -1.0;
        else if (m_RigHiddenSince < 0.0) m_RigHiddenSince = m_Now;
        else if (m_Now - m_RigHiddenSince > 3.0) s_Ready = true;

        if (!s_Ready) {
            m_Entity.SetProperty("m_bVisible", false);
            m_RigHidden = true;
        }
        else if (m_RigHidden) {
            m_Entity.SetProperty("m_bVisible", true);
            m_RigHidden = false;
        }
    }
    // Never matched: walked by the AI instead of sliding about unposed.
    if (s_Matched || m_Now - m_RigCheckAt < 5.0) m_PoseTime = m_Now;
}

void PartnerBody::UpdatePoseHook() {
    void* s_Source = LocalAnimator();
    void* s_Target = m_Actor && !m_Hidden && m_Actor->m_pAnimatedActor ? AnimatorOf(m_Actor) : nullptr;

    if (s_Source && !PoseHook::Installed() && !m_HookFailed) {
        m_HookFailed = !PoseHook::Install(s_Source);
        Trace(m_HookFailed ? "Could not hook the animation system." : "Animation system hooked.");
    }
    PoseHook::SetSource(s_Source);
    if (!Posed()) {
        PoseHook::ClearTargetPose();
        if (m_RigHidden && m_Entity && !m_Hidden && s_Target) { m_Entity.SetProperty("m_bVisible", true); m_RigHidden = false; }
    }

    // The game rebuilt its body or skeleton (an outfit change does): match again.
    if (s_Target) {
        const void* s_Body = m_Actor->m_pAnimatedActor;
        const void* s_Skeleton = *reinterpret_cast<void* const*>(static_cast<const uint8_t*>(s_Target) + 0x50);
        const uint32_t s_Bones = PoseHook::TargetBoneCount();
        const bool s_Changed = m_Rig == 1 && m_Rematches < 4 &&
            ((m_RigSkeleton && s_Skeleton != m_RigSkeleton) || (m_RigBones && s_Bones != m_RigBones));
        m_Rematches += s_Changed ? 1 : 0;
        if ((m_RigBody && s_Body != m_RigBody) || (m_RigAnimator && s_Target != m_RigAnimator) || s_Changed) ResetRig(0.3);
        m_RigBody = s_Body;
        m_RigAnimator = s_Target;
        if (m_Rig != 1) { m_RigSkeleton = nullptr; m_RigBones = 0; }
        else if (!m_RigSkeleton) { m_RigSkeleton = s_Skeleton; m_RigBones = s_Bones; }
    }
    PoseHook::SetTarget(s_Target);
}

void PartnerBody::Frame(double p_Now, bool p_InLevel, bool p_Show, bool p_CopyMoves) {
    m_Now = p_Now;
    if (!p_InLevel) return;

    coop::Transform s_Xf;
    if (p_Show && m_Moves.Sample(m_Now, s_Xf)) {
        coop::Pose s_Pose;
        if (p_CopyMoves && !m_HookFailed && m_Poses.Sample(m_Now, s_Pose)) ShowPose(s_Pose);
        Place(s_Xf);
    }
    else Hide();
    UpdatePoseHook();
}

// --- What the partner does to NPCs --------------------------------------------------

bool PartnerBody::KnockOut(ZActor* p_Actor) {
    // A hit that knocks out, as from a thrown object, so the game has it unconscious and not dead.
    ReflectedValue s_Hit("SHitInfo");
    if (!s_Hit.Valid()) return false;
    ZEntityRef s_Victim;
    p_Actor->GetID(s_Victim);

    if (!s_Hit.Set("m_rHitEntity", s_Victim) || !s_Hit.Set("m_rWeaponOwner", m_Entity) ||
        !s_Hit.Set("m_nDeathType", static_cast<uint32_t>(EDeathType::eDT_PACIFY)) ||
        !s_Hit.Set("m_nDeathContext", static_cast<uint32_t>(EDeathContext::eDC_NOT_HERO)))
        return false;
    Hooks::ZActor_YouGotHit->Call(static_cast<IBaseCharacter*>(p_Actor), *static_cast<const SHitInfo*>(s_Hit.Data()));
    return true;
}

std::vector<cofl::Alert> PartnerBody::CollectAlerts(const ActorsById& p_Actors) const {
    std::vector<cofl::Alert> s_Out;
    for (const auto& [s_Id, s_Npc] : p_Actors) {
        if (Down(s_Npc) || s_Out.size() >= cofl::kMaxAlerts) continue;
        const int32_t s_Level = CrashGuards::TensionOf(s_Npc->m_pKnowledge);
        // Only what our own game came to: a level raised for the partner, told back, never ended.
        if (s_Level <= static_cast<int32_t>(EGameTension::EGT_Ambient) || s_Level <= CrashGuards::AlertFloor(s_Npc->m_pKnowledge)) continue;
        if (const auto s_It = m_Raised.find(s_Id); s_It != m_Raised.end() && s_Level <= s_It->second) continue;
        s_Out.push_back({ s_Id, static_cast<uint8_t>(std::min<int32_t>(s_Level, 255)) });
    }
    return s_Out;
}

void PartnerBody::ApplyAlerts(const ActorsById& p_Actors, const std::vector<cofl::Alert>& p_Alerts) {
    // At most alerted and searching, never hunting or shooting us for what the partner did.
    constexpr int32_t c_Cap = static_cast<int32_t>(EGameTension::EGT_AlertedHigh);
    std::vector<std::pair<const void*, int32_t>> s_Floors;
    std::unordered_set<uint64_t> s_Still;

    for (const auto& s_Alert : p_Alerts) {
        const auto s_Found = p_Actors.find(s_Alert.entityId);
        if (s_Found == p_Actors.end() || !s_Found->second->m_pKnowledge || Down(s_Found->second)) continue;
        ZKnowledge* s_Knowledge = s_Found->second->m_pKnowledge;
        const int32_t s_Now = CrashGuards::TensionOf(s_Knowledge);
        if (s_Now < 0) return; // not readable in this game version
        const int32_t s_Floor = std::min<int32_t>(s_Alert.level, c_Cap);
        s_Still.insert(s_Alert.entityId);
        s_Floors.emplace_back(s_Knowledge, s_Floor);

        if (s_Now < s_Floor) {
            Hooks::ZKnowledge_SetGameTension->Call(s_Knowledge, static_cast<EGameTension>(s_Floor));
            m_Raised[s_Alert.entityId] = s_Floor;
        }
        else if (const auto s_It = m_Raised.find(s_Alert.entityId); s_It != m_Raised.end()) s_It->second = std::max(s_It->second, s_Floor);
    }
    CrashGuards::SetAlertFloors(s_Floors, 1000);

    // Over in the partner's game: ours calm down again, unless they have gone further by themselves.
    for (auto s_It = m_Raised.begin(); s_It != m_Raised.end();) {
        if (s_Still.contains(s_It->first)) { ++s_It; continue; }
        const auto s_Found = p_Actors.find(s_It->first);
        if (s_Found != p_Actors.end() && s_Found->second->m_pKnowledge && !Down(s_Found->second) &&
            CrashGuards::TensionOf(s_Found->second->m_pKnowledge) <= s_It->second)
            Hooks::ZKnowledge_SetGameTension->Call(s_Found->second->m_pKnowledge, EGameTension::EGT_Ambient);
        s_It = m_Raised.erase(s_It);
    }
}

int32_t PartnerBody::AdjustAlert(const void* p_Knowledge, int32_t p_Wanted) {
    if (p_Wanted <= static_cast<int32_t>(EGameTension::EGT_Undefined)) return p_Wanted;
    if (CrashGuards::IsStandInKnowledge(p_Knowledge)) return static_cast<int32_t>(EGameTension::EGT_Ambient);
    return std::max(p_Wanted, CrashGuards::AlertFloor(p_Knowledge));
}
