# CoopFreelancer v1.6

A two-player mod for HITMAN World of Assassination Freelancer (Steam, Windows).

**Based on [HITMAN Co-op by Jordan Rodrigues](https://github.com/JordanRodrigues021/hitman-coop), which is its sync engine.** CoopFreelancer is a different mod: it is not the official HITMAN Co-op and is not made, supported or endorsed by Jordan Rodrigues.

**Status: early test build.** Linking, the shared campaign, shared people, pausing (photos too), what is in a player's hands, and going from mission to safehouse and back worked in the real game (v0.1 to v0.9). Setting your Freelancer money works from the next mission on (v1.2). v1.4 shows your partner in 47's own suits and v1.5 shares everything a campaign board is made from. v1.6 puts bodies straight where the partner has them and follows every drag; that has not been run in the real game yet.

## What's ours

- **Safety lock.** Won't link unless the game is connected to a server on your own PC (Peacock), and unlinks if it goes back to the official servers.
- **Same campaign.** The host's Freelancer campaign seed and rank are used for the other player's board too, whoever gets to the safehouse first. Both need the same maps.
- **Safehouse kept apart.** Nothing is shared there: each player keeps their own.
- **Join code** checked on every packet, and a direct link between two PCs: no co-op server, Steam link or auto-updater.
- **Trainer.** Its own window, everything off until ticked and each player's own: unseen by people, cameras off, infinite health and ammo, perfect aim, one-hit kills, targets through walls, kill targets, go to partner, set your Freelancer money. Works only in missions (money in the safehouse too) and behind the same safety lock.

## What the engine shares

- People: where they are, how they move, distractions, alerts, knock-outs, deaths
- Bodies, items, doors and the level's interactions
- Your partner's character, disguise and held item
- Pausing (can be switched off)

## Limits

- Go into a level **after** the host does, so your game loads their version of it.
- Restarting a level is not shared.
- With "Pause together" off, people your partner's game is running stand still while they are paused.
- A civilian your partner kills may count against you too. "Don't count partner's kills against me" is an experimental fix.
- Money, mastery and gear are each player's own.

## Protecting your progress

1. Back up your Hitman save files first.
2. Set up [Peacock](https://thepeacockproject.org) on both PCs. It keeps its own progress in its `userdata` folder.
3. Start Peacock, then its patcher, **every time** before you play. Check that the mod's window says "Private server: OK".
4. Don't use Peacock's option to sync official progress if you want the two kept fully apart.
5. To go back to normal, close the game and delete `dinput8.dll` from `HITMAN 3\Retail`. That stops all SDK mods loading.

The lock only controls this mod. It can't control other mods, or the SDK itself.

## Building it (no tools to install)

1. Put these files in a new GitHub repository, including the `.github` folder.
2. Open the **Actions** tab and wait for "Build mod" to finish. The first build is slow.
3. Download **CoopFreelancer** from the bottom of the finished run.

Both of you must use the same download.

## Installing

1. In Steam: right-click the game > Manage > Browse local files, then open `Retail`.
2. Copy everything from the download into `Retail`.
3. Start Peacock and its patcher, then the game. Select CoopFreelancer when asked, and restart the game if needed.
4. Press `~` (the key above Tab) and click **CO-OP**.

If it stays locked while Peacock is running, go offline and online again in the game's menu.

## Linking up

1. Agree on a join code of 4 or more characters.
2. Host: type the code and click **Host**. Allow it through Windows Firewall on private networks.
3. Partner: type the same code and the host's IP address, then click **Join**.
   - Same house: use the host's local address (run `ipconfig`, look for IPv4).
   - Different houses: put both PCs on a private network app such as Tailscale and use that address. This is safer than opening a router port.
4. Host starts a **new** Freelancer campaign first. When the partner's window says "Campaign received", they start theirs.

The join code keeps out accidental connections. It is not encryption, so don't use a real password.

## If something goes wrong

Send `CoopFreelancer.log` from `HITMAN 3\Retail\mods` on **both** PCs, copied before you start the game again (the last session's is kept as `CoopFreelancer-previous.log`).

## Licence and credits

GPL-3.0. See LICENSE.

**Based on [HITMAN Co-op by Jordan Rodrigues](https://github.com/JordanRodrigues021/hitman-coop)**, GPL-3.0 with additional terms that also apply to this mod: see `vendor/hitman-coop/LICENSE`. Keep that file, the notices in the source files and the credit in the mod's window in any copy you share.

Built on [ZHMModSDK](https://github.com/OrfeasZ/ZHMModSDK) by Orfeas Zafeiris and contributors. The campaign seed follows its FreelancerSeeder mod. Not made or endorsed by IO Interactive.
