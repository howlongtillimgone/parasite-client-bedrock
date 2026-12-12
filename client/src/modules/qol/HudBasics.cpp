// Server-safe HUD features that need no game data: mode badge, FPS, CPS, clock, keystrokes.
#include "pch.hpp"
#include "modules/Registry.hpp"
#include "modules/ModuleManager.hpp"
#include "gate/ModeGate.hpp"
#include "input/Input.hpp"
#include "render/Overlay.hpp"
#include "ui/Theme.hpp"
#include "modules/HudText.hpp"
#include "ui/HudKit.hpp"
#include "ui/Art.hpp"
#include "core/GameOptions.hpp"

namespace pc::features {
namespace {

using hud::labelValue;

// ------------------------------------------------------------------ mode badge (always on)
class ModeBadge final : public Module {
public:
    ModeBadge() : Module("hud.badge", "Mode Badge", "Shows the client name and the current mode: SINGLE-PLAYER (green), HOSTED (amber) or SERVER (blue). Always on.",
                         Category::Hud, gate::Scope::QoL) {
        addHudStyle();
        m_showName = &addBool("name", "Show client name", true);
        m_showReason = &addBool("reason", "Show why (small text)", false);
        setDefaultEnabled(true);
    }
    bool alwaysOn() const override { return true; }
    void onHud() override {
        if (!hudBegin(ImVec2(0.006f, 0.010f), false)) { hudEnd(); return; }
        const gate::Mode m = gate::mode();
        if (*m_showName) {
            const bool parasite = ui::hudkit::preset() == ui::hudkit::Parasite;
            ImGui::PushFont(ui::fontDisplay(), ImGui::GetStyle().FontSizeBase * (parasite ? 1.45f : 1.25f));
            ImDrawList* dl = ImGui::GetWindowDrawList();
            ImVec2 p = ImGui::GetCursorScreenPos();
            const float fsz = ImGui::GetFontSize();
            // The emblem in front of the wordmark (ParasiteGames style), once its picture has loaded.
            float x = p.x;
            if (parasite && ui::art::ready(ui::art::Image::Emblem)) {
                const float e = fsz * 1.35f;
                if (ui::hudkit::glowOn()) ui::hudkit::glow(dl, ImVec2(x + 3, p.y + 3), ImVec2(x + e - 3, p.y + e - 3), e * 0.5f, ui::accent(), 0.6f * ImGui::GetStyle().Alpha, true);
                ui::art::emblem(dl, ImVec2(x, p.y - fsz * 0.12f), ImVec2(x + e, p.y - fsz * 0.12f + e), ImGui::GetStyle().Alpha);
                x += e + 6.f;
            }
            ui::textShadow(dl, ImVec2(x, p.y), ImGui::GetColorU32(ui::accent()), "PARASITE");
            const float w = ImGui::CalcTextSize("PARASITE ").x;
            ui::textShadow(dl, ImVec2(x + w, p.y), ImGui::GetColorU32(ImVec4(0.953f, 0.929f, 0.906f, 1.f)), "CLIENT");
            ImGui::Dummy(ImVec2(x - p.x + w + ImGui::CalcTextSize("CLIENT").x, fsz * (parasite ? 1.15f : 1.f)));
            ImGui::PopFont();
        }
        const char* label = m == gate::Mode::SinglePlayer ? "SINGLE-PLAYER" : m == gate::Mode::Hosted ? "HOSTED - self-only" : "SERVER - safe features only";
        if (ui::hudkit::glowOn()) {   // the mode pill breathes in its colour
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float h = ImGui::GetFontSize() * 0.82f + 6.f, w = ImGui::GetFont()->CalcTextSizeA(ImGui::GetFontSize() * 0.82f, FLT_MAX, 0.f, label).x + 30.f;
            ui::hudkit::glow(ImGui::GetWindowDrawList(), p, ImVec2(p.x + w, p.y + h), h * 0.5f, ui::modeColor(m), 0.7f * ImGui::GetStyle().Alpha, true);
        }
        ui::pill(label, ui::modeColor(m));
        if (*m_showReason) {
            const auto snap = gate::snapshot();
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.85f, 0.86f, 0.9f, 0.75f));
            ImGui::TextUnformatted(snap.reason.c_str());
            ImGui::PopStyleColor();
        }
        hudEnd();
    }
private:
    bool* m_showName;
    bool* m_showReason;
};

// ------------------------------------------------------------------ FPS
class Fps final : public Module {
public:
    Fps() : Module("hud.fps", "FPS", "Frames per second the game is drawing.", Category::Hud, gate::Scope::QoL) {
        addHudStyle();
        setDefaultEnabled(true);
    }
    void onHud() override {
        if (hudBegin(ImVec2(0.006f, 0.085f))) labelValue("FPS", std::format("{:.0f}", hud::glide("fps", overlay::status().fps)), ui::accent());
        hudEnd();
    }
};

// ------------------------------------------------------------------ CPS
class Cps final : public Module {
public:
    Cps() : Module("hud.cps", "CPS", "Clicks per second (left | right).", Category::Hud, gate::Scope::QoL) {
        addHudStyle();
        m_right = &addBool("right", "Show right clicks", true);
    }
    void onHud() override {
        if (hudBegin(ImVec2(0.006f, 0.120f))) {
            const std::string v = *m_right ? std::format("{:.0f} | {:.0f}", input::cps(0), input::cps(1)) : std::format("{:.0f}", input::cps(0));
            labelValue("CPS", v, ui::accent());
        }
        hudEnd();
    }
private:
    bool* m_right;
};

// ------------------------------------------------------------------ clock
class Clock final : public Module {
public:
    Clock() : Module("hud.clock", "Clock", "Your computer's local time.", Category::Hud, gate::Scope::QoL) {
        addHudStyle();
        m_24h = &addBool("24h", "24-hour time", true);
        m_seconds = &addBool("seconds", "Show seconds", false);
    }
    void onHud() override {
        if (hudBegin(ImVec2(0.006f, 0.155f))) {
            SYSTEMTIME t; GetLocalTime(&t);
            std::string s;
            if (*m_24h) s = *m_seconds ? std::format("{:02}:{:02}:{:02}", t.wHour, t.wMinute, t.wSecond) : std::format("{:02}:{:02}", t.wHour, t.wMinute);
            else {
                const int h = t.wHour % 12 == 0 ? 12 : t.wHour % 12;
                s = *m_seconds ? std::format("{}:{:02}:{:02} {}", h, t.wMinute, t.wSecond, t.wHour < 12 ? "AM" : "PM")
                               : std::format("{}:{:02} {}", h, t.wMinute, t.wHour < 12 ? "AM" : "PM");
            }
            labelValue("TIME", s, ui::accent());
        }
        hudEnd();
    }
private:
    bool* m_24h;
    bool* m_seconds;
};

// ------------------------------------------------------------------ keystrokes
class Keystrokes final : public Module {
public:
    Keystrokes() : Module("hud.keystrokes", "Keystrokes", "Shows W A S D, Space and mouse buttons as you press them, with clicks per second.",
                          Category::Hud, gate::Scope::QoL) {
        addHudStyle();
        m_size = &addFloat("size", "Key size", 38.f, 24.f, 64.f, "%.0f px");
        m_mouse = &addBool("mouse", "Show mouse buttons", true);
        m_space = &addBool("space", "Show space bar", true);
        m_cps = &addBool("cps", "Clicks per second under the mouse buttons", true);
        m_gameKeys = &addBool("gamekeys", "Use your game's movement keys", true, "Shows the keys you've bound in Minecraft instead of W A S D.");
        m_idle = &addColor("idle", "Key colour", ImVec4(0.05f, 0.04f, 0.04f, 0.5f));
        m_pressed = &addColor("pressed", "Pressed colour", ImVec4(0.863f, 0.165f, 0.133f, 0.85f));
        m_textCol = &addColor("text", "Text colour", ImVec4(0.96f, 0.96f, 0.98f, 1.f));
        m_round = &addFloat("round", "Corner rounding", 6.f, 0.f, 16.f, "%.0f px");
        m_fade = &addFloat("fade", "Release fade", 0.12f, 0.f, 0.6f, "%.2f s");
    }
    void onHud() override {
        if (!hudBegin(ImVec2(0.006f, 0.80f), false)) { hudEnd(); return; }
        const float s = *m_size, g = 4.f;
        const ImVec2 o = ImGui::GetCursorScreenPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const bool fg = input::gameForeground();
        const float dt = ImGui::GetIO().DeltaTime;
        int slot = 0;
        auto key = [&](float x, float y, float w, float h, const char* text, bool down, const char* sub = nullptr) {
            float& v = m_glow[slot++ % m_glow.size()];
            v = down ? 1.f : (*m_fade > 0.f ? std::max(0.f, v - dt / *m_fade) : 0.f);
            const ImVec2 a(o.x + x, o.y + y), b(a.x + w, a.y + h);
            ui::hudkit::key(dl, a, b, v, *m_round, *m_idle, *m_pressed, ImGui::GetStyle().Alpha);
            const ImVec2 ts = ImGui::CalcTextSize(text);
            const float ty = sub ? a.y + h * 0.5f - ts.y * 0.9f : a.y + (h - ts.y) * 0.5f;
            dl->AddText(ImVec2(a.x + (w - ts.x) * 0.5f, ty), ImGui::GetColorU32(*m_textCol), text);
            if (sub) {
                const float fs = ImGui::GetFontSize() * 0.72f;
                const ImVec2 ss = ImGui::GetFont()->CalcTextSizeA(fs, FLT_MAX, 0, sub);
                ImVec4 sc = *m_textCol; sc.w *= 0.8f;
                dl->AddText(ImGui::GetFont(), fs, ImVec2(a.x + (w - ss.x) * 0.5f, ty + ts.y), ImGui::GetColorU32(sc), sub);
            }
        };
        auto down = [&](int vk) { return fg && vk > 0 && vk < 256 && input::keyDown(vk); };
        const int kf = *m_gameKeys ? gameoptions::key("forward", 'W') : 'W', kl = *m_gameKeys ? gameoptions::key("left", 'A') : 'A';
        const int kb = *m_gameKeys ? gameoptions::key("back", 'S') : 'S', kr = *m_gameKeys ? gameoptions::key("right", 'D') : 'D';
        const int kj = *m_gameKeys ? gameoptions::key("jump", VK_SPACE) : VK_SPACE;
        key(s + g, 0, s, s, input::keyName(kf).c_str(), down(kf));
        key(0, s + g, s, s, input::keyName(kl).c_str(), down(kl));
        key(s + g, s + g, s, s, input::keyName(kb).c_str(), down(kb));
        key(2 * (s + g), s + g, s, s, input::keyName(kr).c_str(), down(kr));
        float y = 2 * (s + g);
        const float full = 3 * s + 2 * g;
        if (*m_mouse) {
            const float half = (full - g) * 0.5f;
            const std::string l = std::format("{:.0f} CPS", input::cps(0)), r = std::format("{:.0f} CPS", input::cps(1));
            key(0, y, half, s, "LMB", down(VK_LBUTTON), *m_cps ? l.c_str() : nullptr);
            key(half + g, y, half, s, "RMB", down(VK_RBUTTON), *m_cps ? r.c_str() : nullptr);
            y += s + g;
        }
        if (*m_space) { key(0, y, full, s * 0.6f, "_____", down(kj)); y += s * 0.6f; }
        ImGui::Dummy(ImVec2(full, y));
        hudEnd();
    }
private:
    float* m_size;
    bool* m_mouse;
    bool* m_space;
    bool *m_cps, *m_gameKeys;
    ImVec4 *m_idle, *m_pressed, *m_textCol;
    float *m_round, *m_fade;
    std::array<float, 8> m_glow{};
};

} // namespace

std::unique_ptr<Module> makeModeBadge() { return std::make_unique<ModeBadge>(); }
std::unique_ptr<Module> makeFps() { return std::make_unique<Fps>(); }
std::unique_ptr<Module> makeCps() { return std::make_unique<Cps>(); }
std::unique_ptr<Module> makeClock() { return std::make_unique<Clock>(); }
std::unique_ptr<Module> makeKeystrokes() { return std::make_unique<Keystrokes>(); }

} // namespace pc::features
