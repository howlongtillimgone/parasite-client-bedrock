# FINDINGS-3: stats and items, Minecraft.Windows.exe 1.26.70.3 (static only)

For the read-only HUD: health, hunger, XP, held item, armour, durability, TNT fuse.
All 26 entries in `sigs-1.26.70-items.json` pass `sigcheck.py` (23 function patterns, 3 `entt_assure`).
Confidence: high = seen directly in code, medium = consistent evidence, low = guess.

## 0. Strings in this build (needed for names)

**HashedString is 0x38 bytes** (high): `+0x00 u64 hash`, `+0x08 string storage (0x28)`, `+0x30 HashedString* lastMatch`.
The hash is **FNV-1 64** (multiply then xor; basis `0xCBF29CE484222325`, prime `0x100000001B3`), not FNV-1a. Checked against all 19 attribute-name constants in the code and the Item constructor's inline hash loop.

The string storage is `std::variant<std::string, std::string_view>` (copy helper `0x1029520`); index byte at storage+0x20:

| index | meaning | read as |
|---|---|---|
| 0 | MSVC `std::string` | size `+0x10`, cap `+0x18`; data = cap >= 16 ? `*(char**)s` : `(char*)s` |
| 1 | `string_view` (static literal) | `*(char**)s`, length `*(u64*)(s+8)` |
| 0xFF | empty | - |

Comparing the 64-bit hash is cheaper and safer than reading the text.

## 1. Attributes: health, hunger, saturation, exhaustion, XP (high unless marked)

**AttributesComponent** (`0xFD3B0613`, `assure` `0x1398480`) is **0x50 bytes** (`idx*5 << 4`). It starts with `BaseAttributeMap`, now a sorted flat_map:

| Offset | Field |
|---|---|
| +0x00, +0x08 | keys: `u32` attribute ids, begin/end (sorted ascending) |
| +0x18, +0x20 | values: `AttributeInstance` array, begin/end, stride **0x88** |
| +0x30..+0x50 | not mapped (dirty list etc.) |

Evidence: `BaseAttributeMap::getInstance` `0x42973E0` binary-searches `[map+0]..[map+8]` for `*(u32*)(attr+4)` and returns `[map+0x18] + i*0x88` (`shl r9,5; lea r8,[r9+r8*2]` = 128i+8i). Iteration code (`0x8BBF690`) walks keys and values in lockstep (`add r14,4` / `add rdi,0x88`). AttributeInstance's deleting destructor frees `0x88` bytes.

**AttributeInstance** (0x88 bytes, vtable `0x1032DC00`). Float fields from the NBT loader `0x429E3F0` ("Base", "DefaultMin", "DefaultMax", "Min", "Max", "Current"):

| Offset | Field | Confidence |
|---|---|---|
| +0x00 | vtable `base+0x1032DC00` | high |
| +0x08 | `Attribute const*` | high (set in `registerAttribute` `0x4297520`) |
| +0x10 | `vector<AttributeModifier>` (0x50 each: amount `+8`, operation `+0xC`) | high |
| +0x28, +0x40, +0x58 | temporal buffs, listeners, delegate | low (usual order) |
| +0x68 / +0x6C / +0x70 | default min / default max / default ("Base") | high |
| +0x74 / +0x78 | current min / **current max** | high |
| **+0x7C** | **current value** | high |

Code confirms `+0x7C` is the live value: `ucomiss 0, [inst+0x7C]` is the death check, `[inst+0x7C] / [inst+0x70]` is a health fraction, and heal-to-full copies `+0x78` into `+0x7C` (`0x205FE40`). Flarial's 1.21.6x offset `0x7C` agrees.

**Attribute** (static objects in `.data`, 0x40 bytes, ctor `0x4290810`): `+0x00 u8 redefinition mode`, `+0x01 bool syncable`, `+0x04 u32 id`, `+0x08 HashedString name` (text at `+0x10` is a `string_view`, variant index 1).

| Attribute | Static RVA | FNV-1-64 of name | id (medium) | HUD value at `+0x7C` |
|---|---|---|---|---|
| minecraft:health | 0x13A0D650 | 0xB1A77EE7B920668E | 7 | health; max health at `+0x78` |
| minecraft:absorption | 0x13A0D550 | 0x4D3CE94D2C852EA7 | 14 | absorption hearts |
| minecraft:player.hunger | 0x139E78E0 | 0x3C90C06ED4382C12 | 2 | food 0-20 |
| minecraft:player.saturation | 0x139E7860 | 0x5185ACC9F6E9A50B | 3 | saturation |
| minecraft:player.exhaustion | 0x139E78A0 | 0x8AFB6992BDE84D57 | 4 | exhaustion |
| minecraft:player.level | 0x139E7820 | 0x82284D95DF87FAC7 | 5 | XP level (NBT "PlayerLevel") |
| minecraft:player.experience | 0x139E77B8 | 0xD5C6A6B9319A39CB | 6 | level progress 0..1 (NBT "PlayerLevelProgress") |
| minecraft:movement | 0x13A0D5A0 | 0xE1A035CCAA7DABBB | 10 | |
| minecraft:attack_damage | 0x13A0D600 | 0x5A99AF5E843D0F10 | 13 | |

Others: zombie.spawn_reinforcements `0x1395D048` (id 1), follow_range `0x13A0D4D8` (8), knockback_resistance `0x13A0D498` (9), underwater_movement `0x13A0D2C8` (11), lava_movement `0x13A0D308` (12), luck `0x13A0D358` (15), horse.jump_strength `0x13A0D458` (16), friction_modifier `0x13A0D398` (17), bounciness `0x13A0D3D8` (18), air_drag_modifier `0x13A0D418` (19).

**Ids are assigned at startup** (`id = ++counter` at `0x13A0D0A0`), so they are only *medium*. The order comes from the CRT initialiser table: zombie init `0xB17200` (slot `0x10CC7510`), then Player attributes `0x33A4FF0` (slot `0x10CC7E40`), then SharedAttributes `0x42B3F30` (slot `0x10CC8028`). Nothing else increments the counter (`0x4290970` = `Attribute::getByName`, lookup only). Flarial's 1.21.110 ids are one lower (Hunger 1, Health 6), so **don't hard-code ids**: identify instances by `attr->hash` (or read `*(u32*)(base+RVA+4)`).

**Safe walk** (no calls; works for any actor):
```
comp = AttributesComponent of (reg=*(actor+0x10), e=*(u32*)(actor+0x18))   // pool lookup from FINDINGS.md
kb,ke = *(u32**)(comp+0x00), *(u32**)(comp+0x08);  vb,ve = *(u8**)(comp+0x18), *(u8**)(comp+0x20)
n = (ke-kb)/4;  require 0 < n <= 64 and (ve-vb) == n*0x88
for i < n: inst = vb + i*0x88
           attr = *(u8**)(inst+0x08);  hash = *(u64*)(attr+0x08)      // also kb[i] == *(u32*)(attr+4)
           value = *(float*)(inst+0x7C);  max = *(float*)(inst+0x78)
```
Callable alternatives: `Actor::getAttribute` `0x1BE4560` = `AttributeInstance const** (Actor const*, AttributeInstance const** out, Attribute const*)`, returns `out`. It is **fatal** (noreturn `0x8ADBD0`) when the entity has no AttributesComponent. `BaseAttributeMap::getInstance(map, out, attr)` `0x42973E0` is a leaf: it only reads `attr+4`, and returns the empty instance `0x13A0D130` when the id is missing.

## 2. ItemStack and Item (high unless marked)

**ItemStack = 0x98 bytes.** ItemStackBase is 0x80 (copy ctor `0x324CF00` initialises up to `+0x78`). ItemStack adds a net-id `std::variant` at `+0x80` (index byte `+0x90`). Containers divide `(end-begin)>>3` by 19 (`imul 0x286BCA1B`) and index with `imul rax, 0x98`.

| Offset | Field | Evidence |
|---|---|---|
| +0x00 | vtable (ItemStack `0x10277350`, ItemStackBase `0x103DE200`) | ctor |
| +0x08 | `WeakPtr<Item>` = `SharedCounter<Item>*`: `{Item* @0, int strong @8, int weak @0xC}` | `_setItem` `0x3251B30` |
| +0x10 | `CompoundTag*` user data (owned) | "tag" -> `0x321DED0`; getDamageValue reads it |
| +0x18 | `Block const*` (block items) | `_setItem` |
| +0x20 | s16 aux/data ("Damage" NBT; `0x7FFF` means use the block's data) | loader `0x3258420` |
| +0x22 | u8 count | "Count" |
| +0x23 | bool valid (default 1) | medium |
| +0x24 | bool show pick-up (default 1) | medium |
| +0x25 | bool was picked up | "WasPickedUp" |

Item pointer: `ctr = *(u8**)(stack+0x08); item = ctr ? *(Item**)ctr : null`. Treat the slot as empty if `item == null` or `count == 0`. Empty slots return `&ItemStack::EMPTY_ITEM` (`0x139E6600`).

**Item** (ctor `Item::Item(std::string const&, short id)` `0x321A570`, base vtable `0x103DD390`):

| Offset | Field | Evidence |
|---|---|---|
| +0x010 | `std::string` texture atlas ("atlas.items") | ctor |
| +0x0A8 | u8 max stack size (default 64) | ctor, vtable slot 99 |
| +0x0AA | s16 numeric id | ctor, loader reads `[item+0xAA]` |
| +0x0B0 | `std::string` description id ("item.…") | slot 4 returns `&this+0xB0` (medium) |
| +0x0D0 | HashedString raw name ("diamond_sword"): hash `+0xD0`, text `+0xD8` (variant index `+0xF8`) | ctor hashes the lowercased name |
| +0x108 | `std::string` namespace ("minecraft") | ctor |
| **+0x128** | **HashedString full name** ("minecraft:diamond_sword"): **hash `+0x128`**, text `+0x130` (variant index `+0x150`, normally 0 = std::string) | ctor builds `namespace + ":" + name`, FNV-1-64; code compares `item+0x128` with static name HashedStrings via `0xFF8430` |
| **+0x160** | **s16 max damage (durability)** | vtable slot 35 `getMaxDamage` `0x322A3C0` = `movzx eax, word [rcx+0x160]`; slot 26 sets it |
| +0x162 | u8 flags; bit `0x4` set means not damageable | slot 31 `isDamageable` = `maxDamage>0 && !(flags&4)` |

**Current damage:** `ItemStackBase::getDamageValue` `0x32219B0`, `short __fastcall(ItemStackBase const* rcx)` (26 callers). It returns 0 without an item or user data, otherwise the user-data tag `"Damage"` (int, truncated to 16 bits). The value is not cached in the stack, so call it on the client thread (it walks the CompoundTag map). Durability left = `*(s16*)(item+0x160) - damage` when `maxDamage > 0`.
Static item-name HashedStrings (e.g. `minecraft:elytra` `0x139EF820`, `minecraft:diamond_helmet` `0x139E8F20`) are built in `0x3540430`; comparing `*(u64*)(item+0x128)` with an FNV-1-64 of the name needs no static RVAs.

## 3. Equipment: hand and armour containers (high unless marked)

**ActorEquipmentComponent** (`0xB06141A9`, `assure` `0x33B1430`, 16 bytes), created in `0x33A75F0`:

| Offset | Container | ContainerType | Slots |
|---|---|---|---|
| +0x0 | hand | `0x13` HAND | 0 = main hand, **1 = offhand** |
| +0x8 | armour | `0x12` ARMOR | **0 head, 1 chest, 2 legs, 3 feet, 4 body** |

Evidence: the creation code builds a 2-slot type-0x13 container into `+0x0` and a 5-slot type-0x12 container into `+0x8`. `Actor::getHandContainer` `0x33A7B80` (267 callers) returns `+0x0`; about 25 callers then call `getItem(1)` (offhand). `Actor::getArmorContainer` `0x33A7C60` returns `+0x8`. Both take `EntityContext const&` = `Actor+0x8`. Elytra checks (`0x339A0E0`, `0x3782B90`) read armour slot 1. The turtle-helmet check in `Player::tickWorld` reads armour slot 0. Legs = 2, feet = 3 and body = 4 come from the enum order (name table `0x10640A18`: mainhand, offhand, head, chest, legs, feet, body) and are *medium*.

**Container classes** (all store `std::vector<ItemStack>`, stride 0x98):

| Class | Size | Items vector | Other | vtable |
|---|---|---|---|---|
| Container (base) | 0x198 | - | `+0x08` u8 ContainerType | - |
| SimpleContainer (equipment) | 0x1C0 | `+0x1A0` begin, `+0x1A8` end | `+0x198` int size; `+0x1B8` owner `Actor*` | `0x10376250` -> `0x103764D0` |
| FillingContainer / Inventory | 0x1B8 | `+0x198` begin, `+0x1A0` end | `+0x1B0` `Player*` | `0x1044ECF0` -> Inventory `0x103EEE30` |

Container virtuals: **slot 7 (`vtbl+0x38`) = `ItemStack const& getItem(int) const`** (each `getItem` call site does `mov r8,[vtbl+0x38]` with a slot in edx). Slot 20 (`+0xA0`) = `getContainerSize()`.
Main hand on the equipment container: `EquipmentContainer::getItem` `0x1E37D50`, `if (slot==0 && type==0x13) return owner->vtbl[77]()`. That makes the main hand for players the selected hotbar stack (section 4). The stored `items[0]` of a player's hand container may be stale; read it only for mobs.

Direct read: `hand = *(u8**)(equip+0)`; offhand = `*(u8**)(hand+0x1A0) + 1*0x98`; armour slot k = `*(u8**)(*(u8**)(equip+8)+0x1A0) + k*0x98`. Bounds: `(end-begin)/0x98` (2 and 5).

## 4. Player inventory and selected slot (high)

`Player::getCarriedItem` `0x33905E0` (actor vtable slot 77, `+0x268`, identical in the three Player vtables):
```
33905E0 mov rax, [rcx+0x5F8]          ; PlayerInventory*
33905E7 cmp byte [rax+0xB0], 0 ; je   ; flag set -> &EMPTY_ITEM
33905F8 mov rcx, [rax+0xB8]           ; Inventory*
33905FF mov edx, [rax+0x10]           ; selected slot
3390602 mov rax, [rcx] ; jmp [rax+0x38]   ; getItem(slot)
```
- `Player+0x5F8`: `PlayerInventory*` (unique_ptr; built in the Player ctor `0x336C8E0`, 0xE8 bytes).
- PlayerInventory: `+0x00` vtable `0x10428180`, `+0x08` listener vtable `0x10428190`, **`+0x10` int selected hotbar slot**, `+0x18` an ItemStack (role unknown), `+0xB0` bool, **`+0xB8` `Inventory*`**.
- Inventory: 36 slots (`resize(0x24)` in the ctor), **hotbar = slots 0-8**, items at `+0x198/+0x1A0`. `FillingContainer::getItem` `0x3C34410` is a leaf (returns `&EMPTY_ITEM` when the slot is out of range).
- `PlayerInventory::selectSlot(int, ContainerID)` `0x355A5F0`: for container 0 and slot <= 8 it writes `[this+0x10]` and clears `[this+0xB0]`. `Player::readAdditionalSaveData` `0x3380010` calls it with "SelectedInventorySlot".

Selected stack: `inv=*(player+0x5F8); s=*(int*)(inv+0x10); c=*(inv+0xB8); stack = *(u8**)(c+0x198) + s*0x98`.

## 5. ExplodeComponent: TNT fuse (high unless marked)

`ExplodeComponent` (`0xEBB59495`, `assure` `0x51DE6D0`) is **0x30 bytes** (`idx*3 << 4`).

| Offset | Field | Evidence |
|---|---|---|
| **+0x00** | int **fuse ticks left**; -1 when not lit | NBT "Fuse" (`0x4328740` / `0x4328660`); init = `int((min + rand*(max-min)) * 20.0)` in `0x43281E0` |
| +0x04 | int initial fuse ticks (copy of `+0x00` at init) | medium |
| +0x08 | float explosion power | `explode()` `0x4328830` passes it as the radius |
| +0x0C | float (from the definition; probably max resistance) | low |
| **+0x10** | bool **fuse lit** | NBT "IsFuseLit" |
| +0x11 | bool causes fire | medium |
| +0x14..+0x1B | float + 4 bools (breaks blocks / griefing flags) | not mapped |
| +0x1C | bool allow underwater | NBT "AllowUnderwater" |
| +0x20..+0x2C | float, u16, int, u8 copied from the definition | not mapped |

Lit-TNT test in code (`0x51D8F45`): `cmp dword [c],0; jle …; cmp byte [c+0x10],1` before spawning smoke particles. HUD: seconds left = `fuse / 20.0`, progress = `fuse / initial`. The decrementing tick function was not located: check it at runtime.

## Runtime checks, in order

1. All 26 patterns match once in memory. `assure` targets resolve to `base+0x1398480` / `0x33B1430` / `0x51DE6D0`.
2. Local player's AttributesComponent: `n` around 8-12, sorted keys, `ve-vb == n*0x88`, `*(u64*)inst == base+0x1032DC00`, `kb[i] == *(u32*)(attr+4)`, and hashes match the table. At spawn expect health 20/20 (`+0x7C`/`+0x78`), hunger 20, saturation 5. Exhaustion should rise while sprinting, and level/experience should follow the XP bar. Also log the ids to settle the id question.
3. Hotbar: `*(int*)(inv+0x10)` follows the scroll wheel (0..8). `Item+0x130` text / `+0x128` hash name the held item; `+0x22` is the count.
4. Damage a sword: `getDamageValue` rises from 0; `Item+0x160` = 1561 for diamond.
5. Shield in offhand appears at hand container item 1. Armour pieces land in slots 0-3 in head/chest/legs/feet order.
6. TNT: in a local world check both registries. `+0x10` should flip to 1 and `+0x00` count down from ~80 by 1 per tick. On a remote server the client registry may not have a live ExplodeComponent: if `+0x00` never moves there, fall back to the actor's synched data.
7. Call `getDamageValue` / `getInstance` only on the client thread (inside the `tickWorld` hook). Plain field reads elsewhere need SEH, plus a snapshot taken on that thread.

## Not found / open

- AttributesComponent `+0x30..+0x50`, AttributeInstance `+0x28..+0x67` and `+0x80`, ItemStackBase `+0x28..+0x7F` are not mapped (not needed for display).
- Attribute ids depend on static-init order (medium): use hashes.
- The ExplodeComponent per-tick decrement and fields `+0x14..+0x2C`.
- Enchantments (inside the `tag` CompoundTag "ench" list) were not looked at.
