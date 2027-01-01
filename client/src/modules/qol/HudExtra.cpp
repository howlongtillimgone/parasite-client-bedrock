// HUD extras in the ParasiteGames look: Active Features (what's switched on, animated), Key Binds, and the Quick Wheel
// feature (the wheel itself is ui/QuickWheel).
#include "pch.hpp"
#include "modules/Registry.hpp"
#include "modules/ModuleManager.hpp"
#include "modules/HudText.hpp"
#include "input/Input.hpp"
#include "ui/HudKit.hpp"
#include "ui/QuickWheel.hpp"
#include "ui/Theme.hpp"

namespace pc::features {
namespace {

// ------------------------------------------------------------------ Active Features
class ActiveFeatures final : public Module {
public:
    ActiveFeatures() : Module("hud.arraylist", "Active Features", "A list of the features you have switched on, sliding in and out as they change.",
                              Category::Hud, gate::Scope::QoL) {
        addHudStyle();
        m_hud = &addBool("hud", "Include HUD items", false, "Also list HUD items like FPS and Keystrokes.");
        m_keys = &addBool("keys", "Show keys", false);
        m_sort = &addChoice("sort", "Order", { "Longest first", "A to Z" }, 0);
    }
    void onHud() override {
        const float dt = ImGui::GetIO().DeltaTime;
        const bool anim = ui::hudkit::animations();
        // Which features belong in the list now; rows of ones switched off fade out.
        for (Module* m : modules::all()) {
            const bool listed = m != this && m->enabled() && !m->alwaysOn() && !m->isAction() && (m->permitted() || m->paused()) &&
                                (*m_hud || m->category() != Category::Hud);
            auto it = m_rows.find(m);
            if (listed && it == m_rows.end()) it = m_rows.emplace(m, Row{ 0.f, -1.f }).first;
            if (it == m_rows.end()) continue;
            Row& r = it->second;
            const float target = listed ? 1.f : 0.f;
            r.vis = anim ? r.vis + (target - r.vis) * std::min(1.f, dt * 10.f) : target;
            if (!listed && r.vis < 0.01f) m_rows.erase(it);
        }
        if (!hudBegin(ImVec2(0.86f, 0.012f), false)) { hudEnd(); return; }
        ImFont* f = ui::fontSemibold();
        const float fs = ImGui::GetFontSize(), rowH = fs + 5.f;
        struct Line { Module* m; std::string text; float w; };
        std::vector<Line> lines;
        for (auto& [m, r] : m_rows) {
            std::string t = m->name();
            if (*m_keys && m->key() > 0) t += "  [" + input::keyName(m->key()) + "]";
            if (m->paused()) t += "  PAUSED";
            lines.push_back({ m, t, f->CalcTextSizeA(fs, FLT_MAX, 0.f, t.c_str()).x });
        }
        if (*m_sort == 0) std::sort(lines.begin(), lines.end(), [](const Line& a, const Line& b) { return a.w > b.w || (a.w == b.w && a.text < b.text); });
        else std::sort(lines.begin(), lines.end(), [](const Line& a, const Line& b) { return a.text < b.text; });
        float maxW = 60.f;
        for (const auto& l : lines) maxW = std::max(maxW, l.w + 18.f);
        const ImVec2 o = ImGui::GetCursorScreenPos();
        const bool right = hudPosition(ImVec2(0.86f, 0.012f)).x > 0.5f;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float alpha = ImGui::GetStyle().Alpha;
        float y = 0.f;
        for (const auto& l : lines) {
            Row& r = m_rows[l.m];
            const float target = y;
            r.y = (r.y < 0.f || !anim) ? target : r.y + (target - r.y) * std::min(1.f, dt * 12.f);
            const float v = ui::hudkit::ease(r.vis);
            const float w = l.w + 18.f;
            const float slide = (1.f - v) * (w + 10.f) * (right ? 1.f : -1.f);
            const float x = (right ? o.x + maxW - w : o.x) + slide;
            const ImVec2 a(x, o.y + r.y), b(x + w, o.y + r.y + rowH);
            dl->AddRectFilled(a, b, ImGui::GetColorU32(ImVec4(0.071f, 0.047f, 0.047f, std::max(ui::theme().hudBgAlpha, 0.35f) * v * alpha)));
            // Accent bar on the screen-edge side, red -> gold down the list.
            const float k = lines.size() > 1 ? r.y / std::max(1.f, rowH * (lines.size() - 1)) : 0.f;
            const ImVec4 ac = ui::accent(), g = ui::gold();
            const ImVec4 bar(ac.x + (g.x - ac.x) * k, ac.y + (g.y - ac.y) * k, ac.z + (g.z - ac.z) * k, v * alpha);
            if (right) dl->AddRectFilled(ImVec2(b.x - 2.5f, a.y), b, ImGui::GetColorU32(bar));
            else dl->AddRectFilled(a, ImVec2(a.x + 2.5f, b.y), ImGui::GetColorU32(bar));
            const ImVec4 tc = l.m->paused() ? ImVec4(0.98f, 0.70f, 0.16f, v * alpha) : ImVec4(0.953f, 0.929f, 0.906f, v * alpha);
            if (ui::theme().hudShadow) dl->AddText(f, fs, ImVec2(a.x + 8.f + 1.f, a.y + 2.5f + 1.f), IM_COL32(0, 0, 0, (int)(140 * v * alpha)), l.text.c_str());
            dl->AddText(f, fs, ImVec2(a.x + 8.f, a.y + 2.5f), ImGui::GetColorU32(tc), l.text.c_str());
            y += rowH * v;
        }
        ImGui::Dummy(ImVec2(maxW, std::max(rowH, y)));
        hudEnd();
    }
private:
    struct Row { float vis, y; };
    std::map<Module*, Row> m_rows;
    bool *m_hud, *m_keys;
    int* m_sort;
};

// ------------------------------------------------------------------ Key Binds
class KeyBinds final : public Module {
public:
    KeyBinds() : Module("hud.keybinds", "Key Binds", "Your feature keys at a glance; a row lights up while its feature is on.", Category::Hud, gate::Scope::QoL) {
        addHudStyle();
        m_offHidden = &addBool("hideoff", "Only features that are on", false);
    }
    void onHud() override {
        if (!hudBegin(ImVec2(0.86f, 0.30f))) { hudEnd(); return; }
        ImGui::PushFont(ui::hudkit::preset() == ui::hudkit::Parasite ? ui::fontDisplay() : ui::fontSemibold(), 0.f);
        hud::text("KEY BINDS", ui::accent());
        ImGui::PopFont();
        ImFont* f = ui::fontSemibold();
        const float fs = ImGui::GetFontSize();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float alpha = ImGui::GetStyle().Alpha;
        int shown = 0;
        for (Module* m : modules::all()) {
            if (m->key() <= 0 || m->alwaysOn() || (!m->permitted() && m->scope() != gate::Scope::Restricted)) continue;
            const bool on = m->enabled() && !m->paused();
            if (*m_offHidden && !on) continue;
            const std::string k = input::keyName(m->key());
            const ImVec2 ks = f->CalcTextSizeA(fs * 0.85f, FLT_MAX, 0.f, k.c_str());
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float cw = std::max(ks.x + 10.f, fs + 4.f), ch = fs + 2.f;
            ui::hudkit::key(dl, p, ImVec2(p.x + cw, p.y + ch), on ? 1.f : 0.f, 4.f, ImVec4(0.05f, 0.04f, 0.04f, 0.6f), ui::accent(0.85f), alpha);
            dl->AddText(f, fs * 0.85f, ImVec2(p.x + (cw - ks.x) * 0.5f, p.y + (ch - ks.y) * 0.5f), IM_COL32(243, 237, 231, (int)(255 * alpha)), k.c_str());
            ImGui::Dummy(ImVec2(cw, ch));
            ImGui::SameLine(0, 8);
            hud::text(m->paused() ? (m->name() + "  PAUSED").c_str() : m->name().c_str(),
                      m->paused() ? ImVec4(0.98f, 0.70f, 0.16f, 1.f) : on ? ui::gold() : ImVec4(0.604f, 0.561f, 0.537f, 1.f));
            ++shown;
        }
        if (!shown) hud::text(*m_offHidden ? "nothing on" : "no keys bound yet", ImVec4(0.604f, 0.561f, 0.537f, 1.f));
        hudEnd();
    }
private:
    bool* m_offHidden;
};

// ------------------------------------------------------------------ Quick Wheel
class QuickWheel final : public Module {
public:
    QuickWheel() : Module("input.quickwheel", "Quick Wheel", "Hold its key for a wheel of your favourite features (star them in the launcher): flick the mouse towards one "
                          "and release to switch it. Type to search every feature, right-click a slot to bind a key, the outer ring applies a profile, "
                          "click the middle to edit your HUD.", Category::Input, gate::Scope::QoL) {
        setDefaultKey(VK_LMENU);
        setDefaultEnabled(true);
        m_profiles = &addBool("profiles", "Profiles on the outer ring", true);
        m_sens = &addFloat("sens", "Mouse sensitivity", 1.f, 0.3f, 3.f, "%.1fx");
    }
    bool holdKey() const override { return true; }
    void onFrame() override { ui::wheel::frame(key(), { *m_profiles, *m_sens }); }
    void onHud() override { ui::wheel::draw(); }
    void onDisable() override { ui::wheel::close("Quick Wheel switched off"); }
private:
    bool* m_profiles;
    float* m_sens;
};

} // namespace

void addHudExtra(std::vector<std::unique_ptr<Module>>& v) {
    v.push_back(std::make_unique<ActiveFeatures>());
    v.push_back(std::make_unique<KeyBinds>());
}
std::unique_ptr<Module> makeQuickWheel() { return std::make_unique<QuickWheel>(); }

} // namespace pc::features
