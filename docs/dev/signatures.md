# Signatures and game updates

Minecraft updates move the game's code around, so the client finds the functions it needs at run time by searching the game for byte patterns. This page explains that scan, what happens when a pattern isn't found, the analysis toolkit in `tools/re`, and the step-by-step procedure for a new Minecraft version.

## How the client finds game functions

At start-up `sdk::init()` calls `sigs::scanAll()` in [`client/src/sdk/Signatures.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/sdk/Signatures.cpp). For every entry in the built-in table it searches the game's `.text` section with [libhat](https://github.com/BasedInc/libhat) (vendored in `third_party/libhat`, built with its SSE, AVX2 and AVX-512 scanners):

```cpp title="client/src/sdk/Signatures.cpp"
const auto first = hat::find_pattern(begin, end, hat::signature_view{ sig });
if (!first.has_result()) { e.detail = "not found in this game version"; return; }
// A pattern must match exactly once, or we can't trust it.
const auto second = hat::find_pattern(first.get() + 1, end, hat::signature_view{ sig });
if (second.has_result()) { e.detail = "matches more than once"; return; }
e.address = reinterpret_cast<uintptr_t>(first.get()) + e.offset;
e.found = true;
```

Each pattern is searched twice (to prove it's unique), so the scan runs on up to eight threads. The log gets one line per signature and a total, for example `Signatures: 68/68 found in ... ms`. Code elsewhere asks for an address with `sigs::get(Id)`, which returns 0 for anything not found.

### The `kBuiltIn` table

Each signature has an `Id` in [`Signatures.hpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/sdk/Signatures.hpp), commented with the game function and the findings file that describes it, and one row in `kBuiltIn`:

```cpp title="client/src/sdk/Signatures.cpp"
struct BuiltIn { Id id; const char* name; const char* pattern; int offset = 0; };
// 1.26.71.1 - verified unique with tools/re/sigcheck.py
constexpr BuiltIn kBuiltIn[] = {
    { Id::PlayerTickWorld, "Player::tickWorld",
      "55 41 57 41 56 41 55 41 54 56 57 53 48 81 EC 28 02 00 00 48 8D AC 24 80 00 00 00 44 0F 29 95 90 01 00 00" },
    // ...
    { Id::ChatCreateChat, "TextPacket::createChat",
      "C6 44 24 20 00 4C 8D 45 F0 4C 8D 4D 50 48 8B 4D 70 B2 01", -933 },
    // ...
};
```

| Column | Meaning |
|---|---|
| `id` | The `sigs::Id` the code asks for. |
| `name` | The game function's name. Used in the log, Diagnostics, the self-test report, and as the key for [overrides](#overrides-without-rebuilding). It matches the key in `tools/re/sigs-*.json`. |
| `pattern` | Space-separated hex bytes; `??` is a wildcard byte. Patterns normally start at the function's first byte, with relative call targets and RIP-relative displacements wildcarded so they survive code moving. |
| `offset` | Added to the match. Used when the only unique pattern is inside the function: `TextPacket::createChat` is found 933 bytes into it. |

The current source has 68 built-in signatures, all for Minecraft 1.26.71.1.

## When a signature is missing

Nothing crashes, and nothing guesses. The client:

1. **Logs it**, as `Signature <name>: MISSING - <reason>`. The reason is `not found in this game version`, `matches more than once` or `bad pattern`.
2. **Skips the hook.** The hook helpers in each `sdk/*.cpp` file only hook addresses that were found, and that part of the SDK reports itself as not ready.
3. **Greys out the features that need it.** Their `available()` returns `false` and `unavailableReason()` says why, for example "the field-of-view hook isn't available on this game version". The launcher and the in-game menu show the reason, and the manager switches the feature off if it was on.
4. **Fails safe in the gate.** If `Player::tickWorld` or `ServerLevel::_subTick` is missing, the gate's "in a world" and "in-game server" signals stay unknown, so the mode stays SERVER and no overpowered feature can run.
5. **Shows it in Diagnostics.** The launcher's Settings → Diagnostics (and the in-game Diagnostics page) list every signature with its offset or the reason, and the in-game self-test reports each missing one as a failure.

### Version-gated code

Not everything can be a signature. Some parts use fixed addresses checked only for 1.26.71.1: vtables (for example `kGameModeVtblRva` in `sdk/Combat.cpp`), the mob-effect table, and struct offsets inside the game's objects. Those parts run only when the game's file version equals `PC_TESTED_GAME_VERSION` in [`client/src/Version.hpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/Version.hpp); on any other version they report "not available on this game version" and their features are greyed out. Reads through the EnTT registry are also checked at run time (`sdk::playerDataValid()`, the abilities layout calibration) before any feature that writes game data may run.

## Overrides without rebuilding

The client also reads `data\sigs\<game version>.json` at start-up, where `<game version>` is the game's file version exactly as the client log's `Game:` line shows it. It replaces built-in patterns by name:

```json title="data\sigs\<game version>.json"
{
  "sigs": {
    "Player::tickWorld": { "pattern": "55 41 57 41 56 41 55 41 54 56 57 53 ..." },
    "LevelRendererPlayer::getFov": { "pattern": "56 57 53 48 83 EC 60 ..." }
  }
}
```

- Keys must match a `name` in `kBuiltIn`. Other keys are ignored, so an override can replace a pattern but not add a new signature.
- Only `pattern` is read. The built-in `offset` still applies.
- The `tools/re/sigs-*.json` files use the same keys and a `pattern` field, and the client ignores their extra fields, so a checked copy of one works as an override file.
- Overridden entries are logged as `Signature <name> taken from <file>` and show `(override)` in Diagnostics.

An override is trusted as much as a built-in pattern, and version-gated code stays off on an untested version. Use overrides to try out a new version, then put the patterns in the source.

## The `tools/re` toolkit

Small Python scripts for finding and re-checking the game addresses the client uses. They read `Minecraft.Windows.exe` from disk through `mmap` and never modify it. You need Python 3 (the toolkit's README was written against 3.14) with `capstone` and `numpy`:

```powershell
pip install capstone numpy
$EXE = "C:\XboxGames\Minecraft for Windows\Content\Minecraft.Windows.exe"
```

The scripts import each other, and Python puts a script's own folder on its path, so you can run them from the repository root as `python tools\re\<script>.py`. Full notes: [`tools/re/README.md`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/tools/re/README.md).

| Script | What it does | Usage |
|---|---|---|
| [`sigcheck.py`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/tools/re/sigcheck.py) | Checks a signature file against the exe: every pattern must match exactly once, every `entt_assure` must resolve to one call target. Prints `OK` or `FAIL` per entry, notes when an RVA has moved, exits with 1 on any failure. | `sigcheck.py $EXE sigs-1.26.71.json` |
| [`sigmaker.py`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/tools/re/sigmaker.py) | The shortest unique pattern for a function start or an instruction. Relative operands are wildcarded; uniqueness in `.text` is verified. | `sigmaker.py $EXE 0xRVA [--max 96]` |
| [`anchors.py`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/tools/re/anchors.py) | Finds functions from text the game keeps: function-signature strings in assert descriptors and profiler labels. These survive updates far better than byte patterns. | `anchors.py $EXE "virtual void __cdecl ServerLevel::_subTick(void)"`, or `--grep "MinecraftGame::"` |
| [`xrefs.py`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/tools/re/xrefs.py) | Index of RIP-relative references and direct calls. Built once per exe (about a minute) and cached in `%TEMP%\parasite_re_cache` (or `$RE_CACHE`). | `xrefs.py $EXE --string "text"`, `--substring`, `--rva 0x...`, `--calls-to 0x...` |
| [`disasm.py`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/tools/re/disasm.py) | Disassembles the function containing an RVA (from `.pdata`), annotating RIP-relative targets and strings. | `disasm.py $EXE 0xRVA`, `--around N`, `--count N` |
| [`pe.py`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/tools/re/pe.py) | The PE64 reader the others use: sections, RVA and file-offset conversion, function bounds from `.pdata`. | `from pe import PE` |
| [`entt_hash.py`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/tools/re/entt_hash.py) | EnTT component type ids (FNV-1a 32 of the type name), and which variant the binary uses. | `entt_hash.py $EXE StateVectorComponent ...` |
| [`compsize.py`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/tools/re/compsize.py) | Infers EnTT component sizes from the code that indexes them. | `compsize.py $EXE TypeName ...` |
| [`crashstack.py`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/tools/re/crashstack.py) | Reads a crash dump from the in-game self-test. See [Testing](testing.md#the-crash-catcher). | `crashstack.py <dump>` |

### Signature files

`tools/re/sigs-1.26.71*.json` are the machine-readable results for 1.26.71.1, one file per area: `sigs-1.26.71.json` (ticks, game, EnTT pools), and `-camera`, `-chat`, `-freecam`, `-gameplay`, `-items`, `-render`, `-ui`. They hold far more than the client uses (callers, alternatives, instructions used to confirm offsets). Every entry looks like this:

```json title="tools/re/sigs-1.26.71.json"
"Player::tickWorld": {
  "kind": "function",
  "rva": "0x33B70C0",
  "confidence": "high",
  "pattern": "55 41 57 41 56 41 55 41 54 56 57 53 48 81 EC 28 02 00 00 48 8D AC 24 80 00 00 00 44 0F 29 95 90 01 00 00",
  "offset_note": "virtual index 179 in three Player-family vtables; ... this=Player*, [this+0x10]=entt registry*, [this+0x18]=EntityId."
}
```

| `kind` | Checked by |
|---|---|
| `function` | `pattern` matches exactly once, at the function's first byte. |
| `instruction` | `pattern` matches exactly once at the named instruction; an optional `offset` is added. |
| `entt_assure` | `type` names an EnTT component. The pool getter is found by scanning for `mov edx, <fnv1a32(type)>` followed by a `call`; every call site must agree on one target. |

`confidence` is `high` (seen directly in code), `medium` (consistent evidence) or `low` (a guess). `offset_note` says what the function takes, what calls it, and which offsets matter: read it before using an entry.

### Findings notes

The `FINDINGS*.md` files record what's known about the game's code, with confidence levels and a "Runtime checks, in order" list for confirming each finding in the game:

| File | Covers |
|---|---|
| [`FINDINGS.md`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/tools/re/FINDINGS.md) | EnTT component ids, the registry and pool layouts, the local player, detecting the in-game server |
| [`FINDINGS-2.md`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/tools/re/FINDINGS-2.md) | Entities, world-to-screen, blocks, GameMode |
| [`FINDINGS-3-camera.md`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/tools/re/FINDINGS-3-camera.md) | Field of view, perspective, freelook, hurt cam and bobbing, time, weather, fog |
| [`FINDINGS-3-chat.md`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/tools/re/FINDINGS-3-chat.md) | Incoming and outgoing chat, signed chat, names, death |
| [`FINDINGS-3-items.md`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/tools/re/FINDINGS-3-items.md) | Attributes, items, equipment, inventory |
| [`FINDINGS-4-gameplay.md`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/tools/re/FINDINGS-4-gameplay.md) | Placing, using items, inventory on the in-game server, knockback, status flags, player list |
| [`FINDINGS-4-render.md`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/tools/re/FINDINGS-4-render.md) | Block outline, hurt colour, hand and items, particles, render passes |
| [`FINDINGS-4-ui.md`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/tools/re/FINDINGS-4-ui.md) | Chat history, scoreboard, the game's own HUD controls, inventory screens |
| [`FINDINGS-5-freecam.md`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/tools/re/FINDINGS-5-freecam.md) | Where the rendered camera position is set |
| [`FINDINGS-6-1.26.71.md`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/tools/re/FINDINGS-6-1.26.71.md) | What moved in 1.26.71.1, the new fixed addresses, and how each was checked |

The `sigs-1.26.70*.json` files are the same results for 1.26.70.3; `crashstack.py` uses the files that match the build in the dump. The older findings notes quote addresses from 1.26.70.3. `entt_names-1.26.70.txt` lists every EnTT type name in that build.

## When Minecraft updates

!!! tip "Keep a known-good game while you work"
    Turning off automatic updates for Minecraft in the Xbox app keeps your game on the version you're working against.

When a new version comes out, the client still loads. The launcher says the version isn't tested, features whose patterns don't match are greyed out with the reason, and if the gate's own tick hooks are missing the mode stays SERVER. To bring everything back:

1. **See what broke.** Inject into the new version and open Diagnostics, or check every signature file offline:

    ```powershell
    $EXE = "C:\XboxGames\Minecraft for Windows\Content\Minecraft.Windows.exe"
    Get-ChildItem tools\re\sigs-1.26.71*.json | ForEach-Object { python tools\re\sigcheck.py $EXE $_.FullName }
    ```

    `entt_assure` entries usually keep working: they only depend on the type name. A pattern that still matches but whose RVA moved is fine; `sigcheck.py` just tells you to update the `rva`.

2. **Find each failed function again** by what doesn't change between versions. The entry's `offset_note` and its section in the findings notes say how it was found: a function-signature string, a profiler label, a string it uses, a caller, a vtable slot.

    ```powershell
    python tools\re\anchors.py $EXE "virtual void __cdecl ServerLevel::_subTick(void)"
    python tools\re\xrefs.py $EXE --string "ServerInstance::initializeServer"
    python tools\re\xrefs.py $EXE --calls-to 0x1234560
    python tools\re\disasm.py $EXE 0x1234560
    ```

    Compare the disassembly with the notes (arguments, the offsets it touches) before you trust a match.

3. **Make a new pattern** for each one:

    ```powershell
    python tools\re\sigmaker.py $EXE 0x1234560
    ```

4. **Write the new signature files.** Copy the old `sigs-*.json` files to names for the new version, update `pattern` and `rva`, keep the notes, and run `sigcheck.py` until every entry is `OK`.

5. **Check layouts and fixed addresses.** Run `compsize.py` for the components the client reads, and confirm the struct offsets listed in `FINDINGS.md` (registry `+0x48`/`+0x68`, pool `+0x08`/`+0x20`/`+0x50`, Actor `+0x10`/`+0x18`) by disassembling any `assure<T>` and `Player::tickWorld`. Then re-find every fixed RVA in `client/src/sdk` (search for `Rva` and other addresses added to `game::info().base`).

6. **Try it without a rebuild.** Put the updated patterns in `data\sigs\<new version>.json`, reload the client, and check Diagnostics. Signature-based features come back; version-gated ones stay off until step 7.

7. **Update the source:**
    - the patterns (and offsets) in `kBuiltIn` in [`Signatures.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/sdk/Signatures.cpp);
    - fixed RVAs and struct offsets in `client/src/sdk/*.cpp`;
    - `PC_TESTED_GAME_VERSION` in [`Version.hpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/Version.hpp) and `Game.TestedVersion` in [`launcher/Core/Game.cs`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/launcher/Core/Game.cs), which must match;
    - the new `sigs-*.json` files and findings notes in `tools/re`.

8. **Build and test.** Run `.\build.ps1`, then `ParasiteLauncher.exe --gametest` in your own single-player world: the report must say `signatures N/N` with nothing failed. Then check the mode stays SERVER on the [local test server](testing.md#local-server-testing).

!!! warning "Bump the tested version last"
    `PC_TESTED_GAME_VERSION` switches on code that reads and writes the game's memory at fixed offsets. Only change it once every one of those offsets has been checked for the new version: a wrong one can crash the game or damage a world.
