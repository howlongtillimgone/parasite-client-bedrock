#include "pch.hpp"
#include "ui/Theme.hpp"
#include "core/Config.hpp"
#include "core/Log.hpp"
#include "core/Paths.hpp"

#include "imgui_internal.h"

namespace pc::ui {
namespace {
    Theme g_theme;
    ImFont* g_regular = nullptr;
    ImFont* g_semibold = nullptr;
    ImFont* g_bold = nullptr;
    ImFont* g_display = nullptr;

    ImFont* loadFontFile(const std::filesystem::path& path) {
        std::error_code ec;
        if (!std::filesystem::exists(path, ec)) return nullptr;
        ImFontConfig cfg;
        cfg.OversampleH = 2;
        return ImGui::GetIO().Fonts->AddFontFromFileTTF(toUtf8(path.wstring()).c_str(), 16.f, &cfg);
    }

    ImFont* loadFont(const wchar_t* file) {
        wchar_t dir[MAX_PATH]{};
        GetWindowsDirectoryW(dir, MAX_PATH);
        return loadFontFile(std::filesystem::path(dir) / L"Fonts" / file);
    }

    constexpr ImVec4 kRed{ 0.863f, 0.165f, 0.133f, 1.f };
    bool nearColour(ImVec4 a, ImVec4 b) { return std::abs(a.x - b.x) < 0.03f && std::abs(a.y - b.y) < 0.03f && std::abs(a.z - b.z) < 0.03f; }
}

Theme& theme() { return g_theme; }

ImVec4 accent(float alpha) { ImVec4 c = g_theme.accent; c.w *= alpha; return c; }
ImVec4 gold(float alpha) { return ImVec4(0.831f, 0.647f, 0.173f, alpha); }
ImVec4 ink(float alpha) { return ImVec4(0.043f, 0.031f, 0.035f, alpha); }
ImVec4 inkLine(float alpha) { return ImVec4(0.184f, 0.145f, 0.153f, alpha); }

ImVec4 modeColor(gate::Mode m) {
    switch (m) {
    case gate::Mode::SinglePlayer: return ImVec4(0.20f, 0.80f, 0.42f, 1.f);   // green
    case gate::Mode::Hosted: return ImVec4(0.98f, 0.70f, 0.16f, 1.f);         // amber
    default: return ImVec4(0.27f, 0.58f, 1.00f, 1.f);                         // blue
    }
}

ImFont* fontRegular() { return g_regular; }
ImFont* fontSemibold() { return g_semibold ? g_semibold : g_regular; }
ImFont* fontBold() { return g_bold ? g_bold : g_regular; }
ImFont* fontDisplay() { return g_display ? g_display : fontBold(); }

void loadSettings() {
    auto& s = config::section("ui");
    if (const auto* a = s.find("accent"); a && a->array() && a->array()->size() == 3) {
        const auto& v = *a->array();
        g_theme.accent = ImVec4((float)v[0].asNumber(), (float)v[1].asNumber(), (float)v[2].asNumber(), 1.f);
    }
    // Version 2 = the ParasiteGames look: the old default violet becomes red, once (a colour the user chose stays).
    const auto* ver = s.find("themeVersion");
    if ((!ver || ver->asNumber(1) < 2) && nearColour(g_theme.accent, ImVec4(0.56f, 0.38f, 0.98f, 1.f))) {
        g_theme.accent = kRed;
        log::info("Theme: switched the old violet accent to ParasiteGames red");
        config::markDirty();
    }
    if (const auto* v = s.find("hudBgAlpha")) g_theme.hudBgAlpha = std::clamp((float)v->asNumber(g_theme.hudBgAlpha), 0.f, 1.f);
    if (const auto* v = s.find("uiScale")) g_theme.uiScale = std::clamp((float)v->asNumber(1.0), 0.75f, 1.6f);
    if (const auto* v = s.find("watermark")) g_theme.watermark = v->asBool(true);
    if (const auto* v = s.find("hudRounding")) g_theme.hudRounding = std::clamp((float)v->asNumber(6.0), 0.f, 14.f);
    if (const auto* v = s.find("hudShadow")) g_theme.hudShadow = v->asBool(true);
    if (const auto* a = s.find("hudBgColour"); a && a->array() && a->array()->size() == 3)
        g_theme.hudBgColour = ImVec4((float)(*a->array())[0].asNumber(), (float)(*a->array())[1].asNumber(), (float)(*a->array())[2].asNumber(), 1.f);
    if (const auto* v = s.find("hudPreset")) g_theme.hudPreset = std::clamp((int)v->asNumber(0), 0, 2);
    if (const auto* v = s.find("hudBlur")) g_theme.hudBlur = v->asBool(true);
    if (const auto* v = s.find("hudAnim")) g_theme.hudAnim = v->asBool(true);
    if (const auto* v = s.find("hudAccentEdge")) g_theme.hudAccentEdge = v->asBool(true);
    if (const auto* v = s.find("hudNumbers")) g_theme.hudNumbers = std::clamp((int)v->asNumber(0), 0, 1);
    if (const auto* v = s.find("hudGlow")) g_theme.hudGlow = v->asBool(true);
    if (const auto* v = s.find("soundVolume")) g_theme.soundVolume = std::clamp((float)v->asNumber(0.6), 0.f, 1.f);
    if (const auto* v = s.find("splash")) g_theme.splash = v->asBool(true);
}

void saveSettings() {
    auto& s = config::section("ui").objectMut();
    s["accent"] = json::Array{ json::Value((double)g_theme.accent.x), json::Value((double)g_theme.accent.y), json::Value((double)g_theme.accent.z) };
    s["hudBgAlpha"] = (double)g_theme.hudBgAlpha;
    s["uiScale"] = (double)g_theme.uiScale;
    s["watermark"] = g_theme.watermark;
    s["hudRounding"] = (double)g_theme.hudRounding;
    s["hudShadow"] = g_theme.hudShadow;
    s["hudBgColour"] = json::Array{ json::Value((double)g_theme.hudBgColour.x), json::Value((double)g_theme.hudBgColour.y), json::Value((double)g_theme.hudBgColour.z) };
    s["hudPreset"] = (double)g_theme.hudPreset;
    s["hudBlur"] = g_theme.hudBlur;
    s["hudAnim"] = g_theme.hudAnim;
    s["hudAccentEdge"] = g_theme.hudAccentEdge;
    s["hudNumbers"] = (double)g_theme.hudNumbers;
    s["hudGlow"] = g_theme.hudGlow;
    s["soundVolume"] = (double)g_theme.soundVolume;
    s["splash"] = g_theme.splash;
    s["themeVersion"] = 2.0;
}

void setup() {
    ImGuiIO& io = ImGui::GetIO();
    g_regular = loadFont(L"segoeui.ttf");
    g_semibold = loadFont(L"seguisb.ttf");
    g_bold = loadFont(L"segoeuib.ttf");
    if (!g_regular) { g_regular = io.Fonts->AddFontDefault(); log::warn("Segoe UI not found, using the default font"); }
    g_display = loadFontFile(paths::dataDir() / L"fonts" / L"Oswald-Bold.ttf");
    if (!g_display) log::info("Oswald not in data\\fonts (the launcher writes it there) - using Segoe UI Bold for headings");
    io.FontDefault = g_regular;
    applyStyle();
}

void applyStyle() {
    ImGuiStyle& st = ImGui::GetStyle();
    st = ImGuiStyle();
    ImGui::StyleColorsDark(&st);
    st.WindowRounding = 12.f;
    st.ChildRounding = 10.f;
    st.FrameRounding = 7.f;
    st.PopupRounding = 8.f;
    st.GrabRounding = 7.f;
    st.ScrollbarRounding = 8.f;
    st.TabRounding = 7.f;
    st.WindowBorderSize = 1.f;
    st.ChildBorderSize = 0.f;
    st.FrameBorderSize = 0.f;
    st.WindowPadding = ImVec2(14, 12);
    st.FramePadding = ImVec2(9, 5);
    st.ItemSpacing = ImVec2(9, 7);
    st.ScrollbarSize = 10.f;
    st.GrabMinSize = 10.f;
    st.FontScaleMain = g_theme.uiScale;

    const ImVec4 a = g_theme.accent;
    auto mix = [](ImVec4 x, ImVec4 y, float t) { return ImVec4(x.x + (y.x - x.x) * t, x.y + (y.y - x.y) * t, x.z + (y.z - x.z) * t, x.w + (y.w - x.w) * t); };
    // ParasiteGames palette: ink #0B0809, panel #181214, panel 2 #201819, lines #2F2527 / #45383A.
    const ImVec4 bg(0.043f, 0.031f, 0.035f, 0.97f);
    const ImVec4 panel(0.094f, 0.071f, 0.078f, 1.f);
    const ImVec4 frame(0.125f, 0.094f, 0.098f, 1.f);
    ImVec4* c = st.Colors;
    c[ImGuiCol_WindowBg] = bg;
    c[ImGuiCol_ChildBg] = panel;
    c[ImGuiCol_PopupBg] = ImVec4(0.067f, 0.047f, 0.055f, 0.98f);
    c[ImGuiCol_Border] = inkLine();
    c[ImGuiCol_FrameBg] = frame;
    c[ImGuiCol_FrameBgHovered] = mix(frame, a, 0.18f);
    c[ImGuiCol_FrameBgActive] = mix(frame, a, 0.30f);
    c[ImGuiCol_TitleBg] = bg;
    c[ImGuiCol_TitleBgActive] = bg;
    c[ImGuiCol_Button] = frame;
    c[ImGuiCol_ButtonHovered] = mix(frame, a, 0.35f);
    c[ImGuiCol_ButtonActive] = mix(frame, a, 0.55f);
    c[ImGuiCol_Header] = mix(panel, a, 0.20f);
    c[ImGuiCol_HeaderHovered] = mix(panel, a, 0.30f);
    c[ImGuiCol_HeaderActive] = mix(panel, a, 0.45f);
    c[ImGuiCol_SliderGrab] = a;
    c[ImGuiCol_SliderGrabActive] = mix(a, ImVec4(1, 1, 1, 1), 0.25f);
    c[ImGuiCol_CheckMark] = a;
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = ImVec4(1, 1, 1, 0.12f);
    c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(1, 1, 1, 0.2f);
    c[ImGuiCol_ScrollbarGrabActive] = accent(0.8f);
    c[ImGuiCol_Separator] = inkLine();
    c[ImGuiCol_Text] = ImVec4(0.953f, 0.929f, 0.906f, 1.f);           // #F3EDE7
    c[ImGuiCol_TextDisabled] = ImVec4(0.604f, 0.561f, 0.537f, 1.f);   // #9A8F89
    c[ImGuiCol_TextSelectedBg] = accent(0.35f);
    c[ImGuiCol_NavCursor] = accent(0.8f);
}

bool toggleSwitch(const char* id, bool* v, bool enabled) {
    const float h = ImGui::GetFrameHeight() * 0.82f;
    const float w = h * 1.85f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::BeginDisabled(!enabled);
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(w, h));
    ImGui::EndDisabled();
    if (pressed && enabled) *v = !*v;
    ImGuiStorage* store = ImGui::GetStateStorage();
    const ImGuiID sid = ImGui::GetID(id);
    float t = store->GetFloat(sid, *v ? 1.f : 0.f);
    const float target = *v ? 1.f : 0.f;
    t += (target - t) * std::min(1.f, ImGui::GetIO().DeltaTime * 14.f);
    store->SetFloat(sid, t);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec4 off(0.271f, 0.220f, 0.227f, 1.f);   // #45383A
    const ImVec4 on = accent();
    ImVec4 col(off.x + (on.x - off.x) * t, off.y + (on.y - off.y) * t, off.z + (on.z - off.z) * t, 1.f);
    if (!enabled) col.w = 0.35f;
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ImGui::GetColorU32(col), h * 0.5f);
    const float r = h * 0.5f - 2.5f;
    dl->AddCircleFilled(ImVec2(p.x + h * 0.5f + t * (w - h), p.y + h * 0.5f), r, IM_COL32(255, 255, 255, enabled ? 245 : 120));
    return pressed && enabled;
}

void textShadow(ImDrawList* dl, ImVec2 pos, ImU32 col, const char* text, float size, ImFont* font) {
    if (!font) font = ImGui::GetFont();
    if (size <= 0) size = ImGui::GetFontSize();
    dl->AddText(font, size, ImVec2(pos.x + 1, pos.y + 1), IM_COL32(0, 0, 0, 160), text);
    dl->AddText(font, size, pos, col, text);
}

void pill(const char* text, ImVec4 color, float size) {
    ImFont* f = fontBold();
    if (size <= 0) size = ImGui::GetFontSize() * 0.82f;
    const ImVec2 ts = f->CalcTextSizeA(size, FLT_MAX, 0.f, text);
    const ImVec2 pad(9, 3);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 sz(ts.x + pad.x * 2 + 12, ts.y + pad.y * 2);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec4 bgc = color; bgc.w = 0.18f;
    ImVec4 bdc = color; bdc.w = 0.65f;
    dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), ImGui::GetColorU32(bgc), sz.y * 0.5f);
    dl->AddRect(p, ImVec2(p.x + sz.x, p.y + sz.y), ImGui::GetColorU32(bdc), sz.y * 0.5f);
    dl->AddCircleFilled(ImVec2(p.x + pad.x + 3, p.y + sz.y * 0.5f), 3.5f, ImGui::GetColorU32(color));
    dl->AddText(f, size, ImVec2(p.x + pad.x + 12, p.y + pad.y), ImGui::GetColorU32(color), text);
    ImGui::Dummy(sz);
}

} // namespace pc::ui
