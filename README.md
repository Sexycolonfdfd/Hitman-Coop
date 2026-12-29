# CoopFreelancer v0.2

Your own two-player link for HITMAN World of Assassination Freelancer (Steam, Windows).

**Status: early test build.** v0.1 (linking and sharing a campaign) worked in the real game. The new parts in v0.2 pass automated tests against a fake version of the game, but have not been run in the real one yet.

## What it does

- **Safety lock.** Won't link unless the game is connected to a server on your own PC (Peacock), and unlinks if it goes back to the official servers.
- **Same campaign.** The host's Freelancer campaign seed is sent to the other player.
- **Your partner's character.** They appear in your level, in their disguise, copying their movements. They can't be seen, fought or dragged by the NPCs in your game.
- **Shared kills and knock-outs.** What one player does to an NPC happens in the other game too. If the mod can't tell which NPC it was, it does nothing.
- **Shared guard alerts (experimental, off by default).** Guards who are alert in one game become watchful in the other.

Each of these has its own switch in the CO-OP window.

## What it doesn't do yet

- You each still have your own copy of the level. NPCs walk their own way in each game, so your partner may take down someone who isn't standing there for you.
- Items, doors, money, dragged bodies and the safehouse aren't shared.
- If your partner wears one of 47's own suits, they show in a local outfit instead: an NPC in 47's suit can crash the game.
- A shared civilian kill may also count as your own non-target kill.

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

## Testing v0.2, in this order

1. Link up and go into the same level. Your partner's character should appear a few seconds after you're both in.
2. Do they move properly? If they look twisted, turn off **Copy partner's exact movements**: they'll walk using the game's own animations instead.
3. Knock someone out. They should drop in the other game too.
4. Take out a target.
5. Only then, try **Share guard alerts**.

If the game crashes, turn off **Show partner's character** first and try again. Then turn off the others one at a time to find which one did it.

## Licence and credits

GPL-3.0. See LICENSE.

**Based in part on [HITMAN Co-op by Jordan Rodrigues](https://github.com/JordanRodrigues021/hitman-coop)** (GPL-3.0 with additional terms, in `vendor/hitman-coop/LICENSE`): the partner's character, movement copying, crash protection, knock-outs and guard alerts. CoopFreelancer is not the official HITMAN Co-op and is not made, supported or endorsed by Jordan Rodrigues.

Built on [ZHMModSDK](https://github.com/OrfeasZ/ZHMModSDK) by Orfeas Zafeiris and contributors. The campaign seed and kill calls follow its FreelancerSeeder and FreeCam mods. Not made or endorsed by IO Interactive.
