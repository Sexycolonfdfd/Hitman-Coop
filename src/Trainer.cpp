#include "Trainer.h"

#include <cmath>

#include <Functions.h>
#include <Globals.h>
#include <IModSDK.h>
#include <Glacier/ZActor.h>
#include <Glacier/ZHitman5.h>
#include <Glacier/ZItem.h>
#include <Glacier/ZSpatialEntity.h>

#include "CrashGuards.h"

void Trainer::Apply() {
    const auto s_Player = SDK()->GetLocalPlayer();
    if (!s_Player) return;
    ZHitman5* s_Hitman = s_Player.m_pInterfaceRef;

    if (ghostPeople) {
        s_Hitman->m_bIsHiding = true; // the game's own "can't be seen", as in a closet
        m_Hidden = true;
    }
    else if (m_Hidden) {
        s_Hitman->m_bIsHiding = false;
        m_Hidden = false;
    }

    if (ZHM5Health* s_Health = s_Hitman->m_pHealth) {
        if (health) {
            if (!s_Health->m_bInvincible.Get()) s_Health->m_bInvincible.Set(true);
            m_Invincible = true;
        }
        else if (m_Invincible) {
            s_Health->m_bInvincible.Set(false);
            m_Invincible = false;
        }
    }
}

std::vector<Trainer::Target> Trainer::FindTargets() {
    std::vector<Target> s_Out;
    const auto s_Player = SDK()->GetLocalPlayer();
    const auto* s_Me = s_Player ? s_Player.m_entityRef.QueryInterface<ZSpatialEntity>() : nullptr;
    if (!s_Me || !Globals::ActorManager) return s_Out;
    const auto s_From = s_Me->GetObjectToWorldMatrix().Trans;

    for (const auto& s_Entry : Globals::ActorManager->m_activatedActors) {
        ZActor* s_Actor = s_Entry.m_pInterfaceRef;
        if (!s_Actor || !s_Actor->m_bContractTarget || !s_Actor->m_bEnabled) continue;

        const bool s_Lying = s_Actor->IsPacified();
        if (s_Actor->IsDead() && !s_Lying) continue;

        ZEntityRef s_Ref;
        s_Actor->GetID(s_Ref);
        const auto* s_Spatial = s_Ref ? s_Ref.QueryInterface<ZSpatialEntity>() : nullptr;
        if (!s_Spatial) continue;

        const auto s_At = s_Spatial->GetObjectToWorldMatrix().Trans;
        const float dx = s_At.x - s_From.x, dy = s_At.y - s_From.y, dz = s_At.z - s_From.z;
        s_Out.push_back({ s_Actor, std::string(s_Actor->m_sActorName.c_str(), s_Actor->m_sActorName.size()), s_At.x, s_At.y, s_At.z,
            std::sqrt(dx * dx + dy * dy + dz * dz), s_Lying });
    }
    return s_Out;
}

void Trainer::Kill(ZActor* p_Actor) {
    CrashGuards::SetPuppet(p_Actor, false); // its own AI back: the game's death handling runs as for anyone
    TEntityRef<IItem> s_Item;
    TEntityRef<ZSetpieceEntity> s_Setpiece;
    Functions::ZActor_KillActor->Call(p_Actor, s_Item, s_Setpiece, EDamageEvent::eDE_UNDEFINED, EDeathBehavior::eDB_IMPACT_ANIM);
}

bool Trainer::IsOurs(const ZHM5ItemWeapon* p_Weapon) {
    const auto s_Player = SDK()->GetLocalPlayer();
    return p_Weapon && s_Player && p_Weapon->m_pOwner == s_Player.m_entityRef;
}

void Trainer::NextHitKills(ZActor* p_Actor) {
    p_Actor->m_fCurrentHitPoints = 0.f;
}
