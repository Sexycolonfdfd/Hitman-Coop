# CoopFreelancer v0.1

Your own two-player link for HITMAN World of Assassination Freelancer (Steam, Windows).

**Status: early test build.** The networking and mod logic pass automated tests against a fake version of the game. It has not been run in the real game yet.

## What it does

- **Safety lock.** The mod won't link unless the game is connected to a server on your own PC (Peacock). If the game goes back to the official servers, it unlinks.
- **Same campaign.** The host's Freelancer campaign seed is sent to the other player.
- **Partner marker.** Shows your partner's name, position and distance when you're both in the same level.
- **Target alerts.** Tells you when your partner takes out a target.
- **Shared target kills (experimental, off by default).** The matching target also dies in your game. If the mod can't find exactly one match, it does nothing.

## What it doesn't do yet

You each play in your own copy of the level. Guards, bodies, doors, items, money and the safehouse are not shared, and your partner is a marker, not a full character.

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

## First test, in this order

1. Does the window say "Private server: OK"?
2. Do you link up?
3. Do both campaigns show the same targets and locations?
4. In the same level, do you see each other's markers?
5. Only then, turn on shared target kills and take out one target.

If something breaks, note which step and keep the SDK's log.

## Licence and credits

GPL-3.0. Built on [ZHMModSDK](https://github.com/OrfeasZ/ZHMModSDK) by Orfeas Zafeiris and contributors. The campaign seed and kill calls follow its FreelancerSeeder and FreeCam mods. Not made or endorsed by IO Interactive.
