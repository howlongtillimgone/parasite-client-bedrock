# Architecture

This page is the big picture: what the parts of Parasite Client are, how the client gets into Minecraft and starts, which game and system functions it hooks and why, which thread runs what, and how the mode gate keeps overpowered features out of other people's games.

## The pieces

| Part | Where | What it is |
|---|---|---|
| Launcher | [`launcher/`](https://github.com/howlongtillimgone/parasite-client-bedrock/tree/main/launcher) | `ParasiteLauncher.exe`, a WPF app on .NET Framework 4.7.2. Finds Minecraft, injects the client, shows the full menu, and talks to the client over a pipe. |
| Client | [`client/`](https://github.com/howlongtillimgone/parasite-client-bedrock/tree/main/client) | `ParasiteClient.dll`, C++ loaded into `Minecraft.Windows.exe`. Hooks the game, runs the features, draws the HUD and the in-game menu with Dear ImGui. |
| Shared code | [`common/`](https://github.com/howlongtillimgone/parasite-client-bedrock/tree/main/common) | The JSON reader/writer and the pipe constants (`Ipc.hpp`) used by the client. |
| Pipe | `\\.\pipe\ParasiteClient_<pid>` | Local named pipe, one per game process. JSON requests and replies. See [Pipe protocol](pipe-protocol.md). |
| Data folder | `data\` at the repo root | Settings, profiles, logs, screenshots and the copy of the DLL the game loads. Not in git. |

```mermaid
flowchart LR
    subgraph PC["Your PC"]
        L["ParasiteLauncher.exe<br/>WPF, .NET Framework 4.7.2"]
        D[("data folder<br/>config, profiles, logs")]
        subgraph MC["Minecraft.Windows.exe"]
            DLL["ParasiteClient.dll<br/>features, gate, overlay"]
            G["Game code<br/>ticks, camera, chat, UI"]
            SC["DXGI swapchain"]
        end
    end
    L -->|"LoadLibraryW on a remote thread"| DLL
    L <-->|"named pipe, JSON"| DLL
    L -->|"unload event"| DLL
    DLL -->|"MinHook detours"| G
    DLL -->|"overlay drawn in Present"| SC
    DLL <--> D
    L <--> D
```

The client is the authority. The launcher only asks: every request goes through the same checks inside the game as a key press would, so a launcher (or any other program) can't switch on something the [mode gate](#the-mode-gate) forbids.

## Getting into the game

### The launcher side

The launcher's background loop ([`launcher/Core/Worker.cs`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/launcher/Core/Worker.cs)) runs every half second:

1. `Game.Locate()` ([`Game.cs`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/launcher/Core/Game.cs)) looks for a `Minecraft.Windows` process, reads the exe's file version, and checks whether a module whose name starts with `parasiteclient` is loaded (the client is in) and whether `dxgi.dll` plus `d3d11.dll` or `d3d12.dll` are loaded (graphics are up).
2. With auto-inject on (or after **Launch Minecraft & inject**), it waits until the window and graphics have been ready for 4 seconds, then injects once. It never retries automatically for the same game process. **Inject into Minecraft** only needs the window.
3. `Injector.PrepareDll()` copies `ParasiteClient.dll` from next to the launcher to `data\runtime\ParasiteClient-<yyyyMMdd-HHmmss>.dll` and deletes older copies (a copy the game still has loaded can't be deleted, which is fine). The game never locks your build output, so you can rebuild while it runs. It also writes `data\fonts\Oswald-Bold.ttf` for the HUD if it isn't there.
4. `Injector.Inject()` ([`Injector.cs`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/launcher/Core/Injector.cs)) does the classic `LoadLibraryW` injection: `OpenProcess`, `VirtualAllocEx` + `WriteProcessMemory` for the UTF-16 path, `CreateRemoteThread` at `kernel32!LoadLibraryW`, then waits up to 20 seconds. An exit code of 0 means the game refused the DLL.

The launcher's manifest never asks for administrator rights: Minecraft runs as you, so injecting does too.

### The client side

[`client/src/dllmain.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/dllmain.cpp) keeps `DllMain` tiny (it runs under the loader lock):

```cpp title="client/src/dllmain.cpp"
if (reason == DLL_PROCESS_ATTACH) {
    DisableThreadLibraryCalls(module);
    const std::wstring name = L"Local\\ParasiteClient_" + std::to_wstring(GetCurrentProcessId());
    g_instanceMutex = CreateMutexW(nullptr, FALSE, name.c_str());
    if (!g_instanceMutex || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (g_instanceMutex) CloseHandle(g_instanceMutex);
        return FALSE;   // already injected
    }
    g_self = module;
    HANDLE t = CreateThread(nullptr, 0, &mainThread, nullptr, 0, nullptr);
    if (t) CloseHandle(t);
}
```

The named mutex means one client per game process: a second injection fails `LoadLibraryW`, and the launcher reports "already injected". Everything else happens on `mainThread`, in this order:

| Step | Call | What it does |
|---|---|---|
| 1 | `paths::init`, `log::init` | Finds the data folder (the parent of `data\runtime`, or the repo root's `data` when loaded from the build folder) and starts `data\logs\client.log` (the previous run becomes `client.prev.log`). |
| 2 | `game::init` | Reads the game's file version, base address and the `.text`, `.rdata` and `.data` ranges. Logs a warning if the version isn't `PC_TESTED_GAME_VERSION` (1.26.71.1). |
| 3 | `config::load` | Reads `data\config.json`. |
| 4 | `hooks::init` | Starts MinHook. If this fails the client unloads straight away. |
| 5 | `gate::init` | Starts the world-file scan thread (gate signal 1). |
| 6 | `net::init` | Hooks the socket functions (gate signal 3, ping, server names). |
| 7 | `rules::init` | Loads `data\server-rules.json` or writes the starting list. An unreadable file is renamed to `server-rules.unreadable-<time>.json` first, never written over. |
| 8 | `sdk::init` | Scans every signature, hooks the game's ticks, then installs the camera, chat, gameplay, game UI and render hooks. |
| 9 | `modules::init` | Creates every feature ([`modules/Registry.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/modules/Registry.cpp)) and loads its saved state. |
| 10 | `overlay::install` | Finds and hooks `Present`, `ResizeBuffers` and D3D12 `ExecuteCommandLists`. If this fails the client unloads. |
| 11 | `ipc::start` | Starts the pipe thread for the launcher. |

Then the main thread just waits for an unload request (see [Unload and reload](#unload-and-reload)). Nothing is drawn yet: the overlay starts on the game's next `Present`.

```mermaid
sequenceDiagram
    autonumber
    participant W as Launcher worker
    participant G as Minecraft process
    participant M as Client main thread
    participant R as Game render thread
    participant P as Client pipe thread
    W->>W: window and graphics ready for 4 s
    W->>W: PrepareDll copies the DLL to the data/runtime folder
    W->>G: OpenProcess, VirtualAllocEx, WriteProcessMemory with the path
    W->>G: CreateRemoteThread at LoadLibraryW
    G->>G: DllMain takes the instance mutex
    G-->>M: CreateThread(mainThread)
    G-->>W: LoadLibraryW returns the module handle
    M->>M: paths, log, game info, config.json
    M->>M: MinHook, gate, socket hooks, server rules
    M->>M: sdk::init scans signatures and hooks the game
    M->>M: modules::init creates the features
    M->>M: overlay::install hooks Present and ResizeBuffers
    M->>P: ipc::start
    R->>R: next Present creates the ImGui context on D3D12 or D3D11
    R->>R: ui::onSetup loads theme, fonts, art, sound, input
    R->>R: ui::onFrame draws the first frame
    W->>P: ClientLink connects and asks for the state
    P-->>W: state JSON
```

## Hooks

All detours go through a thin MinHook wrapper, [`core/Hooks.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/core/Hooks.cpp). Each hook has a name for the log, and `hooks::removeAll()` takes every one out on unload.

```cpp title="client/src/core/Hooks.hpp"
// Creates and enables a hook. `original` receives the trampoline.
bool create(const char* name, void* target, void* detour, void** original);
void removeAll();
```

Targets come from three places:

- **Game functions** found by byte signature (see [Signatures and game updates](signatures.md)). A missing signature means no hook, and the features that need it are greyed out.
- **Interfaces the client creates itself** (a throwaway DXGI swapchain, its own GameInput instance of the version the game uses), whose vtables point at the same code the game uses.
- **Exported system functions** in `user32.dll` and `ws2_32.dll`.

### Game functions

| Hooked function | File | Why |
|---|---|---|
| `Player::tickWorld` | [`sdk/GameData.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/sdk/GameData.cpp) | The game-thread heartbeat. Tells your client player apart from your player on the in-game server and from everyone else, feeds the gate, collects stats, and runs `onPlayerTick` / `onHostServerTick`. |
| `ServerLevel::_subTick` | `sdk/GameData.cpp` | Gate signal 2: an in-game server is ticking in this process. Only counted. |
| `ClientInstance::requestLeaveGame` | `sdk/GameData.cpp` | Puts the game's own values back while the world still exists, and drops the gate to SERVER at once. |
| `LevelRendererPlayer::preRenderUpdate` | [`sdk/World.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/sdk/World.cpp) | Camera origin and frustum each frame, for drawing on top of the world (ESP, waypoints, chunk borders). |
| `GameMode::getPickRange` | `sdk/World.cpp` | Reach. |
| `GameMode::continueDestroyBlock` | `sdk/World.cpp` | Instant Break. |
| `GameMode::attack`, `SurvivalMode::attack` | [`sdk/Combat.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/sdk/Combat.cpp) | Read-only: your hits, for the combo and reach counters. Taken from vtable slot 15 at a fixed address, so only on the tested game version. |
| `LevelRendererPlayer::getFov` | [`sdk/Camera.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/sdk/Camera.cpp) | Zoom and FOV changer. |
| `VanillaCameraAPI::getPlayerViewPerspective` | `sdk/Camera.cpp` | Perspective, Freelook, Snap Look, Auto Perspective. |
| `VanillaCamera::updatePlayerFromCamera`, `CameraDirectLook::applyLook` | `sdk/Camera.cpp` | Freelook: the camera turns, your player doesn't. |
| `CameraBob::applyHurtBob`, `CameraBob::applyViewBob` | `sdk/Camera.cpp` | No Hurt Cam, Minimal View Bobbing. |
| `OverworldDimension::getTimeOfDay`, `Dimension::getTimeOfDay` | `sdk/Camera.cpp` | Time Changer (what you see only). |
| `Weather::tick` | `sdk/Camera.cpp` | Weather Changer (what you see only). |
| `OverworldDimension::getBrightnessDependentFogColor`, `Dimension::getBrightnessDependentFogColor` | `sdk/Camera.cpp` | Fog Colour. |
| `GuiData::_displayMessage` | [`sdk/Chat.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/sdk/Chat.cpp) | Reads every line that reaches your chat. |
| `MinecraftGame::update` | `sdk/Chat.cpp` | Remembers the game object that owns the chat client, so lines can be sent the way the chat box sends them (signed chat). |
| `ClientNetworkHandler::handle(DeathInfoPacket)` | `sdk/Chat.cpp` | Death Logger. |
| `ServerPlayer::knockback` | [`sdk/Gameplay.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/sdk/Gameplay.cpp) | No Knockback (your player on the in-game server). |
| `GameMode::continueBuildBlock` | `sdk/Gameplay.cpp` | Fast Place. |
| `GuiData::_addToMessageList` | [`sdk/GameUi.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/sdk/GameUi.cpp) | Chat Timestamps. |
| `HudScreenController::tick` | `sdk/GameUi.cpp` | Refreshes the chat after Clear Chat. |
| `HudSidebar::isSidebarVisible` | `sdk/GameUi.cpp` | Clear Scoreboard. |
| `ScreenView::setupAndRender` | `sdk/GameUi.cpp` | Movable Vanilla HUD. |
| `ContainerScreenController::tick`, `_handleTakeAll`, `_handlePlaceAll`, `_handlePlaceOne`, `_onContainerSlotHovered` | `sdk/GameUi.cpp` | Java Inventory Hotkeys and Inventory Lock. |
| `Camera::getActiveCameraComponent`, `LevelRendererPlayer::setupRenderCamera` | [`sdk/Render.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/sdk/Render.cpp) | Freecam: where the picture is drawn from. |
| `LevelRendererPlayer::renderHitSelect`, `MeshHelpers::renderMeshImmediately` (two variants), `OutlineEdgeBuilder` | `sdk/Render.cpp` | Block Outline colour and thickness. |
| `ItemInHandRenderer::renderItem` | `sdk/Render.cpp` | View Model and Item Physics. |
| `Mob::getCurrentSwingDuration` | `sdk/Render.cpp` | Swing Animation. |
| `ParticleListener::addParticle` | `sdk/Render.cpp` | More Particles. |
| `LevelRendererCamera::renderSky`, `WeatherRenderer::render`, `ParticleRenderer::render` (two variants), `BatchedActorRenderer::render`, `ActorRenderDispatcher::renderBatched`, `ItemInHandRenderer::render` | `sdk/Render.cpp` | Render Options: skip drawing the sky, rain and snow, particles, entities or your hand. |

Some signatures aren't hooked but called (sending chat and commands, using and selecting items, reading item damage, moving UI controls) or only used as addresses (a caller check, an instruction to verify). One is a small code patch: Hurt Colour rewrites the displacement of the instruction that loads the hurt colour so it reads the client's own buffer, and `sdk::render::shutdown()` puts it back.

### Graphics

[`render/Overlay.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/render/Overlay.cpp) creates a hidden 256×256 window with a throwaway swapchain on a D3D12 queue and another on a D3D11 device, reads the vtables, and hooks:

| Hooked function | Why |
|---|---|
| `IDXGISwapChain::Present`, `IDXGISwapChain1::Present1` | Draws the overlay on every frame the game presents. |
| `IDXGISwapChain::ResizeBuffers`, `IDXGISwapChain3::ResizeBuffers1` | Releases the overlay's back-buffer views before the game resizes, rebuilds them after. |
| `ID3D12CommandQueue::ExecuteCommandLists` | Captures the game's direct command queue, so the D3D12 overlay can submit its own commands on it. |

When the D3D11 and D3D12 implementations are the same function, only one hook is made. More in [The overlay toolkit](overlay.md).

### Input

| Hook | Where | Why |
|---|---|---|
| Window procedure subclass of the game window (and its root window) | [`input/Input.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/input/Input.cpp) | Feeds mouse and keys to ImGui, swallows them while the menu is open (Alt+F4 still works), counts clicks for CPS. Also gives the game extra key messages for keys a feature holds (Toggle Sprint, Toggle Sneak, Safe Walk) and keeps back the ones it hides (Freecam, Quick Wheel). |
| `user32!ClipCursor`, `SetCursorPos`, `SetPhysicalCursorPos` | `input/Input.cpp` | Keeps the cursor free and un-centred while a client screen is open; puts the game's cursor clip back afterwards. |
| `user32!GetRawInputData`, `GetRawInputBuffer` | `input/Input.cpp` | While a client screen is open, empties raw mouse events and turns key presses into releases. |
| `IGameInputReading::GetMouseState`, `GetKeyCount`, `GetKeyState` | [`input/GameInputBlock.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/input/GameInputBlock.cpp) | Minecraft (GDK) reads the mouse through GameInput. Blocks it while the menu or Quick Wheel is open, and applies the mouse features (sensitivity, mouse wheel, CPS limit). Each GameInput version has its own functions, so the client looks up which one the game uses, and checks the reading's layout on its own instance of that version before hooking anything. |

### Network (read-only)

[`net/Net.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/net/Net.cpp) hooks Windows socket functions, so it doesn't depend on the game version. Packets are only read; nothing is changed or sent.

| Hooked function | Why |
|---|---|
| `ws2_32!sendto`, `WSASendTo` | Spots RakNet "open connection" requests: gate signal 3, "joined a server". If these hooks fail, the gate stays in SERVER. |
| `ws2_32!recvfrom`, `WSARecvFrom` | Ping to the server, and server-side disconnects for Auto-Reconnect. |
| `ws2_32!getaddrinfo`, `GetAddrInfoW` | The host name the game looked up, so server rules and waypoints can name the server. |

## Threads

The client never creates a game loop of its own. Its code runs on the game's threads, inside hooks, plus a few small helper threads.

| Thread | What runs there |
|---|---|
| **Render thread** (the game's thread that calls `Present`) | The whole UI and every per-frame feature callback: `onFrame`, `onHud`, the gate's `update()`, pipe commands, the menu, the HUD editor, config saves. |
| **Game threads** (inside `Player::tickWorld`) | `onPlayerTick` for your client player, `onHostServerTick` for your player on the in-game server, and `onPlayerTickInactive` for both. About 20 times a second each. |
| Client main thread | Start-up, then waits for an unload request and runs the shutdown. |
| Pipe thread | Reads launcher requests, answers `state` from a cached copy, queues everything else for the render thread. |
| World-file scan thread | Gate signal 1, every half second. |
| Short-lived helpers | Signature scan workers (start-up), picture decoding, building the sound effects, writing PNGs, bringing the launcher to the front. |

```mermaid
flowchart TB
    subgraph RT["Render thread: every Present"]
        direction TB
        A1["input::preFrame<br/>window events to ImGui"] --> A2["ImGui::NewFrame"]
        A2 --> B1["ipc::process<br/>apply queued launcher commands, refresh the state"]
        B1 --> B2["modules::frame<br/>gate::update, rules::update,<br/>enforce scopes, key binds, onFrame"]
        B2 --> B3["gametest::frame"]
        B3 --> B4["commit frame requests<br/>input tweaks, camera, render"]
        B4 --> B5["modules::hud runs onHud<br/>toasts"]
        B5 --> B6["HUD editor, in-game menu, splash"]
        B6 --> B7["config::tick"]
        B7 --> A3["ImGui::Render, then draw<br/>D3D11 adds screen effects and blur"]
    end
    subgraph GT["Game threads: each player tick"]
        direction TB
        C0["Player::tickWorld hook"] --> C1{"Which player?"}
        C1 -->|"your client player"| C2["stats and chat collect<br/>modules::playerTick"]
        C1 -->|"your player on the in-game server"| C3["modules::hostServerTick<br/>before and after the game's step"]
        C1 -->|"anyone else"| C4["original only"]
    end
```

Two rules follow from this split:

- **Per-frame requests.** Features that change the camera, rendering, screen effects or input fill a request struct every frame from `onFrame` (`sdk::camera::frameRequests()`, `sdk::render` requests, `postfx::frameParams()`, `input::gameinput::frameTweaks()`). [`ui/Ui.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/ui/Ui.cpp) commits them once per frame and clears them, and the game-side hooks read the committed copy. A feature that stops asking stops having an effect, with nothing to undo.
- **Game-thread state is separate.** Anything a feature touches in both `onFrame`/`onHud` and `onPlayerTick` needs an atomic or a mutex. The game-data layer keeps a locked snapshot of your player (`sdk::localPlayer()`) for the render thread.

## The mode gate

The gate in [`client/src/gate`](https://github.com/howlongtillimgone/parasite-client-bedrock/tree/main/client/src/gate) decides the mode: SINGLE-PLAYER, HOSTED or SERVER. The user-facing rules are in [Modes and fair play](../using/modes.md); this is how it's built.

!!! danger "The gate is a hard rule"
    Overpowered features only ever run in your own world. Anything unknown, missing or contradictory resolves to SERVER. There is deliberately no override: no setting, key, debug flag, pipe command or build option turns overpowered features on in SERVER mode. Pull requests that weaken this aren't accepted.

### Signals

[`gate/ModeGate.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/gate/ModeGate.cpp) collects these, each `Yes`, `No` or `Unknown`:

| Signal | Source |
|---|---|
| In a world | Your client player ticked in this world session (`Player::tickWorld`). |
| 1. Your world's files are open | The scan thread lists this process's open file handles (`NtQuerySystemInformation`) and looks for a `minecraftWorlds\<id>\db\` path. The world id becomes the world key. |
| 2. In-game server running | `ServerLevel::_subTick` ticked in this session. |
| 3. Joined a server | A RakNet open-connection request was sent since this world opened (socket hooks). |
| Other players | Players on the in-game server minus you; `-1` when unknown. |

Signals only count when they happened after this world's files were opened and after you last left a world. If a tick hook is missing for this game version, its signal stays `Unknown`, and the mode stays SERVER.

### Deciding

[`gate/GateLogic.hpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/gate/GateLogic.hpp) is pure logic with no game or Windows code, so the [gate tests](testing.md) can check it exhaustively:

```cpp title="client/src/gate/GateLogic.hpp"
inline Decision evaluate(const Signals& s) {
    if (s.inWorld != Tri::Yes) return { Mode::Server, "not in a world" };
    if (s.remoteJoinSeen == Tri::Unknown) return { Mode::Server, "server-join watch unavailable" };
    if (s.remoteJoinSeen == Tri::Yes) return { Mode::Server, "joined a server this session" };
    if (s.worldDbOpen == Tri::Unknown) return { Mode::Server, "world files unknown" };
    if (s.worldDbOpen == Tri::No) return { Mode::Server, "no local world open" };
    if (s.inProcessServer == Tri::Unknown) return { Mode::Server, "in-game server unknown" };
    if (s.inProcessServer == Tri::No) return { Mode::Server, "no in-game server" };
    if (s.worldKey.empty()) return { Mode::Server, "world identity unknown" };
    if (s.otherPlayers < 0) return { Mode::Hosted, "your world, player count unknown" };
    if (s.otherPlayers > 0) return { Mode::Hosted, "your world, others present" };
    return { Mode::SinglePlayer, "your world, alone" };
}
```

A `Stabilizer` then applies downgrades at once and upgrades only after they've held for 1.5 seconds; a different world key always restarts from SERVER. `gate::update()` re-evaluates every 250 ms on the render thread and stores the mode in an atomic, so `gate::allows(scope)` is safe from any thread. Leaving a world (`reportLeftWorld`, from the `requestLeaveGame` hook) or a server join (`reportRakNetJoin`, from the socket hooks) sets the stored mode to SERVER immediately, on whichever thread sees it.

Each feature has a scope:

| Scope | Allowed in | Examples |
|---|---|---|
| `Scope::QoL` | Every mode | FPS, Zoom, Keystrokes |
| `Scope::OpSelf` | HOSTED and SINGLE-PLAYER | Fly, X-Ray, Nuker |
| `Scope::OpSolo` | SINGLE-PLAYER only | Reach, Player ESP, Kill Aura |
| `Scope::Restricted` | Your worlds, and servers whose rules don't ban it (only when the server is identified) | Freelook, Hitboxes, Waypoints |

`Restricted` features ask [`rules/ServerRules.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/rules/ServerRules.cpp), whose pure logic is in [`gate/ServerRulesLogic.hpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/gate/ServerRulesLogic.hpp). See [Server rules](../using/server-rules.md). The overpowered scopes never look at the rules list.

### Enforcement, every frame

The gate is applied in four places, so no single mistake lets an overpowered feature run:

1. **Switching on.** `Module::setEnabled(true)` refuses when the feature isn't available or isn't permitted (server-rules features may be switched on anywhere; they pause instead). The pipe's `toggle` command and the key-bind handler check too.
2. **Every frame.** [`ModuleManager::frame()`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/modules/ModuleManager.cpp) switches off anything no longer allowed, and only calls `onFrame` for permitted features:

    ```cpp title="client/src/modules/ModuleManager.cpp"
    // 1. Enforce the gate: anything not allowed in this mode is switched off now.
    for (Module* m : g_all) {
        // ... server-rules features pause instead (onPause) ...
        if (m->enabled() && (!m->permitted() || !m->available()) && !m->alwaysOn()) {
            m->setEnabled(false);
            // ... log and toast: "Fly off: server mode"
        }
    }
    // 2. Keybinds: only while playing, never for features the gate forbids.
    // 3. Per-frame work.
    for (Module* m : g_all)
        if (m->enabled() && m->permitted()) m->onFrame();
    ```

3. **Every tick.** `modules::playerTick` and `modules::hostServerTick` only call `onPlayerTick` / `onHostServerTick` when the feature is enabled, permitted and available.
4. **Inside the feature.** Every overpowered feature checks `gate::allows(scope())` again right before it changes anything, on whichever thread it runs. The mode can drop between the frame check and the tick.

Overpowered features never remember being on: `Module::load()` skips `enabled` for them, so they start off every time the client loads.

## Configuration and profiles

| File (in `data\`) | Written by | Holds |
|---|---|---|
| `config.json` | Client ([`core/Config.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/core/Config.cpp)) | `"modules"`: per feature id, `enabled`, `key`, `fav`, `hud` position and `settings`. `"ui"`: the HUD theme. |
| `launcher.json` | Launcher (`Core/Settings.cs`) | Launcher-only settings such as auto-inject and Reduce motion. |
| `server-rules.json` | Client | The server-rules ban list. |
| `waypoints.json` | Client | Waypoints, per world and per server. |
| `profiles\<name>.json` | Launcher (`Core/Profiles.cs`) or client (`core/ProfilesLocal.cpp`) | A saved setup: `name`, `saved`, and `modules` with `enabled`, `key`, `settings`, `hud` per feature. |
| `logs\client.log`, `logs\launcher.log` | Each side | This run's logs. |

Changing anything calls `config::markDirty()`; `config::tick()` on the render thread saves about a second later, writing `config.json.tmp` and renaming it over the old file. Feature settings always live in the client: the launcher only shows what the client reports and sends changes back. Applying a profile sends only the differences, and every switch still goes through the gate. Full list of files: [Files and settings](../reference/files.md).

## Unload and reload

The launcher's **Unload client** sets the named event `Local\ParasiteClientUnload_<pid>` (`Injector.SignalUnload`); the in-game menu's Unload button sets a flag. Either way, the client's main thread then:

1. Stops the pipe thread.
2. Switches off every overpowered feature (`modules::releaseGameChanges()`), waits 300 ms so their `onPlayerTickInactive` steps put the game's values back from inside the game's own ticks, then calls `sdk::restoreLocalChanges()` in case the game is paused and didn't tick.
3. Releases the cursor, asks the render thread to tear down ImGui and the D3D resources on its next `Present`, and waits up to 3 seconds.
4. Shuts down sound, input subclassing, the gate thread, chat, the hurt-colour patch, then removes every hook and saves the config.
5. Waits 250 ms for calls already inside a detour to return, then `FreeLibraryAndExitThread`.

If the render thread didn't let go in time, or a helper thread is still busy, the client logs it and stays loaded rather than free code that might still run.

**Reload client** is unload, wait (up to 10 seconds) until no `ParasiteClient*.dll` is left in the game, then inject the newest build from `data\runtime`. That's the normal edit, build, reload loop: see [Building](building.md).
