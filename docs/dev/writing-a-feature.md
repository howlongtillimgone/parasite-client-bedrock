# Writing a feature

Every feature in Parasite Client is a small C++ class derived from `Module`. This page explains the Module API, walks through a complete new HUD feature from the first line to the docs catalogue, and ends with a checklist.

## How a feature fits in

A feature is one object, created once at start-up by the registry and owned by the [`ModuleManager`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/modules/ModuleManager.cpp). The manager:

- loads and saves its state in `data\config.json`, keyed by the feature's id;
- switches it off when the [mode gate](architecture.md#the-mode-gate) no longer allows it, or when its game data goes missing;
- handles its key bind (toggle, hold or one-press);
- calls its callbacks on the render thread (`onFrame`, `onHud`) and the game's threads (`onPlayerTick`, `onHostServerTick`, `onPlayerTickInactive`).

You don't write any UI for the launcher or the in-game menu: the launcher builds the feature's card, and the in-game menu builds its row and inspector, from the feature object itself.

## The Module API

Everything is in [`client/src/modules/Module.hpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/modules/Module.hpp).

### Constructor

```cpp title="client/src/modules/Module.hpp"
Module(std::string id, std::string name, std::string description, Category category, gate::Scope scope);
```

| Argument | Rules |
|---|---|
| `id` | Lower-case `group.name`, for example `hud.fps` or `move.fly`. It's the key in `config.json`, profiles, pipe commands and the server-rules list, so don't rename it once released: saved settings would be lost. |
| `name` | Shown on launcher cards, in-game rows, toasts and the HUD editor. |
| `description` | One or two plain sentences for the launcher card, the in-game inspector and the generated catalogue. |
| `category` | `Hud`, `View` (shown as "Visuals"), `Input`, `Chat`, `Extras` for safe features; `Movement`, `Vision`, `World`, `Combat` for overpowered ones. |
| `scope` | Where it may run: `gate::Scope::QoL`, `OpSelf`, `OpSolo` or `Restricted`. See [scopes](architecture.md#the-mode-gate). |

!!! warning "Pick the scope honestly"
    `QoL` means fair on any server: client-side only, and nothing a popular legit client wouldn't offer. Anything that gives an advantage over other players or changes the world is `OpSelf` (your worlds) or `OpSolo` (alone in your world). Features some servers ban but most allow are `Restricted`, so the server-rules list can pause them. When in doubt, choose the stricter scope. Reviewers will ask.

The category lists are fixed in several places (the `Category` enum and `categoryName()`, the launcher's `FeaturesPage`, the in-game menu's pages and `tools/docs/gen_features.py`), so use an existing category rather than adding one.

### Settings

Call these in the constructor. Each returns a reference to the live value; keep a pointer to it.

| Call | Setting | Shown as |
|---|---|---|
| `addBool(id, label, def, help = "")` | `bool` | A switch |
| `addFloat(id, label, def, min, max, format = "%.1f", help = "")` | `float`, clamped to `min..max` | A slider; `format` is a printf format such as `"%.0f blocks"` |
| `addInt(id, label, def, min, max, help = "")` | `int`, clamped | A slider |
| `addColor(id, label, def, help = "")` | `ImVec4` RGBA | A colour picker |
| `addText(id, label, def, maxLen = 256, help = "")` | `std::string`, cut to `maxLen` | A text box |
| `addChoice(id, label, choices, def, help = "")` | `int` index into `choices` | A row of buttons |
| `addHudStyle()` | Six `style.*` settings | Size, background, label colour, accent edge, layout. For features that draw a HUD item. |

Settings are stored in a `std::deque`, so the references stay valid as you add more. Values coming from `config.json`, profiles or the launcher are clamped to their range before your code sees them. Setting ids only need to be unique within the feature.

### What a feature can override

| Member | Default | Use it for |
|---|---|---|
| `available()` / `unavailableReason()` | `true` | Return `false` while game data you need is missing (a hook, a signature, your player). The feature is greyed out with the reason, and switched off if it was on. |
| `isAction()` / `onAction()` | `false` | One-press features (Screenshot, Add Waypoint): the key calls `onAction()` instead of toggling. |
| `alwaysOn()` | `false` | Features with no off switch (the mode badge). |
| `holdKey()` | `false` | The manager doesn't toggle on the key; you read `key()` yourself while held (Zoom, Freelook, Quick Wheel). |
| `rememberEnabled()` | `true` | Return `false` if a safe feature should start off every time. Overpowered features never remember being on, whatever this says. |
| `onEnable()` / `onDisable()` | — | Called when the switch changes. |
| `onPause()` | — | `Restricted` features only: the server's rules stopped it while it stays switched on. Undo anything it changed. |
| `onFrame()` | — | Render thread, every frame while enabled and permitted. |
| `onHud()` | — | Render thread, while enabled and the overlay is visible. Draw your HUD item here. |
| `onMenuExtra()` | — | Extra ImGui controls under your settings, in the in-game menu only (the launcher doesn't show them). |
| `onPlayerTick(PlayerTick&)` | — | Game thread, inside your client player's tick, before its movement step. Only while enabled, permitted and available. |
| `onHostServerTick(PlayerTick&)` | — | Game thread, your player on the in-game server (your own worlds only). Called before and again after the game's own movement step. |
| `onPlayerTickInactive(PlayerTick&)` | — | Every player tick while the feature is off or not allowed: put back what you changed. Also called when you leave a world or the client unloads. |

And the protected helpers:

| Helper | What it does |
|---|---|
| `setDefaultKey(vk)` | The key a new install starts with, a Windows virtual-key code (`'F'`, `VK_LMENU`). The user can change it; Right Shift and Insert are reserved. |
| `setDefaultEnabled(true)` | On by default on a fresh install. Safe features only. |
| `hudBegin(defaultFrac, background = true)` / `hudEnd()` | Open and close the feature's HUD window. See [Drawing a HUD item](#drawing-a-hud-item). |

`PlayerTick` (in [`sdk/GameData.hpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/sdk/GameData.hpp)) gives you your player's components for that one call: `stateVector()` (position, previous position, motion), `rotation()`, `fallDistance()`, `maxAutoStep()`, `onGround()`, `abilities()`, `movementAbilities()`, `gameType()`, and `server()` (client side or in-game server side). Pointers are only valid during the call. When `offThread()` is true (leaving a world, unloading), only write plain values: never call into the game.

## A worked example: Session Timer

A safe HUD item that shows how long you've been in the current world or on the current server.

### 1. Write the feature

Create a new file. Safe features go in `client/src/modules/qol/`, overpowered ones in `client/src/modules/op/`. The C++ project compiles every `.cpp` under `client/src` automatically, so there's no project file to edit.

```cpp title="client/src/modules/qol/SessionTimer.cpp"
// Session Timer: how long you've been in this world or on this server.
#include "pch.hpp"   // (1)!
#include "modules/Registry.hpp"
#include "modules/HudText.hpp"
#include "gate/ModeGate.hpp"

namespace pc::features {
namespace {

class SessionTimer final : public Module {
public:
    SessionTimer() : Module("hud.session", "Session Timer", "How long you've been in this world or on this server.",
                            Category::Hud, gate::Scope::QoL) {   // (2)!
        addHudStyle();
        m_hundredths = &addBool("hundredths", "Show hundredths", false);
        m_from = &addChoice("from", "Count from", { "Joining a world or server", "Switching it on" }, 0);
    }

    void onEnable() override { m_since = GetTickCount64(); }

    // Render thread, every frame while enabled.
    void onFrame() override {
        if (*m_from == 1) return;                                   // counts from switching it on
        const bool inWorld = gate::snapshot().signals.inWorld == gate::Tri::Yes;
        if (!inWorld) m_since = 0;                                  // left: start again next time
        else if (!m_since) m_since = GetTickCount64();              // joined: start now
    }

    // Render thread, while enabled and the overlay is visible.
    void onHud() override {
        if (hudBegin(ImVec2(0.006f, 0.30f))) {   // (3)!
            const double seconds = m_since ? (GetTickCount64() - m_since) / 1000.0 : 0.0;
            hud::labelValue("SESSION", hud::mmss(seconds, *m_hundredths), ui::accent());
        }
        hudEnd();   // (4)!
    }

private:
    bool* m_hundredths;
    int* m_from;
    uint64_t m_since = 0;
};

} // namespace

std::unique_ptr<Module> makeSessionTimer() { return std::make_unique<SessionTimer>(); }

} // namespace pc::features
```

1. The client uses a precompiled header: every `.cpp` in `client/src` starts with `#include "pch.hpp"`. It brings in Windows, Direct3D, the standard library and `imgui.h`.
2. Keep the id, name and description as plain string literals in this call: [`tools/docs/gen_features.py`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/tools/docs/gen_features.py) reads them straight from the source.
3. The default position, as fractions of the screen (left edge, 30% down). Items left at their default spot flow down past the ones above them so they never overlap; once the user moves it, the position is saved in `config.json`.
4. Always call `hudEnd()`, even when `hudBegin()` returned `false`: it closes the ImGui window that `hudBegin()` opened.

Both callbacks run on the render thread, so `m_since` needs no locking. A feature that reads something in `onPlayerTick` and draws it in `onHud` would need an atomic or a mutex.

### 2. Register it

Declare the factory with the others in [`modules/Registry.hpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/modules/Registry.hpp):

```cpp title="client/src/modules/Registry.hpp" hl_lines="4"
namespace pc::features {
    std::unique_ptr<Module> makeModeBadge();
    std::unique_ptr<Module> makeFps();
    std::unique_ptr<Module> makeSessionTimer();
    // ...
```

and create it in [`modules/Registry.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/modules/Registry.cpp). The position in `createAll()` is the order in the launcher, the in-game menu, and the HUD's default flow:

```cpp title="client/src/modules/Registry.cpp" hl_lines="5"
    // HUD (QoL)
    v.push_back(features::makeModeBadge());
    v.push_back(features::makeFps());
    // ...
    v.push_back(features::makeSessionTimer());
```

Files that hold a group of features use one `addXxx(std::vector<std::unique_ptr<Module>>&)` function instead (see `addHudInfo` in [`qol/HudInfo.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/modules/qol/HudInfo.cpp)). Adding your class to an existing group works just as well.

### 3. Build and try it

```powershell
.\build.ps1
```

Then **Reload client** in the launcher. Without any other changes:

- **The launcher** lists Session Timer on the Features page under HUD, with its switch, key button, star and settings, including the six HUD style settings. It reads all of this from the client's [state](pipe-protocol.md#the-state-reply) over the pipe.
- **The in-game menu** (++insert++) lists the same feature on its HUD page; selecting it opens the inspector, with the style settings grouped under "Look on the HUD".
- **The live HUD editor** can drag, resize and restyle it, because it draws through `hudBegin()` and called `addHudStyle()`.
- **The Quick Wheel** offers it once it's starred.

### 4. Regenerate the catalogue

The [feature catalogue](../using/features.md) is generated from the source, and CI fails if it's stale:

```bash
python tools/docs/gen_features.py
```

Commit the updated `docs/using/features.md` with your code. Never edit it by hand.

## Drawing a HUD item

Use `hudBegin()` / `hudEnd()` and the helpers in [`modules/HudText.hpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/modules/HudText.hpp) so your item matches every other one and follows the user's HUD style:

| Helper | What it draws |
|---|---|
| `hud::labelValue(label, value, labelColour, flash = false)` | "LABEL value" in the HUD style: a small label over a big number, or inline, depending on the theme and the item's Layout setting. With `flash`, the label lights up gold and the panel flares when the value changes. |
| `hud::glide(key, value)` | A number that glides to its new value instead of jumping (FPS uses it). |
| `hud::text(s, colour, font = nullptr)` | Text with the theme's shadow. |
| `hud::mmss(seconds, hundredths = false)` | `m:ss` or `m:ss.cc`. |
| `hud::col(colour, alpha)` | An `ImU32` with extra alpha. |

`hudBegin()` handles the fade and slide when the item is switched on and off, the saved position, the item's size and label colour, and leaves room for the panel; `hudEnd()` draws the panel underneath (frosted blur, accent edge, glow) through `ui::hudkit`. For custom drawing inside the item, use `ImGui::GetWindowDrawList()` and the pieces described in [The overlay toolkit](overlay.md). For drawing on the world (boxes, lines), use `ImGui::GetBackgroundDrawList()` with `draw3d` or `sdk::world::project`.

## Changing the game: per-frame requests

Most safe features never touch game memory. They fill a request for this frame, and the hooks apply it:

```cpp title="client/src/modules/qol/CameraFeatures.cpp"
void onFrame() override {
    const float target = held(key()) ? 1.f / *m_factor : 1.f;
    // ... smoothing ...
    cam::frameRequests().fovMultiplier *= m_cur;
    if (*m_mouse) input::gameinput::frameTweaks().mouseScale *= std::pow(m_cur, 0.8f);
}
```

The UI commits camera, render, screen-effect and input requests once per frame and then clears them, so when your feature is switched off (or paused, or the gate drops it) it simply stops asking, and there's nothing to undo. Prefer this pattern whenever a request struct exists: `sdk::camera::frameRequests()`, the requests in `sdk/Render.hpp`, `postfx::frameParams()` and `input::gameinput::frameTweaks()`.

## Overpowered features

Overpowered features follow the same API with three extra rules.

**Re-check the gate on the thread that acts.** The manager only calls `onPlayerTick` when the gate allows the feature, but the mode can drop at any moment (leaving the world or a server join set it to SERVER straight away, from another thread). Check `gate::allows(scope())` again immediately before every change, as every existing feature does. From [`op/Movement.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/modules/op/Movement.cpp):

```cpp title="client/src/modules/op/Movement.cpp"
class OpModule : public Module {
public:
    using Module::Module;
    bool available() const override { return sdk::playerDataValid(); }
    std::string unavailableReason() const override { return "waiting for your player's game data (join a world)"; }
protected:
    bool allowed() const { return gate::allows(scope()); }   // checked again on the game thread
};
```

```cpp title="client/src/modules/op/Movement.cpp (Fly, shortened)"
void onPlayerTick(sdk::PlayerTick& t) override { apply(t, 0); }
void onHostServerTick(sdk::PlayerTick& t) override { apply(t, 1); }

void apply(sdk::PlayerTick& t, int side) {
    if (!allowed()) return;
    uint8_t* a = t.abilities();
    if (!a || !sdk::abilities::stillValid(a, 1464)) return;
    // ... remember the game's own values once, then set "may fly", "flying" and the fly speed ...
}
```

Drawing-only features do the same in `onHud`: Mob ESP starts with `if (!gate::allows(scope())) return;`.

**Put everything back.** Remember the game's own values before you change them, and restore them in `onPlayerTickInactive`, which runs every tick while the feature is off or not allowed, and once more when you leave the world or unload. Do it for both sides (`t.server()`) if you change both.

**Never on by default.** Don't call `setDefaultEnabled(true)` on an overpowered feature. They always start off when the client loads.

!!! danger "No exceptions to the gate"
    Don't add settings, keys, build flags or pipe commands that let an overpowered feature run in SERVER mode, skip the re-check, or make the gate trust a signal it can't confirm. Pull requests that do are closed. See [Architecture](architecture.md#the-mode-gate).

## Adding tests

- **The in-game self-test covers you automatically.** Its last step switches every feature on, lets it run for 8 frames, checks it stayed on, and switches it back. It skips one-press and always-on features, overpowered features the gate doesn't allow at that moment, and a short list in `skipFeature()` in [`test/GameTest.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/test/GameTest.cpp). Add your id to that list if the feature acts outside the game (another program, a chat message to other people) or breaks blocks or hits mobs around you.
- **Check the effect, if you can.** Add a step to `buildSteps()` in the same file. A step is a group, a name, a number of frames, and `begin` / `each` / `end` callbacks; record results with `check(ok, group, name, detail)`, and take a picture with `shot("name")`. The Tab List step is a small example.
- **Gate or server-rules logic** lives in `gate/GateLogic.hpp` and `gate/ServerRulesLogic.hpp`. Any change there needs `CHECK`s in [`tests/src/GateTests.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/tests/src/GateTests.cpp), and the exhaustive test must still pass.

How to run them: [Testing](testing.md).

## Checklist

- [ ] The file is in `client/src/modules/qol/` (safe) or `client/src/modules/op/` (overpowered) and starts with `#include "pch.hpp"`.
- [ ] The constructor passes the id, name and description as string literals, an existing `Category`, and the right `gate::Scope`.
- [ ] The id is new, lower-case `group.name`, and won't change.
- [ ] Settings are added in the constructor, with pointers kept to their values.
- [ ] `available()` and `unavailableReason()` say when game data is missing.
- [ ] Changes to the game go through per-frame requests where one exists; anything else is undone in `onDisable`, `onPause` or `onPlayerTickInactive`.
- [ ] Overpowered: `gate::allows(scope())` is checked right before every change, on the thread that makes it; no `setDefaultEnabled(true)`.
- [ ] Data shared between `onPlayerTick` and `onFrame` / `onHud` is atomic or locked.
- [ ] HUD items use `hudBegin()` / `hudEnd()` (with `hudEnd()` always called), `addHudStyle()`, and the `hud::` helpers.
- [ ] The factory is declared in `Registry.hpp` and created in `Registry.cpp` (or added to a group function).
- [ ] `python tools/docs/gen_features.py` was run and `docs/using/features.md` is committed.
- [ ] `.\build.ps1` passes, including the gate tests.
- [ ] `ParasiteLauncher.exe --gametest` passes in your own single-player world.
- [ ] The feature shows correctly in the launcher and the in-game menu, greys out with a clear reason when its data is missing, and (if overpowered) disappears on the [local test server](testing.md#local-server-testing).
