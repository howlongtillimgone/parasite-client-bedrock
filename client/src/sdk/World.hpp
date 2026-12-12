#pragma once
#include "sdk/GameData.hpp"

#include <cstdint>
#include <vector>

#include "imgui.h"

// What the vision and world features read: nearby entities, the camera (for drawing on top of the world),
// and switches for the GameMode hooks (reach, instant break).
namespace pc::sdk::world {

enum class EntityKind : uint8_t { Player, Hostile, Animal, Item, Other };

struct Entity {
    uint32_t id = 0;
    EntityKind kind = EntityKind::Other;
    uint32_t type = 0;
    Vec3 pos{}, prevPos{};          // StateVector (players: eye height)
    Vec3 boxMin{}, boxMax{};        // AABB in world space at `pos`
    float distance = 0;
    int fuse = -1;                  // lit TNT: fuse ticks left (ExplodeComponent), -1 otherwise
};

// Called by the game-data layer on the client thread, after your player's tick.
void collectEntities(uintptr_t registry, uint32_t localEntity);
std::vector<Entity> entities();     // last snapshot, nearest first
float tickAlpha();                  // 0..1 progress between client ticks, for smooth drawing

// Camera captured each frame from LevelRendererPlayer::preRenderUpdate.
bool cameraReady();
// World position -> screen pixels (display size). False if behind the camera.
bool project(const Vec3& world, ImVec2& out);
// Projects an axis-aligned box and returns its 2D bounds. False if any corner is behind the camera.
bool projectBox(const Vec3& mn, const Vec3& mx, ImVec2& outMin, ImVec2& outMax);
Vec3 cameraOrigin();
uintptr_t levelRendererPlayer();    // the renderer that follows your player (0 until the first frame)
uintptr_t clientDimension();        // *(LevelRendererPlayer+0x990): the dimension being drawn
int dimensionKind();                // 0 Overworld, 1 Nether, 2 The End, -1 unknown (from the dimension's vtable)

// GameMode switches, written by features every frame (0 / false = off). The hooks check the gate again.
void setReach(float blocks);
void setInstantBreak(bool on);

void installHooks();                // after signatures are scanned
std::vector<Item> status();

} // namespace pc::sdk::world
