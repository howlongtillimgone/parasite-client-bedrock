# FAQ

Short answers to the questions people ask most. Each links to the page with the details.

## Is this a hacked client?

It's a mod client with two clearly separated halves:

- **Quality-of-life features** that run anywhere: FPS, keystrokes, zoom, a custom crosshair, screenshots, chat tools and so on. These are the kind of thing popular legit clients offer.
- **Overpowered features** such as Fly, Speed, X-Ray, Nuker and Kill Aura, which only ever run **in your own worlds**: single-player, or a world you host.

So it has "hacks", but they're locked to worlds on your own PC. On servers and Realms it behaves like a legit client. [Modes and fair play](../using/modes.md) explains how.

## Can I use the overpowered features on servers or Realms?

**No.** They stay off on servers, Realms and other people's worlds, by design:

- The [mode gate](../using/modes.md) only allows them when it can confirm the world is running on your PC. Anything it can't confirm counts as a server.
- There's no setting, key, file or debug option that turns them on anyway. That's deliberate, not a missing feature.
- Each overpowered feature checks the gate again every time it acts.

Using them on a server would give you an unfair advantage over other players and break that server's rules. They're for your own worlds.

## Can I use them with friends?

Yes, in **your** world. When friends join a world you host, the mode is <span class="pc-mode hosted">HOSTED</span>: the "your worlds" features keep running, and the "alone only" ones (Reach, Kill Aura, Player ESP, No Knockback, Auto Totem) switch off until you're alone again. In a friend's world, you're a guest, so it's <span class="pc-mode server">SERVER</span> mode.

## Will I get banned?

We can't promise anything about other people's servers. What we can say:

- On servers, only quality-of-life features run, plus [server-rules](../using/server-rules.md) features where the server allows them.
- Some servers forbid **any** modified client, even one that only shows FPS. If a server's rules say no clients, unload Parasite Client before you join it (**Unload** in the launcher, or in-game **Settings → Unload client**).
- The ban list for borderline features like Freelook can't know every server's rules. Check the rules of the servers you play on and add them to the list.
- Mojang doesn't support modded clients.

## Does it work on Xbox, phones, consoles or Java Edition?

No. Parasite Client only works with **Minecraft: Bedrock Edition for Windows**, the current version from the Microsoft Store or the Xbox app. It doesn't run on Xbox consoles, PlayStation, Switch, phones or tablets, and it isn't for Java Edition.

## Why Windows only?

The client is a Windows program library (a DLL) that the launcher loads into the running Minecraft for Windows. It draws its overlay through the game's DirectX graphics and reads input the Windows way. Other platforms don't let you load your own code into the game like this.

## Which game versions work?

It's tested with **1.26.70.3**. The launcher's Home page shows your version as *tested* or *not tested*.

- On another version the client still loads. Features whose game data it can't find are greyed out, with the reason.
- If the mode gate's own game data isn't found, the mode stays SERVER, so only safe features run.
- Minecraft updates move the game's code around, so a game update can grey features out until the client is updated. You can turn off automatic updates for Minecraft in the Xbox app to stay on a tested version.

See [Game version mismatch](troubleshooting.md#game-version-mismatch).

## Is it safe? Does it change my game files?

- **It doesn't change any game files.** The client works in the game's memory while it runs. Unload it or close the game and it's gone.
- **It only writes to its own data folder**: settings, logs, screenshots and so on. See [Files and settings](files.md).
- **It only goes online to check for updates.** The launcher downloads one small file from GitHub when it starts and every 6 hours, and sends nothing about you; you can switch it off in **Settings → Updates** ([details](../using/updates.md#privacy)). There's no account and no statistics. Discord Status talks to the Discord app on your PC, and chat features send chat through the game itself.
- **It's open source.** You can read every line, and build it yourself if you'd rather not run the installer.

Security software may warn about the launcher, because loading code into another program is what injectors do.

## Do I need to keep the launcher open?

No. The client keeps running in the game after you close the launcher, and ++insert++ (or ++right-shift++) opens the in-game menu, which can do almost everything. You need the launcher to load the client, to edit the server-rules list and to manage waypoints.

## How do I uninstall it?

1. Unload the client (**Unload** in the launcher) or close Minecraft.
2. Close the launcher.
3. In Windows **Settings → Apps → Installed apps**, find **Parasite Client** and click **Uninstall**. It asks whether to remove your settings too.

If you built it from source, delete the source folder (including its `data` folder) instead. Nothing goes into Minecraft, and auto-inject is only a launcher setting, so nothing starts with Windows.

!!! tip
    If the game ever crashed while an overpowered feature was on (for example while flying), open that world once with the client loaded before you uninstall. The client puts the game's own values back.

## Why is it GPL?

The code is licensed under the GNU General Public License v3.0. That means anyone can read it, build it and change it, and anyone who shares a changed version has to share its source too. For a client like this, being able to check the code matters: you can see for yourself that the overpowered features are locked to your own worlds. See [Licence and credits](licence.md).

## Can I reuse the art?

**No.** The ParasiteGames emblem, the smoke and vein backdrops, the app icon and the docs banner are © ParasiteGames, all rights reserved. They're only included so the client and launcher build and look as intended. You may not use them in another client, a rebranded fork or any other product. If you fork the project, replace them with your own art. The fonts have their own open licences. The details are in [`ASSETS-LICENSE.md`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/ASSETS-LICENSE.md).

## Is there a download?

Yes: [download the installer](https://github.com/howlongtillimgone/parasite-client-bedrock/releases/latest/download/ParasiteClient-Setup.exe), or see [Install and first run](../getting-started/install.md#download-and-install). After that, the launcher [updates itself](../using/updates.md) when you click **Update now**.
