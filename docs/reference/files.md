# Files and settings

Everything Parasite Client saves goes into one **data folder**. This page lists where it is, every file in it, what writes each one, and whether it's safe to delete.

## Where the data folder is

| How you run it | Data folder |
|---|---|
| Installed with the installer (the usual way) | `%LOCALAPPDATA%\Programs\Parasite Client\data\`, next to `ParasiteLauncher.exe`. Updates and reinstalls keep it; uninstalling asks before removing it. |
| Built from source and started from `bin\Release\` | `data\` in the source folder, next to `bin\` (the folder that holds `ParasiteClient.slnx`). |
| The launcher copied somewhere else | `data\` next to `ParasiteLauncher.exe`. |

The launcher creates the folder and its subfolders when it starts. The client finds the same folder because the launcher loads it from `data\runtime\`. Only if the client were loaded some other way would it fall back to `%LOCALAPPDATA%\ParasiteClient`.

To open it:

- Launcher: **Settings → Launcher → Data folder** (also **Logs** and **Screenshots**).
- In-game menu: **Settings → Open data folder** (also **Open screenshots** and **Open logs**).
- The exact path is shown in the in-game **Diagnostics → Client → Data folder**, and at the top of `logs\client.log`.

!!! info "Nothing outside its own folder"
    Parasite Client never changes Minecraft's files. The installer adds a Start menu entry (and a desktop shortcut if you ask for one) and the usual uninstall entry for your Windows account; nothing else goes into Windows. Outside its folder the client only reads Minecraft's `options.txt` (the game's key bindings, for clash warnings) and the name of the world you have open (for Diagnostics).

## Every file

| Path | Written by | What's in it | Safe to delete? |
|---|---|---|---|
| `config.json` | Client | Your feature settings: which quality-of-life and server-rules features are on, keys, favourites, every feature's settings, HUD positions (`modules`), and the HUD look and accent colour (`ui`). Saved about a second after a change, and when the client unloads. | Yes, with the game closed or the client unloaded. You get the defaults back. |
| `launcher.json` | Launcher | Launcher settings: auto-inject, reduce motion, the last page you had open, automatic update checks (`checkUpdates`), a one-time note about old pinned features, and, only while an update installs, the version it came from. | Yes. |
| `server-rules.json` | Client | The [server-rules](../using/server-rules.md) ban list. | Yes. The starting list is written again next time the client loads. |
| `waypoints.json` | Client | Your [waypoints](../using/profiles.md#waypoints), grouped by world (`world:<folder id>`) and by server (`server:<name or address>:<port>`). | Only if you don't want your waypoints. |
| `profiles\<name>.json` | Launcher and client | One file per [profile](../using/profiles.md#profiles). | Yes, one at a time, or use **Delete**. |
| `fonts\Oswald-Bold.ttf` | Launcher | The Oswald font for the in-game HUD and menu, written when the launcher injects (if it's missing). | Yes. It's written again at the next inject. Without it the client uses Segoe UI Bold. |
| `screenshots\Parasite <date> <time>.png` | Client | Pictures from the **Screenshot** feature, without the client's overlay. | Yes. |
| `logs\client.log` | Client | The client's log for this run. | Yes, when the client isn't loaded. |
| `logs\client.prev.log` | Client | The previous run's log. Each time the client loads, `client.log` is renamed to this. | Yes. |
| `logs\launcher.log` | Launcher | The launcher's activity (injections, errors, profiles, updates). It keeps growing. | Yes. |
| `logs\update-install.log` | Installer | What the installer did during the last one-click update. | Yes. |
| `runtime\ParasiteClient-<date>-<time>.dll` | Launcher | A copy of `ParasiteClient.dll` made before each inject, so you can rebuild while the game has the client loaded. Older copies are removed at the next inject. | Yes, with Minecraft closed. |
| `chat\<date>.txt` | Client | The **Message Logger** feature's chat log, one file per day, with times. | Yes. |
| `deaths.txt` | Client | The **Death Logger** feature's list: when, where and how you died. | Yes. |
| `sigs\<game version>.json` | You (optional) | Replacement game-code patterns for a game version, for when Minecraft updates. Not there unless you add it. See [Signatures and game updates](../dev/signatures.md). | Yes. |
| `selftest\` | Launcher and client | Only from the developer test modes: `report.txt`, `progress.txt`, `cli.log`, pictures, and `crash-*.dmp` if the game crashed during the in-game test. See [Testing](../dev/testing.md). | Yes. |

Files ending in `.tmp` (such as `config.json.tmp`) appear for a moment while the client saves. For `config.json` and `server-rules.json` it writes the new file first and then swaps it in, so a crash mid-save doesn't leave you with half a file.

!!! warning "Logs and chat logs can contain personal details"
    Logs mention your world names and the servers you join; the chat log has everything said in chat. Read them before you share them, for example in a bug report.

## config.json in more detail

`config.json` has two sections. You don't need to edit it by hand: every value has a control in the launcher or the in-game menu.

| Section | What's in it |
|---|---|
| `modules` | One entry per feature, by ID (the catalogue shows each feature's ID): `enabled`, `key`, `fav` (favourite), `hud` (position as a share of the screen, if you moved it) and `settings`. |
| `ui` | The HUD look: style, number style, panel opacity and colour, corner rounding, size, blur, animations, glow, accent edge, text shadow, sound volume, splash, accent colour. |

Two things are worth knowing:

- **Overpowered features never start on.** Their `enabled` value is saved, but ignored when the client loads.
- **Screenshot Mode** always starts off too, so you never load into a game with the HUD hidden.

If `config.json`, `server-rules.json` or `waypoints.json` can't be read (for example a missing comma after editing by hand), the client renames it to `<name>.unreadable-<date>-<time>.json` in the same folder and starts that part fresh: the defaults, the starting server-rules list or no waypoints. Nothing is written over the old file, and a toast names the kept copy when you're next in a world. Fix the copy and rename it back, with the game closed or the client unloaded, to get its contents back.

## Resetting

| To reset | Do this |
|---|---|
| HUD positions | **Reset HUD positions** in the launcher's Settings → HUD, or in the in-game menu's HUD look. |
| Every client setting | Unload the client (or close Minecraft), delete `config.json`, then inject again. |
| Launcher settings | Close the launcher and delete `launcher.json`. |
| The server-rules list | **Restore the starting list** in Settings → Server rules. |
