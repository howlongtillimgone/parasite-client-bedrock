#pragma once
#include "sdk/GameData.hpp"
#include "imgui.h"

// Lines, boxes and labels in the world, drawn on the overlay with the camera captured by sdk::world.
// Render thread only. Lines are cut into short pieces so parts behind the camera simply drop out.
namespace pc::draw3d {

bool ready();
void line(ImDrawList* dl, const sdk::Vec3& a, const sdk::Vec3& b, ImU32 col, float thickness = 1.5f);
void box(ImDrawList* dl, const sdk::Vec3& mn, const sdk::Vec3& mx, ImU32 col, float thickness = 1.5f);
// Text centred on a world point, with a dark backing. False if the point is behind the camera.
bool label(ImDrawList* dl, const sdk::Vec3& at, const char* text, ImU32 col, float size = 0.f);

} // namespace pc::draw3d
