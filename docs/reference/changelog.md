# Changelog

What changed in each version. Parasite Client follows the game: each release names the Minecraft version it was
tested with.

## Unreleased

## 0.4.0: overlay overhaul and 38 new features

The mode gate is unchanged. Overpowered features still never run on a server, a Realm or someone else's world.

In-game testing of this version is still outstanding. Overlay screenshots in the docs still show the previous overlay and need recapturing.

### Overlay
- **In-game menu.** Grouped navigation, a compact feature list with All / On / Off filters, and an inspector for the selected feature's settings, key, star and HUD look. Profiles, HUD look, Settings and Diagnostics use the same ink plates.
- **HUD.** Stronger default zones for unmoved items, ink plates with a top red-to-gold bar and gold corner ticks, and Oswald toasts. Saved positions, the live editor and per-item style still work.
- **Wheel, splash and editor.** The Quick Wheel, splash and HUD editor use the same frost fallback, plates and Oswald labels. DirectX 11 still frosts the frame; DirectX 12 still uses a denser ink wash.

### New: anywhere, servers included
- **Frame Time, FPS Graph, Ping Graph, Uptime.** Frame time in milliseconds, small graphs of FPS and ping, and how long the client has been loaded.
- **Dimension, Player Count, Inventory Fill, Hotbar, Fall Distance, Velocity, Status, Item Finder, Block Face.** Extra HUD items from data the client already reads.
- **Chunk.** The chunk you're in. Shown in your own worlds only, like Coordinates.
- **Cycle Perspective, Lock Perspective.** Step through camera views, or keep one view.
- **Auto Walk, Toggle Jump.** Walk forward or keep jumping, as if holding the key.
- **Chat Mentions, Chat Mute.** A toast when chat mentions your name, and a HUD of recent chat with chosen words left out.
- **AFK Reminder, Notes, Panic.** An idle reminder, a note on the HUD, and a key that switches off every overpowered feature.

### New: your own worlds only
- **Bunny Hop, Parkour, Fast Fall, Fast Swim, Home, VClip.** Extra movement for your own worlds.
- **Mob Radar, Mob Nametags, Block Search.** See nearby mobs and named blocks. Players are not shown.
- **Player Radar.** Other players on a radar. Alone only.
- **Vein Miner, Tower, Auto Potion, Tunneller.** Extra building and survival tools.
- **Trigger Bot.** Hits a hostile mob when your crosshair is on it. Alone only, never players.

## 0.3.0: Minecraft 1.26.71 and eight new features

*Tested with Minecraft: Bedrock Edition 1.26.71.1 (Windows, GDK).*

### New: anywhere, servers included
- **Session Stats.** A HUD item with your play time, blocks travelled, hits and deaths. It can start again each time
  you join a world.
- **Hit Marker.** A small mark flashes at your crosshair when your hit lands. Pick its size, colour and how long it
  shows, and add a sound if you like.
- **Background FPS Saver.** Lowers the game's frame rate while you're in another window (30 by default). Full speed
  comes back as soon as you return.
- **Low Item Warning.** Tells you when the blocks, food or arrows you're using are about to run out, and when you've
  used the last one.

### New: your own worlds only
- **Path Trail.** Draws a line where you've walked, so you can find your way back out of a cave.
- **Portal Calculator.** Shows where to build the matching portal in the Nether or the Overworld.
- **Safe Walk.** Sneaks for you when your next step is a drop, so you don't walk off the edge. Jump to go over it.
- **Hotbar Refill.** When the stack in your hand runs out or your tool breaks, takes more of the same from your
  inventory.

### Fixes
- **Works with Minecraft 1.26.71.1.** Some features depend on exact places in the game's code, and 0.2.1 greys them
  out on that version: chat, health and item HUD items, potion effects, hit-based features such as the combo counter,
  Tab List, moving the game's own HUD, changes to what the game draws, and the building and inventory features for
  your own worlds. Every one of those places was found again and checked in the new version.
- **Toggle Sprint, Toggle Sneak, Sensitivity, CPS Limiter and Disable Mouse Wheel now change what the game does.** They
  switched on without an error, but the game reads your mouse and keyboard in a different way from the one they changed,
  so nothing happened. The mouse half of the menu and Quick Wheel's input blocking had the same problem.

### For developers
- `client/src/modules/FeatureLogic.hpp` holds the decisions the new features make, free of game code, and the gate
  tests check them. The in-game test has steps for moving items, Safe Walk, the Portal Calculator and the frame limit.
- `tools/re` has signature files for 1.26.71.1 and [a note](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/tools/re/FINDINGS-6-1.26.71.md)
  on what moved and how each address was checked. No signature pattern changed.
- `client/src/input/InputLogic.hpp` works out what the game is told about your mouse and keyboard, free of game code, and
  the gate tests cover it. The mouse hook now picks the GameInput version the game uses, and held keys go in as window
  messages. The in-game test checks that both really reach the game, and stops by itself if you get hurt.
- `tools/re/crashstack.py` names game functions only from the signature files made for the build that crashed, and
  says so when the installed game is a different build.

## 0.2.1: Join the Discord

*Tested with Minecraft: Bedrock Edition 1.26.70.3 (Windows, GDK).*

### New
- **Join the Discord.** Home and **Settings → About** in the launcher link to the ParasiteGames Discord, which has
  a Parasite Client area for help and chat, and posts every new release.

### Fixes
- **Release files no longer contain the folder they were built in.** The launcher and the client DLL now name only
  their debug-symbols file, not where it was on the build PC. Releases are built from a neutral drive letter, so the
  symbols zip has no such paths either, and the release script checks every file for them before publishing.

### For developers
- `build.ps1 -Rebuild` builds everything from scratch. `tools/re/crashstack.py` looks for PDBs next to the DLL, in
  `bin\Release` and `bin\Debug`, and in folders given with `--symbols DIR` (for example an unzipped symbols zip).

## 0.2.0: installer and one-click updates

*Tested with Minecraft: Bedrock Edition 1.26.70.3 (Windows, GDK).*

### New
- **An installer.** [Download it](../getting-started/install.md) and run it: it installs for your Windows account
  (no admin rights), adds a Start menu entry, and keeps your settings when you update or reinstall. Uninstalling asks
  before removing your settings.
- **One-click updates.** The launcher checks for a new version when it starts and every 6 hours, by downloading one
  small file from GitHub. When there is one, Home shows what's new with an **Update now** button: it downloads the
  installer, checks its SHA-256 (and its signature, once releases are signed), installs it quietly and opens again.
  Nothing installs until you click. See [Updates](../using/updates.md).
- **Settings → Updates:** your version, **Check for updates**, and a switch for the automatic checks.
- After an update, Home says when the game still has the old client loaded, so you can **Reload client**.
- The client DLL now carries its version and ParasiteGames details in its file properties.

### Fixes
- **Unreadable settings files are kept.** If `config.json`, `server-rules.json` or `waypoints.json` can't be read,
  the client renames it to `<name>.unreadable-<date>-<time>.json` and says so in a toast, instead of writing over it
  at the next change. Waypoints are now saved through a temporary file too.
- **The launcher keeps your accent colour.** Its HUD settings used to send ParasiteGames red with every change,
  undoing an accent picked in the in-game menu.
- **Waypoint edits stay in their world.** Unsaved edits in **Tools → Waypoints** are dropped when you leave the world
  or server they were for, and the client ignores a save meant for somewhere else.
- **Key-bind clash notes follow the game.** The gold notes in **Tools → Key binds** update when you rebind a control in
  Minecraft's settings.
- **Pause toasts when you join.** Joining a server that pauses a server-rules feature now says so; several features
  paused for the same reason share one toast.
- **Right-click to reset one HUD item** in **Tools → HUD layout**.
- The in-game test report names the game version that's running, not the one the client was tested with.
- `start-test-server.ps1` no longer claims to fetch the server matching your game: it fetches the newest, warns when
  that isn't the tested version, and takes `-Version` to install a chosen one.
- Removed an unused join signal from the mode gate (`gate::reportJoin`, never called). No change in behaviour.

## 0.1.0: first public release

*Tested with Minecraft: Bedrock Edition 1.26.70.3 (Windows, GDK).*

### Client
- **121 features** in nine groups: HUD, Visuals, Input, Chat, Extras (anywhere) and Movement, Vision, World,
  Combat (your own worlds only). See the [feature catalogue](../using/features.md).
- **The mode gate:** <span class="pc-mode sp">SINGLE-PLAYER</span>, <span class="pc-mode hosted">HOSTED</span>
  and <span class="pc-mode server">SERVER</span>, decided every frame from several independent signals and failing
  safe to SERVER. Four scopes: anywhere, your worlds, alone only, and server rules.
- **Server rules:** borderline features (Freelook, Snap Look, Hitboxes, Waypoints and others) pause on any server
  whose rules you haven't marked as allowing them.
- **The ParasiteGames HUD:** frosted panels, gliding numbers, big bold or inline numbers, glow, flares, smoke and
  veins, toasts with symbols, a mode badge, and sound effects. Presets: ParasiteGames, Minimal and Classic.
- **In-game menu** on ++insert++: every feature with its settings, favourites, key binds with clash warnings,
  search, profiles, the HUD look and diagnostics.
- **Live HUD editor:** drag with snapping and guides, resize from the corner, per-item style, add items, undo,
  and ghosts of the game's own HUD so nothing overlaps.
- **Quick Wheel** on ++left-alt++: favourites, type to search, right-click to bind, profiles on the outer ring.
- **Full-screen splash** when the client loads (can be switched off).
- **Freecam** that moves the picture, not just the culling origin.
- Signed chat support: chat hotkeys and other chat features send through the game's own chat screen.

### Launcher
- WPF launcher in the ParasiteGames look: Home, Features, Tools and Settings.
- Inject, reload and unload; inject automatically whenever Minecraft starts.
- Favourites, quick toggles, profiles, a key-bind overview that shows clashes with the game's own keys, a waypoint
  manager, and every HUD look option.
- ++right-shift++ in the game brings the launcher forward (now from a background thread, so the game never freezes).

### Testing and tools
- 2,789 gate checks, a launcher self-test, and an in-game test (`--gametest`) with a crash catcher that saves a
  minidump if the game crashes, plus `tools/re/crashstack.py` to read it.
- Reverse-engineering notes and signature tools for updating to new game versions (`tools/re`).
- A local Bedrock Dedicated Server set-up for testing SERVER mode (`tools/bds`).
