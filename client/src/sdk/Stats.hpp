#pragma once
#include "sdk/GameData.hpp"
#include <string>
#include <vector>

// Your player's stats and items, read inside your player's own tick (client thread) and kept as a snapshot
// for the HUD. Read-only. Layouts: tools/re/FINDINGS-3-items.md (1.26.70.3 and 1.26.71.1); every read is checked first.
namespace pc::sdk::stats {

struct ItemInfo {
    std::string name;          // "minecraft:diamond_sword", empty = nothing
    int count = 0;
    int damage = 0, maxDamage = 0;   // maxDamage 0 = no durability
    int aux = 0;               // sub-type (potion kind, tipped arrow...)
    bool empty() const { return name.empty() || count <= 0; }
    float durability() const { return maxDamage > 0 ? 1.f - (float)damage / maxDamage : 1.f; }
    std::string shortName() const;   // "Diamond Sword"
};

struct Snapshot {
    bool attributes = false;   // the values below were read and checked
    float health = 0, maxHealth = 0, absorption = 0;
    float hunger = 0, saturation = 0, exhaustion = 0;
    float level = 0, progress = 0;
    bool items = false;        // the item fields were read and checked
    ItemInfo mainHand, offHand, armour[4];   // head, chest, legs, feet
    int selectedSlot = -1;
    std::vector<ItemInfo> inventory;         // 36 slots, hotbar = 0..8
    uint64_t atMs = 0;
    int countOf(const char* name) const;     // across the inventory, offhand included
    // What's under your crosshair (HitResultComponent): -1 unknown, 0 block, 1 entity, 2 entity out of reach, 3 nothing.
    int lookType = -1;
    int lookFace = -1;
    int lookPos[3]{};
    uint32_t lookEntity = 0;
    std::string lookBlock;                   // "minecraft:stone" when known
};

struct Death { uint64_t atMs; Vec3 pos; std::string place; };

void collect(PlayerTick& t);   // client thread, your player only
Snapshot get();
std::vector<Death> deaths();   // this session, newest last
bool attributesReady();
bool itemsReady();
std::string lookDiagnostic();  // why "looking at" was turned off, with the values seen (self-test)
std::vector<pc::sdk::Item> status();

// Any game thread (client or in-game server): one ItemStack (0x98 bytes) at `stack`, and the first item of a
// std::vector<ItemStack> at `vec` when it holds at least `want` stacks. Checked reads only.
bool readStack(uintptr_t stack, ItemInfo& out, bool withDamage = false);
bool stackSlots(uintptr_t vec, size_t want, uintptr_t& begin);

} // namespace pc::sdk::stats
