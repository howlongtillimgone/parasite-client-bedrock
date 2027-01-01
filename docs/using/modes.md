# Modes and fair play

Parasite Client is overpowered in your own worlds and fair everywhere else. A part of the client called the **mode gate** decides, many times a second, which of three modes you're in, and every feature checks it before it acts.

## The three modes

| Mode | When | What runs |
|---|---|---|
| <span class="pc-mode sp">SINGLE-PLAYER</span> | One of your own worlds, with nobody else in it. | Everything. |
| <span class="pc-mode hosted">HOSTED</span> | One of your own worlds, with friends who joined you. | Everything except the "alone only" features (Reach, Kill Aura, Player ESP, No Knockback, Auto Totem). |
| <span class="pc-mode server">SERVER</span> | Servers, Realms, a friend's world, the title screen, or **anything the client can't confirm**. | Only the quality-of-life features, plus server-rules features where the server allows them. No overpowered feature runs. |

You always see the mode in three places: the badge at the top left of the game, the pill in the launcher's top bar, and the mode pill in the in-game menu's header. Hover the pill to see the reason the gate gave.

## The four scopes

Every feature has a **scope** that says where it may run. The [feature catalogue](features.md) shows each feature's scope with a badge.

| Scope | Catalogue badge | Tag in the menus | <span class="pc-mode sp">SINGLE-PLAYER</span> | <span class="pc-mode hosted">HOSTED</span> | <span class="pc-mode server">SERVER</span> |
|---|---|---|:-:|:-:|:-:|
| **QoL** (quality of life) | :material-earth: Anywhere | none | Yes | Yes | Yes |
| **OpSelf** ("your worlds") | :material-home: Your worlds | SELF | Yes | Yes | No |
| **OpSolo** ("alone only") | :material-account: Alone only | SOLO ONLY | Yes | No | No |
| **Restricted** ("server rules") | :material-gavel: Server rules | SERVER RULES | Yes | Yes | Only if the server is identified and its rules allow it |

- **QoL** features are things like FPS, keystrokes, zoom, the crosshair and screenshots. They only change what you see or how your own controls feel, in line with what popular legit clients offer.
- **OpSelf** features (Fly, Speed, X-Ray, Nuker and the rest) only affect you and your world. With friends in your world they still run, because it's your world and they joined it.
- **OpSolo** features affect fights or other players directly (Reach, Kill Aura, Player ESP, No Knockback, Auto Totem). They only run when you're alone.
- **Restricted** features (Freelook, Snap Look, Hitboxes, Waypoints, the TNT timer, Hunger & Saturation) are fine on most servers but banned on some. They have their own rules: see [Server rules](server-rules.md).

OpSelf and OpSolo together are the **overpowered** features. Restricted features don't count as overpowered.

## How the client decides

The gate collects a few signals from inside the game and checks them every 250 milliseconds. A world only counts as yours when **all** of these agree:

| Check | What the client looks at | How it knows |
|---|---|---|
| **In a world** | Your player is ticking in a world. | A hook on the game's own player update. |
| **1. Your world's files are open** | The game has one of your worlds' database folders (`minecraftWorlds\<id>\db`) open. | It lists the files the game process has open, twice a second. |
| **2. The in-game server is running** | Minecraft runs a small server inside the game only for worlds on your PC. This checks that it's running and counts the players on it. | A hook on the in-game server's update, and the game's own list of players there. |
| **3. No server join** | No "open connection" request to a server has been sent since this world opened. | It watches the game's outgoing network packets (read only, nothing is changed). |

On top of that, the open world must be identifiable (its folder id), and the client counts the **other players** on your in-game server.

These checks are tied to the current world session. Anything seen before this world's files opened, or before you last left a world, doesn't count.

```mermaid
flowchart TD
    start([Every 250 ms]) --> inworld{In a world?}
    inworld -- "no or unknown" --> server
    inworld -- yes --> watch{Server-join watch working?}
    watch -- no --> server
    watch -- yes --> joined{Joined a server since this world opened?}
    joined -- yes --> server
    joined -- no --> files{Your world's files open?}
    files -- "no or unknown" --> server
    files -- yes --> local{In-game server running?}
    local -- "no or unknown" --> server
    local -- yes --> ident{World identified?}
    ident -- no --> server
    ident -- yes --> others{Other players in your world?}
    others -- "unknown" --> hosted
    others -- "one or more" --> hosted
    others -- none --> sp
    server[SERVER]
    hosted[HOSTED]
    sp[SINGLE-PLAYER]
    classDef serverMode fill:#16263a,stroke:#5aa2f0,color:#d6e6fb
    classDef hostedMode fill:#33270f,stroke:#e3a83a,color:#f6e3bd
    classDef spMode fill:#13301d,stroke:#4cc46b,color:#cfeed8
    class server serverMode
    class hosted hostedMode
    class sp spMode
```

The decision then goes through one more step that makes it hard to fool by timing:

- **Instant downgrade.** Moving to a stricter mode happens at once. Leaving a world drops you to SERVER straight away, and so does a server join. A friend joining drops you to HOSTED straight away.
- **Delayed upgrade.** Moving to a more permissive mode only happens after the checks have agreed for **1.5 seconds** in a row. While it waits, the reason says *checking...*.
- **A new world starts from zero.** Opening a different world (or leaving one) always restarts from SERVER.

You can read the logic yourself: it's a short file with no game code in it, [`client/src/gate/GateLogic.hpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/gate/GateLogic.hpp), and it has its own tests in [`tests/`](https://github.com/howlongtillimgone/parasite-client-bedrock/tree/main/tests). The code that collects the signals is [`client/src/gate/ModeGate.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/gate/ModeGate.cpp).

### Unknown always means SERVER

Each check can be *yes*, *no* or *unknown*. Unknown happens when the client can't take that reading, for example when a game update moved the code a hook needs. The rule is simple:

!!! danger "Anything unknown, missing or contradictory means SERVER"
    If any check needed for your own world is unknown, the mode is SERVER. The one exception goes the safe way too: if the client knows it's your world but can't count the players, it picks HOSTED, never SINGLE-PLAYER.

So a game update can only ever make the client **stricter**, never looser. On an untested game version where the gate's own hooks aren't found, everything stays in SERVER mode.

### Checked every time

The gate isn't only checked when you switch a feature on:

- Every frame, the client switches off anything the current mode doesn't allow.
- Every overpowered feature asks the gate again each time it acts, inside the game's own update.
- The parts of a feature that act on the in-game server only ever run in a world on your PC, because that server only exists there.
- Keys for features the gate forbids are ignored.

## What happens when the mode changes

| Change | What you see |
|---|---|
| Any change | A toast: *Mode: SERVER* (or HOSTED, or SINGLE-PLAYER), and the badge changes colour. |
| Overpowered features are no longer allowed | Each one that was on switches **off**, with a toast such as *Fly off: server mode* or *Reach off: others are in your world*. They put the game's own values back. They don't switch back on by themselves. |
| You enter SERVER mode | The *Your worlds* groups disappear from the launcher and the in-game menu. Their keys do nothing. |
| You enter HOSTED mode | Solo-only features disappear. The in-game menu says how many are hidden. |
| A server's rules stop a server-rules feature | It **pauses**: it stays switched on but doesn't run. A toast says why when you join the server or when it gets paused, such as *Freelook paused: banned on The Hive*. It comes back by itself when it's allowed again. See [Server rules](server-rules.md#what-paused-means). |

!!! info "Overpowered features always start off"
    The client remembers which quality-of-life features you had on, but overpowered features are always off when the client loads. You switch them on again each time.

If something was left behind (for example the game crashed while you were flying), the client puts the game's own values back the next time you're in that world with the client loaded.

## Realms, LAN and hosting

| Situation | Mode | Why |
|---|---|---|
| Single-player world on your PC | <span class="pc-mode sp">SINGLE-PLAYER</span> | All checks pass and nobody else is there. |
| Your world, a friend joins (LAN or online) | <span class="pc-mode hosted">HOSTED</span> | It's still your world, but the in-game server now counts other players. The switch to HOSTED is instant. |
| Your world, your friends leave | <span class="pc-mode sp">SINGLE-PLAYER</span> | After the player count has been zero for 1.5 seconds. |
| A friend's world (LAN or online) | <span class="pc-mode server">SERVER</span> | Their world's files aren't open on your PC and no in-game server runs for you. |
| A Realm | <span class="pc-mode server">SERVER</span> | Realms run on Mojang's servers, not on your PC. |
| A server (featured or added) | <span class="pc-mode server">SERVER</span> | A server join was sent, and no local world is open. |
| Title screen, menus, loading | <span class="pc-mode server">SERVER</span> | You're not in a world. |

The same applies to the overpowered features when *you* host: your friends see what Fly or X-Ray does in your world, but solo-only combat features switch off as soon as anyone joins.

## Why it works this way

Overpowered features give you an advantage other players don't have. On a server, a Realm or someone else's world, that's unfair to them and breaks the rules of the place you joined. In a world on your own PC, the only people affected are you and friends you invited into your world.

So the client is built on a few rules:

- **No override.** There is no setting, key, file or debug option that turns overpowered features on in SERVER mode. That's deliberate, not a missing feature.
- **Fail safe.** When the client isn't sure, it assumes you're on a server.
- **Safe features stay safe.** What runs in SERVER mode is limited to what popular legit clients offer: information on your screen, your own view and controls.
- **Open code.** The gate is open source under the GPL, so anyone can check that it does what this page says.

Some servers forbid any modified client at all, even one that only shows FPS. Check a server's rules before you join it with Parasite Client loaded, and [unload the client](../getting-started/install.md#reloading-and-unloading) if they say no. Mojang doesn't support modded clients.

## Checking the gate yourself

Both the launcher and the in-game menu show every check live:

- **Launcher:** **Settings → Diagnostics → Mode gate**, and a short version on Home under **Mode**.
- **In-game menu:** **Insert → Diagnostics**.

| Row | Good value | Detail shown |
|---|---|---|
| Mode | — | The reason, for example *your world, alone* or *joined a server this session*. |
| In a world | yes | When your player last ticked. |
| 1. Your world's files open | yes | The world's name and folder id. |
| 2. In-game server running | yes | When the in-game server last ticked, and how many players are on it. |
| 3. Joined a server | no | The last server join and how long ago it was. |
| Other players | 0 for single-player | The number of other players in your world. |

If the mode is SERVER in your own world, wait a couple of seconds after joining, then look for the row that isn't what you expect. [Troubleshooting](../reference/troubleshooting.md#the-mode-says-server-in-my-own-world) has more.
