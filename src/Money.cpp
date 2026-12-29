// How the game (3.300.1) keeps a Freelancer value, read in its own code: every value of the campaign is an
// entity (ZContractProgressionDataValue_int32 and others) on one list, with the value's name in it. Setting
// one goes through the entity's own function, which also sends "CpdSet" to the server: that is the save.
// Everything is checked first; if anything looks different, nothing is touched.
#include "Money.h"

#include <cstdint>
#include <cstring>

#include <Glacier/ZEntity.h>
#include <Glacier/ZObject.h>

#include "CrashGuards.h"

namespace {
// The function that takes such an entity off the list: it names the list's three fields.
constexpr const char* c_ListUser =
    "48 83 EC 28 65 48 8B 04 25 58 00 00 00 41 B8 21 00 00 00 48 8B 10 48 8B 01 41 C6 04 10 01 48 8D 54 24 38 FF 50 28 "
    "48 8B 15 ? ? ? ? 4C 8D 15 ? ? ? ? 4C 8B 0D ? ? ? ? 4C 8B 00 48 8B C2 48 C1 E8 3E A8 01 74 1A 0F B6 C2 49 8D 8A 78 0C 00 00";
constexpr const char* c_Setter = "40 57 48 83 EC 40 41 0F B6 F8 39 51 08 75 0A 80 79 14 00 0F 84 8D 00 00 00 80 79 F0 00";

struct Entry { void* entity; uint8_t* data; }; // data: the entity's IContractProgressionDataEntity, 0x18 into it
constexpr ptrdiff_t c_Name = 0x20 - 0x18, c_Save = 0x30 - 0x18, c_Setting = 0x40 - 0x18, c_Value = 0x48 - 0x18;
constexpr size_t c_Max = 4096;

uint8_t* g_List = nullptr; // begin, end, capacity (or the entries themselves, when there are few)
uintptr_t g_Setter = 0;
size_t g_Entries = 0, g_Named = 0; // what the last look saw, for the log

bool Ready() {
    static bool s_Looked = false;
    if (!s_Looked) {
        s_Looked = true;
        const auto s_User = CrashGuards::FindAll(c_ListUser), s_Setter = CrashGuards::FindAll(c_Setter);
        if (s_User.size() == 1 && s_Setter.size() == 1) {
            const auto Field = [&](uintptr_t p_At) { int32_t s_Off; std::memcpy(&s_Off, reinterpret_cast<void*>(p_At + 3), 4); return p_At + 7 + s_Off; };
            const uintptr_t s_Capacity = Field(s_User[0] + 0x26), s_End = Field(s_User[0] + 0x34);
            if (s_Capacity == s_End + 8) {
                g_List = reinterpret_cast<uint8_t*>(s_End - 8);
                g_Setter = s_Setter[0];
            }
        }
    }
    return g_List && g_Setter;
}

// The entries that are whole numbers called MyMoney. (No C++ objects in here, for __try.)
size_t Find(uint8_t** p_Out, size_t p_Room, void** p_Entity = nullptr) {
    size_t s_Found = 0;
    g_Entries = g_Named = 0;
    __try {
        const uint64_t s_Capacity = *reinterpret_cast<uint64_t*>(g_List + 0x10);
        const bool s_Few = (s_Capacity >> 62) & 1;
        const auto* s_Begin = s_Few ? reinterpret_cast<Entry*>(g_List) : *reinterpret_cast<Entry**>(g_List);
        const auto* s_End = s_Few ? s_Begin + (s_Capacity & 0xFF) : *reinterpret_cast<Entry**>(g_List + 8);
        if (!s_Begin || s_End < s_Begin || static_cast<size_t>(s_End - s_Begin) > c_Max) return 0;
        g_Entries = static_cast<size_t>(s_End - s_Begin);

        for (const auto* s_It = s_Begin; s_It != s_End && s_Found < p_Room; ++s_It) {
            uint8_t* s_Data = s_It->data;
            if (!s_Data) continue;
            const uint32_t s_Length = *reinterpret_cast<uint32_t*>(s_Data + c_Name) & 0x3FFFFFFF;
            const char* s_Chars = *reinterpret_cast<const char**>(s_Data + c_Name + 8);
            if (s_Length != 7 || !s_Chars || std::memcmp(s_Chars, "MyMoney", 7) != 0) continue;
            ++g_Named;
            // Only the whole-number kind has this very function there.
            const auto* s_Table = *reinterpret_cast<uintptr_t**>(s_Data + c_Setting);
            if (s_Table && s_Table[5] == g_Setter) {
                if (p_Entity) p_Entity[s_Found] = s_It->entity;
                p_Out[s_Found++] = s_Data;
            }
        }
    }
    __except (1) { return 0; }
    return s_Found;
}

bool Call(uint8_t* p_Data, int p_Amount) {
    __try {
        reinterpret_cast<void (*)(void*, int32_t, bool)>(g_Setter)(p_Data + c_Setting, p_Amount, true);
        return *reinterpret_cast<int32_t*>(p_Data + c_Value) == p_Amount;
    }
    __except (1) { return false; }
}
}

int Money::Get() {
    uint8_t* s_Found[16];
    return Ready() && Find(s_Found, 16) ? *reinterpret_cast<int32_t*>(s_Found[0] + c_Value) : -1;
}

bool Money::Set(int p_Amount) {
    uint8_t* s_Found[16];
    void* s_Entity[16];
    if (p_Amount < 0 || p_Amount > c_Most || !Ready()) return false;
    const size_t s_Count = Find(s_Found, 16, s_Entity);
    bool s_Done = s_Count > 0;
    for (size_t i = 0; i < s_Count; ++i) {
        // A value is either sent to the server as it changes, or later with the others. The first one is
        // sent now whichever kind it is, so the amount is safe even if the game closes right after.
        const uint8_t s_Kind = s_Found[i][c_Save];
        if (i == 0) s_Found[i][c_Save] = 1;
        if (!Call(s_Found[i], p_Amount)) s_Done = false;
        s_Found[i][c_Save] = s_Kind;
    }
    // The amount the player sees and spends is a copy, handed out on this pin when the level loads. Without
    // this the old copy stayed in use (12000 was set, and giving up a campaign halved the old amount).
    for (size_t i = 0; s_Done && i < s_Count; ++i) {
        ZEntityRef s_Ref;
        s_Ref.m_pObj = static_cast<decltype(s_Ref.m_pObj)>(s_Entity[i]);
        s_Ref.SignalOutputPin("OnValue", ZObjectRef::From(static_cast<int32_t>(p_Amount)));
    }
    return s_Done;
}

std::string Money::Describe() {
    if (!Ready()) return "the game's list of values wasn't found";
    uint8_t* s_Found[16];
    const size_t s_Count = Find(s_Found, 16);
    std::string s_Text = std::to_string(g_Entries) + " values, " + std::to_string(g_Named) + " called MyMoney, " + std::to_string(s_Count) + " usable";
    for (size_t i = 0; i < s_Count; ++i)
        s_Text += " | " + std::to_string(*reinterpret_cast<int32_t*>(s_Found[i] + c_Value)) + (s_Found[i][c_Save] ? " (saved at once)" : " (saved later)");
    return s_Text;
}
