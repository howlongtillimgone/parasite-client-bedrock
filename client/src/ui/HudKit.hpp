#pragma once
// The HUD's look (ParasiteGames): panels, key cells, meters, toasts and small animations. Every HUD item draws through
// here (Module::hudBegin/hudEnd and modules/HudText.hpp), so the preset in ui::Theme changes them all at once.
#include "imgui.h"
#include <cstdint>
#include <string>

namespace pc::ui::hudkit {

enum Preset { Parasite = 0, Minimal = 1, Classic = 2 };
int preset();
bool animations();
float ease(float t);   // 0..1, eased out

// Behind a HUD item, drawn under its content. vis 0..1 = how far it has faded in.
// accent: -1 = like the theme, 0 = off, 1 = on. bgAlpha < 0 = the theme's panel opacity.
// flare 0..1: a gold flare (a value just changed, it just switched on); seed: which edge veins this panel grows.
void panel(ImDrawList* dl, ImVec2 a, ImVec2 b, float vis, int accent = -1, float bgAlpha = -1.f, float flare = 0.f, uint32_t seed = 0);
// A soft glow around a rectangle (breathing when breathe is true), in a colour.
void glow(ImDrawList* dl, ImVec2 a, ImVec2 b, float rounding, ImVec4 colour, float strength, bool breathe);
// Corner ticks on a plate: the ParasiteGames HUD language, used by panels, toasts and the editor.
void ticks(ImDrawList* dl, ImVec2 a, ImVec2 b, float vis, ImVec4 colour);
bool glowOn();   // the theme's "Glow and pulse" and the ParasiteGames style
// One key cell (keystrokes, mouse buttons). glow 0..1 = how pressed it looks.
void key(ImDrawList* dl, ImVec2 a, ImVec2 b, float glow, float rounding, ImVec4 idle, ImVec4 pressed, float vis = 1.f);
// A thin bar (health, hunger, progress). frac 0..1.
void meter(ImDrawList* dl, ImVec2 a, ImVec2 b, float frac, ImVec4 colour, float vis = 1.f);
// A number that glides to its target instead of jumping (per id; jumps when animations are off).
double glide(ImGuiID id, double target, float speed = 9.f);
// 1 right after the value changed, back to 0 over about half a second (per id). 0 the first time it's seen.
float changed(ImGuiID id, const std::string& value);
// Notifications (modules::notify), bottom right: slide in, stack, a line shows the time left.
void toasts();
// The frosted blur was drawn behind a panel this frame (self-test).
bool blurDrawn();
// Full-screen frost behind a menu, wheel or splash. Uses the DirectX 11 blur when it is ready; on DirectX 12 (or
// before the first blur) it lays a denser ink wash so the overlay still reads clearly. Returns true if the blur drew.
bool frostBackdrop(ImDrawList* dl, ImVec2 a, ImVec2 b, float vis);
// True while playing: idle HUD items (combo 0, no armour, no arrows...) stay off the screen. False in the HUD editor,
// so those items can still be placed.
bool idleHidden();

} // namespace pc::ui::hudkit
