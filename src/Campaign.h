// What a new Freelancer campaign board is made of, so both players get the same one.
#pragma once
#include <array>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>

class ZEvergreenCampaignManager;

namespace Campaign {
// The dice (seed) and the other numbers the game rolls the board with: the player's rank, then the fewest
// and most safes, stashes and suppliers. With another rank the same seed gives another board.
struct Roll {
    int32_t seed = 0;
    std::array<int32_t, 7> numbers {};
    bool operator==(const Roll&) const = default;
};

inline std::string ToText(const Roll& r) {
    std::string s = std::to_string(r.seed);
    for (const int32_t n : r.numbers) s += " " + std::to_string(n);
    return s;
}

inline std::optional<Roll> Parse(const std::string& p_Text) {
    Roll r;
    int s_End = 0;
    if (p_Text.size() > 100 ||
        std::sscanf(p_Text.c_str(), "%d %d %d %d %d %d %d %d%n", &r.seed, &r.numbers[0], &r.numbers[1], &r.numbers[2], &r.numbers[3],
            &r.numbers[4], &r.numbers[5], &r.numbers[6], &s_End) != 8 || static_cast<size_t>(s_End) != p_Text.size())
        return std::nullopt;
    if (r.numbers[0] < 0 || r.numbers[0] > 1000) return std::nullopt;
    for (size_t i = 1; i < 7; i += 2) // fewest and most
        if (r.numbers[i] < 0 || r.numbers[i + 1] < r.numbers[i] || r.numbers[i + 1] > 100000) return std::nullopt;
    return r;
}

// What this game would roll with now. Nothing if it isn't as expected.
std::optional<Roll> Read(ZEvergreenCampaignManager* p_Manager);
// A campaign is picked and being played: its board must be left alone.
bool Running(ZEvergreenCampaignManager* p_Manager);

// While it lives, the game's generator reads the given numbers (not the seed) instead of the player's own,
// which are never changed: their rank stays theirs.
class Borrowed {
public:
    Borrowed(ZEvergreenCampaignManager* p_Manager, const Roll& p_Roll);
    ~Borrowed();
    Borrowed(const Borrowed&) = delete;
private:
    struct Number { void* const* table; int32_t value; };
    ZEvergreenCampaignManager* m_Manager;
    std::array<Number, 7> m_Numbers {};
    std::array<void*, 7> m_Own {};
};
}
