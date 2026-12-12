# FINDINGS-2: Minecraft.Windows.exe 1.26.70.3 (static only)

For milestones C-E: entities, world-to-screen, blocks, GameMode, chat, FOV/gamma, item HUD.
All 50 entries in `sigs-1.26.70.json` pass `sigcheck.py` (29 from round 1, 21 new).
Confidence: high = seen directly in code, medium = consistent evidence, low = guess.

## 1. Entity enumeration (high unless marked)

`ActorTypeComponent` (id `0x4F6BA419`) is a 4-byte `ActorType`. The game compares it inline with `0x13F` = `ActorType::Player`.

| ActorType test | Meaning (medium: public enum; the `0xB00` and/or pattern appears once in code) |
|---|---|
| `type == 0x13F` | Player |
| `type == 0x40` | ItemEntity |
| `(type & 0xB00) == 0xB00` | Monster (hostile) |
| `(type & 0x1300) == 0x1300` | Animal |
| `type & 0x400000` | Projectile |

Tag components: `MobFlagComponent` `0x14EA24A2`, `MonsterFlagComponent` `0x6FA87086`, `ItemActorFlagComponent` `0x2151BD4C`, `IsDeadFlagComponent` `0x710A62C4`, `ProjectileFlagComponent` `0x6B353F83`, `RemoveInPeacefulFlagComponent` `0xE58A1108` (hostile hint), `RemotePlayerComponent` (other players on the client), `PlayerComponent`.

Other components:
- `ActorDefinitionIdentifierComponent` (`0xDEB6534F`), 184 bytes (medium): MSVC `std::string`s (namespace, identifier, init event, full name) then a `HashedString`. Offset of `"minecraft:zombie"` is a guess (+0x20 or +0x60): check at runtime.
- `RenderPositionComponent` (`0xE53C7221`), 12 bytes: Vec3, likely the interpolated render position; use it for ESP (medium).
- `AABBShapeComponent` 32 bytes: min +0, max +0xC, width +0x18, height +0x1C (size high, field order medium).
- `ActorRotationComponent` 16 bytes. `RuntimeIDComponent` 8 bytes.

Enumeration: iterate the packed entities of the `ActorTypeComponent` pool in the client registry (local player's `Actor+0x10`); read StateVector / RenderPosition / AABB / ActorType per entity, on the client thread, and publish a snapshot.

Runtime checks: log type, position and identifier for the 10 nearest entities; confirm Player = 0x13F and that hostiles pass `0xB00`.

## 2. World-to-screen

`LevelRendererPlayer::preRenderUpdate` at `0x5CE74D0` (high): virtual, vtable `0x104F32F0` slot 28, every frame.
- `this+0x72C`: camera origin (Vec3); actor AABBs have it subtracted before culling.
- `this+0x66C`: view frustum passed to `Frustum::isVisible` (`0xB9DB10`): 6 planes, vec4 (a,b,c,d) at +0x00..+0x5C, camera-relative and world-aligned; inside where `a*x+b*y+c*z+d >= 0`.

Projection from the planes (exact for perspective), for world point P: `p = P - origin`, `dX = plane_X . (p,1)`;
`ndc.x = (dL-dR)/(dL+dR)`, `ndc.y = (dB-dT)/(dB+dT)`, visible when all six >= 0;
`screen.x = (ndc.x+1)/2*W`, `screen.y = (1-ndc.y)/2*H`. Works for normalised or Gribb-Hartmann planes.
Plane order unknown: find the L/R/B/T pairs at runtime by projecting points ahead, to the right and up.

Runtime checks: `+0x72C` ~ local player position (eye height); planes look like (near-)unit normals; copy origin+planes in the hook and draw on the next Present.

Not mapped: view/projection matrices; `MinecraftCamera::CameraComponent` (296 bytes) layout. FOV isn't needed with the plane method.

## 3. Blocks

- `BlockSourceComponent` (`0xA2E26A5A`, high), 16 bytes = `std::weak_ptr<BlockSource>`: pointer +0, control block +8 (use-count at ctrl+8). Check use > 0 before use.
- `BlockSource::getBlock(BlockPos const&)` = vtable slot 2 (`vtbl+0x10`), returns `Block const&` (high; seen at `0x337585E`). Slot 1 probably `getBlock(int,int,int)` (medium).
- Block -> BlockLegacy-like pointer: `[block+0x68]` (medium); the game compares `[that+0xE8]` with global block-type pointers.
- Block names: no static offset. Calibrate at runtime: read the block under the player and scan the first 0x300 bytes of `*(block+0x68)` for an MSVC std::string starting with `"minecraft:"`; cache the offset and Block pointers per name (interned).
- Call getBlock only on the client thread (tickWorld hook); scan a few thousand blocks per tick.

## 4. GameMode (high unless marked)

GameMode vtable `0x10447940`, ctor `0x3A742D0`; `Player+0xAE0` holds `unique_ptr<GameMode>` (seen in `0x3370960`), same for ServerPlayer. Derived `SurvivalMode` (size 0x110) vtable `0x104479E0`; its overrides check `[this+0xC8]` then jump to the base.
Fields: +0x08 `Player*`, +0x10 destroy BlockPos (ints 0x10/0x14/0x18), +0x1C face (uchar), +0x24 destroy progress (float), +0x28 last destroy time (double).

| Slot | Function | Base RVA | Args | Confidence |
|---|---|---|---|---|
| 1 | startDestroyBlock | 0x3A75930 | (BlockPos const&, uchar face, bool&) | high |
| 2 | destroyBlock | 0x3A761C0 | (BlockPos const&, uchar face) -> bool | high |
| 3 | continueDestroyBlock | 0x3A765E0 | (BlockPos const&, uchar, Vec3 const&, bool&) | high |
| 6 | buildBlock | 0x3A77170 | (BlockPos const&, uchar face, bool) | medium |
| 9 | tick | - | - | high |
| 10 | getPickRange | 0x3A7AA20 | float (InputMode const&, bool) | high |
| 14 | interact (guess) | 0x3A745F0 | ItemUseOnEntity transaction (type 3) | low |
| 15 | attack | 0x3A752F0 | thunk `mov r9,r8; mov r8b,1; jmp 0x3A75300` -> `_attackOrInteract(GameMode*, Actor& target, bool, ?)` | medium |

- Pick range: mouse 5.7, touch/pad 5.6, creative 12.0, else 6.7.
- Server-side reach check in `ItemUseOnActorInventoryTransaction::handle` (`0x32B15B0`, "maxPickRangeWithWiggle"). A getPickRange hook covers both sides in a local world; filter by `GameMode+8` == your player.
- Instant break: `*(float*)(gm+0x24) = 1.0` before the original continueDestroyBlock, own GameMode only.
- Nuker / kill aura / scaffold in local worlds: call the host ServerPlayer's GameMode (`ServerPlayer+0xAE0`) on the server thread inside the host tickWorld (destroyBlock, the attack helper, buildBlock).

Runtime checks: `*(player+0xAE0)` vtable is one of the two above and `[gm+8]` == the player; slot 15 fires on left-clicking a mob; +0x24 rises 0 -> 1 while mining.

## 5. Chat (partial)

- `ChatLoggingEventListener::_write(std::string const&, bool)` `0xA488490` (event-listener vtable `0x1067F3F0` slots 9, 65, 66). May only run with chat logging on (low).
- Server-side TextPacket handler `0x7635EE0` (vtable `0x105A5A50` slot 255, local worlds only).
- Client TextPacket handler not found (ClientNetworkHandler vtables `0x1045BEC0`, `0x105B60C0`; CameraPacket handler slot 158). Outgoing chat not found.

## 6. FOV and gamma (medium)

FloatOption objects, vtable `0x10351260`: +0x08 impl* (option id), +0x10 min, +0x14 max, +0x18 value, +0x1C default, +0x20 step.
- FOV `gfx_field_of_view`: id 0x2F, range 30-110, default 60 (registered in `0x37B39A0`).
- Gamma `gfx_gamma`: id 0x32, range 0-1, default 0.5.
- No static path to the Options instance. Runtime: scan committed RW heap for qwords == `base+0x10351260`; FOV = the one with (min,max) = (30,110); find dword 0x2F in its impl to learn the id offset; pick gamma (0x32) the same way.
- Zoom / fullbright: write `value` temporarily and restore. Risk: the game may save the changed value to options.txt.

## 7. Lower priority

- `ActorEquipmentComponent` (`0xB06141A9`) 16 bytes: two container pointers (hand / armour) (medium). Container / ItemStack layout not mapped.
- `MobEffectsComponent` (`0xE6A1B550`) size unclear (low).
- `AttributesComponent` (`0xFD3B0613`) ~80 bytes (medium); hunger attribute not mapped. `FoodItemComponent` exists for items.
- Also seen: `HitResultComponent` (`0x5AF5CF0E`), `PlayerDestroyProgressCacheComponent`, `AttackCooldownComponent`.

## Not found

View/projection matrices; CameraComponent layout; block name offset (runtime calibration); client TextPacket handler and outgoing chat; Options instance pointer; inventory / ItemStack / effect / hunger layouts.
