// The generator (HITMAN 3.300.1, ZEvergreenCampaignManager, read in its code) takes each number from an
// IValueIntGet it holds a pointer to, through that object's sixth function.
#include "Campaign.h"

#include <Glacier/ZEvergreenCampaignManager.h>

namespace {
// Where the manager keeps the interface half of m_rPlayerRank, m_rMinSafes, m_rMaxSafes, m_rMinStashes, ...
constexpr std::array<ptrdiff_t, 7> c_Numbers = { 0x1A0, 0x130, 0x140, 0x150, 0x160, 0x170, 0x180 };

void** Slot(ZEvergreenCampaignManager* p_Manager, size_t i) {
    return reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(p_Manager) + c_Numbers[i]);
}

bool ReadNumbers(ZEvergreenCampaignManager* p_Manager, int32_t* p_Out) {
    __try {
        for (size_t i = 0; i < c_Numbers.size(); ++i) {
            void* s_Value = *Slot(p_Manager, i);
            if (!s_Value) return false;
            p_Out[i] = reinterpret_cast<int32_t (*)(void*)>((*reinterpret_cast<void***>(s_Value))[5])(s_Value);
        }
        return true;
    }
    __except (1) { return false; }
}

int32_t Value(void* p_This) { return *reinterpret_cast<int32_t*>(static_cast<uint8_t*>(p_This) + sizeof(void*)); }
void* const c_Table[] = {
    reinterpret_cast<void*>(&Value), reinterpret_cast<void*>(&Value), reinterpret_cast<void*>(&Value), reinterpret_cast<void*>(&Value),
    reinterpret_cast<void*>(&Value), reinterpret_cast<void*>(&Value), reinterpret_cast<void*>(&Value), reinterpret_cast<void*>(&Value),
};
}

std::optional<Campaign::Roll> Campaign::Read(ZEvergreenCampaignManager* p_Manager) {
    Roll s_Roll;
    if (!p_Manager || !p_Manager->m_rSeed || !ReadNumbers(p_Manager, s_Roll.numbers.data())) return std::nullopt;
    s_Roll.seed = p_Manager->m_rSeed.m_entityRef.GetProperty<int>("m_nValue").Get();
    return Parse(ToText(s_Roll)); // only what the other side takes too
}

bool Campaign::Running(ZEvergreenCampaignManager* p_Manager) { return p_Manager && p_Manager->m_ActiveCampaign; }

Campaign::Borrowed::Borrowed(ZEvergreenCampaignManager* p_Manager, const Roll& p_Roll) : m_Manager(p_Manager) {
    for (size_t i = 0; i < m_Own.size(); ++i) {
        m_Numbers[i] = { c_Table, p_Roll.numbers[i] };
        m_Own[i] = *Slot(p_Manager, i);
        *Slot(p_Manager, i) = &m_Numbers[i];
    }
}

Campaign::Borrowed::~Borrowed() {
    for (size_t i = 0; i < m_Own.size(); ++i) *Slot(m_Manager, i) = m_Own[i];
}
