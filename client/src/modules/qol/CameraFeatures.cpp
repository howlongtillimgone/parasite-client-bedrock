// Camera and world-look features, all client-side and visual only (sdk/Camera): zoom, FOV changer, no hurt cam,
// no view bobbing, time / weather / fog changers, and the server-rules features freelook and snap look.
#include "pch.hpp"
#include "modules/Registry.hpp"
#include "modules/HudText.hpp"
#include "core/GameOptions.hpp"
#include "input/GameInputBlock.hpp"
#include "input/Input.hpp"
#include "sdk/Camera.hpp"

namespace pc::features {
namespace cam = sdk::camera;
namespace {

bool held(int vk) { return vk > 0 && input::gameplayFocus() && !input::menuOpen() && input::keyDown(vk); }

// ------------------------------------------------------------------ zoom
class Zoom final : public Module {
public:
    Zoom() : Module("view.zoom", "Zoom", "Hold the key to zoom in, like a spyglass. Only your view changes.", Category::View, gate::Scope::QoL) {
        m_factor = &addFloat("factor", "Zoom", 4.f, 1.5f, 15.f, "%.1fx");
        m_smooth = &addBool("smooth", "Smooth", true);
        m_mouse = &addBool("mouse", "Slower mouse while zoomed", true);
        setDefaultKey('C');
        setDefaultEnabled(true);
    }
    bool holdKey() const override { return true; }
    bool available() const override { return cam::fovReady(); }
    std::string unavailableReason() const override { return "the field-of-view hook isn't available on this game version"; }
    void onFrame() override {
        const float target = held(key()) ? 1.f / *m_factor : 1.f;
        const float k = *m_smooth ? std::min(1.f, ImGui::GetIO().DeltaTime * 14.f) : 1.f;
        m_cur += (target - m_cur) * k;
        if (std::fabs(m_cur - 1.f) < 0.002f) m_cur = 1.f;
        if (m_cur >= 1.f) return;
        cam::frameRequests().fovMultiplier *= m_cur;
        if (*m_mouse) input::gameinput::frameTweaks().mouseScale *= std::pow(m_cur, 0.8f);
    }
private:
    float* m_factor; bool *m_smooth, *m_mouse;
    float m_cur = 1.f;
};

// ------------------------------------------------------------------ FOV changer
class FovChanger final : public Module {
public:
    FovChanger() : Module("view.fov", "FOV Changer", "Sets your field of view beyond the game's 30-110 slider. The hand stays as it is.", Category::View, gate::Scope::QoL) {
        m_fov = &addFloat("fov", "Field of view", 110, 20, 150, "%.0f°");
        m_keep = &addBool("keep", "Keep sprint and speed FOV changes", true);
    }
    bool available() const override { return cam::fovReady(); }
    std::string unavailableReason() const override { return "the field-of-view hook isn't available on this game version"; }
    void onFrame() override {
        auto& r = cam::frameRequests();
        r.fovDegrees = *m_fov;
        r.fovKeepEffects = *m_keep;
        r.gameFov = gameoptions::number("gfx_field_of_view", 70.f);
    }
private:
    float* m_fov; bool* m_keep;
};

// ------------------------------------------------------------------ hurt cam / view bob
class NoHurtCam final : public Module {
public:
    NoHurtCam() : Module("view.nohurtcam", "No Hurt Cam", "Your view no longer tilts when you take damage.", Category::View, gate::Scope::QoL) {}
    bool available() const override { return cam::bobReady(); }
    std::string unavailableReason() const override { return "the camera bob hook isn't available on this game version"; }
    void onFrame() override { cam::frameRequests().noHurtCam = true; }
};

class NoViewBob final : public Module {
public:
    NoViewBob() : Module("view.noviewbob", "Minimal View Bobbing", "Your view stops bobbing as you walk; your hand still moves, unlike the game's own setting.", Category::View, gate::Scope::QoL) {}
    bool available() const override { return cam::bobReady(); }
    std::string unavailableReason() const override { return "the camera bob hook isn't available on this game version"; }
    void onFrame() override { cam::frameRequests().noViewBob = true; }
};

// ------------------------------------------------------------------ time / weather / fog (what you see only)
class TimeChanger final : public Module {
public:
    TimeChanger() : Module("view.time", "Time Changer", "Shows the sky at the time of day you pick. Only your view changes: the world's real time doesn't.", Category::View, gate::Scope::QoL) {
        m_preset = &addChoice("preset", "Time", { "Sunrise", "Noon", "Sunset", "Night", "Midnight", "Custom" }, 1);
        m_custom = &addFloat("custom", "Custom time", 6000, 0, 23999, "%.0f ticks", "0 = sunrise, 6000 = noon, 12000 = sunset, 18000 = midnight.");
        m_cycle = &addBool("cycle", "Run a fast day cycle", false);
    }
    bool available() const override { return cam::timeReady(); }
    std::string unavailableReason() const override { return "the time-of-day hook isn't available (or you're not in a world yet)"; }
    void onFrame() override {
        static constexpr float kPresets[] = { 0, 6000, 12000, 14000, 18000 };
        float t = *m_preset < 5 ? kPresets[*m_preset] : *m_custom;
        if (*m_cycle) t = std::fmod((float)(GetTickCount64() % 1200000) / 1000.f * 240.f, 24000.f);
        cam::frameRequests().timeOfDay = t;
    }
private:
    int* m_preset; float* m_custom; bool* m_cycle;
};

class WeatherChanger final : public Module {
public:
    WeatherChanger() : Module("view.weather", "Weather Changer", "Shows clear skies, rain or a storm, whatever the weather really is. Only your view changes.", Category::View, gate::Scope::QoL) {
        m_weather = &addChoice("weather", "Weather", { "Clear", "Rain", "Thunderstorm" }, 0);
    }
    bool available() const override { return cam::weatherReady(); }
    std::string unavailableReason() const override { return "the weather hook isn't available (or you're not in a world yet)"; }
    void onFrame() override { cam::frameRequests().weather = *m_weather; }
private:
    int* m_weather;
};

class FogColour final : public Module {
public:
    FogColour() : Module("view.fogcolour", "Fog Colour", "Tints the distance fog the colour you pick.", Category::View, gate::Scope::QoL) {
        m_colour = &addColor("colour", "Colour", ImVec4(0.55f, 0.08f, 0.07f, 1.f));
    }
    bool available() const override { return cam::fogReady(); }
    std::string unavailableReason() const override { return "the fog-colour hook isn't available (or you're not in a world yet)"; }
    void onFrame() override {
        auto& r = cam::frameRequests();
        r.fog = true;
        r.fogColour[0] = m_colour->x; r.fogColour[1] = m_colour->y; r.fogColour[2] = m_colour->z; r.fogColour[3] = m_colour->w;
    }
private:
    ImVec4* m_colour;
};

// ------------------------------------------------------------------ freelook / snap look (server rules)
class Freelook final : public Module {
public:
    Freelook() : Module("view.freelook", "Freelook", "Hold to look around your player in third person while you keep walking the same way. Works from first person.", Category::View, gate::Scope::Restricted) {
        m_view = &addChoice("view", "Camera", { "Behind you", "In front of you" }, 0);
        m_toggle = &addBool("toggle", "Tap to toggle instead of hold", false);
        setDefaultKey('V');
    }
    bool holdKey() const override { return true; }
    bool available() const override { return cam::freelookReady(); }
    std::string unavailableReason() const override { return "the camera hooks freelook needs aren't available on this game version"; }
    void onPause() override { m_on = false; }
    void onDisable() override { m_on = false; }
    void onFrame() override {
        const bool down = held(key());
        if (*m_toggle) { if (down && !m_down) m_on = !m_on; }
        else m_on = down;
        if (!input::gameplayFocus()) m_on = m_on && *m_toggle;
        m_down = down;
        if (!m_on) return;
        auto& r = cam::frameRequests();
        r.perspective = *m_view == 0 ? 1 : 2;
        r.freezePlayer = true;
    }
private:
    int* m_view; bool* m_toggle;
    bool m_on = false, m_down = false;
};

class SnapLook final : public Module {
public:
    SnapLook() : Module("view.snaplook", "Snap Look", "Hold to look behind you (third person, facing you); let go to look ahead again.", Category::View, gate::Scope::Restricted) {
        m_view = &addChoice("view", "Camera", { "In front of you (look back)", "Behind you" }, 0);
        setDefaultKey('G');   // B is the game's emote key
    }
    bool holdKey() const override { return true; }
    bool available() const override { return cam::perspectiveReady(); }
    std::string unavailableReason() const override { return "the perspective hook isn't available on this game version"; }
    void onFrame() override { if (held(key())) cam::frameRequests().perspective = *m_view == 0 ? 2 : 1; }
private:
    int* m_view;
};

} // namespace

void addCamera(std::vector<std::unique_ptr<Module>>& v) {
    v.push_back(std::make_unique<Zoom>());
    v.push_back(std::make_unique<FovChanger>());
    v.push_back(std::make_unique<Freelook>());
    v.push_back(std::make_unique<SnapLook>());
    v.push_back(std::make_unique<NoHurtCam>());
    v.push_back(std::make_unique<NoViewBob>());
    v.push_back(std::make_unique<TimeChanger>());
    v.push_back(std::make_unique<WeatherChanger>());
    v.push_back(std::make_unique<FogColour>());
}

} // namespace pc::features
