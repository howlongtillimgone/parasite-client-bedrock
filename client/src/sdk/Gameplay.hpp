#pragma once
#include "sdk/Blocks.hpp"
#include "sdk/GameData.hpp"
#include "sdk/Stats.hpp"

#include <string>
#include <vector>

// Gameplay calls from tools/re/FINDINGS-4-gameplay.md (1.26.70.3 and 1.26.71.1).
//  - Server side (your own player on the in-game server, inside onHostServerTick only): placing a block with the held
//    item, eating, moving items to the offhand / armour, picking a hotbar slot. These are the calls the server itself
//    makes for your inputs, followed by the same packets it sends, so your client shows the result.
//  - Client side: status flags (sneaking, gliding...), hurt time, the player list.
//  - Hooks: knockback on your server player (no knockback) and the block-placing repeat delay (fast place).
// Every call into the game is guarded; a fault switches that call off for the session.
namespace pc::sdk::gameplay {

void installHooks();
std::vector<pc::sdk::Item> status();

// ---- In-game server, your player (t.server() must be true, game thread) ----
struct Inventory {
    stats::ItemInfo slots[36];      // hotbar = 0..8
    int selected = -1;
    stats::ItemInfo offhand, armour[4];   // head, chest, legs, feet
};
bool serverReady();                                   // the server-side calls were found
bool readInventory(PlayerTick& t, Inventory& out);
// Places the held item against `clicked` on its `face` side (0 down, 1 up, 2 north, 3 south, 4 west, 5 east).
// True if the game reports a placement.
bool placeBlock(PlayerTick& t, const blocks::BlockPos& clicked, uint8_t face);
bool selectSlot(PlayerTick& t, int slot);             // also tells your client
bool eatSlot(PlayerTick& t, int slot);                // eats / drinks the hotbar item at once, then reselects
bool swapToOffhand(PlayerTick& t, int invSlot);       // inventory slot <-> offhand
bool swapToArmour(PlayerTick& t, int invSlot, int armourSlot);
bool swapSlots(PlayerTick& t, int a, int b);          // two inventory slots (0..35, hotbar = 0..8)
// Best hotbar slot to break `block` with (-1 if none is better than `current`), using the game's own speeds.
int bestToolSlot(PlayerTick& t, const void* block, int current);

// Self-test: one look at your server-side inventory and the best tool for the block under you, on the next host tick.
struct Probe { bool done = false, inventory = false; int selected = -1, filled = 0, best = -1; std::string held, under, why; };
void requestProbe();
Probe probe();
// Self-test: swaps a filled slot with an empty one and back, on the next host tick, checking the items each time.
struct SwapTest { bool done = false, tried = false, ok = false; std::string detail; };
void requestSwapTest();
SwapTest swapTest();
// Blocks placed through placeBlock() this session (newest last), and breaking blocks again (your own worlds only).
std::vector<blocks::BlockPos> placedLog();
void requestBreak(const std::vector<blocks::BlockPos>& positions);
void applyBrake(PlayerTick& t);                       // after the features' tick (client) / in serverTick (in-game server)
void requestBrake(uint32_t ms);                       // self-test: stops your sideways movement for a moment (client and in-game server, your own worlds)
void serverTick(PlayerTick& t);                       // in-game server, your player: runs the two requests above

// ---- Hooks, switched by features every frame (the hooks check the gate again) ----
void setKnockbackKept(float fraction);    // < 0 off (the game's knockback), 0 = none, 0..1 = scaled
void setPlaceDelayScale(float scale);     // < 0 off, 0 = no delay between placements, 1 = the game's
bool knockbackReady();
bool fastPlaceReady();
struct Counters { uint64_t knockbacks, knockbacksChanged, buildCalls, buildChanged, placed, eaten, moved, toolSwitches; };
Counters counters();

// ---- Client thread (your player's tick or the render thread via snapshots) ----
namespace flag { enum : int { OnFire = 0, Sneaking = 1, Riding = 2, Sprinting = 3, UsingItem = 4, Gliding = 32, Swimming = 57, Sleeping = 76, Crawling = 114 }; }
bool statusFlagsReady();
bool statusFlag(uintptr_t actor, int flag);           // false if unknown
int hurtTime(uintptr_t actor);                        // ticks of the red flash left, -1 if unreadable
bool setHurtTime(uintptr_t actor, int ticks);         // client-side actors only: what you see

struct ListedPlayer { std::string name; bool you = false; };
void collect(PlayerTick& t);                          // client thread, your player: refreshes the snapshots below
std::vector<ListedPlayer> players();                  // the server's player list (as the pause screen shows it)
bool playersReady();
bool playerListUsable();                              // the list can be read on this game version (in a world or not)
struct LocalFlags { bool valid = false, sneaking = false, sprinting = false, gliding = false, swimming = false, riding = false, sleeping = false, crawling = false; int hurtTime = -1; };
LocalFlags localFlags();                              // your player's flags, refreshed each client tick

} // namespace pc::sdk::gameplay
