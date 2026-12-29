// HITMAN Co-op by Jordan Rodrigues. Official: https://github.com/JordanRodrigues021/hitman-coop
// Copyright (C) 2026 Jordan Rodrigues. GPL-3.0 with additional terms, see LICENSE: keep this notice and
// the author credit, and don't publish a changed copy as your own work or under the HITMAN Co-op name.
//
// Changed for CoopFreelancer (2026-12-29), not by Jordan Rodrigues: the places marked "Changed for
// CoopFreelancer". See README.md in this folder.

#pragma once

#include <cstdint>
#include <string>

// The game's pause, the way its menus do it: a list of named pause requests in the game loop
// manager (the pause menu's is "UI_Menus"); the game runs while the list is empty. Found by the
// menus' own code, in whatever game build is running.
namespace GamePause {
    bool Available();
    // Our player has the pause menu (or another menu that pauses) open. Changed for CoopFreelancer: or
    // anything else has the game stopped (looking at a photo just taken, say), as long as it isn't us.
    bool MenuOpen();
    // What has it stopped: the names of the requests, or "time" (stopped without one). For the log.
    std::string StoppedBy();
    // Every frame: how far the game's own clock moved. One standing still is a stopped game too.
    void NoteGameTime(int64_t p_Ticks, double p_Now);
    // The partner's: our game is held paused under our own name while they are.
    void SetPartnerPause(bool p_Paused);
    // Held paused until the partner's game is in the mission too ("start together").
    void SetWaitPause(bool p_Paused);
    bool Holding(); // either hold is on
    void Forget(); // a new scene: our hold is gone with the old one

    // The game's "RestartLevel" (what the pause menu's Restart calls), found by its registration
    // under that name; false if this game build has none.
    bool CanRestart();
    bool Restart();
}
