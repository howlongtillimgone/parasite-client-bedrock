# The in-game menu

Press ++insert++ in the game for the full menu, drawn over the game in the ParasiteGames look. It changes the same settings as the [launcher](launcher.md), so the two always agree, and it works without the launcher running.

<figure markdown="span">
  ![The in-game menu on the HUD page](../assets/screenshots/menu-features.jpg){ width="900" }
  <figcaption>The in-game menu: grouped navigation on the left, a feature list in the middle, and the selected feature's inspector on the right. Recapture this picture in the game after the overlay overhaul.</figcaption>
</figure>

## Opening and closing

| To | Do this |
|---|---|
| Open it | ++insert++, whenever the Minecraft window is in front (even on the title screen). If the launcher isn't running, ++right-shift++ opens it too. |
| Close it | ++insert++, ++esc++ or ++right-shift++. |

When it opens, the game dims and frosts behind drifting smoke, veins creep in from both sides, and the panel scales in with a whoosh. DirectX 11 blurs the frame behind the menu. On DirectX 12 the game is dimmed with a denser ink wash instead of a GPU blur.

## Layout

The menu has a header, grouped navigation, a working page, and a footer.

| Part | What's there |
|---|---|
| Header | The emblem, **PARASITE** in red and **CLIENT** beside it, the client's version; a search box; the mode pill (*SINGLE-PLAYER*, *HOSTED - self-only* or *SERVER - safe features only*). Hover the pill for the gate's reason. A red-to-mode-colour stripe runs under the header. |
| Navigation (left) | Pages grouped as **PLAY**, **OVERLAY**, **CONTROLS**, **CLIENT** and **YOUR WORLDS**, each feature page with how many features it holds. |
| Page | The page you picked, or your search results. Feature pages put a compact list on the left and an inspector on the right. In HOSTED or SERVER mode a line at the top says what the gate allows. |
| Footer | A reminder of the keys, the Minecraft version and the renderer (Direct3D 11 or 12). |

### Navigation

| Group | Pages |
|---|---|
| **PLAY** | **Favourites**: the features you've starred. They're on the [Quick Wheel](quick-wheel.md) too. |
| **OVERLAY** | **HUD**, **Visuals**. |
| **CONTROLS** | **Input**, **Chat**. |
| **CLIENT** | **Extras**, **Profiles**, **HUD look**, **Settings**, **Diagnostics**. |
| **YOUR WORLDS** | **Movement**, **Vision**, **World**, **Combat**. These pages only appear in SINGLE-PLAYER and HOSTED mode. In HOSTED mode, the solo-only rows are hidden and the page says how many. |

In SERVER mode, a line under the navigation says *Server mode: only safe features.*

The [feature catalogue](features.md) lists what's in each group: [HUD](features.md#hud), [Visuals](features.md#visuals), [Input](features.md#input), [Chat](features.md#chat), [Extras](features.md#extras), [Movement](features.md#movement), [Vision](features.md#vision), [World](features.md#world) and [Combat](features.md#combat).

## Feature list and inspector

Each feature is a compact row. Click a row to select it. The inspector on the right then shows that feature's name, description, star, key, switch and settings.

Above the list, **All**, **On** and **Off** filter the rows. The page also says how many features it holds, how many are on, and how many are paused by server rules.

| Part | What it does |
|---|---|
| Star | On the row and in the inspector. Click to make the feature a favourite (gold, filled) or not. Favourites fill the Quick Wheel and the Favourites page. |
| Name | Click the row to select the feature. The selected row takes a red wash, a red-to-gold rail and gold corner ticks. |
| Tag | **SELF** (your worlds), **SOLO ONLY** (alone only), **SERVER RULES**, or **PAUSED** in amber when a server's rules stop it right now. A paused row also has an amber wash. |
| Key | The feature's key, shown on the row when it has one. Bind it from the inspector. |
| Switch | Turns the feature on or off from the row or the inspector. Always-on features show *always* (or *key* for one-press features like Screenshot) instead. |
| Description | On the row, a short line of what the feature does, or *Unavailable: ...* with the reason when the game data it needs wasn't found. The inspector shows the full text. |

Switched-on rows have a faint red wash.

### Settings

The inspector lists the selected feature's settings: on/off switches, sliders, colour swatches (click one for a colour picker), text boxes and drop-down lists. Point at a setting for its help text, where it has one. Changes save on their own about a second later.

HUD items have extra settings for how they look, grouped under **LOOK ON THE HUD**: size, background, label colour, accent edge and layout. See [Per-item style](hud.md#per-item-style).

### Binding keys and clash warnings

1. Select the feature, then click **Bind** (or the current key) in the inspector. It turns gold and says *Press a key...*.
2. Press the key you want. Mouse buttons other than the left one work too.
3. ++esc++ clears the key instead.

Under the bind button, a gold line confirms the key for a few seconds, for example *now on H*. If something else already uses that key, it adds who, for example *now on G - also used by Snap Look*. It names up to three: other features, and the game's own controls from your Minecraft settings (shown as *the game's '...'* with the game's name for the control). The key is still set; change one of them if the clash matters to you.

++insert++ and ++right-shift++ can't be bound: the inspector says *Insert opens this menu - pick another key* or *Right Shift brings up the launcher - pick another key*. See [Keys you can't bind](../getting-started/keys.md#keys-you-cant-bind).

## Search

Type in the header's **Search features (Ctrl+F)** box, or press ++ctrl+f++ to jump to it. The box lights gold while a search is active. The page shows every feature whose name or description contains your text, with a count, in the same list-and-inspector layout. Overpowered features only show up where they're allowed. Clear the box, or click a page on the left, to go back.

## Profiles

Tiles of your saved [profiles](profiles.md), each with **Apply** and **Delete**. These are the same files as the launcher's profiles.

- **Apply** sets the profile's features, settings, keys and HUD positions, and shows a toast. It says how many things changed. Overpowered features only switch on where the mode allows them.
- **Delete** removes the profile straight away. There's no undo.
- **SAVE WHAT YOU HAVE NOW**: type a name (for example *PvP*) and click **Save profile**. A profile with the same name is replaced.

## HUD look

<figure markdown="span">
  ![The HUD look page in the in-game menu](../assets/screenshots/menu-hud-look.jpg){ width="900" }
  <figcaption>HUD look: a live preview on the left, style and motion controls on the right. Recapture this picture in the game after the overlay overhaul.</figcaption>
</figure>

The page is split: a live preview plate and the editor buttons on the left, grouped controls on the right.

| Control | What it does |
|---|---|
| Preview | A live plate in the current style, with sample FPS, ping and key cells. |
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

Settings sit on four plates: accent, keys, files, and unload.

| Control | What it does |
|---|---|
| **Accent colour** | The red used for highlights, edges and glows. Click the swatch to pick another colour. |
| **KEYS** | A reminder: Insert opens this menu, Right Shift brings up the launcher, Left Alt (hold) opens the Quick Wheel. Change the wheel's key on the Quick Wheel feature (Input). |
| **Open data folder**, **Open screenshots**, **Open logs** | Open those folders in File Explorer. See [Files and settings](../reference/files.md). |
| **Unload client** | Removes the client from the game. It asks *Unload now?* first: click **Yes, unload** or **Cancel**. Use the launcher to load it again. |

!!! note
    The accent colour is only set here. Changing HUD settings in the launcher keeps it.

## Diagnostics

For checking what the client sees. Each part sits on its own ink plate:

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
