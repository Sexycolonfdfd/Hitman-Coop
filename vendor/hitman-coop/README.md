These files are the sync engine: copies from **HITMAN Co-op by Jordan Rodrigues**
(https://github.com/JordanRodrigues021/hitman-coop, commit 9e6800e), used under its
GPL-3.0 licence with additional terms (see LICENSE here).

All are unchanged except `SdkWorld.cpp` and `SdkWorld.h`, changed for CoopFreelancer on 2026-12-28
(each place is marked "Changed for CoopFreelancer"):

- The partner templates are let go of when a different level loads. Held for good, the game stopped
  itself on the second mission of a session ("non-zero refcount ... when unmounting package").
- A body our 47 throws over an edge is told as put away, a body put in a container a moment after it
  was told as moved is told too, and so is one handled within 4 seconds of going down.
- Someone knocked out and then killed by the partner loses the knock-out icon.

CoopFreelancer is not the official HITMAN Co-op and is not made, supported or endorsed by Jordan Rodrigues.
