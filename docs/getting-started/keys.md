# Keys and controls

Every key and mouse control Parasite Client uses, in one place. Most feature keys are yours to change; two client keys are fixed.

## The client's own keys

These work as soon as the client is loaded.

| Key | What it does | When it works |
|---|---|---|
| ++insert++ | Opens or closes the [in-game menu](../using/in-game-menu.md). | Whenever the Minecraft window is in front, even on the title screen. Not while the HUD editor is open. |
| ++right-shift++ (tap) | Brings the [launcher](../using/launcher.md) window to the front. If the launcher isn't running, it opens the in-game menu instead. | While you're playing (no game screen open). |
| ++right-shift++ (tap, menu open) | Closes the in-game menu, or finishes [HUD editing](../using/hud.md#the-live-hud-editor). | While the menu or the HUD editor is open. |
| ++right-shift++ (hold for about half a second) | Brings up the launcher from anywhere in the game, for example the title screen or a pause screen. | Whenever the Minecraft window is in front and the in-game menu is closed. |
| Hold ++left-alt++ | Opens the [Quick Wheel](../using/quick-wheel.md) while you hold it. | While you're playing. You can change this key. |
| Any key or click | Skips the splash when the client loads. | While the splash plays. |

## In the in-game menu

| Key | What it does |
|---|---|
| ++insert++ or ++esc++ | Closes the menu. |
| ++ctrl+f++ | Jumps to the search box at the top. |
| ++esc++ (while a **Bind** button says *Press a key...*) | Clears that feature's key instead of closing the menu. |

The mouse works as normal in the menu. While it's open, the game doesn't see your mouse or keys. See [How the menu blocks the game](../using/in-game-menu.md#how-the-menu-blocks-the-game).

## In the HUD editor

The live HUD editor opens from the launcher, the in-game menu's **HUD look** page, or the middle of the Quick Wheel. Its top bar repeats these hints.

| Control | What it does |
|---|---|
| Drag an item | Moves it. It snaps to the screen edges, the centre lines and other items. |
| Hold ++alt++ while dragging | Moves it freely, with no snapping. |
| Drag the gold corner of the selected item | Resizes it. |
| Click an item | Selects it and opens its style panel. |
| ++ctrl+z++ | Undoes the last move, resize or reset. |
| ++esc++ | Closes the *Add item* panel if it's open, otherwise finishes editing. |
| ++right-shift++ or **Done** | Finishes editing. |

## On the Quick Wheel

| Control | What it does |
|---|---|
| Hold ++left-alt++ | Opens the wheel. |
| Move the mouse | Points at a slot (a gold dot shows where you're pointing). |
| Let go of the key | Switches the slot you're pointing at, then closes the wheel. |
| ++left-button++ | Switches the slot you're pointing at and keeps the wheel open, so you can switch several. |
| ++left-button++ on the middle | Closes the wheel and opens the HUD editor. |
| ++right-button++ on a slot, then a key | Binds that key to the feature. ++esc++ clears its key instead. |
| Type letters or numbers | Searches every feature. ++backspace++ deletes a letter. |
| ++esc++ | Clears the search, or closes the wheel if there's no search. |

## Feature keys

Most features have no key until you give them one. These come with a key:

| Feature | Default key | How the key works | Where it runs |
|---|---|---|---|
| Fly | ++f++ | Press to switch on or off. | Your worlds only |
| Zoom | ++c++ | Hold to zoom. | Anywhere |
| Freelook | ++v++ | Hold to look around (a setting makes it tap to toggle). | Server rules |
| Snap Look | ++g++ | Hold to look behind you. (Not B, which is the game's emote key.) | Server rules |
| Screenshot | ++f2++ | Press to save a picture. | Anywhere |
| Screenshot Mode | ++f1++ | Press to hide or show everything the client draws. F1 also hides the game's own HUD, so both go together. | Anywhere |
| Tab List | ++tab++ | Hold to show the player list. | Anywhere |
| Quick Wheel | ++left-alt++ | Hold to open the wheel. | Anywhere |

The [feature catalogue](../using/features.md) lists every feature's default key in its **Key** column.

### Three kinds of feature key

| Kind | What the key does | Examples |
|---|---|---|
| **Toggle** | Each press switches the feature on or off. A toast and a click sound confirm it. | Fly, FPS, Fullbright |
| **Hold** | The feature acts while you hold the key. | Zoom, Freelook, Snap Look, Tab List, Quick Wheel |
| **Press** | Each press does one thing. These features are always on, so the key is all there is. | Screenshot, Add Waypoint, Remove Nearest Waypoint, Chat Hotkey 1-3, Clear Chat |

The Stopwatch is a hold-key feature with its own rule: tap its key to start or stop, hold it for a second to reset.

## Changing a key

You can bind a key in four places. They all change the same setting.

=== "Launcher, Features page"

    1. Click the feature's key button (it says **BIND** when no key is set).
    2. It changes to **PRESS A KEY**. Press the key you want.
    3. ++esc++ clears the key instead.

=== "Launcher, Tools page"

    The **Key binds** list on the Tools page shows every feature that has a key. Click a key to change it the same way. Features without a key aren't listed there: bind them on the Features page first.

=== "In-game menu"

    1. Click **Bind** (or the current key) on the feature's card.
    2. It says *Press a key...*. Press the key you want.
    3. ++esc++ clears the key.

    In the in-game menu you can also bind a mouse button other than the left one.

=== "Quick Wheel"

    Right-click a slot, then press a key. ++esc++ clears it.

After you bind a key, the client warns you if something else uses it: another feature, or one of the game's own controls (read from your Minecraft settings). The launcher's [Key binds list](../using/profiles.md#key-binds) marks these clashes in red and gold.

## Keys you can't bind

| Key | Why |
|---|---|
| ++insert++ | It always opens the in-game menu. If a feature shared it, you'd switch the feature every time you opened the menu. |
| ++right-shift++ | It always brings up the launcher (or the menu). Keeping it free means you can always get back to your controls. |
| Left mouse button | It's how you click the Bind button and attack in the game, so the in-game menu ignores it. |

If you press Insert or Right Shift while binding, the in-game menu and the Quick Wheel tell you to pick another key; the launcher simply keeps waiting for a different key.

## When feature keys work

- **Only while you're playing.** Feature keys do nothing while chat, your inventory, a pause screen or any other game screen is open, or while the in-game menu is open. The client checks that the game window is in front and the mouse pointer is hidden.
- **Only where the feature may run.** Keys for overpowered features do nothing on servers and Realms. Keys for paused [server-rules](../using/server-rules.md) features do nothing either. The press is simply ignored.
- **Only for features the game data supports.** A greyed-out feature ignores its key.
