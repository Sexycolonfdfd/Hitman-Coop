// Our own trainer: cheats for this player only, off until ticked and never on the official servers.
// How the game's own switches are used here was learned from the ZHMModSDK's Player mod.
#pragma once
#include <atomic>
#include <string>
#include <vector>

class ZActor;
class ZHM5ItemWeapon;

class Trainer {
public:
    // Ticked on the render thread, used on the game's.
    std::atomic<bool> ghostPeople { false }, ghostCameras { false }, ammo { false }, health { false };
    std::atomic<bool> aim { false }, oneHit { false }, showTargets { false };

    struct Target { ZActor* actor = nullptr; std::string name; float x = 0, y = 0, z = 0, distance = 0; bool out = false; };

    // Every frame in a level. Keeps 47's switches as ticked, and puts them back once when unticked.
    void Apply();
    // The level went, or the lock closed: nothing to put back in the level that is gone.
    void Forget() { m_Hidden = m_Invincible = false; }
    // The living targets of the level.
    static std::vector<Target> FindTargets();
    static void Kill(ZActor* p_Actor);
    static bool IsOurs(const ZHM5ItemWeapon* p_Weapon);
    static void NextHitKills(ZActor* p_Actor);

private:
    bool m_Hidden = false, m_Invincible = false; // what we switched on ourselves
};
