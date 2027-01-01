#pragma once
// Small shared drawing helpers for HUD features.
#include "ui/Theme.hpp"
#include "ui/HudKit.hpp"
#include "imgui.h"
#include <string>

namespace pc::features::hud {

// The label colour a HUD item's style asks for (set by Module::hudBegin, w == 0 = none).
inline ImVec4& labelOverride() { static thread_local ImVec4 c{ 0, 0, 0, 0 }; return c; }

// Text at the cursor, with the theme's text shadow.
inline void text(const char* s, const ImVec4& colour, ImFont* font = nullptr) {
    if (!font) font = ImGui::GetFont();
    const float size = ImGui::GetFontSize();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 ts = font->CalcTextSizeA(size, FLT_MAX, 0.f, s);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (ui::theme().hudShadow) dl->AddText(font, size, ImVec2(p.x + 1, p.y + 1), IM_COL32(0, 0, 0, (int)(150 * colour.w)), s);
    dl->AddText(font, size, p, ImGui::GetColorU32(colour), s);
    ImGui::Dummy(ts);
}

// Per item (set by Module::hudBegin): its "Layout" style (0 = like the theme, 1 = big number, 2 = inline) and how much
// it should flare this frame (raised by values that just changed; read by Module::hudEnd for the panel glow).
inline int& layoutOverride() { static thread_local int v = 0; return v; }
inline float& itemFlare() { static thread_local float f = 0.f; return f; }
inline bool bigNumbers() {
    if (layoutOverride() == 1) return true;
    if (layoutOverride() == 2) return false;
    return ui::theme().hudNumbers == 0 && ui::hudkit::preset() != ui::hudkit::Classic;
}

// "LABEL value" in the HUD style. Big numbers (the ParasiteGames default): a small Oswald label above a large Oswald
// value. Inline: label then value on one line. flash: the label lights up gold for a moment when the value changes
// (combo, reach, ping...), and the item's panel flares.
inline void labelValue(const char* label, const std::string& value, const ImVec4& labelColor, bool flash = false) {
    ImVec4 lc = labelOverride().w > 0 ? labelOverride() : labelColor;
    const float t = flash ? ui::hudkit::changed(ImGui::GetID(label), value) : 0.f;
    itemFlare() = std::max(itemFlare(), t);
    if (t > 0.f) {
        const ImVec4 g = ui::gold();
        lc = ImVec4(lc.x + (g.x - lc.x) * t, lc.y + (g.y - lc.y) * t, lc.z + (g.z - lc.z) * t, lc.w);
    }
    const float base = ImGui::GetStyle().FontSizeBase;
    if (bigNumbers()) {
        ImGui::BeginGroup();
        ImGui::PushFont(ui::fontDisplay(), base * 0.66f);
        text(label, lc, ImGui::GetFont());
        ImGui::PopFont();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() - 3.f);
        ImGui::PushFont(ui::fontDisplay(), base * 1.58f);
        if (t > 0.f) {
            const ImVec2 p = ImGui::GetCursorScreenPos(), ts = ImGui::CalcTextSize(value.c_str());
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x - 3, p.y + 2), ImVec2(p.x + ts.x + 3, p.y + ts.y - 2), ImGui::GetColorU32(ui::gold(0.20f * t)), 4.f);
        }
        text(value.c_str(), t > 0.f ? ImVec4(1.f, 0.93f + 0.07f * (1 - t), 0.80f + 0.2f * (1 - t), 1.f) : ImGui::GetStyleColorVec4(ImGuiCol_Text));
        ImGui::PopFont();
        ImGui::EndGroup();
        return;
    }
    const bool display = ui::hudkit::preset() == ui::hudkit::Parasite;
    ImGui::PushFont(display ? ui::fontDisplay() : ui::fontSemibold(), 0.f);
    text(label, lc, ImGui::GetFont());
    ImGui::PopFont();
    ImGui::SameLine(0, 5);
    if (t > 0.f) {   // a soft glow behind the new value
        const ImVec2 p = ImGui::GetCursorScreenPos(), ts = ImGui::CalcTextSize(value.c_str());
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x - 3, p.y), ImVec2(p.x + ts.x + 3, p.y + ts.y), ImGui::GetColorU32(ui::gold(0.22f * t)), 3.f);
    }
    text(value.c_str(), ImGui::GetStyleColorVec4(ImGuiCol_Text));
}

// A number that glides to its new value instead of jumping (the ParasiteGames HUD look; jumps with animations off).
inline double glide(const char* key, double value) { return ui::hudkit::glide(ImGui::GetID(key), value); }

inline std::string mmss(double seconds, bool hundredths = false) {
    if (seconds < 0) seconds = 0;
    const int total = (int)seconds;
    if (hundredths) return std::format("{}:{:02}.{:02}", total / 60, total % 60, (int)((seconds - total) * 100));
    return std::format("{}:{:02}", total / 60, total % 60);
}

inline ImU32 col(const ImVec4& c, float alpha = 1.f) { ImVec4 x = c; x.w *= alpha; return ImGui::GetColorU32(x); }

// Idle readouts (combo 0, no armour...) stay off the HUD while playing, and stay visible in the HUD editor.
inline bool hideIdle() { return ui::hudkit::idleHidden(); }

} // namespace pc::features::hud
