# Testing

Parasite Client has four kinds of test, from pure logic that runs on every build to checks inside the real game. This page covers each one, the crash catcher that watches the game during the in-game test, and the local server used to check SERVER mode.

| Test | Needs | Command | Checks |
|---|---|---|---|
| [Gate tests](#gate-tests) | Nothing | Runs in `build.ps1`, or `bin\Release\GateTests.exe` | The mode gate's and server rules' logic, exhaustively, and the decisions some features make |
| [Launcher self-test](#launcher-self-test) | Nothing | `ParasiteLauncher.exe --selftest <folder>` | The launcher against made-up client states |
| [In-game self-test](#in-game-self-test) | Minecraft, your own world | `ParasiteLauncher.exe --gametest` | Every hook and feature, inside the game |
| [Local server](#local-server-testing) | Minecraft, a local server | `tools\bds\start-test-server.ps1` | That SERVER mode holds on a real server (by hand) |

## Gate tests

[`tests/src/GateTests.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/tests/src/GateTests.cpp) builds into `GateTests.exe`, a console program that includes only [`gate/GateLogic.hpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/gate/GateLogic.hpp) and [`gate/ServerRulesLogic.hpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/gate/ServerRulesLogic.hpp). Those headers hold the gate's decisions with no game or Windows code, which is what makes them testable.

| Test | What it proves |
|---|---|
| `testEvaluate` | Each signal on its own: anything unknown or wrong gives SERVER; others present (or an unknown count) gives HOSTED; only a fully confirmed world, alone, gives SINGLE-PLAYER. |
| `testExhaustive` | Every combination of the four signals, player counts and world keys (648 combinations): overpowered scopes are allowed only when every signal positively says "your own world", and `OpSolo` only when you're alone. |
| `testStabilizer` | Upgrades wait 1.5 seconds, downgrades are instant, and flickering signals never upgrade. |
| `testWorldChange` | A different world starts again from SERVER; a server join keeps SERVER for as long as it's seen. |
| `testServerRules` | The server-rules scope for every mode and verdict, judging and matching (case, exact addresses, `*`, blank rules), and that an unidentified server never allows a server-rules feature. |
| `testNames` | The mode names the launcher and HUD show. |
| `testFeatureLogic` | The decisions in `modules/FeatureLogic.hpp`: distance travelled, portal coordinates, when an item is low or used up, which slot to refill from, and when Safe Walk holds sneak (walking at an edge from every direction and speed). |
| `testInputLogic` | The decisions in `input/InputLogic.hpp`: no jump after the mouse was blocked or its speed changed, one position per mouse, the click limiter, and which key messages the game gets for held and hidden keys (nothing is ever left stuck). |

It prints each failure with its line, then a total such as `GateTests: 3172 passed, 0 failed`, and exits with 1 if anything failed. [`build.ps1`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/build.ps1) runs it after every build and fails the build if it fails. Run it on its own with:

```powershell
.\bin\Release\GateTests.exe
```

Any change to the gate or server-rules logic needs new `CHECK`s here, and the exhaustive test must keep passing unchanged. If a change makes it fail, the change is wrong.

## Launcher self-test

```powershell
.\bin\Release\ParasiteLauncher.exe --selftest C:\path\to\an\empty\folder
```

[`launcher/Core/SelfTest.cs`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/launcher/Core/SelfTest.cs) checks the launcher without the game or the pipe. It opens the main window off-screen, uses `<folder>\data` as its data folder, and feeds it made-up client states shaped like the real [state reply](pipe-protocol.md#the-state-reply) (`ClientLink.FakeState`, `Worker.Fake`). Commands the UI would send are recorded instead of sent.

It checks, among other things, that:

- SINGLE-PLAYER shows overpowered and single-player-only features, HOSTED hides the single-player-only ones, and SERVER shows no overpowered features at all;
- a server-rules feature banned on the made-up server shows as paused, with the server's name;
- switches, settings, key buttons, stars and the HUD look controls send the right pipe commands, one per change;
- Right Shift and Insert can't be bound;
- profiles save and apply as commands, and the Tools and Settings pages list what they should;
- with no client connected there are no feature cards;
- the [updater](../using/updates.md) offers only newer versions, refuses a wrong SHA-256, a wrong size, a link that isn't a GitHub download and a broken or mismatched signature, never offers updates to a copy built from source, and starts the installer with the right switches. It uses a made-up `latest.json` and a tiny download server on `127.0.0.1`, so it needs no internet.

Results go to `<folder>\selftest.txt` (a `PASS` or `FAIL` line per check, then the totals), with a PNG of each page (`1-home.png` to `8b-settings-updates.png`) in the same folder. Exit code 0 means everything passed.

## In-game self-test

!!! warning "Only in your own single-player world"
    The in-game test changes things where you are. In your own worlds it jumps (High Jump and Long Jump, with No Fall Damage on), places a block under you and breaks it again if you hold one, and may eat or move items. In single-player it sends a chat line and runs `/time query daytime`. Use a world of your own that you don't mind it touching, never a server or a Realm.

    Pick a Creative or Peaceful world, or a safe spot: you stand still for about a minute, so mobs can reach you. The test stops by itself as soon as you get hurt, and counts that as a failure because it didn't finish.

```powershell
.\bin\Release\ParasiteLauncher.exe --gametest
```

| Option | Effect |
|---|---|
| `--no-reload` | Use the client already in the game instead of reloading the newest build. |
| `--no-crash-watch` | Don't attach the [crash catcher](#the-crash-catcher) (for example when your own debugger is attached). |

### What happens

[`launcher/Core/GameTestCli.cs`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/launcher/Core/GameTestCli.cs) drives it from outside, and [`client/src/test/GameTest.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/test/GameTest.cpp) runs inside the game:

1. Minecraft must already be running.
2. Unless you pass `--no-reload`, the launcher unloads the client and injects the newest build. (If a launcher window with auto-inject puts it back first, that copy is used.)
3. It clears the previous `report.txt`, `progress.txt` and `done.flag`, keeps only the three newest crash dumps, and starts the crash catcher.
4. It writes `data\selftest\run.flag`. The client checks for that file every 60 frames, deletes it and starts.
5. The client waits, for up to 3 minutes, until you're in a world, not paused, with no inventory, chat or menu open, for 4 seconds in a row. Toasts in the game tell you what it's waiting for. Click into Minecraft and keep playing.
6. It runs for about a minute. Keep your hands off the mouse and keyboard.
7. The launcher waits up to five and a half minutes for `done.flag`, then prints the report.

Exit codes: **0** everything passed, **1** something failed, **2** it couldn't run (Minecraft not running, injection failed, no report in time) or the game closed or crashed. Started from a console, the launcher writes its progress there; it always also writes `data\selftest\cli.log`.

### What it checks

| Group | Checks |
|---|---|
| Setup | Every signature (`signatures N/N`, plus a failure per missing one), each game-data part's status, the game reading the mouse through the client's hook, screen effects (Direct3D 11), the mode. |
| Stats | Health, hunger, items and nearby entities can be read. |
| Camera | Zoom, FOV changer, front perspective, Freelook and its release, no hurt cam and view bobbing; Freecam, once the client reports that it works, with your forward key pressed to check that your player stays put. |
| World look | Time, weather and fog colour. |
| Screen effects | Upside down and hue. |
| Chat | A local line shows and is read back. In single-player only: a chat line is sent and echoed (signed chat or not), and a command runs. |
| Movement | In your own worlds, standing on the ground: High Jump and Long Jump peak where they should, and the leap is stopped. Safe Walk looks at the ground, a held sneak key makes you sneak and is let go again, and Safe Walk sees the same floor while you sneak. |
| Players | Status flags, your hurt time, the player list and the Tab List. |
| Inventory, Building | In your own worlds: your inventory on the in-game server and the best tool for the block under you; an item moved to an empty slot and back; Scaffold, if you're holding a block. |
| World | In your own worlds: the dimension you're in, the Portal Calculator and Path Trail. |
| Render | Sky and weather hidden, entities and hand hidden, block outline, hurt colour, view model. |
| Game UI | Chat timestamps, the game's hotbar and chat moved and put back, scoreboard hidden, clear chat. |
| HUD | The ParasiteGames look with frosted panels, the Classic look, the live HUD editor (snap to centre, undo), the Quick Wheel, a profile applied in the game. |
| Overlay | Pictures and sound loaded, the frame limit that Background FPS Saver uses, the splash, in-game menu pages, the menu closing, a profile saved from the game. |
| Features | Every feature switched on for 8 frames, checked that it stayed on, and put back. |

The feature sweep skips one-press and always-on features, overpowered features the gate doesn't allow at that moment, and a fixed list: `extras.discord`, `chat.autogg`, `view.cleanmode`, `input.centrecursor`, `extras.mumble`, `world.nuker` and `combat.killaura` (they act outside the game, or break blocks or hit mobs around you). At the end it takes a picture of the HUD with a set of HUD features on, and every feature goes back to how it was before the test.

### Results

Everything goes to `data\selftest`:

| File | What |
|---|---|
| `report.txt` | The results, rewritten after every step. The first line names the client, the game version that's running (with *(tested: ...)* when it isn't the tested one), the mode and the time taken. It's marked `UNFINISHED` until the end. Then `N passed, N failed, N skipped`, and one `PASS`, `FAIL` or `SKIP` line per check, grouped. |
| `progress.txt` | The step (or feature) running now. After a crash, this says where it happened. |
| `done.flag` | Written at the end, with the totals. |
| `NN-name.png` | Pictures of the finished frame with the HUD (Direct3D 11). |
| `cli.log` | The launcher's side of the run. |
| `crash-<time>.dmp` | A crash dump, if the game crashed. |

The report looks like this (shortened):

```text title="data\selftest\report.txt"
Parasite Client 0.1.0 self-test - game 1.26.70.3 - SINGLE-PLAYER (your world, alone) - 70 s
... passed, 0 failed, ... skipped


[Setup]
PASS  signatures 68/68
...

[Features]
PASS  FPS  -  ran
...
```

!!! note "Look before you share"
    The pictures, the report and the client log show your game: they can include your gamertag, world names and coordinates. Check them before attaching them to an issue.

To add a check for your own feature, see [Writing a feature](writing-a-feature.md#adding-tests).

## The crash catcher

During `--gametest` only, [`launcher/Core/CrashCatcher.cs`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/launcher/Core/CrashCatcher.cs) watches Minecraft as a debugger, because Windows' own crash report keeps no dump and a fail-fast crash can't be caught inside the game. It changes nothing in the game:

- every exception goes straight back to the game's own handlers, exactly as without it;
- on a crash (an exception nobody handled, or a fail-fast) it writes `data\selftest\crash-<yyyyMMdd-HHmmss>.dmp` with `MiniDumpWriteDump`: thread stacks and the memory they point at, thread and memory-region information, unloaded modules, but not the game's whole memory;
- it detaches when the test ends, and the game keeps running if the launcher is closed.

After a crash, the launcher prints the exception code and address (and the fail-fast reason; 10 means Control Flow Guard stopped a call to a bad address), the dump's path, the last step from `progress.txt`, and the results so far. Only one debugger can attach to a process, so pass `--no-crash-watch` if you're debugging the game yourself.

Read a dump with [`tools/re/crashstack.py`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/tools/re/crashstack.py) (needs `capstone`):

```powershell
python tools\re\crashstack.py data\selftest\crash-20261211-153000.dmp
python tools\re\crashstack.py data\selftest\crash-20261211-153000.dmp --all-threads --disasm 10
```

It prints the exception, the crashing thread's registers and its call stack, found by scanning the stack for return addresses that follow a call. Each frame is shown as module + RVA. For `Minecraft.Windows.exe` it adds the start of the function (from `.pdata`) and its name when one of the `sigs-*.json` files for that build of the game knows it. If the installed game isn't the build that crashed, it says so and leaves out the game frames it can't check. For `ParasiteClient` and Windows DLLs it uses the symbol from a matching PDB through dbghelp, so keep the `.pdb` from the build that crashed. Release builds name only the PDB's file, so it looks next to the DLL, in `bin\Release` and `bin\Debug`, and in each folder given with `--symbols DIR` (for a release, unzip its `ParasiteClient-x.y.z-symbols.zip` and pass that folder). `--disasm N` shows N instructions before each game call site (default 6).

## Local server testing

SERVER mode has to hold on a real server: the gate tests prove the logic, but only a server proves the signals. [`tools/bds/start-test-server.ps1`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/tools/bds/start-test-server.ps1) runs Mojang's Bedrock Dedicated Server on your own PC.

```powershell
.\tools\bds\start-test-server.ps1                      # start it (downloads the newest server on the first run)
.\tools\bds\start-test-server.ps1 -Version 1.26.70.3   # start that server version (downloads it if it isn't installed)
.\tools\bds\start-test-server.ps1 -Stop                # stop it
```

- **The server software isn't in the repository.** On the first run the script asks Minecraft's download service for the newest official Windows server (or the version you give with `-Version`), downloads it from Mojang, and unpacks it into `tools/bds/server/`, which is git-ignored. Downloading or running it means agreeing to the [Minecraft EULA](https://minecraft.net/eula) and Privacy Policy, the same terms as the game. Never commit it.
- After downloading, it sets test-friendly options in `server.properties`: the name "Parasite Test Server", creative mode, cheats off, allow list off.
- It starts the server hidden on `127.0.0.1:19132`, logging to `tools/bds/server.log`.
- The game and the server need to be the same version to connect. The script warns when the newest server isn't the version the client was tested with (`PC_TESTED_GAME_VERSION`). To change versions, stop the server and start it with `-Version` and the server version that matches your game: it downloads that one over the old one and keeps the test worlds. It notes which version it installed in `tools/bds/server/parasite-server-version.txt`.

Join it from **Play → Friends** (it shows up on the LAN) or **Play → Servers → Add Server** with address `127.0.0.1`, port `19132`. Then check:

- [ ] The badge and the launcher show **SERVER**, and Diagnostics shows "3. Joined a server: yes".
- [ ] The launcher's Features page and the in-game menu have no overpowered groups, and overpowered keys do nothing.
- [ ] Server-rules features run (the server is identified by its address and isn't on the list). In Settings → Server rules, add a rule for the server's address as the launcher shows it (`127.0.0.1` if you added the server by that address) covering one of them: it should pause with "banned on …".
- [ ] Leaving the server and opening your own world goes back to SINGLE-PLAYER after the checks have held for 1.5 seconds.

User-facing background: [Modes and fair play](../using/modes.md) and [Server rules](../using/server-rules.md).
