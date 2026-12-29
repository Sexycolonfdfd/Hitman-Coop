// CoopFreelancer core: the safety lock and small helpers. No game or OS code,
// so all of it can be tested outside HITMAN.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

namespace cofl {

constexpr const char* kVersion = "1.0";

inline uint64_t Hash64(std::string_view s) {
    uint64_t h = 14695981039346656037ull;
    for (unsigned char c : s) { h ^= c; h *= 1099511628211ull; }
    return h;
}

// ---------------------------------------------------------------------------
// Safety lock: true only when the game's online host is this PC. Anything
// unknown, empty or public counts as "not private", so the lock fails closed.
// ---------------------------------------------------------------------------
inline bool IsLocalServer(std::string_view url) {
    std::string s;
    for (char c : url) s += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (const auto p = s.find("://"); p != std::string::npos) s = s.substr(p + 3);
    s = s.substr(0, s.find_first_of("/?#"));
    if (s.find('@') != std::string::npos) return false;
    if (s.rfind("[::1]", 0) == 0) return s.size() == 5 || s[5] == ':';
    s = s.substr(0, s.find(':'));
    if (s == "localhost") return true;

    int parts = 0;
    size_t i = 0;
    int first = -1;
    while (i <= s.size()) {
        const size_t dot = std::min(s.find('.', i), s.size());
        const std::string part = s.substr(i, dot - i);
        if (part.empty() || part.size() > 3) return false;
        int v = 0;
        for (char c : part) {
            if (c < '0' || c > '9') return false;
            v = v * 10 + (c - '0');
        }
        if (v > 255) return false;
        if (parts == 0) first = v;
        ++parts;
        i = dot + 1;
    }
    return parts == 4 && first == 127;
}

// The Freelancer safehouse: each player keeps their own, so nothing is shared there.
inline bool IsSafehouse(std::string_view scene) {
    std::string s;
    for (char c : scene) s += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s.find("/snug/") != std::string::npos;
}

// The campaign seed as sent to the partner, checked on arrival.
inline std::optional<int> ParseSeed(const std::string& text) {
    if (text.empty() || text.size() > 11) return std::nullopt;
    char* end = nullptr;
    errno = 0;
    const long long v = std::strtoll(text.c_str(), &end, 10);
    if (*end != '\0' || errno == ERANGE || v < std::numeric_limits<int>::min() || v > std::numeric_limits<int>::max()) return std::nullopt;
    return static_cast<int>(v);
}

// Reads one string field out of a game event's JSON text.
inline std::string JsonString(const std::string& json, const std::string& key) {
    const std::string k = "\"" + key + "\":";
    size_t p = json.find(k);
    if (p == std::string::npos) return {};
    p += k.size();
    while (p < json.size() && json[p] == ' ') ++p;
    if (p >= json.size() || json[p] != '"') return {};
    std::string out;
    for (++p; p < json.size() && json[p] != '"'; ++p) {
        if (json[p] == '\\' && p + 1 < json.size()) ++p;
        out += json[p];
    }
    return p < json.size() ? out : std::string {};
}

} // namespace cofl
