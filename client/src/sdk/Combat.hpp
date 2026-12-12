#pragma once
#include "sdk/GameData.hpp"
#include <string>
#include <vector>

// Your own attacks, seen through GameMode::attack (vtable slot 15) on your client player. Read-only:
// nothing is changed, the call goes through as normal. For the combo and reach counters.
namespace pc::sdk::combat {

struct Hit {
    uint64_t atMs = 0;        // GetTickCount64
    uint32_t target = 0;      // entity id
    float reach = 0;          // from your eyes to the nearest point of the target's hitbox, blocks
    uintptr_t actor = 0;      // the target (client side); only for reading on the client thread, may be gone later
    uint64_t seq = 0;         // increasing
};

void installHooks();          // after signatures; only on the tested game version
bool ready();
std::vector<Hit> recentHits(uint64_t withinMs = 5000);
std::vector<pc::sdk::Item> status();

} // namespace pc::sdk::combat
