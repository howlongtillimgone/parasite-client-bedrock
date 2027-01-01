# HUD, editor and effects

The HUD is everything the client draws over the game while you play: the mode badge, items like FPS and keystrokes, and toasts. This page covers how it looks, how to change that, how to move things with the live HUD editor, and the sounds and splash that go with it.

<figure markdown="span">
  ![The client's HUD in a single-player world](../assets/screenshots/hud.jpg){ width="900" }
  <figcaption>The HUD in the ParasiteGames style: the badge and vitals on the left, combat readouts beside them, compass and looking-at at the top, Active Features and armour on the right, keystrokes at the bottom left, toasts at the bottom right. Recapture this picture in the game after the overlay overhaul.</figcaption>
</figure>

## HUD items

A HUD item is any feature that draws a panel on the screen. Most are in the [HUD group](features.md#hud) of the catalogue (FPS, CPS, Keystrokes, Coordinates, Armour HUD and so on); a few features in other groups show one too, such as Toggle Sprint's *[Sprinting]*.

- Switch items on and off like any feature: in the launcher, the in-game menu, the Quick Wheel, or with the editor's **Add item** button.
- Each item has a default spot in a zone: vitals and movement down the left, combat readouts just to their right, compass and looking-at at the top centre, lists and gear on the right, keystrokes and mouse strokes at the bottom left, counters near the lower right. Items you haven't moved yourself stack downwards so they never overlap; one that would run off the bottom of the screen starts a new column to its right.
- Unplaced items also stay out of the vanilla hotbar, hearts, hunger and XP band at the bottom centre, so they don't sit on top of the game's own HUD.
- Items you have moved stay exactly where you put them. Positions are saved as a share of the screen, so they follow you to other resolutions.
- While you play, idle readouts stay off the screen: Combo at 0, Reach or Hit Ping with no recent hit, Armour with nothing equipped, item counters at 0 (unless you turn **Hide when you have none** off), and Toggle Sprint's *[Sprint ready]*. Open the HUD editor to place those items; they show there even when idle.

### The mode badge

The badge at the top left is the one item you can't switch off. It shows:

- the emblem and **PARASITE CLIENT** (the emblem only in the ParasiteGames style), and
- a pill with the mode in its colour: <span class="pc-mode sp">SINGLE-PLAYER</span> (green), <span class="pc-mode hosted">HOSTED - self-only</span> (amber) or <span class="pc-mode server">SERVER - safe features only</span> (blue). With glow on, the pill breathes in its colour.

Its settings are **Show client name** and **Show why (small text)**, which adds the gate's reason under the pill. You can still move and restyle it. **Screenshot Mode** (++f1++) hides it along with everything else the client draws.

### Toasts

Toasts are short notices at the bottom right: a feature switching on or off, the mode changing, a profile applied, a screenshot saved, a feature paused by a server's rules.

- They slide in, stack upwards (up to five) and stay for four seconds. A thin line along the bottom shows the time left. They sit above the hotbar, not on it.
- In the ParasiteGames style each toast is a plated notice in Oswald, with gold corner ticks, a coloured rail, and a small symbol: a tick for *on*, a dash for *off*, a dot for a mode change, a star for a profile, an exclamation mark for warnings (such as *paused* or *off: server mode*).
- They arrive with a short flare in their colour. Mode changes, profiles and other notices chime; warnings make a lower sound.

## The ParasiteGames look

The default style matches the ParasiteGames launcher: dark ink panels, red and gold, smoke and veins.

| Part | What it looks like |
|---|---|
| Panels | Dark ink plates with a soft shadow, a thin outer border, an inner hairline, a red-to-gold bar along the top, and gold corner ticks. Behind them the game is frosted on DirectX 11. On DirectX 12 the panels use a denser ink wash and a faint top highlight instead of a GPU blur. |
| Accent edge | A thicker red-to-gold stripe down the left of each panel, with a faint light that runs down it. |
| Glow | A slow, breathing red glow around panels. A gold flare when a value changes or an item switches on. |
| Edge veins | Thin red veins that now and then grow from a panel's edge. |
| Text | Oswald for labels and numbers, with a text shadow. |
| Big numbers | A small label above a large value (FPS, CPS, combo, reach...). |
| Motion | Items fade and slide in from the nearest side when switched on, and out when switched off. Numbers like FPS glide to their new value instead of jumping. Values like combo, reach and ping flash gold when they change. |

The other two styles are simpler:

| Style | Look |
|---|---|
| **ParasiteGames** | Everything above. The default. |
| **Minimal** | Flat, lighter panels (still frosted on DirectX 11). No shadow, border or glow, and no accent edge unless you turn it on for an item. |
| **Classic** | Plain dark boxes with no frosting or edge, inline numbers and plain key cells. |

## Theme options

You can change the look in two places, which stay in sync: the launcher's **Settings → HUD** and the in-game menu's **HUD look** page.

<figure markdown="span">
  ![The HUD look page in the in-game menu](../assets/screenshots/menu-hud-look.jpg){ width="900" }
  <figcaption>The in-game HUD look page: a live preview and the editor buttons on the left, grouped controls on the right. Recapture this picture in the game after the overlay overhaul.</figcaption>
</figure>

| Option | Choices | Default | What it does |
|---|---|---|---|
| **Style** | ParasiteGames, Minimal, Classic | ParasiteGames | The overall look, as above. |
| **Number style** | Big, Inline | Big | Big: a small label above a large value. Inline: label and value on one line. Classic always uses inline unless an item says otherwise. |
| **Panel opacity** | 0 to 1 | 0.42 | How solid panels are. |
| **Panel colour** | Swatches | ParasiteGames ink | The panel tint. Launcher only. |
| **Corner rounding** | 0 to 14 px | 6 px | How round the panel corners are. |
| **HUD size** (Size in the menu) | 0.75x to 1.6x | 1x | Scales all the client's text, including the in-game menu. |
| **Sound effects** | Off to 100% | 60% | The volume of the [sound effects](#sound-effects). |
| **Frosted blur** | On, off | On | Frosts the game behind panels, the menu and the wheel. DirectX 11 blurs the frame. DirectX 12 uses a denser ink wash so the overlay stays readable without a blur. |
| **Animations** | On, off | On | Fades, slides and gliding numbers. Off: everything appears at once. |
| **Glow and pulse** | On, off | On | The breathing glow, gold flares and edge veins (ParasiteGames style only). |
| **Accent edge** | On, off | On | The red-to-gold stripe on panels (ParasiteGames style). |
| **Text shadow** | On, off | On | A soft shadow behind HUD text. |
| **Splash on load** | On, off | On | Plays the [splash](#the-splash) when the client loads. |
| **Accent colour** | Colour picker | ParasiteGames red | In-game menu **Settings** only. Changing HUD settings in the launcher keeps it. |

### Per-item style

Every HUD item also has its own style settings. You'll find them on the item's card in the launcher, in the in-game menu's inspector under **LOOK ON THE HUD**, and in the HUD editor's style panel.

| Setting | Choices | What it does |
|---|---|---|
| **Size** | 0.6x to 2.5x | How big this item is. The editor's corner handle changes this. |
| **Background** | Like the theme, Always, None | Whether this item has a panel. *Always* also keeps it readable at low panel opacity. |
| **Label colour** | Accent, Gold, White, Custom | The colour of the item's labels. *Custom* uses **Custom label colour**. |
| **Accent edge** | Like the theme, On, Off | The red-to-gold stripe, for this item only. |
| **Layout** | Like the theme, Big number, Inline | The number style, for this item only. |

## The live HUD editor

The editor lets you move, resize and restyle HUD items directly over the game. Idle items that hide while you play (combo at 0, empty armour, and so on) show in the editor so you can still place them. Open it from any of these:

- the launcher: **Settings → HUD → Edit layout in game**, or **Tools → HUD layout → Edit in game** (both bring Minecraft to the front);
- the in-game menu: **HUD look → Edit HUD in the game**;
- the [Quick Wheel](quick-wheel.md): click its middle.

While it's open, the game dims and frosts (DirectX 11) or takes a denser ink wash (DirectX 12), with smoke, a grid, faint centre lines and veins at the sides. The selected item gets a red glow and gold corner ticks, and its name sits on an Oswald plate. The game doesn't get your mouse or keys (as with the [in-game menu](in-game-menu.md#how-the-menu-blocks-the-game)).

### The top bar

| Control | What it does |
|---|---|
| **Add item** | Opens a searchable list of HUD items that are off. Click one to switch it on and select it. |
| **Snap** | Turns snapping on or off. |
| **Grid** | Shows or hides the background grid. |
| **Undo** | Undoes the last change. Same as ++ctrl+z++. |
| **Reset all** | Puts every item on screen back at its default spot. You can undo it. |
| **Done** | Finishes editing. ++esc++ and ++right-shift++ do the same. |

### Moving, resizing and styling

| To | Do this |
|---|---|
| Move an item | Drag it. While you drag, it snaps to the screen edges, the centre lines and the edges of other items (lined up, or just apart). Glowing gold guide lines show what it snapped to, and you hear a click. |
| Move without snapping | Hold ++alt++ while you drag, or untick **Snap**. |
| Resize an item | Click it to select it, then drag the gold square at its bottom-right corner. This changes the item's **Size**. |
| Style an item | Click it. A panel opens next to it with **Size**, **Background**, **Accent edge**, **Layout**, **Label colour** (and **Colour** for a custom one), **Reset position** and **Switch off**. Other settings are in the launcher card or the in-game inspector. |
| Undo | ++ctrl+z++ or **Undo**. It covers moves, corner resizes and position resets since you opened the editor. |
| Finish | ++esc++ (closes *Add item* first if it's open), ++right-shift++ or **Done**. Your layout is saved. |

### The game's own HUD

The game's own **hotbar**, **chat**, **scoreboard**, **boss bars** and **titles** show as gold "ghost" boxes. You can move them the same way, through the **Movable Vanilla HUD** feature (it switches on by itself when you drag one).

- Click a ghost for **Hide it** and **Put it back**.
- Ghosts can be moved and hidden but not resized.
- They only appear when Movable Vanilla HUD can run on your game version.

### The launcher's layout canvas

The launcher's **Tools → HUD layout** also has a small game-shaped canvas with a box for each HUD item that's on. Drag a box to move the item; it snaps to the edges and the middle. Right-click a box to put that item back where it started. **Reset all positions** puts everything back.

## Sound effects

The overlay has its own small set of sounds: soft clicks when you switch something, ticks when you point at a slot or a menu entry, whooshes when the menu or wheel opens and closes, chimes for favourites and toasts, a snap when an item lines up in the editor, and a hit when the splash lands.

- They're made in code when the client loads. There are no sound files.
- They play through their own audio engine, apart from the game's sound, so the game's volume settings don't change them.
- **Sound effects** in the theme options sets their volume. All the way down is off.
- They're silent while the Minecraft window isn't in front.

## The splash

When the client loads, a short splash (about two and a half seconds) plays over the game: smoke and veins, the emblem on an ink plate with a breathing red glow, the letters of **PARASITE CLIENT** closing in, a plated line with the keys (*Insert: menu · Left Alt: quick wheel · Right Shift: launcher*) in Oswald, and *Any key or click skips*.

<figure markdown="span">
  ![The splash shown when the client loads](../assets/screenshots/splash.jpg){ width="900" }
  <figcaption>The splash. Any key or click skips it. Recapture this picture in the game after the overlay overhaul.</figcaption>
</figure>

- Any key or click skips it. It never blocks the game.
- Turn it off with **Splash on load** (in the in-game menu) or **Splash when the client loads** (in the launcher).
- Watch it again with **HUD look → Play the splash**.
