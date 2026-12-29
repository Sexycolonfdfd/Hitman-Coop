// Records what the plugin asks of the partner's character. The real one needs HITMAN.
#pragma once
#include <functional>
#include <unordered_map>
#include "coop/Interpolation.h"
#include "../../src/CoopCore.h"
struct PartnerBody {
    std::function<void(const std::string&)> say, trace;
    static inline int knockOuts = 0; int poses = 0, alerts = 0, cleared = 0; bool shown = false; cofl::Outfit wearing; std::vector<int16_t> skeleton; coop::SnapshotBuffer moves { 0.1 }; coop::Transform at;
    void Install() {} void Uninstall() {} void SceneCleared() { ++cleared; shown = false; } void ForgetPartner() { moves.Clear(); }
    static coop::Quat Rotation(const SMatrix&) { return {}; }
    bool LocalOutfit(cofl::Outfit& o) const { o = { "12345678-1234-1234-1234-123456789abc", 1, 2 }; return true; }
    bool LocalPose(coop::Pose& p) { p = {}; p.rotations.resize(231); return true; }
    bool LocalSkeleton(std::vector<int16_t>& p) { p = { -1, 0, 1 }; return true; }
    void PushTransform(double n, uint32_t t, const coop::Transform& x) { moves.Push(n, t, x); }
    void PushPose(double, uint32_t, const coop::Pose&) { ++poses; }
    void SetSkeleton(const std::vector<int16_t>& s) { skeleton = s; } void SetOutfit(const cofl::Outfit& o) { wearing = o; } void SetName(const std::string&) {}
    void Frame(double n, bool in, bool show, bool) { shown = in && show && moves.Sample(n, at); }
    bool Shown() const { return shown; } bool IsBody(const void*) const { return false; }
    bool KnockOut(ZActor* a) { ++knockOuts; a->dead = true; return true; }
    using ActorsById = std::unordered_map<uint64_t, ZActor*>;
    std::vector<cofl::Alert> CollectAlerts(const ActorsById&) const { return { { 1, 5 } }; }
    void ApplyAlerts(const ActorsById&, const std::vector<cofl::Alert>& a) { alerts += (int)a.size(); }
    static int32_t AdjustAlert(const void*, int32_t w) { return w; }
};
