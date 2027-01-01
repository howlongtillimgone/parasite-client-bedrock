# Profiles, keys and waypoints

Profiles save your whole setup under a name so you can switch between, say, a PvP setup and a building setup in one click. This page also covers favourites, the key-binds list with its clash colours, and waypoints.

## Profiles

A profile is a snapshot of every feature at the moment you save it.

| A profile stores | A profile doesn't store |
|---|---|
| Which features are on or off | The HUD look (style, opacity, blur and the rest of the theme) |
| Each feature's settings, including each HUD item's own style | Your favourites (applying a profile never changes them) |
| Each feature's key | The server-rules ban list |
| Each HUD item's position | Waypoints |
| The profile's name and when it was saved | Launcher settings such as auto-inject |

Profiles are files in the `profiles` folder of your [data folder](../reference/files.md), one `<name>.json` per profile. The launcher and the client read and write the same files, so a profile saved in one shows up in the other. You can copy them to another PC.

### Saving, applying and deleting

You need the client loaded in the game to save or apply a profile.

=== "Launcher, Tools page"

    - Type a name and click **Save current as profile**.
    - Each saved profile has **Apply**, **Overwrite** (save what you have now over it) and **Delete**.
    - The line under the list says what happened, for example *Applied "PvP" (12 change(s)).*

=== "Launcher, Home"

    The **Profiles** box shows a button for each profile (up to eight). One click applies it.

=== "In-game menu"

    **Insert → Profiles** lists your profiles with **Apply** and **Delete**. Under **SAVE WHAT YOU HAVE NOW**, type a name and click **Save profile**. A profile with the same name is replaced.

=== "Quick Wheel"

    Your profiles (up to eight) sit on the [Quick Wheel's](quick-wheel.md#profiles-on-the-outer-ring) outer ring. Point at one and let go.

Names can use letters, numbers, spaces, hyphens and underscores; any other characters are dropped. **Delete** removes the file straight away, with no undo.

### Applying only switches on what's allowed

Applying a profile sets everything it stores, then shows a toast (*Profile: PvP*). Switching features on goes through the [mode gate](modes.md) like any other switch:

- **Overpowered features** in a profile only switch on where the mode allows them. Apply your "Survival tricks" profile on a server and Fly stays off. Apply it again in your own world to switch them on.
- **Solo-only features** stay off while friends are in your world.
- **Server-rules features** switch on, and may [pause](server-rules.md#what-paused-means) on a server that bans them.

## Favourites

Click the **star** on a feature to make it a favourite. Stars are on:

- feature cards on the launcher's **Features** page and Home's quick toggles,
- feature rows and the inspector in the in-game menu.

Favourites are saved by the client (in `config.json`), so the launcher and the game always show the same stars. They appear in four places:

| Where | What you get |
|---|---|
| Launcher **Features** → **Favourites** chip | Only your starred features. |
| Launcher **Home** → **Quick toggles** | The first six favourites that are allowed right now, each with a switch. |
| In-game menu → **Favourites** | All your starred features, as a list with an inspector. |
| [Quick Wheel](quick-wheel.md) | The first eight favourites that can be switched right now. |

They're listed in the client's feature order, not the order you starred them. Applying a profile doesn't change your favourites.

## Key binds

The launcher's **Tools → Key binds** list shows every feature that has a key, sorted by key, so you can see your whole keyboard at once.

| Column | What it shows |
|---|---|
| Name | The feature. |
| Key | The key. Click it, then press a new key. ++esc++ clears it. ++insert++ and ++right-shift++ are ignored. |
| Notes | Clashes and how the key works (below). |

| Note | Colour | Meaning |
|---|---|---|
| *also Fly, Zoom* | <span style="color:#dc2a22">red</span> | Two or more features share this key. Pressing it switches them all. |
| *also the game's swap offhand key* | <span style="color:#d4a52c">gold</span> | One of Minecraft's own controls uses this key too. Both will happen when you press it. |
| *hold* | grey | A hold-key feature, like Zoom. |
| *press* | grey | A one-press feature, like Screenshot. |

The game's own keys come from Minecraft's settings file (`options.txt`, in the most recently used of your Minecraft user folders). The launcher and the client only read it; they never change it. Minecraft saves the file when you leave its settings, and the gold notes follow within a couple of seconds.

Features without a key aren't in this list. Bind them on the Features page or in the in-game menu first. The in-game menu and the Quick Wheel give the same warnings as text when you bind a key, for example *now on G - also used by Snap Look*.

## Waypoints

Waypoints are markers you drop in a world, shown with their name, distance and a light beam. They belong to three [server-rules](server-rules.md) features in the [Visuals group](features.md#visuals):

| Feature | What it does |
|---|---|
| **Waypoints** | Shows your waypoints in the world. Settings: **Show up to** (distance, default 2000 blocks), **Light beam**, **Show coordinates**, **Add a waypoint where you die** (on by default; the waypoint is called *Death*). |
| **Add Waypoint** | Press its key to drop a waypoint where you stand. |
| **Remove Nearest Waypoint** | Press its key to delete the waypoint closest to you. |

Neither key feature has a key until you give it one.

Waypoints are saved **per world and per server**: each of your worlds has its own list, and each server (by its name or address and port) has its own. On a server, waypoints need the client to know which server it is, and they pause where the server's rules ban them.

### Managing waypoints in the launcher

The launcher's **Tools → Waypoints** section edits the list for the world or server you're in right now. The heading says which, for example *Waypoints in this world*.

| Control | What it does |
|---|---|
| Colour dot, name, X, Y, Z | Edit a waypoint's name and position. |
| Colour swatches | Change its colour. |
| **Delete** | Removes it from the list. |
| **Add one here** | Adds a waypoint where you're standing, straight away (through the Add Waypoint feature). |
| **Add at coordinates** | Adds a row at 0 64 0 for you to fill in. |
| **Save changes** | Sends the whole list to the game. Edits aren't applied until you click it. |

Edits belong to the world or server you made them in. If you leave it before clicking **Save changes**, they're dropped (the section says so) and the list switches to where you are now, so they can't end up in the wrong world.

Waypoints only show in the game while the **Waypoints** feature is on. All waypoints live in `waypoints.json` in the [data folder](../reference/files.md).
