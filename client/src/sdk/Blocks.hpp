#pragma once
#include "sdk/GameData.hpp"

#include <cstdint>
#include <string>

// Reading blocks and acting through your own GameMode, inside the game's own player tick (owning thread only).
// Layouts in tools/re/FINDINGS-2.md sections 3-4: BlockSourceComponent = weak_ptr<BlockSource>,
// BlockSource vtable slot 2 = getBlock(BlockPos const&), Block+0x68 = block type, Player+0xAE0 = GameMode.
namespace pc::sdk::blocks {

struct BlockPos { int x, y, z; };

void* blockSource(PlayerTick& t);                       // nullptr if unavailable
const void* getBlock(void* source, const BlockPos& p);  // nullptr on any problem
// Full block name ("minecraft:diamond_ore"), or nullptr until names are calibrated / if unreadable.
const std::string* name(const void* block);
bool namesReady();
std::string status();

// GameMode of a player (checked against the known GameMode classes for this game version), or nullptr.
void* gameMode(uintptr_t player);
bool destroyBlock(void* gameMode, const BlockPos& p, uint8_t face);
bool attack(void* gameMode, uintptr_t targetActor, const Vec3& hitPos);

} // namespace pc::sdk::blocks
