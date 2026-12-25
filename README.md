<div align="center">

<img src="docs/assets/banner.png" alt="Parasite Client: overpowered in your own worlds, fair everywhere else" width="100%">

<h3>An open-source mod client for Minecraft: Bedrock Edition on Windows</h3>

<a href="https://github.com/howlongtillimgone/parasite-client-bedrock/releases/latest/download/ParasiteClient-Setup.exe"><img src="https://img.shields.io/badge/download%20for%20windows-ParasiteClient--Setup.exe-dc2a22?style=for-the-badge&logo=windows&logoColor=white" alt="Download for Windows" height="38"></a>
<a href="https://discord.gg/7FPT94V4gB"><img src="https://img.shields.io/badge/join%20the%20discord-help%20%26%20new%20releases-5865f2?style=for-the-badge&logo=discord&logoColor=white" alt="Join the ParasiteGames Discord" height="38"></a>
<br>

[![Latest release](https://img.shields.io/github/v/release/howlongtillimgone/parasite-client-bedrock?style=for-the-badge&color=d4a52c&label=latest)](https://github.com/howlongtillimgone/parasite-client-bedrock/releases/latest)
[![Licence: GPL-3.0](https://img.shields.io/badge/licence-GPL--3.0-dc2a22?style=for-the-badge)](LICENSE)
[![Minecraft Bedrock 1.26.71](https://img.shields.io/badge/minecraft%20bedrock-1.26.71.1-d4a52c?style=for-the-badge)](https://minecraft.parasitegames.studio/reference/changelog/)
[![Windows 10/11](https://img.shields.io/badge/windows-10%20%7C%2011-1d1415?style=for-the-badge&logo=windows&logoColor=white)](https://minecraft.parasitegames.studio/getting-started/install/)
[![C++23](https://img.shields.io/badge/C%2B%2B-23-1d1415?style=for-the-badge&logo=cplusplus&logoColor=white)](https://minecraft.parasitegames.studio/dev/architecture/)
<br>
[![Docs](https://img.shields.io/badge/docs-read%20the%20site-dc2a22?style=for-the-badge&logo=materialformkdocs&logoColor=white)](https://minecraft.parasitegames.studio/)
[![Docs build](https://img.shields.io/github/actions/workflow/status/howlongtillimgone/parasite-client-bedrock/docs.yml?branch=main&label=docs%20build&style=for-the-badge)](https://github.com/howlongtillimgone/parasite-client-bedrock/actions/workflows/docs.yml)
[![Features](https://img.shields.io/badge/features-129-d4a52c?style=for-the-badge)](https://minecraft.parasitegames.studio/using/features/)

**[Download](https://github.com/howlongtillimgone/parasite-client-bedrock/releases/latest/download/ParasiteClient-Setup.exe)** ·
**[Documentation](https://minecraft.parasitegames.studio/)** ·
**[Discord](https://discord.gg/7FPT94V4gB)** ·
[Quick start](#quick-start) ·
[Features](#features) ·
[How it works](#how-it-works) ·
[Building](#building) ·
[Contributing](CONTRIBUTING.md)

</div>

---

Parasite Client gives Minecraft: Bedrock Edition (the Windows GDK build) a frosted, animated HUD, a full in-game
menu, a Quick Wheel, a live HUD editor and a desktop launcher, plus **129 features**: from FPS counters and
keystrokes to fly, X-ray and ESP.

The overpowered features only ever run **in your own worlds**. On servers and Realms you get fair, client-side
quality-of-life features, and nothing can switch that off.

Questions, help and new releases: **[join the ParasiteGames Discord](https://discord.gg/7FPT94V4gB)**. It has a Parasite Client
area where every new release is posted.

<table>
  <tr>
    <td width="50%"><img src="docs/assets/screenshots/hud.jpg" alt="The ParasiteGames HUD in a world"><br><sub><b>The HUD.</b> Big gliding numbers, keystrokes, compass, key binds and chunk borders.</sub></td>
    <td width="50%"><img src="docs/assets/screenshots/menu-features.jpg" alt="The in-game menu"><br><sub><b>The in-game menu</b> (<kbd>Insert</kbd>). Feature cards with settings, favourites and key binds.</sub></td>
  </tr>
  <tr>
    <td><img src="docs/assets/screenshots/quick-wheel.jpg" alt="The Quick Wheel"><br><sub><b>The Quick Wheel</b> (hold <kbd>Left Alt</kbd>). Flick towards a favourite and let go; type to search.</sub></td>
    <td><img src="docs/assets/screenshots/launcher-home.jpg" alt="The launcher"><br><sub><b>The launcher</b> (<kbd>Right Shift</kbd>). Inject, see the mode, quick toggles and profiles.</sub></td>
  </tr>
</table>

## Highlights

- **Fair play by design.** A mode gate decides every frame whether you're in
  <img src="https://img.shields.io/badge/-SINGLE--PLAYER-2f7d44?style=flat-square" alt="SINGLE-PLAYER" align="center">,
  <img src="https://img.shields.io/badge/-HOSTED-8a6420?style=flat-square" alt="HOSTED" align="center"> or
  <img src="https://img.shields.io/badge/-SERVER-2f5d8f?style=flat-square" alt="SERVER" align="center">, and it fails
  safe to SERVER when it isn't sure.
- **A HUD you can shape.** 36 HUD items in the ParasiteGames look: frosted blur, gliding numbers, glow, smoke and
  veins, sound effects. Drag, snap, resize and restyle them live in the game.
- **Three ways in.** The in-game menu on <kbd>Insert</kbd>, the Quick Wheel on <kbd>Left Alt</kbd>, and a desktop
  launcher on <kbd>Right Shift</kbd>. Favourites, profiles and key binds are shared between all three.
- **Built to survive updates.** Game functions are found by byte signature when the client loads. When an update
  moves something, only the features that need it grey out, each with a reason. The rest keep working.
- **Tested in the real game.** 3,172 gate and feature-logic checks, a launcher self-test, and an in-game test that drives every hook
  and feature in your own world, with a crash catcher if anything goes wrong.
- **No game files changed.** The client loads into the running game and unloads cleanly. Nothing is installed into
  Minecraft, and the client itself sends nothing over the internet.
- **Installs and updates in one click.** A small per-user installer (no admin rights), and a launcher that offers
  new versions from GitHub Releases, checks each download's SHA-256 and signature, and keeps your settings.

> [!IMPORTANT]
> **What runs where.** The overpowered features never run on servers, Realms or anyone else's world.
>
> | Mode | When | What runs |
> |---|---|---|
> | 🟢 **SINGLE-PLAYER** | Your own world, nobody else in it | Everything |
> | 🟠 **HOSTED** | Your own world, friends have joined | Fair features, plus overpowered features that only affect you and your world. Ones that affect other players (reach, player ESP, kill aura) switch off. |
> | 🔵 **SERVER** | Servers, Realms, someone else's world, or anything the client can't confirm | Fair, client-side features only |
>
> A few borderline features (Freelook, Snap Look, Hitboxes, Waypoints, the TNT timer and others) are allowed on
> servers **unless that server bans them**: they pause on any server on the ban list. See
> [Modes and fair play](https://minecraft.parasitegames.studio/using/modes/).

## Features

| Group | Runs | Features |
|---|---|---|
| **HUD** (36) | Anywhere | FPS, CPS, Keystrokes, Mouse Strokes, Coordinates, Direction, Armour HUD, Potion HUD, Ping, Reach Display, Combo Counter, Speed Display, Clock, Stopwatch, Session Stats, Tab List, item counters, warnings, Active Features, Key Binds… |
| **Visuals** (32) | Anywhere | Zoom, Freelook, FOV Changer, Custom Crosshair, Hit Marker, Block Outline, Chunk Borders, Hitboxes, Time and Weather Changer, Fog Colour, Motion Blur, Hurt Colour, Item Physics, View Model, Waypoints, Screenshot… |
| **Input** (12) | Anywhere | Quick Wheel, Toggle Sprint, Toggle Sneak, Sensitivity, CPS Limiter, Java Inventory Hotkeys, Movable Vanilla HUD… |
| **Chat** (11) | Anywhere | Chat Hotkeys, Chat Timestamps, Compact Chat, Message Logger, Death Logger, Auto GG, Auto-Reconnect… |
| **Extras** (6) | Anywhere | Discord Status, Background FPS Saver, Nick, 20-20-20 Reminder, MumbleLink, DVD Screen |
| **Movement** (12) | Your worlds | Fly, Speed, Air Jump, High Jump, Long Jump, Glide, Spider, Jesus, Step-Up, No Fall Damage, Anti-Void, Safe Walk |
| **Vision** (7) | Your worlds | X-Ray, Path Trail, Fullbright, Mob ESP, Mob Tracers, Freecam, Player ESP (alone only) |
| **World** (9) | Your worlds | Instant Break, Nuker, Scaffold, Fast Place, Auto Tool, Auto Eat, Auto Armour, Hotbar Refill, Portal Calculator |
| **Combat** (4) | Alone only | Kill Aura, Reach, No Knockback, Auto Totem |

Every feature, its settings and its default key are in
**[the feature catalogue](https://minecraft.parasitegames.studio/using/features/)**. It's
generated from the source, so it always matches the client.

## Quick start

1. **[Download `ParasiteClient-Setup.exe`](https://github.com/howlongtillimgone/parasite-client-bedrock/releases/latest/download/ParasiteClient-Setup.exe)** and run it. It installs for your Windows account, with no admin
   rights. ([Install guide](https://minecraft.parasitegames.studio/getting-started/install/))
2. Start **Parasite Client** from the Start menu. On **Home**, click **Launch Minecraft & inject**. If Minecraft is already open, click **Inject into Minecraft**.
3. Join one of your worlds. The badge at the top left shows the mode, and a short splash shows the keys.
4. Switch features on in the launcher's **Features** tab, the in-game menu or the Quick Wheel. Changes apply
   straight away.

| Key | Does |
|---|---|
| <kbd>Insert</kbd> | Opens and closes the in-game menu |
| <kbd>Right Shift</kbd> | Brings the launcher to the front (or opens the in-game menu if the launcher is closed) |
| hold <kbd>Left Alt</kbd> | Quick Wheel: flick towards a feature and release; type to search; right-click to bind |
| <kbd>Esc</kbd> | Closes the in-game menu or the HUD editor |
| <kbd>Ctrl</kbd> + <kbd>Z</kbd> | Undo in the HUD editor (hold <kbd>Alt</kbd> while dragging to stop snapping) |

> [!NOTE]
> Releases aren't code-signed yet, so Windows SmartScreen may say *Windows protected your PC*: click **More info**,
> then **Run anyway**. Each release lists SHA-256 checksums. Antivirus software may also flag the launcher, because
> loading code into a game is what injectors do; the source is all here if you'd like to check or build it yourself.

When a new version is out, the launcher's Home page offers it with an **Update now** button. **Reload client** swaps
the new client into a running game and **Unload** removes it. You never need to restart Minecraft.

## How it works

```mermaid
flowchart LR
    subgraph Desktop
        L["Launcher<br/>(WPF)"]
    end
    subgraph Minecraft["Minecraft.Windows.exe"]
        direction TB
        D["ParasiteClient.dll"]
        S["Signature scan<br/>(libhat)"]
        H["Hooks<br/>(MinHook)"]
        G{"Mode gate"}
        M["Feature manager<br/>129 features"]
        O["Overlay<br/>(Dear ImGui, DX11/DX12)"]
        D --> S --> H
        H -- "player tick<br/>(game thread)" --> M
        H -- "Present<br/>(render thread)" --> O
        G -- "allowed?" --> M
        M --> O
    end
    L -- "inject" --> D
    L <-- "named pipe<br/>(JSON)" --> D
```

1. **The launcher** finds Minecraft, copies the DLL to `data\runtime` and injects it. After that it talks to the
   client over a local named pipe: it sends commands (switch, bind, theme) and reads the live state.
2. **The client** scans the game for about 70 byte signatures, hooks the functions it needs, and draws with Dear
   ImGui inside the game's own `Present` call (DirectX 12, or 11 when the game uses it).
3. **The mode gate** decides the mode from several independent signals: whether the game has one of your world
   folders open, whether the in-game server is running with you on it, how many players it has, and whether a
   server connection was made. Anything unknown means SERVER. Upgrades wait for 1.5 seconds of agreement;
   downgrades are instant.
4. **The feature manager** runs each feature on the right thread and checks the gate every frame. Each
   overpowered feature checks it again on the game thread before it acts.

More in [Architecture](https://minecraft.parasitegames.studio/dev/architecture/).

## Building

**You need:** Windows 10/11 64-bit and Visual Studio 2026 with *Desktop development with C++* (MSVC v145, Windows
SDK) and *.NET desktop development* (the launcher targets .NET Framework 4.7.2, which Windows already includes).

```powershell
.\build.ps1          # Release build into bin\Release, then the gate tests
.\build.ps1 -Debug   # Debug build
```

This builds `ParasiteClient.dll`, `ParasiteLauncher.exe` and `GateTests.exe`. You can also open
`ParasiteClient.slnx` in Visual Studio. The third-party libraries (Dear ImGui, MinHook, libhat) are vendored in
`third_party\`, so there's nothing else to download.

<details>
<summary><b>Testing</b></summary>

| Test | Command | What it checks |
|---|---|---|
| Gate tests | runs at the end of `build.ps1` | 3,172 checks: the mode gate's logic (every mode, scope and transition) and the decisions some features make |
| Launcher self-test | `ParasiteLauncher.exe --selftest <folder>` | Opens the launcher off-screen with made-up states, checks what shows and what it sends, and saves a picture of each page |
| In-game test | `ParasiteLauncher.exe --gametest` | In one of your own worlds: drives every hook and switches each feature on and off, with pictures and a report in `data\selftest`. Watches for crashes and saves a dump |

See [Testing](https://minecraft.parasitegames.studio/dev/testing/).
</details>

<details>
<summary><b>When Minecraft updates</b></summary>

Updates move code around. The client still loads on a new version, but features whose game data can't be found are
greyed out with the reason, and if the gate's own data is missing the mode stays SERVER. To update the signatures,
run `tools\re\sigcheck.py` against the new game file to see what still matches, re-find what's missing with the
tools in `tools\re`, then update `client\src\sdk\Signatures.cpp`. See
[Signatures and game updates](https://minecraft.parasitegames.studio/dev/signatures/).
</details>

<details>
<summary><b>Project layout</b></summary>

| Path | What's there |
|---|---|
| `client/src/core` | Logging, config, profiles, hooks, paths |
| `client/src/gate` | The mode gate: `GateLogic.hpp` (pure logic, unit-tested) and the signals that feed it |
| `client/src/sdk` | Game data: signatures, entities, abilities, camera, chat, effects, rendering, UI |
| `client/src/modules` | The features (`qol/` fair, `op/` overpowered) and the manager that enforces the gate |
| `client/src/render`, `client/src/ui` | The overlay: DirectX hooks, blur, HUD kit, menu, wheel, editor, splash, sounds |
| `client/src/input`, `net`, `rules`, `ipc` | Input and blocking, server joins and ping, server rules, the launcher pipe |
| `launcher/` | The WPF launcher: `Core/` (finder, injector, pipe, tests) and `UI/` (pages and controls) |
| `common/`, `tests/` | Shared protocol code and the gate tests |
| `tools/re`, `tools/bds`, `tools/docs`, `tools/release` | Reverse-engineering tools and notes, a local test server, docs generators, the release script |
| `installer` | The Inno Setup installer and its pictures |
| `docs/` | The documentation website |

See [Project layout](https://minecraft.parasitegames.studio/dev/layout/).
</details>

## Contributing

Bug reports, fixes and new fair features are welcome: read [CONTRIBUTING.md](CONTRIBUTING.md) first. The one hard
rule: **the mode gate stays.** Pull requests that let overpowered features run on servers or Realms, weaken the
gate, or try to hide the client from anti-cheat won't be accepted.

## Licence

- **Code:** [GNU GPL v3.0](LICENSE). You can use, change and share it; share your changes under the same licence.
- **Art:** the ParasiteGames emblem, smoke and veins are **© ParasiteGames, all rights reserved**
  ([ASSETS-LICENSE.md](ASSETS-LICENSE.md)). If you fork, use your own art.
- **Third-party:** Dear ImGui (MIT), MinHook (BSD 2-Clause), libhat (MIT), Oswald (OFL), Special Elite
  (Apache 2.0). See [THIRD-PARTY.md](THIRD-PARTY.md).

Some quality-of-life ideas came from other Bedrock clients, notably [Flarial](https://github.com/flarialmc/dll-oss);
no code was copied.

<sub>Parasite Client isn't affiliated with, made, endorsed or supported by Mojang Studios or Microsoft. Minecraft is a
trademark of Mojang Synergies AB. Some servers forbid any modified client: check a server's rules before you join
it. You use this software at your own risk.</sub>
