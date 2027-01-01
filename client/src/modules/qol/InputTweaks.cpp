// Input features (QoL): toggle sprint, toggle sneak, sensitivity, no mouse wheel, click limiter, centre cursor.
// They change what the game is told about your mouse and keys (input/GameInputBlock.cpp, input/Input.cpp), the same as
// holding a key or moving the mouse less; nothing else in the game is touched.
#include "pch.hpp"
#include "modules/Registry.hpp"
#include "modules/HudText.hpp"
#include "core/GameOptions.hpp"
#include "input/GameInputBlock.hpp"
#include "input/Input.hpp"
#include "sdk/Stats.hpp"

namespace pc::features {
namespace {
namespace gi = input::gameinput;

int boundKey(const char* action, int def) {
    const int k = gameoptions::key(action, def);
    return k > 0 && k < 256 ? k : def;
}

class ToggleSprint final : public Module {
public:
    ToggleSprint() : Module("input.togglesprint", "Toggle Sprint", "You always sprint when walking forward, as if holding your sprint key.", Category::Input, gate::Scope::QoL) {
        addHudStyle();
        m_hud = &addBool("hud", "Show [Sprinting]", true);
    }
    void onFrame() override {
        m_active = input::gameplayFocus() && (input::moveKeys() & input::keys::W);
        if (m_active) gi::frameTweaks().hold(boundKey("sprint", VK_CONTROL));
    }
    void onHud() override {
        if (!*m_hud) return;
        if (hud::hideIdle() && !m_active) return;
        if (hudBegin(ImVec2(0.006f, 0.86f))) ImGui::TextColored(m_active ? ui::accent() : ImVec4(0.604f, 0.561f, 0.537f, 1), m_active ? "[Sprinting]" : "[Sprint ready]");
        hudEnd();
    }
private:
    bool* m_hud; bool m_active = false;
};

class ToggleSneak final : public Module {
public:
    ToggleSneak() : Module("input.togglesneak", "Toggle Sneak", "Tap your sneak key to start sneaking, tap it again to stop.", Category::Input, gate::Scope::QoL) {
        addHudStyle();
        m_hud = &addBool("hud", "Show [Sneaking]", true);
    }
    void onDisable() override { m_latched = false; }
    void onFrame() override {
        const int vk = boundKey("sneak", VK_SHIFT);
        const bool down = input::gameplayFocus() && input::keyDown(vk);
        if (down && !m_down) m_latched = !m_latched;
        m_down = down;
        if (m_latched && input::gameplayFocus()) gi::frameTweaks().hold(vk);
    }
    void onHud() override {
        if (!*m_hud || !m_latched) return;
        if (hudBegin(ImVec2(0.006f, 0.83f))) ImGui::TextColored(ui::gold(), "[Sneaking]");
        hudEnd();
    }
private:
    bool* m_hud; bool m_down = false, m_latched = false;
};

class Sensitivity final : public Module {
public:
    Sensitivity() : Module("input.sensitivity", "Sensitivity", "Multiplies your mouse sensitivity beyond the game's own slider.", Category::Input, gate::Scope::QoL) {
        m_mult = &addFloat("mult", "Multiplier", 0.5f, 0.1f, 4.f, "%.2fx");
        m_bow = &addFloat("bow", "Extra while drawing a bow", 1.f, 0.1f, 2.f, "%.2fx", "Applied on top while you hold right-click with a bow or crossbow.");
    }
    void onFrame() override {
        float m = *m_mult;
        if (*m_bow != 1.f && input::gameplayFocus() && input::keyDown(VK_RBUTTON)) {
            const auto s = sdk::stats::get();
            if (s.items && (s.mainHand.name == "minecraft:bow" || s.mainHand.name == "minecraft:crossbow")) m *= *m_bow;
        }
        gi::frameTweaks().mouseScale *= m;
    }
private:
    float *m_mult, *m_bow;
};

class NoMouseWheel final : public Module {
public:
    NoMouseWheel() : Module("input.nowheel", "Disable Mouse Wheel", "Stops the scroll wheel changing your hotbar slot while playing. Menus still scroll.", Category::Input, gate::Scope::QoL) {}
    void onFrame() override { if (input::gameplayFocus()) gi::frameTweaks().wheel = false; }
};

class CpsLimiter final : public Module {
public:
    CpsLimiter() : Module("input.cpslimit", "CPS Limiter", "Caps your clicks per second, for servers with a click limit. Extra clicks are dropped.", Category::Input, gate::Scope::QoL) {
        m_left = &addInt("left", "Left clicks per second", 15, 5, 30);
        m_right = &addInt("right", "Right clicks per second", 15, 5, 30);
    }
    void onFrame() override {
        auto& t = gi::frameTweaks();
        t.cpsLimit[0] = t.cpsLimit[0] ? std::min(t.cpsLimit[0], *m_left) : *m_left;
        t.cpsLimit[1] = t.cpsLimit[1] ? std::min(t.cpsLimit[1], *m_right) : *m_right;
    }
private:
    int *m_left, *m_right;
};

class CentreCursor final : public Module {
public:
    CentreCursor() : Module("input.centrecursor", "Centre Cursor", "Puts the mouse pointer in the middle of the screen whenever you open your inventory or a menu.", Category::Input, gate::Scope::QoL) {}
    void onFrame() override {
        const bool playing = input::gameplayFocus();
        if (m_playing && !playing && input::gameForeground() && !input::menuOpen()) m_pendingAt = GetTickCount64();
        m_playing = playing;
        // A moment later, once the game has shown the cursor.
        if (m_pendingAt && GetTickCount64() - m_pendingAt > 40) {
            m_pendingAt = 0;
            RECT r;
            HWND w = input::window();
            if (w && GetClientRect(w, &r)) {
                POINT c{ (r.right - r.left) / 2, (r.bottom - r.top) / 2 };
                ClientToScreen(w, &c);
                SetCursorPos(c.x, c.y);
            }
        }
    }
private:
    bool m_playing = false;
    ULONGLONG m_pendingAt = 0;
};

} // namespace

void addInputTweaks(std::vector<std::unique_ptr<Module>>& v) {
    v.push_back(std::make_unique<ToggleSprint>());
    v.push_back(std::make_unique<ToggleSneak>());
    v.push_back(std::make_unique<Sensitivity>());
    v.push_back(std::make_unique<NoMouseWheel>());
    v.push_back(std::make_unique<CpsLimiter>());
    v.push_back(std::make_unique<CentreCursor>());
}

} // namespace pc::features
