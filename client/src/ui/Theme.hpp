#pragma once
#include "gate/GateLogic.hpp"
#include "imgui.h"

namespace pc::ui {

struct Theme {
    ImVec4 accent{ 0.863f, 0.165f, 0.133f, 1.f };   // ParasiteGames red #DC2A22
    float hudBgAlpha = 0.42f;
    float hudRounding = 6.f;          // HUD item corners
    bool hudShadow = true;            // text shadow on HUD labels and values
    ImVec4 hudBgColour{ 0.043f, 0.031f, 0.035f, 1.f };   // ParasiteGames ink
    float uiScale = 1.f;
    bool watermark = true;
    // The HUD look (ui/HudKit): 0 = ParasiteGames (accent edge, shadow, animations), 1 = Minimal, 2 = Classic (plain boxes).
    int hudPreset = 0;
    bool hudBlur = true;              // frosted game behind HUD panels (DirectX 11)
    bool hudAnim = true;              // fades, slides, counting numbers
    bool hudAccentEdge = true;        // red -> gold edge on HUD panels
    int hudNumbers = 0;               // 0 = big bold numbers (small label above), 1 = inline "LABEL value"
    bool hudGlow = true;              // breathing glow, flares, edge veins
    float soundVolume = 0.6f;         // overlay sound effects, 0 = off
    bool splash = true;               // full-screen splash when the client loads
};

Theme& theme();
void setup();                 // fonts + style, once the ImGui context exists
void applyStyle();
void loadSettings();
void saveSettings();

ImVec4 accent(float alpha = 1.f);
ImVec4 gold(float alpha = 1.f);                 // ParasiteGames gold #D4A52C, for highlights
ImVec4 ink(float alpha = 1.f);                  // ParasiteGames ink #0B0809, HUD and toast backgrounds
ImVec4 inkLine(float alpha = 1.f);              // panel border #2F2527
ImVec4 modeColor(gate::Mode m);
ImFont* fontRegular();
ImFont* fontSemibold();
ImFont* fontBold();
ImFont* fontDisplay();        // Oswald Bold (data\fonts, written by the launcher); Segoe UI Bold without it

// Small widgets
bool toggleSwitch(const char* id, bool* v, bool enabled = true);
void textShadow(ImDrawList* dl, ImVec2 pos, ImU32 col, const char* text, float size = 0.f, ImFont* font = nullptr);
void pill(const char* text, ImVec4 color, float size = 0.f);

} // namespace pc::ui
