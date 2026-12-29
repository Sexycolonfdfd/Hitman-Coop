These files are the sync engine: copies from **HITMAN Co-op by Jordan Rodrigues**
(https://github.com/JordanRodrigues021/hitman-coop, commit 9e6800e), used under its
GPL-3.0 licence with additional terms (see LICENSE here).

All are unchanged except `SdkWorld.cpp` and `SdkWorld.h` (changed for CoopFreelancer on 2026-12-28 and
2026-12-29) and `GamePause` and `CrashGuards` (.cpp and .h, 2026-12-29)
(each place is marked "Changed for CoopFreelancer"):

- The helper entities made for the partner are deleted when a level is cleared, and their templates let
  go of. Kept, the templates stopped the game on the second mission of a session, and the entities came
  along into the next level.
- Someone knocked out and then killed by the partner is killed in our game too (it was only taken for
  dead), and loses the knock-out icon. One the partner knocked out and our 47 killed is told as dead.
- A drag is told whoever knocked the body out, and seen by the body moving when the game doesn't say so.
- A body our 47 throws over an edge is told as put away, a body put in a container a moment after it
  was told as moved is told too, and so is one handled within 4 seconds of going down.
- Someone about to go down for the partner is first put where they are in the partner's game.
- The stand-in's template is let go of when another level loads, and its walking helpers are switched off
  (both kept level files for good, which stops the game when the level goes).
- Anything that stops our game pauses the partner's, not only menus (a photo just taken).
- The item in hand is read from the game's own record of what is in 47's hands and on his back; if that
  isn't found, only an item within reach and moving, not a holstered one left elsewhere.
- Items made for the stand-in, and copies of the partner's items, are hidden and kept when they are no
  longer needed, not destroyed while the level runs: the game still held one.
- The stand-in is deleted together with its level: it isn't the level's, and came along into the next.
- In one of 47's suits, the partner shows in that suit: the stand-in stays dressed as a local for the game's AI, and wears the suit's clothes.
- Bodies are placed directly instead of pushed there through the physics, and a drag is told even when the body plays no animation.
- The partner's outfit is checked after a change, and put on again if needed.
- A level can be marked as each player's own (the safehouse): the partner is seen in it, nothing else is shared.
- One more guard in the game: someone in a guard's outfit who was never in an AI group's list of guards
  isn't taken out of it (the stand-in, after a change of disguise).

CoopFreelancer is not the official HITMAN Co-op and is not made, supported or endorsed by Jordan Rodrigues.
