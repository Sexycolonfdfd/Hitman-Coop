// The player's own Freelancer money (Merces), changed the way the game changes it itself.
#pragma once
#include <string>

namespace Money {
constexpr int c_Most = 9999999;

// What the player has now, or -1 while the game doesn't have it loaded (or this version isn't known).
int Get();

// Sets it in the running game, which shows it and saves it on the server by itself. False if it can't.
bool Set(int p_Amount);

// What was found, for the log.
std::string Describe();
}
