# Install and first run

This page covers what you need, how to get Parasite Client onto your PC, and what happens the first time you load it into Minecraft. It takes about five minutes once the client is built.

## Requirements

| You need | Details |
|---|---|
| Windows | Windows 10 or 11, 64-bit. |
| Minecraft | **Minecraft: Bedrock Edition for Windows**, the current version from the Microsoft Store or the Xbox app (the "GDK" build, installed under `XboxGames\Minecraft for Windows` on one of your drives). Java Edition, consoles and phones aren't supported. |
| Game version | Tested with **1.26.70.3**. Other versions load, but features whose game data can't be found are greyed out. See [Which game versions work?](../reference/faq.md#which-game-versions-work) |
| .NET Framework 4.7.2 | The launcher is a WPF app on .NET Framework 4.7.2, which is part of current Windows 10 and 11. There's nothing extra to install. |
| Graphics | Whatever the game runs on. The overlay works on DirectX 12 and DirectX 11; a few effects (frosted blur, screen effects) need DirectX 11. |

!!! note "Nothing goes into the game's folder"
    Parasite Client never changes Minecraft's files. The launcher loads the client into the running game, and everything the client saves goes into its own `data` folder. See [Files and settings](../reference/files.md).

## Getting it

There are **no pre-built downloads yet**. For now you build Parasite Client from source with Visual Studio. The steps are on the [Building](../dev/building.md) page.

A build gives you, in `bin\Release\`:

| File | What it is |
|---|---|
| `ParasiteLauncher.exe` | The launcher: starts the game, loads the client and holds the full menu. |
| `ParasiteClient.dll` | The client itself, loaded into Minecraft. Keep it next to the launcher. |

[Build it from source](../dev/building.md){ .md-button .md-button--primary }

!!! warning "Antivirus and SmartScreen"
    Programs that load code into another program often trigger Windows Defender or SmartScreen warnings. Whether you allow it is your call. You built it yourself from the source, so you can read exactly what it does.

## First run

1. **Start the launcher.** Run `bin\Release\ParasiteLauncher.exe`. Only one launcher runs at a time: starting it again brings the open one to the front.
2. **Check the Home page.** The chips under the title tell you whether Minecraft was found, which version it is ("tested" or "not tested"), whether it's running, and whether the client is loaded. If it says *ParasiteClient.dll missing*, build the solution first.
3. **Start the game and inject.** Click **Launch Minecraft & inject**. The launcher starts Minecraft, waits until its window and graphics are ready and the game has settled for a few seconds, then loads (injects) the client. If Minecraft is already open, the button says **Inject into Minecraft** instead.
4. **Wait for "Client is running in Minecraft".** The status line under the buttons says so, the chip changes to *Client loaded*, and a mode pill appears in the launcher's top bar (it shows *CONNECTING* for a moment first).
5. **Look at the game.** A short splash plays with the client's emblem and keys; any key or click skips it. Then a toast at the bottom right says *Parasite Client loaded - Insert: menu, Right Shift: launcher*.
6. **Find the mode badge.** At the top left of the game is the **PARASITE CLIENT** badge with the current mode. On the title screen it says <span class="pc-mode server">SERVER</span>. Open one of your own worlds and, after about 1.5 seconds, it turns <span class="pc-mode sp">SINGLE-PLAYER</span>. [Modes and fair play](../using/modes.md) explains why.
7. **Open the menus.**
    - ++insert++ opens the full in-game menu. Press it again (or ++esc++) to close it.
    - ++right-shift++ brings the launcher window to the front.
    - Holding ++left-alt++ while playing opens the [Quick Wheel](../using/quick-wheel.md).
8. **Switch something on.** Pick a feature on the launcher's **Features** page or in the in-game menu. Changes apply in the game straight away, and both places stay in sync.

<figure markdown="span">
  ![The launcher's Home page with the client loaded in a single-player world](../assets/screenshots/launcher-home.jpg){ width="900" }
  <figcaption>Home with the client loaded: the game's status on the left, the mode and its three checks on the right.</figcaption>
</figure>

### Auto-inject

Switch on **Inject automatically whenever Minecraft starts** (on Home, or **Settings → Launcher**). With it on, the launcher loads the client into Minecraft on its own whenever the game starts (or is already running without the client) while the launcher is open.

- It waits until the game has finished starting, then injects once.
- It never retries automatically for the same game session. If something went wrong, click **Inject into Minecraft**.

### What you'll see change

| Where | What |
|---|---|
| Top left of the game | The mode badge: <span class="pc-mode sp">SINGLE-PLAYER</span>, <span class="pc-mode hosted">HOSTED</span> or <span class="pc-mode server">SERVER</span>. It's always on. |
| Bottom right of the game | Toasts: features switching on and off, the mode changing, profiles applied. |
| Launcher top bar | The same mode pill. Hover it to see why the client chose that mode. |
| Launcher Home → Mode | The mode with its three checks ticked or not. |

## Reloading and unloading

You never need to restart Minecraft to update or remove the client. When the client is loaded, Home shows two buttons instead of the big one:

| Button | What it does |
|---|---|
| **Reload client** | Asks the client to unload, waits for it, then loads the newest `ParasiteClient.dll`. Use it after you rebuild. |
| **Unload** | Removes the client from the game. |

You can also unload from inside the game: **Insert → Settings → Unload client**, then **Yes, unload**.

When the client unloads, it first switches off the overpowered features and puts the game's own values back (your walking speed, step height, flying and so on), then removes itself. To load it again, use the launcher.

!!! tip "Closing the launcher doesn't unload the client"
    The client keeps running in the game without the launcher. ++right-shift++ then opens the in-game menu instead. Start the launcher again and it reconnects on its own.

If the Activity box says *The client did not unload in time*, restart Minecraft. See [Troubleshooting](../reference/troubleshooting.md#unload-or-reload-doesnt-work).

## Next steps

<div class="grid cards" markdown>

- :material-keyboard: **[Keys and controls](keys.md)**

    Every key the client uses, and which ones you can change.

- :material-shield-check: **[Modes and fair play](../using/modes.md)**

    Why overpowered features only run in your own worlds.

- :material-view-list: **[Feature catalogue](../using/features.md)**

    All the features, with where each one runs.

- :material-monitor-dashboard: **[The launcher](../using/launcher.md)**

    What every page and control does.

</div>
