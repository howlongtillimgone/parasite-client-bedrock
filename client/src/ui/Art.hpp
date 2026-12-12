#pragma once
// Overlay art built into the DLL (client/res: the ParasiteGames emblem, smoke and veins), decoded with WIC
// on a background thread and handed to ImGui as user textures (uploaded by the DirectX 11 or 12 backend), plus the
// drawing helpers the HUD, menu, wheel and splash share.
#include "imgui.h"
#include <cstdint>

namespace pc::ui::art {

enum class Image { Emblem, SmokeBack, SmokeFront, VeinsLeft, VeinsRight, Count };

void init();                 // once ImGui exists (render thread): starts decoding
void frame();                // render thread, every frame: registers decoded images with ImGui
void release();              // after the ImGui context is gone (unload): frees the pixel copies
bool ready(Image i);
int loadedCount();           // self-test

// Two smoke layers drifting slowly across the rectangle, like the launcher's backdrop.
void smoke(ImDrawList* dl, ImVec2 a, ImVec2 b, float alpha);
// The vein art creeping in from the left or right edge of the rectangle (growth 0..1 = how far in).
void veins(ImDrawList* dl, ImVec2 a, ImVec2 b, bool left, float growth, float alpha);
// Small red capillaries that grow from a HUD panel's left edge now and then and pulse (procedural, per seed).
void edgeVeins(ImDrawList* dl, ImVec2 a, ImVec2 b, uint32_t seed, float alpha);
// The emblem in a square; false (draws nothing) until it's loaded.
bool emblem(ImDrawList* dl, ImVec2 a, ImVec2 b, float alpha);

} // namespace pc::ui::art
