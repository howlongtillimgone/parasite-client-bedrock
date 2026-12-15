# Changelog

What changed in each version. Parasite Client follows the game: each release names the Minecraft version it was
tested with.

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
