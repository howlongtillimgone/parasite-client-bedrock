// Server-safe view features that need no game data: custom crosshair, screenshot, screenshot mode.
#include "pch.hpp"
#include "modules/Registry.hpp"
#include "modules/ModuleManager.hpp"
#include "render/Overlay.hpp"
#include "render/Screenshot.hpp"
#include "ui/Theme.hpp"
#include "sdk/Camera.hpp"
#include "sdk/Stats.hpp"

namespace pc::features {
namespace {

class Crosshair final : public Module {
public:
    Crosshair() : Module("view.crosshair", "Custom Crosshair", "Draws your own crosshair in the middle of the screen (on top of the game's).",
                         Category::View, gate::Scope::QoL) {
        m_style = &addChoice("style", "Style", { "Plus", "Plus + dot", "Dot", "Circle", "T-shape", "X", "Arrow", "Square" }, 0);
        m_size = &addFloat("size", "Size", 9.f, 2.f, 30.f, "%.0f px");
        m_thick = &addFloat("thickness", "Thickness", 2.f, 1.f, 6.f, "%.0f px");
        m_gap = &addFloat("gap", "Gap", 3.f, 0.f, 15.f, "%.0f px");
        m_color = &addColor("color", "Colour", ImVec4(1, 1, 1, 0.95f));
        m_outline = &addBool("outline", "Dark outline", true);
        m_dot = &addBool("dot", "Centre dot", false);
        m_aim = &addBool("aim", "Change colour when aiming at a mob or player", false);
        m_aimColor = &addColor("aimcolor", "Aiming colour", ImVec4(0.863f, 0.165f, 0.133f, 1.f));
        m_third = &addBool("third", "Hide in third person", true);
    }
    void onHud() override {
        ImDrawList* dl = ImGui::GetForegroundDrawList();
        const ImVec2 ds = ImGui::GetIO().DisplaySize;
        const ImVec2 c(std::floor(ds.x * 0.5f), std::floor(ds.y * 0.5f));
        if (*m_third && sdk::camera::perspectiveReady() && sdk::camera::counters().perspLast > 0) return;
        const bool aiming = *m_aim && sdk::stats::get().lookType == 1;
        const ImU32 col = ImGui::GetColorU32(aiming ? *m_aimColor : *m_color);
        const ImU32 out = IM_COL32(0, 0, 0, (int)(m_color->w * 200));
        const float s = *m_size, t = *m_thick, g = *m_gap;
        auto bar = [&](float x0, float y0, float x1, float y1) {
            if (*m_outline) dl->AddRectFilled(ImVec2(x0 - 1, y0 - 1), ImVec2(x1 + 1, y1 + 1), out);
            dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), col);
        };
        const float h = t * 0.5f;
        auto plus = [&](bool top) {
            bar(c.x - g - s, c.y - h, c.x - g, c.y + h);
            bar(c.x + g, c.y - h, c.x + g + s, c.y + h);
            if (top) bar(c.x - h, c.y - g - s, c.x + h, c.y - g);
            bar(c.x - h, c.y + g, c.x + h, c.y + g + s);
        };
        switch (*m_style) {
        case 0: plus(true); break;
        case 1: plus(true); bar(c.x - h, c.y - h, c.x + h, c.y + h); break;
        case 2:
            if (*m_outline) dl->AddCircleFilled(c, t + 1.5f, out);
            dl->AddCircleFilled(c, t, col);
            break;
        case 3:
            if (*m_outline) dl->AddCircle(c, s, out, 0, t + 2.f);
            dl->AddCircle(c, s, col, 0, t);
            break;
        case 4: plus(false); break;
        case 5: case 6: {
            const float d = (g + s) * 0.7071f, e = g * 0.7071f;
            auto line = [&](float sx, float sy) {
                const ImVec2 p0(c.x + sx * e, c.y + sy * e), p1(c.x + sx * d, c.y + sy * d);
                if (*m_outline) dl->AddLine(p0, p1, out, t + 2.f);
                dl->AddLine(p0, p1, col, t);
            };
            line(1, 1); line(-1, 1);
            if (*m_style == 5) { line(1, -1); line(-1, -1); }
            break;
        }
        case 7:
            if (*m_outline) dl->AddRect(ImVec2(c.x - s, c.y - s), ImVec2(c.x + s, c.y + s), out, 0.f, 0, t + 2.f);
            dl->AddRect(ImVec2(c.x - s, c.y - s), ImVec2(c.x + s, c.y + s), col, 0.f, 0, t);
            break;
        }
        if (*m_dot && *m_style != 1 && *m_style != 2) {
            if (*m_outline) dl->AddCircleFilled(c, h + 1.5f, out);
            dl->AddCircleFilled(c, std::max(1.f, h), col);
        }
    }
private:
    int* m_style; float* m_size; float* m_thick; float* m_gap; ImVec4* m_color; bool* m_outline;
    bool *m_dot, *m_aim, *m_third; ImVec4* m_aimColor;
};

class Screenshot final : public Module {
public:
    Screenshot() : Module("view.screenshot", "Screenshot", "Press the key to save a PNG of the game without the client's overlay (saved in BedrockClient\\data\\screenshots).",
                          Category::View, gate::Scope::QoL) {
        setDefaultKey(VK_F2);
        setDefaultEnabled(true);
    }
    bool isAction() const override { return true; }
    bool alwaysOn() const override { return true; }
    void onAction() override { overlay::requestScreenshot(); }
    void onFrame() override {
        const std::string last = screenshot::lastSaved();
        if (!last.empty() && last != m_announced) {
            m_announced = last;
            modules::notify("Screenshot saved", ui::accent());
        }
    }
private:
    std::string m_announced;
};

class ScreenshotMode final : public Module {
public:
    ScreenshotMode() : Module("view.cleanmode", "Screenshot Mode", "Hides everything the client draws. Bound to F1 by default so it hides together with the game's own HUD (F1).",
                              Category::View, gate::Scope::QoL) {
        setDefaultKey(VK_F1);
    }
    bool rememberEnabled() const override { return false; }
    void onEnable() override { overlay::setHidden(true); }
    void onDisable() override { overlay::setHidden(false); }
};

} // namespace

std::unique_ptr<Module> makeCrosshair() { return std::make_unique<Crosshair>(); }
std::unique_ptr<Module> makeScreenshot() { return std::make_unique<Screenshot>(); }
std::unique_ptr<Module> makeScreenshotMode() { return std::make_unique<ScreenshotMode>(); }

} // namespace pc::features
