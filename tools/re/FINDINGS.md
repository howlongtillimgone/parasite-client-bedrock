# Game-data findings: Minecraft.Windows.exe 1.26.70.3

PE timestamp `0x6AFF85C6`. RVAs are relative to the module base. Static analysis only; every item still needs the runtime checks at the end.
Confidence: **high** = seen directly in code, **medium** = consistent evidence, **low** = guess.

## a. EnTT component ids and pool lookup (high)

**Component id = FNV-1a-32 of the bare type name** (basis 2166136261, prime 16777619, no `struct `/`class ` prefix).
Evidence: the 32-bit constants appear as immediates throughout `.text` (`StateVectorComponent` = `0x1B5D5238`, 543 times). Prefixed variants and FNV-1a-64 never appear.

| Component | Id |
|---|---|
| LocalPlayerComponent | 0xACB47B38 |
| ServerPlayerComponent | 0x122C9226 |
| RemotePlayerComponent | 0x80C5C301 |
| PlayerComponent | 0xF95D258F |
| StateVectorComponent | 0x1B5D5238 |
| ActorOwnerComponent | 0x85B93800 |
| AbilitiesComponent | 0x68B75D48 |
| FallDistanceComponent | 0xCE6B34F6 |
| MoveInputComponent | 0x018B1887 |
| ActorRotationComponent | 0x75DF36B7 |
| AABBShapeComponent | 0xBAC1B3CF |
| OnGroundFlagComponent | 0xC29078A0 |
| MaxAutoStepComponent | 0x9AAE5D7F |
| ActorGameTypeComponent | 0x88D3EDDF |

**Pool getter `assure<T>(registry* rcx, u32 id edx)`: exactly one function per component.**
Every call site is `mov edx, <id>; call assure<T>` (`BA id32 E8 rel32`); for each component all call sites agree on one target. Scanning for that pattern is the most update-proof way to find these (`sigcheck.py` kind `entt_assure`). All `assure<T>` prologues are byte-identical, so function-start patterns can't tell them apart. `assure` creates missing pools: don't call it off-thread; read pools directly as below.

**Registry pools map** (from `assure<ServerPlayerComponent>` at `0x20904B0`; same in the other getters):
- `reg+0x48` buckets begin, `+0x50` end (`size_t`, power of two)
- `reg+0x68` nodes begin, `+0x70` end (each vector has an allocator word in front: `+0x40`, `+0x60`)
- node = 0x20 bytes `{ u64 next (~0 = end); u32 key; void* pool @+0x10; ctrl @+0x18 }`
- lookup: `idx = buckets[id & (n-1)]`, follow `next` until `key == id`

**Pool layout** (view constructor `0xC6A1C0` and get-component code):

| Offset | Field |
|---|---|
| +0x00 | vtable |
| +0x08, +0x10 | sparse pages begin/end (`u32*`, 2048 entries per page) |
| +0x20, +0x28 | packed `u32` EntityIds begin/end; size = (end-begin)/4 |
| +0x38 | `type_info*` |
| +0x40 | deletion policy |
| +0x48 | free-list head |
| +0x50, +0x58 | payload pages begin/end (`T*`, 128 elements per page; non-empty T only) |

EntityId: 32 bits, index mask `0x3FFFF`, version mask `0xFFFC0000`, null/tombstone `0x3FFFF`.

```
contains: page = (e & 0x3FFFF) >> 11;  v = sparse[page][e & 0x7FF];  (v ^ (e & 0xFFFC0000)) < 0x3FFFF
get:      idx = v & 0x3FFFF;  T* = payload[idx >> 7] + (idx & 0x7F) * sizeof(T)
```
When counting members, skip packed entries whose low 18 bits are `0x3FFFF`.

Component sizes (medium, from `(idx & 0x7F) * N`; check at runtime):

| Component | Size | Notes |
|---|---|---|
| StateVectorComponent | 36 | expected pos @0, posPrev @0xC, posDelta (velocity) @0x18 |
| ActorOwnerComponent | 8 | holds the `Actor*` |
| AbilitiesComponent | 1464 | layout not mapped |
| ActorRotationComponent | 16 | |
| AABBShapeComponent | 32 | |
| ActorGameTypeComponent | 4 | |
| FallDistanceComponent | ? | expect a float at +0 |
| LocalPlayer / ServerPlayer / OnGroundFlag | 0 | empty tags (membership only) |

## b. Local player and registry

**Actor has its EntityContext at +0x8** (high): `Actor+0x10` = `entt::basic_registry*`, `Actor+0x18` = `u32` EntityId. `Player::tickWorld` (`this` in rdi) reads `[rdi+0x10]`/`[rdi+0x18]` before pool lookups more than 7 times. Self-check: `*(Actor+0x8)+0x30 == *(Actor+0x10)` (`0xC61D52` adds 0x30 to the wrapper to get the registry).

**Recommended route:** hook `Player::tickWorld` at `0x3391C00` (virtual index 179 in three Player-family vtables, once per tick per player). In the hook: `reg = *(this+0x10)`, `e = *(u32*)(this+0x18)`; it's the local player when reg's LocalPlayerComponent pool contains e. Unconfirmed: whether the client calls the base `Player::tickWorld` for the LocalPlayer (vtable `0x10428D40` overrides slot 179 with `0x35A7B80`, which calls the base).

Fallbacks: hook `assure<StateVectorComponent>` (`0xC66980`, 240 call sites, every tick on both sides) and collect distinct `rcx` registries. The local player's Actor is the ActorOwnerComponent value of the single entity in the LocalPlayerComponent pool.

**ClientInstance:** `requestLeaveGame` `0x7949730` and `setupClientGame` `0x7953200` are virtual; hooking either gives `ClientInstance*` on entering/leaving a world. No static global path mapped.

## c. In-process server detection

- **`ServerLevel::_subTick`** `0x205F280` (high): only in the ServerLevel vtable (slot `0x10381760`), found via its assert descriptor `{ServerLevel.cpp, funcsig}` at `0x10381870`. Ticks only while a server level runs in this process. Signal 2 = "ticked within the last ~1 s".
- **Player count** (high mechanism): the server registry's ServerPlayerComponent pool has one live entity per connected player, host included. Read it inside a hook on the server thread, publish with a timestamp; > 1.5 s old = unknown. Others = count - 1. The client registry may hold an empty pool of the same type.
- Extra events: `MinecraftGame::completeServerStartup` `0x12003F0` (high); `ServerInstance::initializeServer` `0x2049850`, `ServerInstance::_update` `0x2084750` (medium).
- Remote-join events: `MinecraftGame::joinMultiplayerWithAddress` `0x1216B60` (high: server list, featured, direct connect); `_joinMultiplayerGame` `0x12141D0` (medium: friends, Realms); `_joinMultiplayerAfterTransportLayerDetermined` `0x1218610` (medium).
- Per-tick client anchors (medium): `MinecraftGame::update` `0x11E0CA0` (virtual, every frame), `MinecraftGame::onTick` `0x11EBE90`, `ClientLevel::cameraTick` `0x3EDE1A0`, `Level::tick` `0x2B1A490` (client and server).

## d. Lower priority

- Not found: GameMode (attack/break/place), chat display, RakNet ping, `showcoordinates` (no text anchors; needs runtime or vtable-index work).
- FOV: string `gfx_field_of_view` (`0x107F5C23`) used only in options registration `0x37B39A0`. `gfx_gamma` doesn't exist as a plain string.
- Ping idea (unverified): time RakNet ConnectedPing (0x00) / ConnectedPong (0x03) inside datagrams 0x80-0x8F from the sendto/recvfrom hooks.

## Input (found during milestone A testing)

Minecraft GDK reads the mouse through GameInput (`GameInputRedist.dll` 4.0.306, out-of-process raw input via `GameInputRawInputProxy.exe`). In-process `GetRawInputData`/`GetRawInputBuffer` hooks never fire. The game window still receives legacy `WM_KEYDOWN`/`WM_LBUTTONDOWN`. Ordinary key presses come from those window messages, and the mouse from GameInput **v2**, not the v0 object that `GameInputCreate` returns: see "Input" in [FINDINGS-6](FINDINGS-6-1.26.71.md).

## Runtime checks, in order

1. The `BA id E8` scan resolves `assure<LocalPlayerComponent>` to `base+0xC68730`; every function pattern matches exactly once in memory.
2. A `Player::tickWorld` hook logs distinct `(this, reg, e)`. In single-player expect a client registry (LocalPlayer pool size 1) and a server registry (ServerPlayer pool size 1).
3. `ServerLevel::_subTick` fires ~20/s in a local world and never on a remote server or Realm.
4. StateVector pos/prev/delta make sense; `Actor+0x10 == reg` for the ActorOwner value.
5. Only then write to components (velocity, fall distance), inside the hook on the owning thread.

Wrap all reads in SEH and treat any failure as unknown, which the gate turns into SERVER mode.
