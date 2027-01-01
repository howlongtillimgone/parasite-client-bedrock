# The in-game menu

Press ++insert++ in the game for the full menu, drawn over the game in the ParasiteGames look. It changes the same settings as the [launcher](launcher.md), so the two always agree, and it works without the launcher running.

<figure markdown="span">
  ![The in-game menu on the HUD page, with the Keystrokes card open](../assets/screenshots/menu-features.jpg){ width="900" }
  <figcaption>The in-game menu: the rail on the left, feature cards on the right, search and the mode at the top.</figcaption>
</figure>

## Opening and closing

| To | Do this |
|---|---|
| Open it | ++insert++, whenever the Minecraft window is in front (even on the title screen). If the launcher isn't running, ++right-shift++ opens it too. |
| Close it | ++insert++, ++esc++ or ++right-shift++. |

When it opens, the game dims and frosts behind drifting smoke, veins creep in from both sides, and the panel scales in with a whoosh. DirectX 11 blurs the frame behind the menu. On DirectX 12 the game is dimmed with a denser ink wash instead of a GPU blur.

## Layout

| Part | What's there |
|---|---|
| Header | Your emblem, **PARASITE CLIENT** and the client's version; a wider search box; the mode pill (*SINGLE-PLAYER*, *HOSTED - self-only* or *SERVER - safe features only*). Hover the pill for the gate's reason. The stripe under the header takes the mode colour. |
| Rail (left) | The pages, listed below, each with how many features it holds. |
| Page (right) | The page you picked, or your search results. In HOSTED or SERVER mode a line at the top says what the gate allows. |
| Footer | A reminder of the keys, the Minecraft version and the renderer (Direct3D 11 or 12). |

### The rail

| Page | What's on it |
|---|---|
| **Favourites** | The features you've starred. They're on the [Quick Wheel](quick-wheel.md) too. |
| **HUD**, **Visuals**, **Input**, **Chat**, **Extras** | The quality-of-life feature groups, plus the server-rules features in them. |
| **Your worlds**: **Movement**, **Vision**, **World**, **Combat** | The overpowered features. These pages only appear in SINGLE-PLAYER and HOSTED mode. In HOSTED mode, the solo-only cards are hidden and the page says how many. |
| **Profiles** | Apply, save and delete profiles. |
| **HUD look** | The look of the HUD, toasts, wheel and menu, plus the HUD editor. |
| **Settings** | Accent colour, folders and **Unload client**. |
| **Diagnostics** | The mode gate's checks, game data, client details and the log. |

In SERVER mode, a line under the rail says *Server mode: only safe features.*

The [feature catalogue](features.md) lists what's in each group: [HUD](features.md#hud), [Visuals](features.md#visuals), [Input](features.md#input), [Chat](features.md#chat), [Extras](features.md#extras), [Movement](features.md#movement), [Vision](features.md#vision), [World](features.md#world) and [Combat](features.md#combat).

## Feature cards

Each feature is a card, two to a row.

| Part | What it does |
|---|---|
| Star | Click to make the feature a favourite (gold, filled) or not. Favourites fill the Quick Wheel and the Favourites page. |
| Name | Click the name (or the description) to open the feature's settings. The card then takes the full width. Click again to close it. |
| Tag | **SELF** (your worlds), **SOLO ONLY** (alone only), **SERVER RULES**, or **PAUSED** in amber when a server's rules stop it right now. A paused card also has an amber edge. |
| **Bind** | The feature's key. Click it, then press a key. |
| Switch | Turns the feature on or off. Always-on features show *always* (or *key* for one-press features like Screenshot) instead. |
| Description | What the feature does, or *Unavailable: ...* with the reason when the game data it needs wasn't found. |
| *N settings · click the name to open* | Shown while the settings are closed. |

Switched-on cards have a red edge and a red-to-gold stripe on the left. Cards glow when you point at them.

### Settings

Open a card to see its settings: on/off switches, sliders, colour swatches (click one for a colour picker), text boxes and drop-down lists. Point at a setting for its help text, where it has one. Changes save on their own about a second later.

HUD items have extra settings for how they look, grouped under **LOOK ON THE HUD**: size, background, label colour, accent edge and layout. See [Per-item style](hud.md#per-item-style).

### Binding keys and clash warnings

1. Click **Bind** (or the current key). It turns gold and says *Press a key...*.
2. Press the key you want. Mouse buttons other than the left one work too.
3. ++esc++ clears the key instead.

Under the card, a gold line confirms the key for a few seconds, for example *now on H*. If something else already uses that key, it adds who, for example *now on G - also used by Snap Look*. It names up to three: other features, and the game's own controls from your Minecraft settings (shown as *the game's '...'* with the game's name for the control). The key is still set; change one of them if the clash matters to you.

++insert++ and ++right-shift++ can't be bound: the card says *Insert opens this menu - pick another key* or *Right Shift brings up the launcher - pick another key*. See [Keys you can't bind](../getting-started/keys.md#keys-you-cant-bind).

## Search

Type in the header's **Search features (Ctrl+F)** box, or press ++ctrl+f++ to jump to it. The box lights gold while a search is active. The page shows every feature whose name or description contains your text, with a count. Overpowered features only show up where they're allowed. Clear the box, or click a page on the rail, to go back.

## Profiles

A list of your saved [profiles](profiles.md), each with **Apply** and **Delete**. These are the same files as the launcher's profiles.

- **Apply** sets the profile's features, settings, keys and HUD positions, and shows a toast. It says how many things changed. Overpowered features only switch on where the mode allows them.
- **Delete** removes the profile straight away. There's no undo.
- **SAVE WHAT YOU HAVE NOW**: type a name (for example *PvP*) and click **Save profile**. A profile with the same name is replaced.

## HUD look

<figure markdown="span">
  ![The HUD look page in the in-game menu](../assets/screenshots/menu-hud-look.jpg){ width="900" }
  <figcaption>HUD look: the style for every HUD item, toast, the wheel and this menu.</figcaption>
</figure>

| Control | What it does |
|---|---|
| **Style** | ParasiteGames, Minimal or Classic. |
| **Number style** | Big numbers or Inline. |
| **Panel opacity** | How solid HUD panels are, 0 to 1. |
| **Corner rounding** | 0 to 14 px. |
| **Size** | Scales the client's text and this menu, 0.75x to 1.6x. |
| **Sound effects** | Volume, off to 100%. |
| Switches | **Frosted blur**, **Glow and pulse**, **Animations**, **Accent edge**, **Text shadow**, **Splash on load**. Point at a switch for what it does. |
| **Edit HUD in the game** | Closes the menu and opens the [live HUD editor](hud.md#the-live-hud-editor). |
| **Reset HUD positions** | Puts every HUD item back where it started. |
| **Play the splash** | Closes the menu and plays the load-up splash again. |

[HUD, editor and effects](hud.md#theme-options) explains each option. The launcher's **Settings → HUD** shows the same options, plus the panel colour.

## Settings

| Control | What it does |
|---|---|
| **Accent colour** | The red used for highlights, edges and glows. Click the swatch to pick another colour. |
| **KEYS** | A reminder: Insert opens this menu, Right Shift brings up the launcher, Left Alt (hold) opens the Quick Wheel. Change the wheel's key on the Quick Wheel card (Input). |
| **Open data folder**, **Open screenshots**, **Open logs** | Open those folders in File Explorer. See [Files and settings](../reference/files.md). |
| **Unload client** | Removes the client from the game. It asks *Unload now?* first: click **Yes, unload** or **Cancel**. Use the launcher to load it again. |

!!! note
    The accent colour is only set here. Changing HUD settings in the launcher keeps it.

## Diagnostics

For checking what the client sees. It has four parts:

| Part | What it shows |
|---|---|
| **Mode gate** | The mode and its reason, then each check: *In a world*, *1. Your world's files open*, *2. In-game server running*, *3. Joined a server*, *Other players*. Green is good, red is not, grey is unknown. See [Modes and fair play](modes.md#checking-the-gate-yourself). |
| **Game data** | Each piece of game code the client looks for, and whether it was found. Missing items explain greyed-out features. |
| **Client** | The client's version; the Minecraft version (green if tested, amber if not); the renderer, resolution and frame rate; the status of the menu's input block; the data folder. |
| **Log** | The last 120 lines of the client's log, following new lines. Errors are red, warnings amber. |

## How the menu blocks the game

While the menu is open, your mouse and keys go to the menu, not the game:

- The mouse pointer is shown and kept inside the game window. The game can't move it back to the centre.
- The game doesn't see mouse movement, clicks, the scroll wheel or key presses. This covers the different ways Minecraft reads input, including the GameInput system the Windows version uses. Diagnostics shows whether that part is active (*Menu input block*).
- Key releases still reach the game, so no key gets stuck down after you close the menu.
- ++alt+f4++ still closes the game.

Feature keys don't work while the menu is open. The [HUD editor](hud.md#the-live-hud-editor) blocks the game the same way. The [Quick Wheel](quick-wheel.md) hides your mouse and keys from the game too, while it's open.
