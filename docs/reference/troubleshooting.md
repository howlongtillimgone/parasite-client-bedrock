# Troubleshooting

Real problems and how to fix them. Most answers start in one of three places: the launcher's **Activity** box on Home, **Diagnostics** (launcher Settings, or ++insert++ → Diagnostics in the game), and the logs in the data folder's `logs\` folder.

## Where to look first

| Place | What it tells you |
|---|---|
| Launcher Home → **Activity** | The last few launcher messages, such as *Injection failed: ...*. |
| `logs\launcher.log` | Everything the launcher did, with times. |
| `logs\client.log` | Everything the client did in this run: game data found or missing, the overlay starting, mode changes, features switched off and why. |
| `logs\client.prev.log` | The previous run. **After a crash, look here**: when the client loads again, the crashed run's log moves to this name. |
| **Diagnostics** | The mode gate's checks, which game data was found, the renderer, and the client's recent log lines. |

The logs are in the [data folder](files.md#where-the-data-folder-is). Open them from **Settings → Launcher → Logs**.

## The launcher can't find Minecraft

The Home chip says *Minecraft for Windows not found*.

- The launcher looks for the current Windows version of Minecraft from the Microsoft Store or the Xbox app, installed under `XboxGames\Minecraft for Windows` on one of your fixed drives. Install or repair it from the Xbox app.
- If the game is installed somewhere else, start Minecraft yourself first. Once it's running, the launcher finds it and the button says **Inject into Minecraft**.

## ParasiteClient.dll is missing

The Home chip says *ParasiteClient.dll missing* and the main button is greyed out. The launcher needs `ParasiteClient.dll` in the same folder as `ParasiteLauncher.exe`.

- **Installed copy:** run the [installer](../getting-started/install.md#download-and-install) again. If the file keeps disappearing, your antivirus may be removing it: see [Windows or antivirus blocks it](#windows-or-antivirus-blocks-it).
- **Built from source:** [build the solution](../dev/building.md), and start the launcher from `bin\Release\`.

## Windows or antivirus blocks it

- **"Windows protected your PC" when you run the installer:** click **More info**, then **Run anyway**. Releases aren't code-signed yet. See [Windows protected your PC](../getting-started/install.md#windows-protected-your-pc), which also shows how to check the download's SHA-256.
- **Your antivirus flags, quarantines or blocks the launcher or the DLL:** programs that load code into another program look suspicious to antivirus software. Whether to allow it is your call; the source is public. If you allow it, restore the file from quarantine (or reinstall) and add the Parasite Client folder as an exception in your antivirus.

## An update didn't install

The Update box on Home says why. [Updates: if an update goes wrong](../using/updates.md#if-an-update-goes-wrong) lists each message and what to do. You can always download the newest installer from the [release page](https://github.com/howlongtillimgone/parasite-client-bedrock/releases/latest) and run it over the top: your settings stay.

## Injection fails

Activity says *Injection failed: ...* and the status line says *Injection failed - see Activity*. The message names the step that went wrong:

| Message | What to do |
|---|---|
| *the game refused the DLL (already injected, or blocked by antivirus)* | If the client is already loaded, use **Reload client** instead. Otherwise check whether your antivirus blocked it. |
| *the game did not finish loading the DLL in time* | The game was busy (starting up, loading a world). Wait a few seconds and click **Inject into Minecraft** again. |
| *could not open the game process* (or another *could not ...*) | Windows refused a step. Make sure the game isn't starting up or closing at that moment, and that the launcher and the game run as the same Windows user. |
| *could not copy the DLL* | Something holds the file open, or the data folder isn't writable. Close other copies of the game and try again. |
| *ParasiteClient.dll is missing next to the launcher* | See [above](#parasiteclientdll-is-missing). |

Auto-inject tries **once** per game start and never retries on its own. After a failure, click **Inject into Minecraft**. Only one copy of the client can be loaded into the game; a second attempt is refused.

!!! note "Windows Defender or SmartScreen warnings"
    Loading code into another program is what injectors do, and security software often warns about it. Whether you allow it is up to you. The source is open, so you can check what it does.

## Features are greyed out

A greyed-out feature says *Unavailable:* and a reason. Hover it in the launcher, or read it on the in-game row and in the inspector.

| Reason looks like | What it means |
|---|---|
| *waiting for your player's game data (join a world)*, *waiting for the camera (join a world)*, *... (or you're not in a world yet)* | Nothing's wrong. Open a world and it becomes available. |
| *... (join one of your own worlds)* | The feature works through the game's own in-game server, which only exists in your worlds. |
| *not available on this game version*, *the ... hook isn't available on this game version* | The client couldn't find the game code this feature needs. Usually your Minecraft version isn't the tested one. |
| *needs DirectX 11 (the game is on DirectX 12)* | The screen effects (Motion Blur, Hue Changer, Deep Fry, Upside Down) only work on DirectX 11. |

### Game version mismatch

Home shows the game's version with *tested* (green) or *not tested - some features may be greyed out* (gold), and Diagnostics shows the same. Parasite Client is tested with **1.26.71.1**.

On another version the client still loads. Anything whose game data it can't find is greyed out with the reason, and Diagnostics → **Game data** lists what's missing. If the mode gate's own data is missing, the mode stays SERVER: safe features only.

What you can do:

- Wait for an update to the client.
- To stay on a tested version, you can turn off automatic updates for Minecraft in the Xbox app.
- If you build the client yourself, [Signatures and game updates](../dev/signatures.md) explains how to find the game data again.

## The mode says SERVER in my own world

1. **Wait two seconds.** Moving up from SERVER needs every check to agree for 1.5 seconds. The reason says *checking...* meanwhile.
2. **Open Diagnostics** and look at the **Mode gate** rows. The reason on the **Mode** row says which check stopped it.

| Reason | What it means |
|---|---|
| *not in a world* | You're on the title screen or loading. |
| *joined a server this session* | A server connection was seen after this world opened. Leave and reopen the world. |
| *no local world open* | The game doesn't have one of your world folders open: this is someone else's world, a Realm or a server. |
| *no in-game server* | The game isn't hosting this world itself. |
| *... unknown*, *... unavailable* | The client can't take that reading on this game version. That's treated as SERVER on purpose: see [Unknown always means SERVER](../using/modes.md#unknown-always-means-server). |

There's no way to force SINGLE-PLAYER or HOSTED mode, by design. [Modes and fair play](../using/modes.md) explains why.

## Nothing shows in the game

The launcher says the client is loaded, but you see no badge, toasts or menu.

1. **Press ++f1++.** Screenshot Mode (on ++f1++ by default) hides everything the client draws. It's easy to switch on by accident, because F1 also hides the game's own HUD.
2. **Press ++insert++.** If the menu appears, the overlay works and it's only your HUD.
3. **Check `logs\client.log`** for lines starting with `Overlay:`.
    - *Overlay: ready on D3D12 ...* or *ready on D3D11 ...* means drawing started.
    - *Overlay hooks failed; unloading* means the client couldn't hook the game's drawing and removed itself. Restart Minecraft and try again.

### DirectX 12 and DirectX 11

The overlay draws on both. Diagnostics → **Client → Renderer** (and the in-game menu's footer) shows which one the game is using. On DirectX 12:

- the frosted blur behind HUD panels, the menu, the wheel and the splash is left out (panels are drawn without it);
- the screen effects (Motion Blur, Hue Changer, Deep Fry, Upside Down) are greyed out.

Everything else works the same.

## Keys don't work

| Symptom | Why |
|---|---|
| A feature key does nothing while chat, your inventory, a pause screen or another game screen is open | Feature keys only work while you're playing, with the mouse pointer hidden. Close the screen first. |
| A feature key does nothing on a server | Overpowered features can't run there, so their keys are ignored. The same goes for paused server-rules features. |
| A feature key does something else as well | The game or another feature uses the same key. Check **Tools → Key binds** for red and gold notes. |
| ++right-shift++ doesn't bring up the launcher on the title screen or in a menu | A tap only works while you're playing. Hold it for about half a second instead. |
| ++right-shift++ opens the in-game menu instead of the launcher | The launcher isn't running. Start it. |
| Holding ++left-alt++ doesn't open the Quick Wheel | The **Quick Wheel** feature is off, or you changed its key, or a game screen is open. |
| ++insert++ does nothing | The HUD editor is open (finish it with ++esc++), or the Minecraft window isn't in front. |

## The launcher isn't reacting

- **It doesn't open.** Only one launcher runs at a time; starting it again brings the open window to the front. Look for it on the taskbar.
- **It says *CONNECTING* or *Client loaded - connecting…* for a long time.** The launcher talks to the client through a local connection. Click **Reload client**. If the button does nothing, restart Minecraft.
- **Changes don't seem to reach the game.** Check the mode pill shows a mode, not *CONNECTING*. Changes from the launcher apply within a quarter of a second once it's connected.
- **You closed the launcher.** The client keeps running without it. Start the launcher again and it reconnects.

## Unload or reload doesn't work

Activity says *The client did not unload in time*. The client waits until it's safe to remove its code; if the game doesn't let it within a few seconds, it stays in memory (inactive) rather than risk a crash. Restart Minecraft to clear it.

If Activity says *This client build can't be unloaded from the launcher - restart Minecraft instead*, do what it says.

## The game crashed

1. Start the game again and inject the client.
2. Open `logs\client.prev.log`: that's the log of the run that crashed. The last lines show what the client was doing.
3. If an overpowered feature was on when it crashed, open that world once with the client loaded. The client puts the game's own values back (for example, it removes leftover flying).

The launcher's crash catcher, which saves a crash dump, only runs during the developer in-game test (`ParasiteLauncher.exe --gametest`). The dump goes to `selftest\crash-*.dmp`; [Testing](../dev/testing.md) explains how to read it.

### Reporting a bug

Open an issue on [GitHub](https://github.com/howlongtillimgone/parasite-client-bedrock/issues) with your Minecraft version, what you did, and the relevant lines from `client.log` or `client.prev.log`. Logs can contain your world names and server addresses, so check them before you post.

For a question rather than a bug, ask in the Parasite Client area of the [ParasiteGames Discord](https://discord.gg/7FPT94V4gB).

## Other things

| Problem | Fix |
|---|---|
| HUD items overlap or are off the screen | **Reset HUD positions** (launcher Settings → HUD, or in-game HUD look). |
| No sound effects | **Sound effects** is at Off, or the game window isn't in front (they're silent then). |
| Headings in the game use a plain font | `fonts\Oswald-Bold.ttf` is missing from the data folder. The launcher writes it when it injects. |
| A server-rules feature stays paused | The server is on the ban list, or the client can't identify it (Realms, friends' worlds). See [Server rules](../using/server-rules.md). |
| Overpowered features switched themselves off | The mode changed, for example you left your world or a friend joined. The toast says why. They always start off when the client loads, too. |
| The splash plays every time | Turn off **Splash on load** (in-game HUD look) or **Splash when the client loads** (launcher). |
