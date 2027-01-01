# Quick Wheel

Hold ++left-alt++ while playing and a wheel of your favourite features opens in the middle of the screen. Flick the mouse towards one and let go to switch it, without opening any menu.

<figure markdown="span">
  ![The Quick Wheel open in a world, with four favourites](../assets/screenshots/quick-wheel.jpg){ width="900" }
  <figcaption>The Quick Wheel: favourites around the ring (on ones in gold), the middle opens the HUD editor. Recapture this picture in the game after the overlay overhaul.</figcaption>
</figure>

The wheel is itself a feature, **Quick Wheel**, in the [Input group](features.md#input). It's on by default.

## Using it

1. **Hold the key** (++left-alt++ unless you changed it) while you're playing. The wheel opens after a moment, so a quick tap of the key doesn't open it.
2. **Point with the mouse.** Move the mouse towards a slot. A gold ringed dot shows where you're pointing, the slot grows, fills red and takes a gold edge, and the middle shows its name and whether it's *ON*, *OFF* or *PAUSED*. The mouse doesn't turn your view while the wheel is open.
3. **Let go of the key.** The slot you're pointing at switches on or off, and the wheel closes. If you're pointing at the middle, nothing changes.

| Also | How |
|---|---|
| Switch several | Click with the left mouse button. The slot switches and the wheel stays open. |
| Open the HUD editor | Point at the middle and click. The wheel closes and the [live HUD editor](hud.md#the-live-hud-editor) opens. |
| Search | Type letters or numbers. ++space++ adds a space, ++backspace++ deletes a letter. |
| Bind a key | Right-click a slot, then press a key. |
| Apply a profile | Point past the slots into the outer ring, at a profile, and let go (or click). |
| Cancel | ++esc++ clears a search; with no search it closes the wheel without switching anything. |

The wheel sits on a frosted or ink-washed backdrop with smoke and veins. Gold and red rings frame the disc, and slot names use Oswald. Each slot shows the feature's name, *ON*, *OFF* or *PAUSED* (or *RUN* for a one-press feature like Screenshot), and its key if it has one. Slots for features that are on use a gold fill and a gold *ON*. A paused slot says *PAUSED* in amber. A slot flares gold for a moment when you switch it, and a toast confirms the change. DirectX 11 frosts the game behind the wheel; DirectX 12 uses a denser ink wash.

## Favourites fill the ring

The ring holds up to **eight** of your favourites. Star features to put them there:

- the star on a feature card in the launcher's **Features** page or on Home,
- the star on a feature row or in the inspector in the [in-game menu](in-game-menu.md#feature-list-and-inspector).

The slots follow the client's own feature order, not the order you starred them in. With no favourites, the middle says *star features in the launcher*.

The wheel only offers features that can be switched right now:

- Overpowered favourites only appear where the [mode](modes.md) allows them. On a server, they're left out.
- Server-rules favourites always appear, but they may be [paused](server-rules.md#what-paused-means).
- Greyed-out (unavailable) features and always-on features are left out.

## Search

Start typing while the wheel is open. The ring changes to the first eight features whose name contains what you typed, whether they're favourites or not, and the middle shows *SEARCH* with your text and how many were found. Switch one the same way: point and let go, or click.

## Binding a key from the wheel

1. Right-click a slot. The middle says *PRESS A KEY* with the feature's name.
2. Press a key. The feature now uses it, and the wheel says so. If another feature or one of the game's own controls uses that key, it says that too, under the wheel.
3. ++esc++ clears the feature's key instead.

++insert++ and ++right-shift++ are refused (they're the menu and launcher keys). The left, right and middle mouse buttons, the Alt keys and the wheel's own key aren't taken here either. Letting go of the wheel key while binding just closes the wheel without switching anything.

## Profiles on the outer ring

Outside the slots is a thinner ring with your [profiles](profiles.md), up to eight, in alphabetical order. Point at one (the middle says *PROFILE* and *release to apply*) and let go, or click it. A toast confirms it. Overpowered features in the profile only switch on where the mode allows.

The profile ring is hidden while you're searching. Turn it off altogether with the **Profiles on the outer ring** setting.

## Settings

Open the **Quick Wheel** feature in the launcher or the in-game menu.

| Setting | Default | What it does |
|---|---|---|
| Key | ++left-alt++ | The key you hold. Change it with the feature's key button. |
| **Profiles on the outer ring** | On | Shows your profiles around the wheel. |
| **Mouse sensitivity** | 1.0x (0.3x to 3x) | How far the pointer moves for a given mouse movement. Raise it if you have to move the mouse a long way. |

Switch the Quick Wheel feature off if you want ++left-alt++ back for something else.

## When it opens and closes

- It only opens while you're playing: not while chat, your inventory or another game screen is open, and not while the in-game menu or the HUD editor is open.
- It closes by itself if the game window loses focus, or if the menu or HUD editor opens.
- While it's open, the game doesn't see your mouse or keys, so you won't attack, place blocks or turn while you pick.
- Switching from the wheel works exactly like switching anywhere else, so the [mode gate](modes.md) still decides what may run.
