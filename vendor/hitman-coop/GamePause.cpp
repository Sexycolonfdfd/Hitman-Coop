// HITMAN Co-op by Jordan Rodrigues. Official: https://github.com/JordanRodrigues021/hitman-coop
// Copyright (C) 2026 Jordan Rodrigues. GPL-3.0 with additional terms, see LICENSE: keep this notice and
// the author credit, and don't publish a changed copy as your own work or under the HITMAN Co-op name.
//
// Changed for CoopFreelancer (2026-12-29), not by Jordan Rodrigues: the places marked "Changed for
// CoopFreelancer". See README.md in this folder.

#include "GamePause.h"

#include "CrashGuards.h"

#include <Windows.h>

#include <cstdint>
#include <cstring>
#include <string_view>

#include "Globals.h"
#include "Hooks.h"

#include <Glacier/ZGameLoopManager.h>
#include <Glacier/ZString.h>

namespace {
    // A menu asking for a pause (3.280.0: inlined at four places, all alike):
    //   lea rdx,[rsp+20h]; lea rcx,[requests]; call Find; cmp eax,-1; jne
    //   lea rdx,[rsp+20h]; lea rcx,[requests]; call PushBack; mov byte ptr [changed],1
    constexpr const char* c_Request =
        "48 8D 54 24 20 48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 83 F8 FF 75 ?? 48 8D 54 24 20 48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? C6 05 ?? ?? ?? ?? 01";

    using FindFn = int32_t (*)(void* p_Requests, const ZString* p_Name);
    using PushFn = void (*)(void* p_Requests, const ZString* p_Name);

    bool g_Looked = false;
    void* g_Requests = nullptr;
    uint8_t* g_Changed = nullptr;
    FindFn g_Find = nullptr;
    PushFn g_Push = nullptr;
    bool g_Holding = false;
    bool g_Waiting = false;

    // Static strings: the game only frees ones it allocated.
    constexpr char c_Ours[] = "HitmanCoopPartner";
    constexpr char c_Wait[] = "HitmanCoopWait";

    uintptr_t Rel(uintptr_t p_Rel32At) {
        int32_t s_Rel;
        std::memcpy(&s_Rel, reinterpret_cast<const void*>(p_Rel32At), 4);
        return p_Rel32At + 4 + s_Rel;
    }

    void Look() {
        if (g_Looked)
            return;

        g_Looked = true;
        const auto s_Sites = CrashGuards::FindAll(c_Request);

        if (s_Sites.empty())
            return;

        // Every site must agree on the list, the functions and the flag.
        for (const uintptr_t s_At : s_Sites) {
            void* s_Requests = reinterpret_cast<void*>(Rel(s_At + 8));
            auto s_Find = reinterpret_cast<FindFn>(Rel(s_At + 13));
            auto s_Push = reinterpret_cast<PushFn>(Rel(s_At + 35));
            auto* s_Changed = reinterpret_cast<uint8_t*>(Rel(s_At + 41) + 1); // the imm8 follows the disp32

            if (s_At != s_Sites[0] && (s_Requests != g_Requests || s_Find != g_Find || s_Push != g_Push || s_Changed != g_Changed)) {
                g_Requests = nullptr;
                return;
            }

            g_Requests = s_Requests;
            g_Find = s_Find;
            g_Push = s_Push;
            g_Changed = s_Changed;
        }

        // The list belongs to the game loop manager the SDK knows (it releases from it).
        const auto s_Manager = reinterpret_cast<uintptr_t>(Globals::GameLoopManager);

        if (!s_Manager || reinterpret_cast<uintptr_t>(g_Requests) - s_Manager > 0x400)
            g_Requests = nullptr;
    }

    ZString Name(const char* p_Text, size_t p_Length) { return ZString(std::string_view(p_Text, p_Length)); }
}

namespace {
    // Registered under the hash of its name: lea rax,[RestartLevel]; mov dword ptr [..],CRC32("RestartLevel")
    constexpr const char* c_RestartRegistration = "48 8D 05 ?? ?? ?? ?? C7 05 ?? ?? ?? ?? 3E AE 2B 50";
    using RestartFn = void (*)();
    RestartFn g_Restart = nullptr;
    bool g_RestartLooked = false;

    void LookRestart() {
        if (g_RestartLooked)
            return;

        g_RestartLooked = true;
        const auto s_Sites = CrashGuards::FindAll(c_RestartRegistration);

        if (s_Sites.size() == 1)
            g_Restart = reinterpret_cast<RestartFn>(Rel(s_Sites[0] + 3));
    }
}

bool GamePause::CanRestart() {
    LookRestart();
    return g_Restart != nullptr;
}

bool GamePause::Restart() {
    if (!CanRestart())
        return false;

    g_Restart();
    return true;
}

namespace {
    // Changed for CoopFreelancer: the game's clock, for a stop that isn't in the list.
    bool g_ClockRan = false;       // in this level (it stands still while one starts)
    double g_StoppedSince = -1.0;
    bool g_ClockStopped = false;

    // The list as the game's own search reads it: begin and end, or (bit 62 of the third word) the
    // names in place and their count in its low byte. A name is a length and its characters.
    struct RawName { uint32_t length; uint32_t pad; const char* text; };

    void ForEachRequest(void (*p_Do)(std::string_view, void*), void* p_Context) {
        const auto* s_Words = static_cast<const uint64_t*>(g_Requests);
        const bool s_InPlace = (s_Words[2] >> 62) & 1;
        const auto* s_At = s_InPlace ? static_cast<const RawName*>(g_Requests) : reinterpret_cast<const RawName*>(s_Words[0]);
        const size_t s_Count = s_InPlace ? static_cast<uint8_t>(s_Words[2]) : (s_Words[1] - s_Words[0]) / sizeof(RawName);

        if (!s_At || s_Count > 64)
            return;

        for (size_t i = 0; i < s_Count; ++i)
            if (s_At[i].text)
                p_Do(std::string_view(s_At[i].text, s_At[i].length & 0x3FFFFFFF), p_Context);
    }

    bool Ours(std::string_view p_Name) { return p_Name == c_Ours || p_Name == c_Wait; }

    // The results after our player has left the mission: the partner's goes on meanwhile.
    bool MissionOver(std::string_view p_Name) { return p_Name.starts_with("Evergreen_EndPage"); }
}

void GamePause::NoteGameTime(int64_t p_Ticks, double p_Now) {
    if (p_Ticks > 0) {
        g_ClockRan = true;
        g_StoppedSince = -1.0;
        g_ClockStopped = false;
        return;
    }

    // Standing still for our own hold (and a moment after it): not our player's doing.
    if (!g_ClockRan || Holding()) {
        g_StoppedSince = -1.0;
        g_ClockStopped = false;
        return;
    }

    if (g_StoppedSince < 0.0)
        g_StoppedSince = p_Now;

    g_ClockStopped = p_Now - g_StoppedSince > 0.15;
}

std::string GamePause::StoppedBy() {
    std::string s_Out;

    if (Available())
        ForEachRequest([](std::string_view p_Name, void* p_Out) {
            if (!Ours(p_Name)) {
                auto& s_List = *static_cast<std::string*>(p_Out);
                s_List += (s_List.empty() ? "" : ", ") + std::string(p_Name.empty() ? "(no name)" : p_Name);
            }
        }, &s_Out);

    return s_Out.empty() && g_ClockStopped ? "time" : s_Out;
}

void GamePause::Forget() {
    g_Holding = g_Waiting = false;
    g_ClockRan = g_ClockStopped = false;
    g_StoppedSince = -1.0;
}

bool GamePause::Holding() { return g_Holding || g_Waiting; }

bool GamePause::Available() {
    Look();
    return g_Requests != nullptr;
}

bool GamePause::MenuOpen() {
    if (!Available())
        return g_ClockStopped;

    int s_Any = 0; // 1: stopped, 2: by the results
    ForEachRequest([](std::string_view p_Name, void* p_Any) { *static_cast<int*>(p_Any) |= MissionOver(p_Name) ? 2 : Ours(p_Name) ? 0 : 1; }, &s_Any);
    return s_Any == 1 || (s_Any == 0 && g_ClockStopped);
}

namespace {
    // A pause request of ours, by its name, pushed once and released once.
    void SetHold(const char* p_Name, size_t p_Length, bool p_Paused, bool& p_Holding) {
        if (!GamePause::Available() || p_Paused == p_Holding)
            return;

        const ZString s_Name = Name(p_Name, p_Length);

        if (p_Paused) {
            if (g_Find(g_Requests, &s_Name) < 0) {
                g_Push(g_Requests, &s_Name);
                *g_Changed = 1;
            }
        }
        else
            Hooks::ZGameLoopManager_ReleasePause->Call(Globals::GameLoopManager, s_Name);

        p_Holding = p_Paused;
    }
}

void GamePause::SetPartnerPause(bool p_Paused) { SetHold(c_Ours, sizeof(c_Ours) - 1, p_Paused, g_Holding); }

void GamePause::SetWaitPause(bool p_Paused) { SetHold(c_Wait, sizeof(c_Wait) - 1, p_Paused, g_Waiting); }
