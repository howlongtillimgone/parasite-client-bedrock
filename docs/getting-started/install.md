# Install and first run

This page covers what you need, how to install Parasite Client, and what happens the first time you load it into Minecraft. It takes about five minutes.

## Requirements

| You need | Details |
|---|---|
| Windows | Windows 10 (version 1809 or newer) or Windows 11, 64-bit. |
| Minecraft | **Minecraft: Bedrock Edition for Windows**, the current version from the Microsoft Store or the Xbox app (the "GDK" build, installed under `XboxGames\Minecraft for Windows` on one of your drives). Java Edition, consoles and phones aren't supported. |
| Game version | Tested with **1.26.71.1**. Other versions load, but features whose game data can't be found are greyed out. See [Which game versions work?](../reference/faq.md#which-game-versions-work) |
| .NET Framework 4.7.2 | The launcher is a WPF app on .NET Framework 4.7.2, which is part of Windows 10 1809 and newer. There's nothing extra to install. |
| Graphics | Whatever the game runs on. The overlay works on DirectX 12 and DirectX 11; a few effects (frosted blur, screen effects) need DirectX 11. |

!!! note "Nothing goes into the game's folder"
    Parasite Client never changes Minecraft's files. The launcher loads the client into the running game, and everything the client saves goes into its own `data` folder. See [Files and settings](../reference/files.md).

## Download and install

[:material-download: Download Parasite Client](https://github.com/howlongtillimgone/parasite-client-bedrock/releases/latest/download/ParasiteClient-Setup.exe){ .md-button .md-button--primary }
[All releases and checksums](https://github.com/howlongtillimgone/parasite-client-bedrock/releases){ .md-button }

1. **Download `ParasiteClient-Setup.exe`** (about 5 MB) with the button above. It always gets the newest version.
2. **Run it.** If Windows says *Windows protected your PC*, see [below](#windows-protected-your-pc).
3. **Click through the setup.** It installs for your Windows account only, so it doesn't ask for admin rights. You can add a desktop shortcut; a Start menu entry is always added.
4. **Leave *Start Parasite Client* ticked** on the last page and click **Finish**. Then carry on with [First run](#first-run).

| What | Where |
|---|---|
| The launcher and the client | `%LOCALAPPDATA%\Programs\Parasite Client`: `ParasiteLauncher.exe`, `ParasiteClient.dll` (the client itself, loaded into Minecraft) and the licences. |
| Your settings, profiles, waypoints, screenshots and logs | The `data` folder inside it. Updates and reinstalls never touch it. See [Files and settings](../reference/files.md). |
| Start menu | **Parasite Client**. |

### Windows protected your PC

Releases aren't code-signed yet, so the first time you run the installer, Windows SmartScreen may show a blue box: *Windows protected your PC ... Unknown publisher*. Click **More info**, then **Run anyway**.

That box appears for any new program that isn't signed with a certificate Windows already trusts. Signing is on its way: once it's ready, the publisher's name shows instead of *Unknown publisher*.

To check your download is the one that was published, compare its SHA-256 with `SHA256SUMS.txt` on the [release page](https://github.com/howlongtillimgone/parasite-client-bedrock/releases/latest). In PowerShell:

```powershell
Get-FileHash "$env:USERPROFILE\Downloads\ParasiteClient-Setup.exe" -Algorithm SHA256
```

!!! warning "Antivirus"
    Programs that load code into another program, like Parasite Client's launcher does, often look suspicious to antivirus software, and some may flag or block it. Whether you allow it is your call. The full source is on [GitHub](https://github.com/howlongtillimgone/parasite-client-bedrock), so you (or anyone) can read exactly what it does, and you can [build it yourself](../dev/building.md).

### Updating

The launcher tells you when there's a new version and installs it in one click: see [Updates](../using/updates.md). You can also run a newer installer over the top at any time; your settings stay.

### Uninstalling

Open Windows **Settings → Apps → Installed apps**, find **Parasite Client** and click **Uninstall**. Close the launcher first. The uninstaller asks whether to remove your settings, profiles, waypoints and logs too; the answer is **No** unless you choose otherwise, so they're there if you install again.

The client in a running game isn't affected until you close Minecraft or unload it.

!!! info "Building from source instead"
    Developers can build Parasite Client with Visual Studio: see [Building](../dev/building.md). A copy built from source runs from `bin\Release\`, keeps its data in the repository's `data` folder, and updates with git, not the launcher.

## First run

1. **Start the launcher.** Use the Start menu (**Parasite Client**) or the installer's last page. Only one launcher runs at a time: starting it again brings the open one to the front.
2. **Check the Home page.** The chips under the title tell you whether Minecraft was found, which version it is ("tested" or "not tested"), whether it's running, and whether the client is loaded. If it says *ParasiteClient.dll missing*, run the installer again.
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
| **Reload client** | Asks the client to unload, waits for it, then loads the newest `ParasiteClient.dll`. Use it after an update (Home reminds you) or after you rebuild. |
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
