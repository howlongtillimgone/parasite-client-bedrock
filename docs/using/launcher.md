# The launcher

The launcher (`ParasiteLauncher.exe`) starts Minecraft, loads the client into it and holds the full menu in its own window. It talks to the client inside the game over a local connection four times a second, so everything you change applies in the game straight away.

You don't have to keep it open: the client keeps running without it, and the [in-game menu](in-game-menu.md) can do almost everything the launcher can.

## The window

| Part | What it does |
|---|---|
| Emblem and **PARASITE CLIENT** | The title. Drag the top bar to move the window. |
| **Home**, **Features**, **Tools**, **Settings** | The four pages. The launcher reopens on the page you used last. |
| Mode pill | The current mode: *SINGLE-PLAYER*, *HOSTED · SELF-ONLY* or *SERVER · SAFE ONLY*, or *CONNECTING* while the launcher reaches the client. Hover it for the reason. See [Modes and fair play](modes.md). |
| Window buttons | Minimise, maximise and close. Closing the launcher doesn't unload the client. |

Only one launcher runs at a time. Starting it again brings the open window to the front. In the game, ++right-shift++ does the same.

## Home

<figure markdown="span">
  ![The launcher's Home page](../assets/screenshots/launcher-home.jpg){ width="900" }
  <figcaption>Home: status and the main button on the left; mode, quick toggles, profiles and activity on the right.</figcaption>
</figure>

### Left side

| Control | What it does |
|---|---|
| Status chips | Whether Minecraft for Windows was found and which version it is (*tested* or *not tested*), whether it's running, and whether the client is loaded. Warnings appear here too, such as *ParasiteClient.dll missing*, or, after an update, *The game has client 0.3.0 - Reload client to use 0.4.0*. |
| **Launch Minecraft & inject** | Starts Minecraft, waits until it has finished starting, then loads the client. When the game is already running, it says **Inject into Minecraft**. Greyed out while the game isn't found or the DLL is missing. |
| **Reload client** | Shown while the client is loaded. Unloads it and loads the newest `ParasiteClient.dll`, without restarting the game. |
| **Unload** | Shown while the client is loaded. Removes the client from the game. |
| Status line | What the launcher is doing: *Waiting for Minecraft to finish starting...*, *Injecting...*, *Client is running in Minecraft*, and so on. |
| **Inject automatically whenever Minecraft starts** | Auto-inject. With it on, the launcher loads the client once each time the game starts. The same switch is on the Settings page. |
| **Join the ParasiteGames Discord** | Opens the [Discord invite](https://discord.gg/7FPT94V4gB) in your browser. The Discord has a Parasite Client area for help and chat, and every new release is posted there. |

### Right side

| Box | What it shows |
|---|---|
| **Update** | Only when a new version is out: the version, the Minecraft version it was tested with, and **Update now**, **What's new** and **Not now**. See [Updates](updates.md). |
| **Mode** | The mode pill, the reason, and the gate's three checks with a tick or a cross: *Your world's files are open*, *In-game server is running*, *No server joined*. Before the client is loaded it says *NOT CONNECTED*. |
| **Quick toggles** | Up to six of your [favourite](profiles.md#favourites) features that are allowed right now, each with its star and switch. If you have more, a link opens the Favourites list on the Features page. |
| **Profiles** | One button per [profile](profiles.md) (up to eight). One click applies it. |
| **Activity** | The launcher's last five log lines, such as *Client injected* or *Injection failed: ...*. |

## Features

<figure markdown="span">
  ![The launcher's Features page](../assets/screenshots/launcher-features.jpg){ width="900" }
  <figcaption>Features: search, category chips and a card for every feature allowed right now.</figcaption>
</figure>

| Control | What it does |
|---|---|
| **Search features…** | Filters the cards by name and description as you type. |
| Category chips | **Favourites** (only starred features), **All**, then **HUD**, **Visuals**, **Input**, **Chat**, **Extras** and, while overpowered features are allowed, **Your worlds**. Each chip shows how many features it holds. |
| Banner | Explains what's hidden: in SERVER mode only the safe features are shown (and some server-rules features may be paused); in HOSTED mode the solo-only features are hidden. Before the client is loaded, it asks you to start the game and inject. |
| *Your worlds* section | The overpowered features, under their own heading. It only exists in SINGLE-PLAYER and HOSTED mode. On a server it isn't drawn at all. |

### Feature cards

Each card is one feature.

| Part | What it does |
|---|---|
| Name and tags | **self** (your worlds), **solo only** (alone only) or **server rules**. Hover *server rules* for a short explanation. |
| Star | Makes the feature a [favourite](profiles.md#favourites): the Favourites chip, Home's quick toggles, the in-game Favourites page and the Quick Wheel. |
| Settings arrow | Opens or closes the feature's settings under the card. Only on features that have settings. |
| Key button | Shows the feature's key, or **BIND**. Click it, then press a key. ++esc++ clears the key. ++insert++ and ++right-shift++ are ignored because the client keeps them. See [Keys and controls](../getting-started/keys.md#changing-a-key). |
| Switch | Turns the feature on or off. Always-on features show **ALWAYS ON** instead; one-press features (like Screenshot) only have a key. |
| Description | What the feature does. If the feature can't run, this line says why instead: *Unavailable: ...* (dimmed, the whole card greyed out) or *Paused: ...* (gold). |

The settings editors under a card are switches, sliders with their value, choice buttons, colour swatches and text boxes. A text box is sent to the game when you stop typing for a moment, press ++enter++ or click elsewhere.

!!! note "Changes you make win for a moment"
    When you click something, the card keeps your value for a second and a half while the game catches up, so nothing jumps back.

## Tools

<figure markdown="span">
  ![The launcher's Tools page](../assets/screenshots/launcher-tools.jpg){ width="900" }
  <figcaption>Tools: profiles, key binds, waypoints and the HUD layout.</figcaption>
</figure>

The Tools page has four sections. Most need the client loaded in the game.

| Section | What it does | More |
|---|---|---|
| **Profiles** | Save your whole setup under a name, then **Apply**, **Overwrite** or **Delete** it. | [Profiles](profiles.md#profiles) |
| **Key binds** | Every feature that has a key, in one list, with clashes marked in red (two features) and gold (the game's own key). Click a key to change it. | [Key binds](profiles.md#key-binds) |
| **Waypoints** | The waypoints of the world or server you're in: rename, recolour, move, add or delete them, then **Save changes**. | [Waypoints](profiles.md#waypoints) |
| **HUD layout** | **Edit in game** opens the [live HUD editor](hud.md#the-live-hud-editor) over the game and brings Minecraft to the front. Below it, a small game-shaped canvas shows a box for each HUD item that's on: drag a box to move the item (it snaps to the edges and the middle), or right-click it to put that item back where it started. **Reset all positions** puts every item back. | [HUD](hud.md) |

## Settings

<figure markdown="span">
  ![The launcher's Settings page](../assets/screenshots/launcher-settings.jpg){ width="900" }
  <figcaption>Settings: the HUD look, server rules, updates, launcher options, diagnostics and about.</figcaption>
</figure>

### HUD

How every HUD item, toast, the Quick Wheel and the in-game menu look. The in-game menu's **HUD look** page shows the same settings, and the two stay in sync. [HUD, editor and effects](hud.md#theme-options) describes each one.

| Control | Choices |
|---|---|
| **Style** | ParasiteGames, Minimal, Classic |
| **Number style** | Big, Inline |
| **Panel opacity** | 0 to 1 |
| **Panel colour** | Colour swatches (launcher only) |
| **Corner rounding** | 0 to 14 px |
| **HUD size** | 0.75x to 1.6x |
| **Sound effects** | Off to 100% |
| Switches | Frosted blur behind HUD items (DirectX 11 blurs the frame; DirectX 12 uses a denser ink wash), Animations, Glow and pulse, Red/gold accent edge, Text shadow on HUD items, Splash when the client loads |
| **Edit layout in game** | Opens the live HUD editor and brings Minecraft to the front. |
| **Reset HUD positions** | Puts every HUD item back where it started. |

!!! note "The accent colour"
    The launcher itself is always ParasiteGames red. The game's accent colour is picked in the in-game menu's **Settings**, and changing HUD settings here keeps it.

### Server rules

The ban list for server-rules features: which servers they pause on. It shows the server you're on, each listed server with a **Remove** button, and fields to add one. [Server rules](server-rules.md#changing-the-list) explains every control.

### Updates

Your version, what the last update check found, **Check for updates**, **All releases**, and the switch **Check for updates automatically** (on by default). See [Updates](updates.md#settings-updates).

### Launcher

| Control | What it does |
|---|---|
| **Inject automatically whenever Minecraft starts** | Auto-inject, the same switch as on Home. |
| **Reduce motion (still backdrop, no fades)** | Stops the smoke and veins behind the pages from moving, and pages appear without fading in. |
| **Data folder**, **Logs**, **Screenshots** | Open those folders in File Explorer. See [Files and settings](../reference/files.md). |

### Diagnostics

| Table | What it shows |
|---|---|
| **Mode gate** | The mode, its reason, and every check with its value and detail. See [Checking the gate yourself](modes.md#checking-the-gate-yourself). |
| **Game data** | Each piece of game code the client looks for, whether it was found, and details. Missing items explain greyed-out features. |
| **Client log** | The last 60 lines of the client's log. Errors are red, warnings gold. |

### About

The launcher's version, and the fonts and libraries it uses. Full credits are on [Licence and credits](../reference/licence.md).
**Join the Discord** opens the ParasiteGames Discord invite in your browser, like the link on Home.

## Command-line options

The launcher has two test modes for developers: `--gametest` (tests the client inside the running game) and `--selftest <folder>` (checks the launcher's pages with made-up game states, without the game). They're described on [Testing](../dev/testing.md).

The installer starts it with `--updated` after a one-click update. A few more switches test updates against a feed on your own PC: see [Releasing](../dev/releasing.md#testing-updates-locally).
