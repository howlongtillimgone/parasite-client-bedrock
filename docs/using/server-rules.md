# Server rules

A few features are fine on most servers but banned on some. Parasite Client tags them **SERVER RULES** and keeps a ban list, so they run where they're allowed and pause where they're not.

## Which features

These features are in the **Restricted** scope ("server rules"). The catalogue shows them with the :material-gavel: badge.

| Feature | Group | ID (for the ban list) |
|---|---|---|
| Freelook | [Visuals](features.md#visuals) | `view.freelook` |
| Snap Look | Visuals | `view.snaplook` |
| Hitboxes | Visuals | `view.hitboxes` |
| Waypoints | Visuals | `view.waypoints` |
| Add Waypoint | Visuals | `view.addwaypoint` |
| Remove Nearest Waypoint | Visuals | `view.removewaypoint` |
| TNT Timer | Visuals | `view.tnttimer` |
| Hunger & Saturation | [HUD](features.md#hud) | `hud.hunger` |
| Faster Inventory | [Input](features.md#input) | `input.fasterinv` |

Faster Inventory is listed but always greyed out: on this game version there's no wait in the game itself to remove (the delay is the server's reply).

!!! note "Overpowered features never use this list"
    Fly, X-Ray, Reach and the other overpowered features stay off on **every** server, whatever the list says. The ban list can only ever stop server-rules features; it can't allow anything. See [Modes and fair play](modes.md).

## How a feature is decided

| Where you are | Server-rules features |
|---|---|
| Your own world (<span class="pc-mode sp">SINGLE-PLAYER</span> or <span class="pc-mode hosted">HOSTED</span>) | Always run. |
| A server the client can identify, with no rule banning the feature | Run. |
| A server with a rule that bans the feature | **Paused.** |
| A server, Realm or friend's world the client can't identify | **Paused.** |

In short: on a server, a server-rules feature only runs when the client knows **which** server it is **and** nothing on the list bans that feature there.

### How the client knows the server

The client watches the game's network traffic (it only reads it, and changes nothing) and uses two things:

- the **address** the game is connected to, for example `1.2.3.4`, and
- the **name** the game looked up to get that address, for example a featured server's host name.

It only counts while the game is actually talking to that server, so an address from an earlier server never sticks. If you join by typing an IP address, there's no name, so only an address rule can match. Realms and friends' worlds don't give the client a server it can check (the Ping item shows *n/a* there too), so server-rules features pause there.

### How a rule matches

Each rule on the list has three parts:

| Part | Meaning |
|---|---|
| **Match** | An IP address, which must match exactly, or a piece of the server's name, which matches anywhere in the name (any capitals). `hive` matches any name containing "hive". |
| **Name** | What the client shows you, for example *The Hive*. If it's empty, the match text is shown. |
| **Features** | The feature IDs the rule bans there, or `*` for every server-rules feature. |

The first rule that matches the server and covers the feature bans it.

## The starting list

The first time the client loads, it writes a starting list. These are the servers that Flarial, another Bedrock client, already turns Freelook off on:

| Match | Shown as | Bans |
|---|---|---|
| `hive` | The Hive | Freelook, Snap Look |
| `galaxite` | Galaxite | Freelook, Snap Look |
| `venity` | Venity | Freelook, Snap Look |
| `139.99.38.170` | 139.99.38.170 | Freelook, Snap Look |

!!! warning "The list can't be complete"
    On a server that bans one of these features but isn't on the list, the feature runs, and you'd be breaking that server's rules. Read the rules of the servers you play on and add the ones you know about.

## What "paused" means

A paused feature is still switched **on**, but doesn't run. In practice:

- It stops acting at once. Freelook and Snap Look hand the camera back; HUD items and markers stop drawing.
- Its key does nothing.
- A toast says why: when you join a server where it's paused, when you switch it on there, and when it gets paused while you play (for example you added a rule for the server you're on, or the server moved you to another address). For example *Freelook paused: banned on The Hive* or *Freelook paused: this server isn't identified*. Several features paused for the same reason share one toast: *Freelook and Hitboxes paused: banned on The Hive*.
- The launcher's card says *Paused: banned on The Hive* in gold. The in-game menu's card is tagged **PAUSED** in amber, with an amber edge. The Active Features list shows it in amber with *PAUSED*.
- It **comes back by itself** as soon as it's allowed again, for example when you leave that server. You don't need to switch it on again.

You can switch a server-rules feature on or off at any time, even while it's paused. It simply waits until it's allowed.

## Changing the list

Edit the list in the launcher: **Settings → Server rules**. You need the client loaded in the game.

| Control | What it does |
|---|---|
| *You're on: ...* | The server the client thinks you're on: its name and address, or just the address. *You're not on a server right now* otherwise. Handy for writing a match. |
| The list | Each rule with its name, its match text and what it bans, and a **Remove** button. |
| **Address or part of the name** | The match: an IP address like `1.2.3.4`, or part of the server's name like `hive`. |
| **Name to show** | Optional. The name for messages, like *The Hive*. |
| **Freelook & Snap Look** / **Every server-rules feature** | What the new rule bans. |
| **Add server** | Adds the rule. It applies straight away. |
| **Restore the starting list** | Replaces your list with the starting list above. |

If the list is empty, the launcher reminds you that server-rules features then run on every server the client can identify.

To ban one specific feature, such as Hitboxes or Waypoints only, edit the file (below).

## The file

The list is saved in `server-rules.json` in the [data folder](../reference/files.md). The client writes it whenever the list changes in the launcher.

```json
{
  "about": "Borderline features (server rules) are switched off on these servers. ...",
  "rules": [
    {
      "features": ["view.freelook", "view.snaplook"],
      "match": "hive",
      "name": "The Hive"
    },
    {
      "features": ["view.hitboxes", "view.waypoints", "view.addwaypoint", "view.removewaypoint"],
      "match": "example.net",
      "name": "Example Network"
    }
  ],
  "version": 1
}
```

- `features` takes the IDs from the [table above](#which-features), or `"*"` for all of them. Waypoints, Add Waypoint and Remove Nearest Waypoint are separate features, so list all three to cover waypoints fully.
- A rule needs a `match` and at least one feature; rules without them are skipped.
- The client reads the file when it loads. After editing it by hand, **Reload client** in the launcher (or unload and inject again).

!!! warning "Keep the file valid JSON"
    If the client can't read the file (for example a missing comma), it goes back to the starting list. Your file isn't lost: it's renamed to `server-rules.unreadable-<date>-<time>.json` in the same folder, and a toast says so. Fix it and rename it back to `server-rules.json`, then reload the client.
