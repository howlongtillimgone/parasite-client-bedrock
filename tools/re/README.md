# tools/re: game-file analysis toolkit

These are small Python scripts for finding and re-checking the game addresses Parasite Client uses. They are meant to be rerun on every new Minecraft version.

**Requirements:** Python 3.14, `capstone`, `numpy`. Every script reads the game file through `mmap` and never copies it whole.

The examples use `$EXE` for the game file:
```
C:\XboxGames\Minecraft for Windows\Content\Minecraft.Windows.exe
```

## Scripts
| Script | What it does |
|---|---|
| `pe.py` | PE64 reader: sections, RVA↔offset, `.pdata` function bounds (`func_at`, `func_start` follows chained unwind info), string search |
| `xrefs.py` | RIP-relative reference index plus a direct call/jmp index. Built once (~1 min) and cached in `%TEMP%\parasite_re_cache`. `python xrefs.py $EXE --string "text"` / `--rva 0x...` / `--calls-to 0x...` |
| `disasm.py` | capstone disassembly of a function (`python disasm.py $EXE 0xRVA`), or `--around N` / `--count N`. Annotates RIP-relative targets and strings |
| `anchors.py` | Finds functions from the text the game keeps: funcsig strings in assert descriptors `{file*, funcsig*}` and profiler labels. `python anchors.py $EXE "virtual void __cdecl ServerLevel::_subTick(void)"`, or `--grep "MinecraftGame::"` to list them |
| `entt_hash.py` | FNV-1a type ids for EnTT components, and a check of which hash variant appears in the code |
| `sigmaker.py` | Shortest unique pattern for a function start or an instruction. Relative operands are wildcarded and uniqueness in `.text` is verified. `python sigmaker.py $EXE 0xRVA` |
| `sigcheck.py` | Checks a signature file: each pattern must match exactly once, and each `entt_assure` must resolve to a single call target. `python sigcheck.py $EXE sigs-1.26.71.json` (exit code 1 on failure) |

## Updating for a new game version
1. `python sigcheck.py $EXE sigs-1.26.71.json` (and the other `sigs-1.26.71-*.json` files)
   - `entt_assure` entries usually keep working. They only depend on the type name.
2. For each failed function pattern:
   1. Find the function again by its anchor (the funcsig or label named in FINDINGS.md) with `anchors.py`.
   2. Make a new pattern with `sigmaker.py`.
   3. Save it to `sigs-<version>.json`.
3. Check the struct offsets in FINDINGS.md (registry `+0x48/+0x68`, pool `+0x08/+0x20/+0x50`, Actor `+0x10/+0x18`) by disassembling any `assure<T>` (see `sigcheck` output) and `Player::tickWorld`.

## Files
| File | What it holds |
|---|---|
| `FINDINGS.md` | What is known about 1.26.70.3, with confidence levels and runtime checks |
| `FINDINGS-6-1.26.71.md` | What moved in 1.26.71.1, and the new fixed addresses |
| `sigs-1.26.71*.json` | The same signatures with 1.26.71.1 addresses, one file per area (all 328 verified) |
| `sigs-1.26.70.json` | Machine-readable signatures for 1.26.70.3 (all 50 verified with `sigcheck.py`) |
| `entt_names-1.26.70.txt` | All 12,090 EnTT type names in the build |
