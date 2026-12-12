# Pipe protocol

The launcher and the client inside the game talk over a local named pipe: JSON requests from the launcher, JSON replies from the client. This page documents the pipe, every command, the shape of the `state` reply, and the few other channels the two use.

The code is [`client/src/ipc/IpcServer.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/ipc/IpcServer.cpp) (server, in the game), [`common/Ipc.hpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/common/Ipc.hpp) (shared constants) and [`launcher/Core/ClientLink.cs`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/launcher/Core/ClientLink.cs) with [`ClientState.cs`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/launcher/Core/ClientState.cs) (client side, in the launcher).

!!! info "The client decides"
    The pipe carries requests, not orders. Every command goes through the same checks inside the game as a key press: the mode gate, the feature's availability, the setting's range. A program on the other end of the pipe can't do anything the in-game menu couldn't.

## Connecting

| | |
|---|---|
| Name | `\\.\pipe\ParasiteClient_<pid>`, where `<pid>` is the game's process id (`ipc::pipeName()` in `Ipc.hpp`). |
| Created by | The client's pipe thread, started at the end of start-up (`ipc::start()`). |
| Instances | One. A second client gets "pipe busy" until the first disconnects. |
| Mode | Message mode for reading and writing (`PIPE_TYPE_MESSAGE \| PIPE_READMODE_MESSAGE`), overlapped I/O on the server side. |
| Remote clients | Refused (`PIPE_REJECT_REMOTE_CLIENTS`). |

The launcher's worker only points `ClientLink` at a game process once it has seen a `ParasiteClient*.dll` module loaded in it. `ClientLink` then connects with a 300 ms timeout and switches its stream to message mode:

```csharp title="launcher/Core/ClientLink.cs"
var c = new NamedPipeClientStream(".", "ParasiteClient_" + p, PipeDirection.InOut);
c.Connect(300);
c.ReadMode = PipeTransmissionMode.Message;
```

## Framing

- **One request, one reply.** Each request is one pipe message holding one JSON object, UTF-8. The client answers each with exactly one message, also a UTF-8 JSON object.
- **Sizes.** The client reads requests in 64 KiB chunks and accepts up to 4 MiB (`ipc::kMaxMessage`); anything bigger closes the connection. Replies can be any size; the launcher reads 64 KiB at a time until `IsMessageComplete`.
- **JSON details.** The client writes compact JSON. Object keys come out in alphabetical order (the client's `json::Object` is a sorted map), so don't depend on order. Whole numbers are written without a decimal point; other numbers come from `float` values, so `0.42` may arrive as `0.41999998688697815`.

A full exchange looks like this:

```text
launcher → client   {"cmd":"toggle","id":"hud.fps","on":true}
client → launcher   {"ok":true}
launcher → client   {"cmd":"state"}
client → launcher   {"client":"0.1.0","data":[...],"game":"1.26.70.3", ... }
```

## How the launcher uses it

`ClientLink` runs one background thread:

1. Every 40 ms it sends any queued commands, one transaction each. Setting changes are coalesced: only the latest value per feature and setting is sent.
2. Every 250 ms, or straight after sending commands, it sends `{"cmd":"state"}`, parses the reply into a `ClientState` and raises `Changed` for the UI.
3. On any I/O error it drops the pipe, clears the state, and tries to connect again after 300 ms.

On the client, the pipe thread never touches features. It answers `state` from a cached string and puts every other command in a queue. Once per frame, the render thread applies the queued commands in order (`ipc::process()`) and then rebuilds the cached state, at most every 150 ms or right after commands were applied. So a command takes effect on the game's next frame, and the next `state` shows the result.

## Commands

Every request is an object with a `cmd` field. Apart from `state`, every well-formed request gets the same reply as soon as it's queued:

```json
{"ok":true}
```

That means "received", not "done": a refused or unknown command gets the same reply. Read the next `state` to see what happened.

| `cmd` | Fields | What the client does |
|---|---|---|
| `state` | none | Replies with the [state](#the-state-reply). |
| `toggle` | `id`, `on` (bool) | Switches the feature on or off. Ignored for always-on features. Switching on is refused (and logged) when the gate doesn't permit the feature, except server-rules features, which may be on and pause. Shows an "on"/"off" toast in the game. |
| `setting` | `id`, `key`, `value` | Sets the feature's setting whose id is `key`. Numbers are clamped to the setting's range, choices to a valid index, text is cut to its maximum length; colours need a 4-element `[r, g, b, a]` array of 0..1 values. |
| `bind` | `id`, `vk` | Sets the feature's key: a Windows virtual-key code from 0 to 255, `0` for none. Right Shift (161) and Insert (45) are refused: they open the launcher and the in-game menu. |
| `favourite` | `id`, `on` (bool) | Stars or unstars the feature (Favourites, Home's quick toggles, the Quick Wheel). |
| `action` | `id` | Runs a one-press feature's action if it's permitted and available. The launcher's waypoint tool uses it with `view.addwaypoint`. |
| `theme` | any of `accent` `[r,g,b]` (the launcher never sends it, so the colour picked in the game stays), `hudBg` (0–1), `scale` (0.75–1.6), `hudRounding` (0–14), `hudShadow`, `hudBgColour` `[r,g,b]`, `hudPreset` (0–2), `hudBlur`, `hudAnim`, `hudAccentEdge`, `hudNumbers` (0–1), `hudGlow`, `soundVolume` (0–1), `splash` | Changes the HUD look. Every field is optional and clamped to the range shown. See [Theme fields](overlay.md#uitheme). |
| `hudEdit` | `on` (bool) | Starts or ends the live HUD editor in the game (it frees the cursor, like the menu). |
| `resetHud` | none | Puts every HUD item back at its default position. |
| `hud.set` | `id`, `x`, `y` | Moves one HUD item. `x` and `y` are fractions of the screen, clamped to 0–0.98. |
| `hud.reset` | `id` | Puts one HUD item back at its default position. The launcher sends it when you right-click an item in **Tools → HUD layout**. |
| `waypoints.set` | `key` (optional), `list`: array of `{ "name", "pos": [x,y,z], "colour": [r,g,b] }` | Replaces the waypoints of the world or server you're in. `key` is the `waypoints.key` the list was edited for: if it isn't where you are now, the command is ignored, so edits can't land in the wrong world. Names are cut to 40 characters, entries without a 3-element `pos` or with a non-finite position are dropped, a missing colour becomes red. Ignored when you aren't in a world or on a server. |
| `rules.add` | `match`, `name`, `features` (array of feature ids or `"*"`) | Adds a server rule. See [Server rules](../using/server-rules.md). |
| `rules.remove` | `index` | Removes the rule at that position in the `rules` list. |
| `rules.reset` | none | Restores the starting rules list. |

Requests with an unknown `cmd`, or an `id` that matches no feature, are queued and then ignored.

Examples, as the launcher sends them:

```json
{"cmd":"setting","id":"move.fly","key":"speed","value":12}
{"cmd":"bind","id":"view.zoom","vk":71}
{"cmd":"hud.set","id":"hud.fps","x":0.006,"y":0.085}
{"cmd":"rules.add","match":"example","name":"Example Network","features":["view.freelook","view.snaplook"]}
```

## The state reply

The reply to `{"cmd":"state"}` is one object describing everything the launcher shows. Trimmed, with one feature of each kind:

```json
{
  "client": "0.1.0",
  "game": "1.26.70.3",
  "testedGame": "1.26.70.3",
  "mode": "SINGLE-PLAYER",
  "modeReason": "your world, alone",
  "hudEdit": false,
  "screen": [1920, 1080],
  "server": "",
  "waypoints": {
    "key": "world:<world folder id>",
    "list": [ { "name": "Base", "pos": [12.5, 64, -30.5], "colour": [0.863, 0.165, 0.133] } ]
  },
  "rules": [
    { "match": "hive", "name": "The Hive", "features": ["view.freelook", "view.snaplook"] }
  ],
  "theme": {
    "accent": [0.863, 0.165, 0.133], "hudBg": 0.42, "scale": 1, "hudRounding": 6, "hudShadow": true,
    "hudBgColour": [0.043, 0.031, 0.035], "hudPreset": 0, "hudBlur": true, "hudAnim": true,
    "hudAccentEdge": true, "hudNumbers": 0, "hudGlow": true, "soundVolume": 0.6, "splash": true
  },
  "modules": [
    {
      "id": "hud.fps", "name": "FPS", "desc": "Frames per second the game is drawing.",
      "cat": "HUD", "scope": "QoL", "op": false, "solo": false, "restricted": false,
      "enabled": true, "permitted": true, "available": true, "why": "",
      "key": 0, "fav": true, "alwaysOn": false, "action": false, "hold": false,
      "hud": [0.006, 0.085, 0.05, 0.03],
      "settings": [
        { "id": "style.size", "label": "Size", "help": "How big this HUD item is.", "kind": "float",
          "value": 1, "min": 0.6, "max": 2.5, "format": "%.1fx" },
        { "id": "style.bg", "label": "Background", "help": "", "kind": "choice",
          "value": 0, "choices": ["Like the theme", "Always", "None"] }
      ]
    },
    {
      "id": "move.fly", "name": "Fly", "desc": "Creative-style flight in your own worlds: ...",
      "cat": "Movement", "scope": "OP (self)", "op": true, "solo": false, "restricted": false,
      "enabled": false, "permitted": true, "available": true, "why": "",
      "key": 70, "fav": false, "alwaysOn": false, "action": false, "hold": false,
      "settings": [
        { "id": "speed", "label": "Speed", "help": "", "kind": "float",
          "value": 11, "min": 3, "max": 60, "format": "%.0f blocks/s" }
      ]
    },
    {
      "id": "view.freelook", "name": "Freelook", "desc": "Hold to look around your player in third person ...",
      "cat": "Visuals", "scope": "server rules", "op": false, "solo": false, "restricted": true,
      "paused": false, "bannedBy": "", "pauseWhy": "",
      "enabled": true, "permitted": true, "available": true, "why": "",
      "key": 86, "fav": false, "alwaysOn": false, "action": false, "hold": true,
      "settings": [
        { "id": "view", "label": "Camera", "help": "", "kind": "choice",
          "value": 0, "choices": ["Behind you", "In front of you"] },
        { "id": "toggle", "label": "Tap to toggle instead of hold", "help": "", "kind": "bool", "value": false }
      ]
    }
  ],
  "gate": [
    { "name": "In a world", "value": "yes", "detail": "last player tick 0.0 s ago" },
    { "name": "1. Your world's files open", "value": "yes", "detail": "<world name>" },
    { "name": "2. In-game server running", "value": "yes", "detail": "last in-game server tick 0.0 s ago; 1 player(s) there" },
    { "name": "3. Joined a server", "value": "no", "detail": "no joins this session" },
    { "name": "Other players", "value": "0", "detail": "" }
  ],
  "data": [
    { "name": "Player::tickWorld", "value": "yes", "detail": "+0x3391C00" },
    { "name": "Renderer", "value": "Direct3D 11", "detail": "1920x1080, 3 buffers, ..., 60 fps" }
  ],
  "log": [ "12:00:00.000 [INFO] Gate: mode SERVER -> SINGLE-PLAYER (your world, alone)" ],
  "dataDir": "<path to the data folder>"
}
```

### Top-level fields

| Field | Type | Meaning |
|---|---|---|
| `client` | string | The client's version (`PC_VERSION`). |
| `game` | string | The running game's file version. |
| `testedGame` | string | The game version this build's data was checked against (`PC_TESTED_GAME_VERSION`). |
| `mode` | string | `SINGLE-PLAYER`, `HOSTED` or `SERVER`. |
| `modeReason` | string | Why, as the gate's stabiliser reports it ("your world, alone", "checking...", "not in a world"). |
| `hudEdit` | bool | The live HUD editor is open. |
| `screen` | `[w, h]` | The game's display size in pixels. |
| `server` | string | The server you're on, such as `"host.name (1.2.3.4)"`, or `""` when not on a server. |
| `waypoints` | object | `key`: `"world:<world folder id>"` in your worlds, `"server:<host or ip>:<port>"` on a server, `""` otherwise. `list`: the waypoints there, each `name`, `pos [x,y,z]`, `colour [r,g,b]`. |
| `rules` | array | The server-rules list: `match`, `name`, `features`. Indexes match `rules.remove`. |
| `theme` | object | The HUD look, the same fields the `theme` command takes. |
| `modules` | array | Every feature, in registry order (below). |
| `gate` | array of rows | The gate's checks for Diagnostics. |
| `data` | array of rows | Every signature (found or not, with its offset or the reason), every game-data part's status, the renderer, the in-game input block and the server connection. |
| `log` | array of strings | The client log's last 80 lines, `HH:MM:SS.mmm [LEVEL] message`. |
| `dataDir` | string | The client's data folder. |

A "row" is `{ "name", "value", "detail" }`, all strings. In `gate`, `value` is `yes`, `no` or `unknown` (a count for "Other players"); in `data` it's usually `yes` or `no`.

### Feature fields

| Field | Type | Meaning |
|---|---|---|
| `id`, `name`, `desc` | string | From the feature's constructor. |
| `cat` | string | `HUD`, `Visuals`, `Input`, `Chat`, `Extras`, `Movement`, `Vision`, `World` or `Combat`. |
| `scope` | string | `QoL`, `OP (self)`, `OP (solo)` or `server rules`. |
| `op`, `solo`, `restricted` | bool | Overpowered; single-player only; a server-rules feature. |
| `enabled` | bool | Switched on. |
| `permitted` | bool | The gate (and for server-rules features, the rules) allow it right now. |
| `available` | bool | Its game data was found. `why` says what's missing when it's `false`. |
| `paused`, `bannedBy`, `pauseWhy` | bool, string, string | Server-rules features only: on but not running, the rule that banned it, and the reason. |
| `key` | number | Virtual-key code, `0` for none. |
| `fav` | bool | Starred. |
| `alwaysOn`, `action`, `hold` | bool | No switch; one-press; hold-key. |
| `hud` | `[x, y, w, h]` | Only for HUD items drawn in the last 3 seconds: position and size as fractions of the screen. |
| `settings` | array | Its settings, below. |

### Setting fields

| Field | Present for | Meaning |
|---|---|---|
| `id`, `label`, `help`, `kind` | all | `kind` is `bool`, `float`, `int`, `color`, `choice` or `text`. |
| `value` | all | `bool`; a number; a number; `[r,g,b,a]`; the chosen index; a string. |
| `min`, `max` | `float`, `int` | The range. |
| `format` | `float` | printf-style display format, such as `"%.0f blocks/s"`. |
| `max` | `text` | The longest allowed text. |
| `choices` | `choice` | The options' labels. |

The launcher's `ClientState.From()` reads every field with a default, so older client builds that don't send newer fields (such as `fav` or the HUD style fields in `theme`) still work.

## Events

There are none on the pipe. The launcher polls `state` four times a second, and anything that changes in the game (a key press, the in-game menu, a mode change, a feature switching itself off) appears in the next reply. In-game notifications are toasts drawn by the client; the launcher shows the `log` lines instead.

## Errors

| Situation | What happens |
|---|---|
| The request isn't valid JSON, or isn't an object | Reply `{"ok":false,"error":"bad request"}`. |
| Unknown `cmd`, unknown `id`, a refused toggle, a value of the wrong type | Reply `{"ok":true}`; the command is ignored or the value is left as it was. Refused toggles are logged. |
| More than 256 commands waiting for the render thread | Extra commands are dropped (still `{"ok":true}`). |
| A request over 4 MiB, or any read or write error | The client closes the connection and waits for a new one. |
| The game isn't presenting frames | Commands wait in the queue and `state` stays as it was until the next frame. |
| The client unloads | The pipe thread stops first; the launcher's next transaction fails and it shows the client as not connected. |

## Security

- **Local only.** The pipe refuses remote clients and is created with the default security descriptor. Nothing in the protocol leaves your PC, and the client doesn't send anything over the internet.
- **No trust in the caller.** Any program running as you could connect while the launcher isn't connected, so the client treats every request as untrusted input: the gate checks every toggle, values are clamped, text is cut to length, reserved keys are refused, and the command queue is bounded. There is no command that changes the mode or bypasses the gate, and there must never be one.
- **Treat the state as personal data.** It includes your data folder path, world and server names, waypoint coordinates and recent log lines. Don't paste raw `state` replies or logs into public bug reports without reading them first.

## Other channels

A few things don't go through the pipe:

| Channel | Name | Use |
|---|---|---|
| Named event | `Local\ParasiteClientUnload_<pid>` | The launcher sets it to unload or reload the client (`Injector.SignalUnload`). |
| Named mutex | `Local\ParasiteClient_<pid>` | Held by the client: one client per game process. |
| Named mutex | `Local\ParasiteClientLauncher` | Held by the launcher: one launcher window. A second start brings the first to the front. |
| File | `data\selftest\run.flag` | Written by `ParasiteLauncher.exe --gametest` to start the in-game self-test; the client checks for it every 60 frames. Results come back as `report.txt`, `progress.txt` and `done.flag`. See [Testing](testing.md). |
| Window search | A top-level window titled `Parasite Client` owned by `ParasiteLauncher.exe` | ++right-shift++ in the game brings the launcher to the front (`ipc::kLauncherWindowTitle`, `ipc::kLauncherExe`). |
