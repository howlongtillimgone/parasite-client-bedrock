# Findings 6: moving from 1.26.70.3 to 1.26.71.1

What changed for the client when Minecraft for Windows went from 1.26.70.3 (PE timestamp `0x6AFF85C6`) to **1.26.71.1** (`0x6B1C57C1`), and how each address was checked. Everything here was read from the game file on disk.

The other findings notes were written on 1.26.70.3 and quote its addresses. The functions, arguments and layouts the client uses are the same in 1.26.71.1; only the addresses moved.

## Signatures
All 328 entries of the eight `sigs-1.26.70*.json` files still match exactly once, and so do the 68 patterns built into the client (`kBuiltIn`). No pattern changed. The `sigs-1.26.71*.json` files hold the new addresses.

## Converting an old address
Code moved in blocks, so an old code address maps to the new one by adding the shift of the block it is in. The table lists where each shift starts, from the addresses of the matched signatures. Near a boundary two shifts are possible, so check the code there.

| Old RVA from | Add | | Old RVA from | Add |
|---|---|---|---|---|
| 0x2B480 | 0 | | 0x3863EB0 | 0x254B0 |
| 0x4BE980 | 0x21630 | | 0x6427070 | 0x253B0 |
| 0x8B33F0 | 0x24F40 | | 0x6765480 | 0x25400 |
| 0xE60C70 | 0x24F70 | | 0x6A80BC0 | 0x25360 |
| 0x11E0CA0 | 0x24F90 | | 0x77082B0 | 0x25230 |
| 0x197D690 | 0x25020 | | 0x7949730 | 0x25A30 |
| 0x2A66C40 | 0x25030 | | 0xE559D90 | 0x26190 |
| 0x312D190 | 0x254C0 | | 0xF165820 | 0x260B0 |

This does not work for data: vtables moved by 0x28230 or 0x28240, and each one has to be found from its constructor.

## Fixed addresses in the client
These are the ones no signature covers. They are used only when the game's version is `PC_TESTED_GAME_VERSION`.

| Used in | What | 1.26.70.3 | 1.26.71.1 | Checked by |
|---|---|---|---|---|
| `Blocks.cpp`, `Combat.cpp` | `GameMode` vtable | 0x10447940 | **0x1046FB70** | its constructor 0x3A99780; slots 1, 2, 3, 6, 7, 10, 13, 15, 16 are the expected functions |
| `Blocks.cpp`, `Combat.cpp` | `SurvivalMode` vtable | 0x104479E0 | **0x1046FC10** | right after `GameMode`'s 20 slots; slot 15 tests +0xC8, then jumps to the base |
| `Chat.cpp` | `LocalPlayer` vtable | 0x10428D40 | **0x10450F70** | slots 77, 179, 197 |
| `Chat.cpp` | `ClientInstance` vtable | 0x105B31B0 | **0x105DB3E0** | slots 6, 13, 190, 264, 430 |
| `Chat.cpp` | `ScreenModel` vtables | 0x10311CF0, 0x10311DD0 | **0x10339F20, 0x1033A000** | their constructor 0x1605B60 |
| `Gameplay.cpp` | `ServerPlayer` vtable | 0x10381900 | **0x103A9B40** | slots 71, 76, 77, 78, 141, 159, 165 (moved by 0x28240, not 0x28230) |
| `Stats.cpp` | crosshair result holder vtable | 0x1046C780 | **0x104949B0** | 0x35CC7E0 allocates 0x20 bytes, stores this vtable and puts it in `HitResultComponent` |
| `Stats.cpp` | `AttributeInstance` vtable | 0x1032DC00 | **0x10355E30** | `registerAttribute` 0x42BC9D0; its destructor frees 0x88 bytes |
| `Options.cpp` | `FloatOption` vtable | 0x10351260 | **0x10379490** | 72 uses, including `registerOptions` 0x37D8E60 |
| `World.cpp` | Overworld, Nether, End vtables | 0x105D6760, 0x105D64D0, 0x105D68D0 | **0x105FE990, 0x105FE700, 0x105FEB00** | constructors 0x8063E80, 0x8064820, 0x8064D30; slots 24 and 31 |
| `Effects.cpp` | `addEffect`, `removeEffect`, `getEffect` | 0x1BE48E0, 0x1BE5920, 0x1BE64B0 | **0x1C09900, 0x1C0A940, 0x1C0B4D0** | function starts with the same first 12 bytes |
| `Effects.cpp` | mob effect table | 0x139A4F88 | **0x139CCF88** | `lea` at 0xCC1428, with the same highest index (0x26) |

## Layouts
Read again in the new code; none changed.
- **EnTT:** registry +0x48/+0x50 and +0x68/+0x70, pool +0x08, +0x10, +0x20/+0x28, +0x50, node 0x20.
- **Component sizes** (`compsize.py`): Abilities 1464, Rotation 16, AABB 32, GameType 4, Equipment 16, BlockSource 16, MovementAbilities 16, PlayerMovementSettings 56.
- **Mob effect object:** 0xA8 bytes, amplifier +0x20, hidden effects +0x28, particles +0x43, floats +0x4C, callback +0x58 with its pointer at +0x90.
- **Attributes:** instance 0x88 bytes, +0x78 maximum, +0x7C current.
- **Players and items:** player +0x5F8, +0x770, +0x808, +0x80C, +0xAE0; item +0x128, +0x130, +0x160; stack +0x80, +0x90; containers +0x198, +0x1A0.
- **Crosshair:** two 0x88-byte results per 0x110-byte entry; type +0x18, face +0x1C, position +0x20, entity +0x48.
- **Chat:** player +0xC00, +0xDB0, +0x1178; screen model +0x48, +0x58, +0x198, +0x1A8; `TextPacket` 0xF8 bytes.
- **Player list:** `Level`+0x4E0; map head +0x08 and count +0x10; the entry is at node+0x20, with the name at node+0x38.
- **Game UI:** control +0x10, flags +0x18, name +0x20, position +0x40, size +0x48, children +0x98; HUD +0x11B0; chat history +0x178/+0x180 with 0x118-byte entries.
- **Camera and rendering:** +0x654/+0x660, +0x66C, +0x72C, +0x990, +0x1168; camera position +0x48; hurt time +0x460; weather +0x34 to +0x44 and +0x58.

## Input
How the game really gets your mouse and keyboard. Until 0.3.0 the client hooked GameInput v0, which the game never calls after start-up, so the hooks went in without an error and did nothing.

- **Version.** 0x100F6A20 opens GameInput with the v0 id. 0x8D8450 then asks that object for IGameInput **v2** (`BBAA66D2-837A-40F7-A303-917D500955F4`, stored at 0x10297D08) and keeps it at +0x120 of its device object. Only the v0 and v2 ids are in the game.
- **Each version has its own functions in the DLL**, so a hook on one version doesn't see calls made through another. From v1 on the reading's slots are 5 `GetDevice`, 12 `GetKeyCount`, 13 `GetKeyState`, 14 `GetMouseState`; v0 has 6, 14, 15, 16. The mouse state is 56 bytes from v1 on (buttons, positions, x, y, absolute x, absolute y, wheel x, wheel y) and 40 bytes in v0. The key state is 12 bytes in all of them.
- **Poll function** 0x8E3C80, once per frame. It takes the current reading of **every** connected mouse and compares each with that mouse's last state, so anything that remembers a position has to do it per device. It uses the low 32 bits of the differences. When there was no movement it can use the absolute position instead (a flag at +0x398 of the client instance).
- **GameInput keyboards** are in the same function (0x8E481A), but an unchanged reading drops the device from the list. In a running world the list was empty.
- **Key presses** come from the window: 0x8F5140 handles `WM_KEYDOWN`, `WM_KEYUP`, `WM_SYSKEYDOWN` and `WM_SYSKEYUP`, and writes the state per virtual key at 0x139D0C40 and a 28-byte event in the queue at 0x139D1040. 0xF48E60 (press) and 0xF48F80 (release) do the same for GameInput keyboards.
