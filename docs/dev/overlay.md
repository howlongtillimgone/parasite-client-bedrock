# The overlay toolkit

Everything Parasite Client draws in the game (the HUD, toasts, the in-game menu, the Quick Wheel, the HUD editor, the splash) is Dear ImGui on the game's own swapchain. This page goes through the layers from the `Present` hook up to the HUD widgets, and ends with how to draw a new HUD item in the house style.

![The HUD in the ParasiteGames style: ink plates with a red-to-gold edge and gold corner ticks, big numbers, keystrokes, compass and toasts](../assets/screenshots/hud.jpg)

## The layers

```mermaid
flowchart TB
    P["Game calls Present"] --> O["render/Overlay<br/>ImGui on D3D12 or D3D11"]
    O --> U["ui/Ui onFrame<br/>the per-frame order"]
    U --> F["Features: Module::onHud<br/>hudBegin, hudEnd, HudText"]
    U --> S["Screens: Menu, HudEditor,<br/>QuickWheel, Splash"]
    F --> K["ui/HudKit<br/>panels, glow, keys, meters, toasts"]
    S --> K
    K --> T["ui/Theme<br/>colours, fonts, style"]
    K --> A["ui/Art<br/>embedded pictures"]
    K --> X["render/PostFx<br/>blur texture, D3D11"]
    S --> SND["ui/Sound<br/>XAudio2 effects"]
    U --> I["input<br/>menu input and blocking"]
```

| Layer | Files | In one line |
|---|---|---|
| Overlay | [`render/Overlay.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/render/Overlay.cpp) | Hooks `Present`, sets up ImGui on whichever API the game uses, draws each frame. |
| Post effects | [`render/PostFx.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/render/PostFx.cpp) | Screen effects and the frosted-glass blur (Direct3D 11 only). |
| Theme | [`ui/Theme.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/ui/Theme.cpp) | The palette, fonts, ImGui style, small widgets, and the HUD settings. |
| HudKit | [`ui/HudKit.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/ui/HudKit.cpp) | The HUD's look: panels, glow, key cells, meters, gliding numbers, toasts. |
| Art | [`ui/Art.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/ui/Art.cpp) | The emblem, smoke and veins, embedded in the DLL. |
| Sound | [`ui/Sound.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/ui/Sound.cpp) | Clicks, whooshes and chimes made in code. |
| Screens | `ui/Splash.cpp`, `ui/Menu.cpp`, `ui/HudEditor.cpp`, `ui/QuickWheel.cpp` | The full-screen parts of the overlay. |
| Input | [`client/src/input`](https://github.com/howlongtillimgone/parasite-client-bedrock/tree/main/client/src/input) | Feeds ImGui, and keeps mouse and keys from the game while a client screen is open. |

## render/Overlay

The overlay hooks `Present`, `Present1`, `ResizeBuffers`, `ResizeBuffers1` and D3D12's `ExecuteCommandLists` (see [Architecture](architecture.md#graphics)). On the first `Present` of a swapchain at least 200×150 (smaller helper swapchains are ignored), it:

1. Creates the ImGui context, once, with no `.ini` or log file.
2. Asks the swapchain for an `ID3D12Device`, then for an `ID3D11Device`, and initialises that ImGui backend.
    - **Direct3D 12** needs the game's direct command queue, which the `ExecuteCommandLists` hook has been collecting. Until it's seen, set-up quietly retries on the next frame. The overlay keeps its own command allocators, RTV and SRV heaps, command list and fence, one set per back buffer, and rebuilds them on resize.
    - **Direct3D 11** uses the device's immediate context and a render-target view of the back buffer.
3. Runs the `setup` callback (`ui::onSetup`: theme, fonts, art, sound, `input::attach`).

Every frame after that:

```cpp title="client/src/render/Overlay.cpp (onPresent, shortened)"
if (g_cb.preFrame) g_cb.preFrame();       // input::preFrame: window events to ImGui
ImGui::NewFrame();
if (g_cb.frame) g_cb.frame();             // ui::onFrame: everything the client draws
ImGui::Render();
if (g.api == Api::D3D12) render12(wantShot); else render11(wantShot);
```

On Direct3D 11 the draw order is: a copy for the Screenshot feature (without the overlay), screen effects, the blur texture (only if something asked for it this frame), the ImGui draw data, then the self-test's capture (with the overlay). On Direct3D 12 it's the screenshot copy, then the ImGui draw data.

Other entry points:

| Function | Use |
|---|---|
| `overlay::status()` | API, size, buffer count, format and FPS, for Diagnostics and the FPS item. |
| `overlay::setHidden(bool)` | Screenshot Mode: `ui::onFrame` skips the HUD and toasts while hidden. |
| `overlay::requestScreenshot()` | A PNG of the next frame without the overlay, saved on a worker thread. |
| `overlay::requestCapture(file)` | A PNG of the next frame with the overlay (self-test pictures, Direct3D 11). |
| `overlay::requestShutdown()` | On unload: the render thread releases everything and destroys the ImGui context on its next `Present`. |

If the game recreates its swapchain, the overlay notices another swapchain presenting while its own has been quiet for 1.5 seconds, tears down and starts again on the new one.

## render/PostFx

Both parts are Direct3D 11 only. `postfx::supported()` is `false` on Direct3D 12 or if the shaders didn't compile, and everything that uses them falls back gracefully.

**Screen effects.** Motion Blur, Hue Changer, Deep Fry and Upside Down add to `postfx::frameParams()` every frame (`motionBlur`, `hue`, `saturation`, `fry`, `flipX`, `flipY`). The overlay applies the result in one full-screen pass under the HUD, then clears it. A feature that stops asking leaves no trace.

**The frosted blur.** `postfx::blurTexture()` returns a quarter-size, blurred copy of the finished frame as an `ImTextureID` (a 4×4 box shrink, then a 9-tap Gaussian across and down). Calling it also tells the overlay to refresh the copy right before the HUD is drawn, so the blur is only computed on frames that use it. It returns `nullptr` when unavailable. HUD panels, the menu, the wheel and the splash draw it behind themselves. Without it (DirectX 12, or the first DirectX 11 frame) `hudkit::panel` and `hudkit::frostBackdrop` use a denser ink wash and a faint top highlight so the overlay stays readable. A DirectX 12 GPU blur is still not implemented: that path would need its own command lists, heaps and shaders, and this change leaves it alone.

## ui/Theme

[`ui/Theme.hpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/ui/Theme.hpp) holds the HUD settings the launcher's Settings → HUD page and the in-game HUD look page edit. They're saved in the `"ui"` section of `config.json`, and the launcher sends them with the [`theme` command](pipe-protocol.md#commands).

| Field | Meaning |
|---|---|
| `accent` | The accent colour, ParasiteGames red `#DC2A22` by default. |
| `hudBgAlpha`, `hudBgColour` | Panel opacity and colour (ink `#0B0809`). |
| `hudRounding` | Panel corner radius. |
| `hudShadow` | Text shadow on labels and values. |
| `uiScale` | Text scale for everything the client draws (ImGui's `FontScaleMain`); the launcher calls it HUD size. |
| `hudPreset` | `0` ParasiteGames, `1` Minimal, `2` Classic. |
| `hudBlur`, `hudAnim`, `hudAccentEdge`, `hudGlow` | Frosted panels, motion, the red-to-gold edge, the breathing glow and veins. |
| `hudNumbers` | `0` big numbers (small label over a large value), `1` inline. |
| `soundVolume` | Overlay sound effects, `0` = off. |
| `splash` | Play the splash when the client loads. |

Colours and fonts to use instead of literals:

| Function | Value |
|---|---|
| `ui::accent(alpha)` | The theme's accent (red by default) |
| `ui::gold(alpha)` | Gold `#D4A52C`, for highlights and "just changed" |
| `ui::ink(alpha)`, `ui::inkLine(alpha)` | Panel ink `#0B0809` and border `#2F2527` |
| `ui::modeColor(mode)` | Green, amber or blue for SINGLE-PLAYER, HOSTED, SERVER |
| `ui::fontRegular()`, `fontSemibold()`, `fontBold()` | Segoe UI |
| `ui::fontDisplay()` | Oswald Bold from `data\fonts\Oswald-Bold.ttf` (the launcher writes it there), or Segoe UI Bold without it |

ImGui 1.93 sizes fonts dynamically, so pass the size when you push one: `ImGui::PushFont(ui::fontDisplay(), ImGui::GetStyle().FontSizeBase * 1.45f)`. Small widgets: `ui::toggleSwitch`, `ui::textShadow`, `ui::pill`.

## ui/HudKit

Every HUD item draws through [`ui/HudKit.hpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/ui/HudKit.hpp), so changing the preset restyles them all at once.

| Function | What it does |
|---|---|
| `panel(dl, a, b, vis, accent, bgAlpha, flare, seed)` | The panel behind an item. `vis` 0..1 is how far it has faded in; `accent` −1 like the theme, 0 off, 1 on; `flare` 0..1 a gold flare; `seed` picks which edge veins grow. `Module::hudEnd()` calls it for you. |
| `glow(dl, a, b, rounding, colour, strength, breathe)` | A soft glow around a rectangle, optionally breathing. |
| `ticks(dl, a, b, vis, colour)` | Gold (or other) corner ticks on a plate. Panels, toasts, the menu and the HUD editor use them. |
| `glowOn()` | The theme's glow is on and the preset is ParasiteGames. |
| `key(dl, a, b, glow, rounding, idle, pressed, vis)` | A key cell (Keystrokes); `glow` 0..1 is how pressed it looks. |
| `meter(dl, a, b, frac, colour, vis)` | A thin bar (health, hunger, progress). |
| `glide(id, target, speed)` | A value that glides to its target (jumps when animations are off). |
| `changed(id, value)` | 1 right after the value changed, back to 0 over about half a second. |
| `ease(t)`, `animations()`, `preset()` | Easing, and the theme's motion and preset. |
| `toasts()` | Draws the notifications, above the vanilla hotbar. |
| `frostBackdrop(dl, a, b, vis)` | Full-screen frost for the menu and splash: the DirectX 11 blur when it is ready, otherwise a denser ink wash. |
| `idleHidden()` | True while playing, so idle HUD items can stay off the screen; false in the HUD editor. |

What each preset draws:

| Preset | Panel |
|---|---|
| ParasiteGames | Soft shadow, breathing red glow (gold flare on change), frosted blur, tint, top gloss, outer border, inner hairline, a red-to-gold bar along the top, gold corner ticks, a thicker red-to-gold accent edge with a light running down it, and capillaries that grow from the edge now and then. |
| Minimal | Frosted blur and a flatter tint. |
| Classic | A plain rounded box in the panel colour. |

**Toasts.** `modules::notify(text, colour)` is safe from any thread. The newest five are kept for four seconds and drawn bottom right, above the vanilla hotbar, on the foreground draw list: they slide in, stack, show a line for the time left, and new ones play a short sound. In the ParasiteGames style they use Oswald, gold corner ticks and a coloured rail.

Default HUD spots for items the player has not moved live in `defaultHudFrac()` in [`modules/Module.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/modules/Module.cpp). Saved positions still win. Unplaced items still flow so they never overlap, and they still stay out of the vanilla hotbar band.

## ui/Art

The pictures are built into the DLL. [`client/res/overlay.rc`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/res/overlay.rc) embeds five PNGs as `RCDATA`:

```text title="client/res/overlay.rc"
EMBLEM      RCDATA "emblem.png"
SMOKE_BACK  RCDATA "smoke_back.png"
SMOKE_FRONT RCDATA "smoke_front.png"
VEINS_LEFT  RCDATA "veins_left.png"
VEINS_RIGHT RCDATA "veins_right.png"
```

1. `art::init()` (render thread, once ImGui exists) starts a background thread that loads each resource with `FindResourceW` / `LoadResource` and decodes it with WIC to 32-bit RGBA (up to 4096×4096).
2. `art::frame()` (render thread, every frame) takes each decoded picture, wraps it in an `ImTextureData` and calls `ImGui::RegisterUserTexture`. The Direct3D 11 or 12 backend uploads it; `art::ready(image)` is true once its status is `ImTextureStatus_OK`.
3. Drawing helpers: `art::smoke()` (two drifting layers), `art::veins()` (creeping in from an edge), `art::edgeVeins()` (procedural capillaries for a panel, per seed), `art::emblem()`.
4. On unload, `art::release()` runs after the ImGui context is gone and frees the pictures.

To add a picture: put the PNG in `client/res`, add a line to `overlay.rc`, and add a value to `art::Image` (before `Count`) with its resource name at the same position in `kNames` in `Art.cpp`.

!!! warning "The art isn't GPL"
    The emblem, smoke and vein pictures are © ParasiteGames, all rights reserved ([`ASSETS-LICENSE.md`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/ASSETS-LICENSE.md)). A fork with its own branding must replace them.

## ui/Sound

There are no sound files. [`ui/Sound.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/ui/Sound.cpp) synthesises eight effects at 44.1 kHz on a background thread at start-up (`On`, `Off`, `Tick` and `Snap` clicks; `Open` and `Close` whooshes of filtered noise; a low `Hit`; a `Chime`) and plays them through XAudio2 (`xaudio2_9.dll`, part of Windows) with its own engine and a pool of ten voices, apart from the game's audio.

`sound::play(Sfx, gain)` works from any thread. It does nothing until the sounds are ready, when `soundVolume` is 0, or while the game isn't the window in front. `sound::shutdown()` releases everything on unload.

## The screens

| Screen | What it is |
|---|---|
| [`ui/Splash.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/ui/Splash.cpp) | About 2.4 seconds when the client loads: smoke and veins, the emblem on an ink plate, PARASITE CLIENT and a plated key hint. Any key or click skips it; it never blocks the game. `splash::play()` replays it. |
| [`ui/Menu.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/ui/Menu.cpp) | The full in-game menu (++insert++, or ++right-shift++ when the launcher isn't open). The game dims and frosts behind smoke and veins, and the panel scales in. Grouped navigation, a compact feature list and a right-hand inspector. It lists `modules::all()` by category, shows the overpowered pages only while the gate allows `OpSelf`, and edits the same `Module` objects as the launcher, so the two stay in sync. `menuTestPage` still uses the same page indices; `menuTestExpand` selects that feature in the inspector. |
| [`ui/HudEditor.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/ui/HudEditor.cpp) | The live HUD editor: drag items with snapping to edges, centre lines and other items (hold Alt for none), resize from the corner, click for an item's style, add items, move the game's own hotbar, chat, scoreboard, boss bars and titles, Ctrl+Z to undo. The backdrop uses `hudkit::frostBackdrop`, smoke and veins; the selected item gets gold ticks. Started by the launcher's `hudEdit` command, the menu or the Quick Wheel. |
| [`ui/QuickWheel.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/ui/QuickWheel.cpp) | Driven by the Quick Wheel feature (`input.quickwheel`, hold Left Alt): up to eight starred features, flick and release to switch, type to search, right-click to bind a key, an outer ring of profiles, the centre opens the HUD editor. Slots show *ON*, *OFF* or *PAUSED* in Oswald. The backdrop uses `hudkit::frostBackdrop` (DirectX 11 blur, DirectX 12 ink wash). Features switch the normal way, so the gate still decides. |

User-facing details: [The in-game menu](../using/in-game-menu.md), [HUD, editor and effects](../using/hud.md), [Quick Wheel](../using/quick-wheel.md).

## Input and blocking

The client reads input three ways, all in [`client/src/input`](https://github.com/howlongtillimgone/parasite-client-bedrock/tree/main/client/src/input):

- `input::keyDown(vk)` polls a key, `input::cps(button)` counts clicks, and `input::moveKeys()` gives game-thread features W, A, S, D, jump, sneak and sprint (zero unless you're playing).
- `input::gameplayFocus()` is true when the game is in front and its cursor is hidden: you're playing, with no chat, inventory or pause screen open. Act on your own keys only when `gameplayFocus() && !input::menuOpen()`.
- The window-procedure subclass queues mouse, wheel, key and character events, and `input::preFrame()` hands them to ImGui before each frame.

While the menu or the HUD editor is open (`input::setMenuOpen(true)`), the game must not see anything:

| Path the game reads | What the client does while a screen is open |
|---|---|
| Window messages | Mouse and key messages go to ImGui and are swallowed. Key-ups and button-ups always pass, so nothing sticks. Alt+F4 still closes the game. |
| Raw input (`WM_INPUT`, `GetRawInputData`, `GetRawInputBuffer`) | Mouse events are emptied and key presses become releases, whichever thread reads them. |
| GameInput readings | Report no mouse movement or buttons, with no jump in position when the screen closes (`input::gameinput::setBlocked`). |
| Keys already down | Released for the game when the screen opens, and pressed again when it closes if you're still holding them (`KeyFeed` in `input/InputLogic.hpp`). |
| Cursor | Released from the game's clip and centred once; the game's own `SetCursorPos` calls are ignored. The game's clip is put back afterwards. |

The Quick Wheel blocks the GameInput readings and the keys (`setWheelBlocked`) and reads the raw mouse motion itself, so it can follow a flick while the game stays still.

## Drawing a new HUD item in the house style

1. Make it a feature (see [Writing a feature](writing-a-feature.md)) and call `addHudStyle()` in the constructor, so the user can size and restyle it.
2. Draw inside `hudBegin(defaultFrac)` ... `hudEnd()` in `onHud()`. Always call `hudEnd()`.
3. Use `hud::labelValue()` for "LABEL value", with `flash = true` for values worth noticing when they change, and `hud::glide()` for counters.
4. For your own shapes, use `ImGui::GetWindowDrawList()`, size things from `ImGui::GetFontSize()` (it follows the item's Size setting), take colours from `ui::accent()` and `ui::gold()`, and multiply alpha by `ImGui::GetStyle().Alpha` so the fade in and out works. Reserve the space with `ImGui::Dummy()` so the panel fits.
5. Respect the theme: no motion when `hudkit::animations()` is off, glow only when `hudkit::glowOn()`.

For example, a label with a gold bar under it:

```cpp title="An onHud() with a meter"
void onHud() override {
    if (hudBegin(ImVec2(0.006f, 0.40f))) {
        hud::labelValue("PROGRESS", std::format("{:.0f}%", m_frac * 100.f), ui::accent(), true);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetFontSize() * 6.f, h = ImGui::GetFontSize() * 0.3f;
        ui::hudkit::meter(dl, p, ImVec2(p.x + w, p.y + h), m_frac, ui::gold(), ImGui::GetStyle().Alpha);
        ImGui::Dummy(ImVec2(w, h));
    }
    hudEnd();
}
```

Drawing on the world rather than in a panel (boxes, lines, labels at a 3D position) uses [`render/Draw3D.hpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/render/Draw3D.hpp) or `sdk::world::project()` on `ImGui::GetBackgroundDrawList()`, with the camera captured each frame by the `preRenderUpdate` hook.
