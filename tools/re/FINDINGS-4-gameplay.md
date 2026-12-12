# FINDINGS-4: gameplay, Minecraft.Windows.exe 1.26.70.3 (static only)

Covers placing and fast place, item use and eating, server-side inventory edits, destroy speed and best tool, knockback, hurt time and status flags, and the player list.
All 60 entries in `sigs-1.26.70-gameplay.json` pass `sigcheck.py`: 43 function patterns, 9 instruction patterns that pin offsets, and 8 `entt_assure`.
Confidence: high = seen directly in code, medium = consistent evidence, low = guess.
In local worlds, run server calls on the server thread (inside the host `Player::tickWorld` hook), the same way as the proven `destroyBlock` and `attack` calls.

## 0. GameMode vtable (correction to FINDINGS-2 §4)

The base vtable `0x10447940` has **20 slots**, and SurvivalMode `0x104479E0` comes right after it. Every SurvivalMode override checks `[this+0xC8]==1` and the trial byte `0x139FE4D4`, then jumps to the base.

| Slot | Offset | Base RVA | Function |
|---|---|---|---|
| 4 | +0x20 | 0x3A77100 | stopDestroyBlock (zeroes +0x24 and +0x90) |
| 5 | +0x28 | 0x3A77140 | startBuildBlock(pos, face, hand): sets `+0x40 = 0`, then slot 6 with isSimTick 0 |
| 6 | +0x30 | 0x3A77170 | **buildBlock(BlockPos const&, u8 face, u8 hand, bool isSimTick [rsp+0x28])** → bool (client-side: reads the client hit result and sends a transaction; don't use on the server) |
| 7 | +0x38 | 0x3A77900 | **continueBuildBlock(pos, face, hand, float delayScale)** |
| 8 | +0x40 | 0x3A782C0 | stopBuildBlock (not inspected) |
| 11 | +0x58 | 0x3A79FD0 | baseUseItem core `(out{int,bool}*, ItemStack&, hand)`; name is ours |
| 12 | +0x60 | 0x3A7A830 | unknown use variant `(ItemStack&, ?, bool)` → bool; calls Item slot 82 |
| 13 | +0x68 | 0x3A78840 | **useItemOn** |
| 14 | +0x70 | 0x3A745F0 | interact? (FINDINGS-2 guess, not re-checked) |
| 15 | +0x78 | 0x3A752F0 | attack (proven) |
| 16 | +0x80 | 0x3A7AB40 | releaseUsingItem() |
| 17–19 | | 0x1290 / 0x80FA0 / 0x956F70 | setTrialMode / isInTrialMode / registerUpsellScreenCallback |

New GameMode fields:
- `+0x34`: Vec3 player position at the last build, copied from `*(Player+0x248)`.
- `+0x40`: u8 build-state flag.
- **`+0x88`: i64 last build time (steady_clock ns).**
- `+0x90`: i64 next destroy time (ns).

## 1. Placing blocks

### 1a. useItemOn (high), slot 13, base `0x3A78840`

`InteractionResult* useItemOn(GameMode* rcx, u8* out rdx, ItemStack& item r8, BlockPos const& clicked r9, u8 face [rsp+0x28], Vec3 const& clickPos [+0x30], u8 hand [+0x38], Block const* expected [+0x40], bool isFirstEvent [+0x48])`
- `out` is one byte: bit 0 = success, bit 1 = swing. Reserve 8 bytes.
- `clickPos` is in **world coordinates**; the function subtracts `(float)pos` itself.
- `clicked` is the block that was clicked; the new block goes on the `face` side of it.
- It modifies `item` in place (count goes down), through `ItemStack::useOn` `0x324E260`.

Evidence from the client build lambda at `0x3A7D3D3` (instruction sig `GameMode::buildBlock.useItemOnCall`):
```
mov dl,[rbx+0x20] ; mov r9,[rbx+0x18] ; mov rax,[rdi] ; mov rax,[rax+0x68]
cmp byte [rbx+0x21],1 ; sete [rsp+0x40] ; mov [rsp+0x30],cl(hand) ; mov [rsp+0x28],&hit ; mov [rsp+0x20],dl ; mov qword [rsp+0x38],0
```

On the server, `ItemUseInventoryTransaction::handle` (`0x32AEEB0`, transaction vtable `0x10277230` slot 2) runs its action switch (`0x32D3620`) through a **player adapter** (vtable `0x103E3FF0`, `Player*` at `+8`):

| Adapter slot | What it does |
|---|---|
| 4 (getItem) | hand 1 → hand container `getItem(1)`, otherwise `getCarriedItem` |
| 5 (setItem) | hand 0 → Player vtable `+0x260`, hand 1 → `+0x270` |
| 13 | `GameMode::useItem` |
| 15 | `*(Player+0xAE0)` → vtable `+0x68` (useItemOn) |
| 18 | `sendInventory(false)` |

The adapter slot 15 thunk pins `Player+0xAE0` and the slot number.

The server's click-block case:
1. Copies the hand stack.
2. Calls useItemOn with `clickPos = pos + txn.relClick`, `block = region.getBlock(pos)` and `isFirstEvent = (trigger == 1)`.
3. If the count or stack changed, writes the copy back with adapter `setItem`.

**Server recipe (scaffold, local worlds):**
```
gm = *(sp+0xAE0); stk = sp->vtbl[77](sp)          // getCarriedItem (selected hotbar stack)
ItemStack c; ItemStack_copy(&c, stk)               // 0x321F930
u8 out[8]={0}; Vec3 hit = {pos.x+.5f, pos.y+.5f, pos.z+.5f}   // or the face centre
gm->vtbl[13](gm, out, &c, &pos, face, &hit, 0 /*main hand*/, nullptr, true)
if (out[0]&1 && c.count != stk.count) sp->vtbl[76](sp, &c)     // setSelectedItem → Inventory setItem
ItemStack_dtor(&c, 0)                              // vtable slot 0 of 0x10277350 = 0xA63C00
sp->vtbl[165](sp, false)                           // sendInventory, so the client sees the new count
```
The block change itself reaches the client the normal way, as a block update.

**How the item is chosen:** `buildBlock` and `continueBuildBlock` take hand `r9b`. Hand 1 uses hand container slot 1 (offhand). Anything else uses Player vtable slot 77 `getCarriedItem` (the selected hotbar slot). `useItemOn` uses whatever stack you pass in.

### 1b. Fast place (client), continueBuildBlock `0x3A77900` (high)

`bool(GameMode*, BlockPos const&, u8 face, u8 hand, float delayScale [rsp+0x28])`
- Delay in ms: 200 by default; 300 when `gm+0x42` is set; `900/sqrt(speed)` capped at 180 while moving; minimum 100 except on touch input or in creative; multiplied by `delayScale`.
- It builds (slot 6 with `isSimTick=1`) when `*(i64*)(gm+0x88) + (int)delay*1e6 < now_ns`, then stores the new time in `+0x88`. Instruction sig `GameMode.lastBuildTimeRead` pins `add rcx,[rsi+0x88]`.
- **Fast place:** hook it on the LocalPlayer's GameMode (`*(lp+0xAE0)`), write `*(i64*)(gm+0x88) = 0`, then call the original. Calling the original with `delayScale = 0` also works.
- Not found: a separate repeat delay for right-clicking air.
- Risk: the server may rate-check placements (an `ItemUseInventoryTransaction::ClientCooldownState` type exists).

Runtime checks: holding right-click calls `0x3A77900` repeatedly and `+0x88` grows in roughly 200 ms steps; with `+0x88 = 0` placements come every tick; a server-side `useItemOn` places a block with `out&1` set, and the stack count drops by one after `setSelectedItem` and `sendInventory`.

## 2. Using and eating items

| Function | RVA | Signature / notes | Confidence |
|---|---|---|---|
| GameMode::useItem (click air, not virtual) | 0x3A79BC0 | `(gm, {int res; bool changed}* out, ItemStack&, u8 hand)`. Builds a ClickAir transaction; lambda `0x3A7DEA0` calls slot 11 (`ItemStack::use` `0x324E4E0` → Item slot 80 `use`), writes back with Player vtable 76/78 when `out+4`; sends the transaction only on the client. The server's click-air case reaches it through adapter slot 13. | high |
| Player::startUsingItem | 0x337B080 | `void(Player*, ItemStack const&, int durationTicks, u8 hand)` (hand 0 main, 1 offhand, 2 none). Stores the stack at **Player+0x770** (0x98-byte ItemStack), container id at **+0x808** (0 or 0x77), slot at **+0x80C**. 22 callers (food, bows, shields). | high |
| Player::completeUsingItem | 0x3379E00 | `void(Player*)`. Called from the Player vtable slot 24 tick when the use time runs out. Lambda `0x339F080` calls Item vtable slot 85 (`+0x2A8`) `useTimeDepleted(ItemStack&, Level*, Player*)` (eat/drink, count down), writes the stack back, sends CompletedUsingItemPacket (vtable `0x105FAA40`). | high |
| Player::stopUsingItem | 0x337A930 | `void(Player*)` | high |
| Player::releaseUsingItem | 0x337B760 | `void(Player*)`; only caller is the lambda of GameMode slot 16 | medium |
| GameMode::releaseUsingItem | 0x3A7AB40 | slot 16, `void(gm)` | medium |

**Make the server player eat the food in hotbar slot s:**
1. Select the slot. Server: `PlayerInventory::selectSlot(*(sp+0x5F8), s, 0)` (`0x355A5F0`), then `sp->vtbl[165](sp, true)`, which sends PlayerHotbarPacket with select-slot set. Client: select the same slot on the LocalPlayer.
2. Copy the stack (`c`), then call `GameMode::useItem(gm, out, &c, 0)`. This starts the 32-tick eat, and the server completes it by itself.
3. For an instant eat (medium), call `Player::completeUsingItem(sp)` straight after step 2.

Runtime checks: after step 2, `*(u8*)(sp+0x792)` (count of the stack at `+0x770`) is non-zero and `+0x808 == 0`; hunger (attribute `+0x7C`) rises after completion; check whether the client's input packets cancel the server-side use (unknown).

## 3. Moving items on the server and syncing them

**Container virtuals:** slot 7 = `getItem(int)`, **slot 12 (`+0x60`) = `setItem(int, ItemStack const&)`**, slot 13 (`+0x68`) = `setItemWithForceBalance(int, ItemStack const&, bool)` (Inventory/FillingContainer), slot 20 = size, slot 14 (`+0x70`) = probably `removeItem(int slot, int count)` (low).

| Container | Vtable | setItem |
|---|---|---|
| Inventory (PlayerInventory+0xB8) | 0x103EEE30 | `0x3550B10` thunk → `0x3550B30` (before-change event, then FillingContainer `0x3C33B30`, which writes `items[+0x198]` and notifies listeners) |
| Equipment (hand / armour) | 0x103764D0 | `0x1E37DB0`: hand container slot 0 → `owner->vtbl[76]`, otherwise writes `items[+0x1A0]` |
| SimpleContainer base | 0x10376250 | `0x1E37990` |

Player-family vtable slots (identical in Player `0x103E6280`, ServerPlayer **`0x10381900`**, SimulatedPlayer `0x103A3F00`, LocalPlayer `0x10428D40`, unless an override is listed):

| Slot | Function | Base / ServerPlayer | Sync |
|---|---|---|---|
| 71 (+0x238) | setArmor(ArmorSlot edx 0–4, ItemStack const&) | 0x3397560 / **0x2070040** | none seen → follow with slot 159 or 165 |
| 76 (+0x260) | setSelectedItem(ItemStack const&) | 0x3390620 | ends with `inv->vtbl[12](inv, sel, item)` |
| 77 (+0x268) | getCarriedItem | 0x33905E0 | |
| 78 (+0x270) | setOffhandSlot(ItemStack const&) | 0x3397670 / **0x2070660** | **sends InventoryContentPacket(0x77)** |
| 159 (+0x4F8) | sendArmor(u32 bitmask) | ServerPlayer 0x2068700 | InventorySlotPacket(0x78, slot) for each set bit |
| 165 (+0x528) | **sendInventory(bool selectSlot)** | ServerPlayer 0x206C850 | InventoryContentPacket for 0, 0x78, 0x7C and 0x77, plus PlayerHotbarPacket |

A plain Container `setItem` on the main inventory showed **no packet path** for the player's own inventory: ServerPlayer `slotChanged` (slot 218, `0x206F0D0`) skips the player's own inventory menu at `this+0xD70`. So call `sendInventory(false)` after an edit (medium).

**Totem to offhand:** copy `&inv.items[k]` → `sp->vtbl[78](sp, &c)` → `inv->vtbl[12](inv, k, EMPTY_ITEM /*0x139E6600*/)` → `sp->vtbl[165](sp, false)`.
**Armour:** copy → `sp->vtbl[71](sp, slot, &c)` → `inv->vtbl[12](inv, k, EMPTY)` → `sp->vtbl[159](sp, 1<<slot)` (or slot 165).

ItemStack helpers: copy constructor `0x321F930` `(dst, src)`, `operator=` `0x3222D40`, destructor = vtable slot 0 `0xA63C00` `(this, flags)` (pass 0 for a stack object).

Runtime checks: the offhand totem appears on the client without slot 165; an inventory slot change appears only after slot 165; `*(sp+0)` equals base+`0x10381900`.

## 4. Destroy speed and best tool (high)

`Player::getDestroyProgress(Block const&)` `0x337F8D0` returns the per-tick progress using the **carried** item. `continueDestroyBlock` adds `ticks * progress` to `gm+0x24`. It calls `0x33ABD40`:
- **Hardness:** `Block::getDestroySpeed(ItemStack const&)` `0x4C713F0` returns `*(float*)(Block+0xB4)` unless the block has per-item overrides at `+0xD0` (medium). Below 0 = unbreakable; exactly 0 gives progress 1.
- **canHarvest:** `!(BlockLegacy(+0x68)->[+0x175] & 2) || item->vtbl[32](item, block)`.
- **Speed:** `0x33AC090` starts at 1.0 or **Item vtable slot 87 (`+0x2B8`) `getDestroySpeed(ItemStackBase const&, Block const&)`**, then applies haste and mining fatigue (MobEffectsComponent), water and not-on-ground modifiers.
- **Result:** `speed / hardness / (canHarvest ? 30 : 100)`.

Item base slot 87 returns 1.0 (`0xAF60B0`) and slot 32 returns false. The tool override (7 vtables) is `0x34DF190` / `0x34DF2E0`: it reads the `minecraft:digger` destroy_speeds entry for the block and adds `efficiency² + 1`.

**Best hotbar tool (client thread):** for each slot 0–8: `item = stack ? *(Item**)*(stack+8) : null`, `s = item ? item->vtbl[87](item, stack, block) : 1`, `ok = item && item->vtbl[32](item, block)`. Rank by `ok` first if the block needs a tool, then by `s`.

Runtime check: a diamond pickaxe on stone gives about 8 (plus efficiency), and its slot 32 returns true.

## 5. Knockback (high)

**`Mob::knockback`** `0x3780AB0` = Actor vtable **slot 141 (`+0x468`)** for every Mob-derived class (LocalPlayer and RemotePlayer use it too).
- Signature: `void(Mob*, Actor* source, float damage xmm2, float dx xmm3, float dz [+0x28], KnockbackParams const* [+0x30])` (arg names medium).
- It writes the velocity into `*(Actor+0x248)` (StateVectorComponent): `+0x18 / +0x1C / +0x20`.
- KnockbackParams: +0 horizontal strength, +4 vertical strength, +8 vertical cap, +0xC keep-Y factor, +0x10 scale by `max(1, sqrt(damage))`, +0x11 slow the attacker ×0.6; +0x12.. not mapped.

**`ServerPlayer::knockback`** `0x20650C0` (vtables `0x10381900` and `0x103A3F00`) calls `Mob::knockback`, then `0x33AD7D0(this+8)`, which sends **SetActorMotionPacket** (vtable `0x10379FB0`) to the client.

**No knockback:** hook `0x20650C0` and return without calling the original when `this` is the host ServerPlayer.

Runtime checks: being hit calls `0x20650C0` once with `this` = the host ServerPlayer; skipping it leaves the velocity unchanged and sends no motion packet; confirm no other path (e.g. client prediction calling `0x3780AB0` on the LocalPlayer).

## 6. Hurt time and status flags

**Hurt time (high):** MobHurtTimeComponent (`0xD7A3585C`, assure `0x37AFD00`) is a 4-byte `int` of hurt ticks. The Mob constructor `0x374EF50` builds a component-pointer cache at `Mob+0x450` (instruction sig `Mob.componentCacheInit`); `cache+0x10` gives **`hurtTime = **(int**)(Mob+0x460)`**. Expect about 10 right after a hit, counting down to 0.

**ActorDataFlagComponent (high):** `0xC67426F3`, 24 bytes = `u64 w[3]`; flag = `(w[f>>6] >> (f&63)) & 1`. **`Actor::getStatusFlag`** `0x312D190` (leaf, no `.pdata`): `bool(EntityContext const& = Actor+8, int flag)`.

Flag numbers, proven from the Molang registration in `0x19254D0` (each `query.*` lambda calls `0x312D190` with its flag):

| Flag | Query | Flag | Query |
|---|---|---|---|
| 0 | is_onfire | 32 | **is_gliding** |
| 1 | **is_sneaking** | 48 / 49 | has_collision / has_gravity |
| 3 | is_sprinting | 57 | **is_swimming** |
| 4 | is_using_item | 63 | is_eating |
| 5 | is_invisible | 72 | blocking |
| 21 | can_fly | 76 | is_sleeping |
| 24 | is_sitting | 114 | is_crawling |

- **Riding = 2** (medium). PassengerComponent (`0x98E40C0E`, assure `0xC8FE40`) is present while riding (medium).
- **In water:** no actor flag; use WasInWaterFlagComponent (`0x78E89F39`, assure `0x33B0E90`) or ActorHeadInWaterFlagComponent (`0x89718A63`, `0x33B0BC0`).
- **On fire:** flag 0 or OnFireComponent (`0x7E613FF3`).
- **Item use:** ItemInUseComponent (`0x05B90AEF`, assure `0x356E2B0`, 16 bytes, layout not mapped).

## 7. Player list (high unless marked)

- **Where it is:** Level vtable slot 323 (`+0xA18`) `0x2B25030` returns a NonOwnerPointer whose pointer is read from `Level+0x4E0` (instruction sig `Level.playerListRead`: `mov rcx,[rcx+0x4E0]`), so **`PlayerList* = *(Level+0x4E0)`** with `Level* = *(LocalPlayer+0x200)`.
- **Map:** MSVC `std::unordered_map<mce::UUID, PlayerListEntry>` at `pl+0`: +0x00 float max load factor, +0x08 list sentinel node, +0x10 count, +0x18 bucket vector, +0x30 mask, +0x38 bucket count. Hash `(uuid.hi * 0x1F1F1F1F) ^ uuid.lo`. Nodes 0xE8 bytes: `next +0, prev +8, UUID +0x10, PlayerListEntry +0x20`; iterate `for (n = head->next; n != head; n = n->next)`. A signal object lives at `pl+0x88`.

**PlayerListEntry (0xC8):** +0x00 i64 ActorUniqueID (default -1), +0x08 UUID, **+0x18 std::string name**, +0x38 xuid, +0x58 platform chat id, +0x78 string (unknown), +0x98 int build platform, +0xA0 shared_ptr<SerializedSkin>, +0xB0 Color, +0xC0..+0xC2 bools (teacher / host / subclient; order medium).

**Adding and removing:** `PlayerList::add(pl, UUID const&, PlayerListEntry const&)` = `0x6A80BC0` (callers: the client handler and the server's `0x6A7FF90`); `PlayerList::remove(pl, UUID const&)` = `0x6A80F50`; `ClientNetworkHandler::handle(PlayerListPacket)` = `0x3EF9A90` (CNH vtable `0x1045BEC0` slot 184, Level at `this+0x2E8`).

**Join and leave notifier:** hook `0x6A80BC0` / `0x6A80F50` filtered to the client list, or compare the name set over time.

## Not found / open

GameMode slots 8 and 12 and the exact role of slot 14; ItemInUseComponent and PlayerDestroyProgressCacheComponent layouts; a repeat-use delay for right-clicking air; whether client input cancels a server-side item use; the exact x/z order of the knockback arguments and params `+0x12..+0x18`; whether any player knockback path bypasses vtable slot 141.

## Runtime checks, in order

1. All 60 patterns match once in memory.
2. `*(sp+0)` equals base+`0x10381900`, and `*(*(sp+0xAE0))` is one of the two GameMode vtables.
3. Read-only first: status flags, hurt time, player list iteration, destroy speed for the hotbar.
4. Then the server calls, from the host `tickWorld` hook: `sendInventory`, `setOffhandSlot`, `useItemOn`, `useItem` plus `completeUsingItem`, the knockback hook.
5. Fast place last, because the server may rate-limit placements.

Wrap everything in SEH, and switch a feature off for the session if it faults.
