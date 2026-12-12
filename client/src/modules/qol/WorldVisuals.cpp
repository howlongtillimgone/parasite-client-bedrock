// What the game draws, changed for you only (sdk/Render, tools/re/FINDINGS-4-render.md): block outline, hurt colour,
// instant hurt animation, view model, swing speed, item physics, particles, render options and auto perspective.
// All QoL: nothing here is sent anywhere.
#include "pch.hpp"
#include "modules/Registry.hpp"
#include "sdk/Camera.hpp"
#include "sdk/Combat.hpp"
#include "sdk/Gameplay.hpp"
#include "sdk/Render.hpp"
#include "ui/Theme.hpp"

namespace pc::features {
namespace {
namespace rn = sdk::render;

// ------------------------------------------------------------------ Block Outline
class BlockOutline final : public Module {
public:
    BlockOutline() : Module("view.outline", "Block Outline", "Recolours the box around the block you're looking at. Thickness works on the game's line outline "
                            "(turn on Outline Selection in the game's video settings).", Category::View, gate::Scope::QoL) {
        m_colour = &addColor("colour", "Colour", ImVec4(0.863f, 0.165f, 0.133f, 1.f));
        m_width = &addFloat("width", "Thickness", 2.f, 0.f, 8.f, "%.1f", "0 = the game's own.");
    }
    bool available() const override { return rn::outlineReady(); }
    std::string unavailableReason() const override { return "the outline hooks aren't available on this game version"; }
    void onFrame() override {
        auto& r = rn::frameRequests();
        r.outline = true;
        r.outlineColour[0] = m_colour->x; r.outlineColour[1] = m_colour->y; r.outlineColour[2] = m_colour->z; r.outlineColour[3] = m_colour->w;
        r.outlineWidth = *m_width > 0 ? 0.002f * *m_width : 0.f;
    }
private:
    ImVec4* m_colour; float* m_width;
};

// ------------------------------------------------------------------ Hurt Colour
class HurtColour final : public Module {
public:
    HurtColour() : Module("view.hurtcolour", "Hurt Colour", "Changes the red flash on mobs and players when they're hit.", Category::View, gate::Scope::QoL) {
        m_colour = &addColor("colour", "Colour", ImVec4(0.30f, 0.55f, 1.f, 0.45f));
    }
    bool available() const override { return rn::hurtColourReady(); }
    std::string unavailableReason() const override { return "the hurt colour isn't found on this game version"; }
    void onFrame() override {
        auto& r = rn::frameRequests();
        r.hurtColour = true;
        r.hurt[0] = m_colour->x; r.hurt[1] = m_colour->y; r.hurt[2] = m_colour->z; r.hurt[3] = m_colour->w;
    }
private:
    ImVec4* m_colour;
};

// ------------------------------------------------------------------ Instant Hurt Animation
class InstantHurt final : public Module {
public:
    InstantHurt() : Module("view.instanthurt", "Instant Hurt Animation", "Mobs and players flash red the moment you hit them, instead of when the server answers. "
                           "Only what you see changes.", Category::View, gate::Scope::QoL) {}
    bool available() const override { return sdk::combat::ready(); }
    std::string unavailableReason() const override { return "attack watch not available on this game version"; }
    void onPlayerTick(sdk::PlayerTick& t) override {
        if (t.server()) return;
        for (const auto& h : sdk::combat::recentHits(1000)) {
            if (h.seq <= m_seen) continue;
            m_seen = h.seq;
            if (h.actor && sdk::gameplay::hurtTime(h.actor) == 0) sdk::gameplay::setHurtTime(h.actor, 10);
        }
    }
private:
    uint64_t m_seen = 0;
};

// ------------------------------------------------------------------ View Model
class ViewModel final : public Module {
public:
    ViewModel() : Module("view.viewmodel", "View Model", "Moves, turns and resizes the item in your hand (first person).", Category::View, gate::Scope::QoL) {
        m_x = &addFloat("x", "Left / right", 0.f, -1.f, 1.f, "%.2f");
        m_y = &addFloat("y", "Down / up", 0.f, -1.f, 1.f, "%.2f");
        m_z = &addFloat("z", "Near / far", 0.f, -1.f, 1.f, "%.2f");
        m_rx = &addFloat("rx", "Tilt", 0.f, -180.f, 180.f, "%.0f°");
        m_ry = &addFloat("ry", "Turn", 0.f, -180.f, 180.f, "%.0f°");
        m_rz = &addFloat("rz", "Roll", 0.f, -180.f, 180.f, "%.0f°");
        m_size = &addFloat("size", "Size", 1.f, 0.2f, 2.f, "%.2fx");
    }
    bool available() const override { return rn::viewModelReady(); }
    std::string unavailableReason() const override { return "the held-item hook isn't available on this game version"; }
    void onFrame() override {
        auto& r = rn::frameRequests();
        r.viewModel = true;
        r.vmPos[0] = *m_x; r.vmPos[1] = *m_y; r.vmPos[2] = -*m_z;
        r.vmRot[0] = *m_rx; r.vmRot[1] = *m_ry; r.vmRot[2] = *m_rz;
        r.vmScale = *m_size;
    }
private:
    float *m_x, *m_y, *m_z, *m_rx, *m_ry, *m_rz, *m_size;
};

// ------------------------------------------------------------------ Swing Animation
class SwingSpeed final : public Module {
public:
    SwingSpeed() : Module("view.swing", "Swing Animation", "How long your arm takes to swing. Only the animation changes: hits work as normal.", Category::View, gate::Scope::QoL) {
        m_ticks = &addInt("ticks", "Swing length (ticks)", 12, 2, 30, "The game's is 6 (a third of a second).");
    }
    bool available() const override { return rn::swingReady(); }
    std::string unavailableReason() const override { return "the swing hook isn't available on this game version"; }
    void onFrame() override { rn::frameRequests().swingTicks = *m_ticks; }
private:
    int* m_ticks;
};

// ------------------------------------------------------------------ Item Physics
class ItemPhysics final : public Module {
public:
    ItemPhysics() : Module("view.itemphysics", "Item Physics", "Dropped items lie flat on the ground instead of spinning and bobbing.", Category::View, gate::Scope::QoL) {}
    bool available() const override { return rn::itemPhysicsReady(); }
    std::string unavailableReason() const override { return "the dropped-item hook isn't available on this game version"; }
    void onFrame() override { rn::frameRequests().itemPhysics = true; }
};

// ------------------------------------------------------------------ Particles
class Particles final : public Module {
public:
    Particles() : Module("view.particles", "More Particles", "More particles from hits, breaking blocks, splashes and the like. Hide them all in Render Options.",
                         Category::View, gate::Scope::QoL) {
        m_mul = &addInt("mul", "Times as many", 2, 2, 5);
    }
    bool available() const override { return rn::particlesReady(); }
    std::string unavailableReason() const override { return "the particle hook isn't available on this game version"; }
    void onFrame() override { rn::frameRequests().particleMul = *m_mul; }
private:
    int* m_mul;
};

// ------------------------------------------------------------------ Render Options
class RenderOptions final : public Module {
public:
    RenderOptions() : Module("view.render", "Render Options", "Stop drawing parts of the world you don't need. Only what you see changes.", Category::View, gate::Scope::QoL) {
        m_sky = &addBool("sky", "Hide the sky (sun, moon, stars, clouds)", false);
        m_weather = &addBool("weather", "Hide rain and snow", true);
        m_particles = &addBool("particles", "Hide particles", false);
        m_entities = &addBool("entities", "Hide mobs, players and items", false);
        m_hand = &addBool("hand", "Hide your hand", false);
    }
    bool available() const override { return rn::togglesReady(); }
    std::string unavailableReason() const override { return "the render hooks aren't available on this game version"; }
    void onFrame() override {
        auto& r = rn::frameRequests();
        r.hideSky |= *m_sky; r.hideWeather |= *m_weather; r.hideParticles |= *m_particles; r.hideEntities |= *m_entities; r.hideHand |= *m_hand;
    }
private:
    bool *m_sky, *m_weather, *m_particles, *m_entities, *m_hand;
};

// ------------------------------------------------------------------ Auto Perspective
class AutoPerspective final : public Module {
public:
    AutoPerspective() : Module("view.autoperspective", "Auto Perspective", "Switches to third person while you glide, ride or swim, and back afterwards.",
                               Category::View, gate::Scope::QoL) {
        m_glide = &addBool("glide", "While gliding (elytra)", true);
        m_ride = &addBool("ride", "While riding", true);
        m_swim = &addBool("swim", "While swimming", false);
        m_view = &addChoice("view", "View", { "Behind you", "In front of you" }, 0);
    }
    bool available() const override { return sdk::camera::perspectiveReady() && sdk::gameplay::statusFlagsReady(); }
    std::string unavailableReason() const override { return "the perspective hook or status flags aren't available on this game version"; }
    void onFrame() override {
        const auto f = sdk::gameplay::localFlags();
        if (!f.valid) return;
        if ((*m_glide && f.gliding) || (*m_ride && f.riding) || (*m_swim && f.swimming)) {
            auto& c = sdk::camera::frameRequests();
            if (c.perspective < 0) c.perspective = *m_view == 0 ? 1 : 2;
        }
    }
private:
    bool *m_glide, *m_ride, *m_swim; int* m_view;
};

} // namespace

void addWorldVisuals(std::vector<std::unique_ptr<Module>>& v) {
    v.push_back(std::make_unique<BlockOutline>());
    v.push_back(std::make_unique<HurtColour>());
    v.push_back(std::make_unique<InstantHurt>());
    v.push_back(std::make_unique<ViewModel>());
    v.push_back(std::make_unique<SwingSpeed>());
    v.push_back(std::make_unique<ItemPhysics>());
    v.push_back(std::make_unique<Particles>());
    v.push_back(std::make_unique<RenderOptions>());
    v.push_back(std::make_unique<AutoPerspective>());
}

} // namespace pc::features
