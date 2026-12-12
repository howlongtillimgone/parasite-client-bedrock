// Single-player (your own worlds only) movement features: fly, speed, no-fall, step-up, air jump.
// They run inside the game's own player tick. The manager only calls them when the gate allows their scope,
// and every one of them checks the gate again before touching anything.
#include "pch.hpp"
#include "modules/Registry.hpp"
#include "core/Log.hpp"
#include "gate/ModeGate.hpp"
#include "input/Input.hpp"
#include "sdk/GameData.hpp"
#include "sdk/Abilities.hpp"
#include "sdk/World.hpp"
#include "modules/HudText.hpp"

namespace pc::features {
namespace {

using namespace input::keys;

constexpr float kTicksPerSecond = 20.f;

// Horizontal direction from W/A/S/D and the player's yaw. Returns false when no movement key is held.
bool wishDir(sdk::PlayerTick& t, uint32_t k, float& dx, float& dz) {
    const float fwd = ((k & W) ? 1.f : 0.f) - ((k & S) ? 1.f : 0.f);
    const float side = ((k & D) ? 1.f : 0.f) - ((k & A) ? 1.f : 0.f);
    if (fwd == 0.f && side == 0.f) return false;
    const sdk::Rotation* r = t.rotation();
    if (!r) return false;
    const float yaw = r->yaw * 3.14159265f / 180.f;
    // Minecraft: yaw 0 faces +Z (south); forward = (-sin, cos), right = (-cos, -sin).
    dx = -std::sin(yaw) * fwd - std::cos(yaw) * side;
    dz = std::cos(yaw) * fwd - std::sin(yaw) * side;
    const float len = std::sqrt(dx * dx + dz * dz);
    if (len < 1e-4f) return false;
    dx /= len; dz /= len;
    return true;
}

class OpModule : public Module {
public:
    using Module::Module;
    bool available() const override { return sdk::playerDataValid(); }
    std::string unavailableReason() const override { return "waiting for your player's game data (join a world)"; }
protected:
    bool allowed() const { return gate::allows(scope()); }   // checked again on the game thread
};

// ------------------------------------------------------------------ fly
// Uses the game's own creative flight: "may fly" + "flying" abilities and the fly speed, set on your player
// AND on your player inside the in-game server, so the server expects you to fly and never pulls you back.
// The originals are put back when it's switched off.
class Fly final : public OpModule {
public:
    Fly() : OpModule("move.fly", "Fly", "Creative-style flight in your own worlds: Space up, Left Shift down, W A S D to move. The in-game server agrees, so nothing snaps back.",
                     Category::Movement, gate::Scope::OpSelf) {
        m_speed = &addFloat("speed", "Speed", 11.f, 3.f, 60.f, "%.0f blocks/s");
        setDefaultKey('F');
    }
    bool available() const override { return sdk::playerDataValid() && sdk::abilities::layout().ok; }
    std::string unavailableReason() const override {
        return !sdk::playerDataValid() ? "waiting for your player's game data (join a world)" : "the game's ability data wasn't recognised (" + sdk::abilities::layout().why + ")";
    }
    void onPlayerTick(sdk::PlayerTick& t) override { apply(t, 0); }
    void onHostServerTick(sdk::PlayerTick& t) override { apply(t, 1); }
    void onPlayerTickInactive(sdk::PlayerTick& t) override {
        const int side = t.server() ? 1 : 0;
        Saved& sv = m_saved[side];
        uint8_t* a = t.abilities();
        if (!a || !sdk::abilities::stillValid(a, 1464)) return;
        if (sv.valid) {
            sdk::abilities::setBool(a, sdk::abilities::kMayFly, sv.mayFly);
            sdk::abilities::setBool(a, sdk::abilities::kFlying, sv.flying && sv.mayFly);
            sdk::abilities::setFloat(a, sdk::abilities::kFlySpeed, sdk::abilities::kDefaultFlySpeed);
            sv.valid = false;
            return;
        }
        // Repair, once per player: values left behind by an earlier session (e.g. unloaded while paused).
        if (m_repaired[side] == t.actor()) return;
        m_repaired[side] = t.actor();
        float fs = 0; bool mf = false, fl = false;
        bool fixed = false;
        if (sdk::abilities::getFloat(a, sdk::abilities::kFlySpeed, fs) && std::fabs(fs - sdk::abilities::kDefaultFlySpeed) > 1e-5f) {
            sdk::abilities::setFloat(a, sdk::abilities::kFlySpeed, sdk::abilities::kDefaultFlySpeed); fixed = true;
        }
        const int gt = t.gameType();
        if ((gt == 0 || gt == 2) && sdk::abilities::getBool(a, sdk::abilities::kMayFly, mf) && sdk::abilities::getBool(a, sdk::abilities::kFlying, fl) && (mf || fl)) {
            sdk::abilities::setBool(a, sdk::abilities::kMayFly, false);
            sdk::abilities::setBool(a, sdk::abilities::kFlying, false);
            fixed = true;
        }
        if (fixed) log::info("Fly: reset leftover flight values on your {} player", t.server() ? "server-side" : "client");
    }
private:
    struct Saved { bool valid = false, mayFly = false, flying = false; float flySpeed = 0.05f; };
    void apply(sdk::PlayerTick& t, int side) {
        if (!allowed()) return;
        uint8_t* a = t.abilities();
        if (!a || !sdk::abilities::stillValid(a, 1464)) return;
        Saved& sv = m_saved[side];
        if (!sv.valid) {
            if (!sdk::abilities::getBool(a, sdk::abilities::kMayFly, sv.mayFly) ||
                !sdk::abilities::getBool(a, sdk::abilities::kFlying, sv.flying) ||
                !sdk::abilities::getFloat(a, sdk::abilities::kFlySpeed, sv.flySpeed)) return;
            if (!std::isfinite(sv.flySpeed) || sv.flySpeed <= 0.f || sv.flySpeed > 1.f) sv.flySpeed = 0.05f;
            sv.valid = true;
        }
        sdk::abilities::setBool(a, sdk::abilities::kMayFly, true);
        sdk::abilities::setBool(a, sdk::abilities::kFlying, true);
        sdk::abilities::setFloat(a, sdk::abilities::kFlySpeed, *m_speed / 218.4f);   // 0.05 = 10.9 blocks/s
        if (float* f = t.fallDistance()) *f = 0.f;
    }
    float* m_speed;
    Saved m_saved[2];
    uintptr_t m_repaired[2] = { 0, 0 };
};

// ------------------------------------------------------------------ speed
class Speed final : public OpModule {
public:
    Speed() : OpModule("move.speed", "Speed", "Move faster. 'Walk speed ability' is accepted by the in-game server; 'Push' moves you directly and may snap back.",
                       Category::Movement, gate::Scope::OpSelf) {
        m_mode = &addChoice("mode", "Method", { "Walk speed ability", "Push (may snap back)" }, 0);
        m_mult = &addFloat("mult", "Walk speed multiplier", 2.f, 1.1f, 6.f, "%.1fx");
        m_speed = &addFloat("speed", "Push speed", 10.f, 4.f, 40.f, "%.0f blocks/s");
    }
    void onPlayerTick(sdk::PlayerTick& t) override {
        if (!allowed()) return;
        if (*m_mode == 0) { applyAbility(t, 0); return; }
        const uint32_t k = input::moveKeys();
        if (!(k & Playing)) return;
        sdk::StateVector* sv = t.stateVector();
        float dx, dz;
        if (!sv || !wishDir(t, k, dx, dz)) return;
        const float h = *m_speed / kTicksPerSecond;
        sv->posDelta.x = dx * h;
        sv->posDelta.z = dz * h;
    }
    void onHostServerTick(sdk::PlayerTick& t) override { if (allowed() && *m_mode == 0) applyAbility(t, 1); }
    void onPlayerTickInactive(sdk::PlayerTick& t) override {
        const int side = t.server() ? 1 : 0;
        uint8_t* a = t.abilities();
        if (!a || !sdk::abilities::stillValid(a, 1464)) return;
        if (m_saved[side] >= 0) {
            sdk::abilities::setFloat(a, sdk::abilities::kWalkSpeed, sdk::abilities::kDefaultWalkSpeed);
            m_saved[side] = -1.f;
            return;
        }
        if (m_repaired[side] == t.actor()) return;   // repair leftovers once per player
        m_repaired[side] = t.actor();
        float w = 0;
        if (sdk::abilities::getFloat(a, sdk::abilities::kWalkSpeed, w) && std::fabs(w - sdk::abilities::kDefaultWalkSpeed) > 1e-5f) {
            sdk::abilities::setFloat(a, sdk::abilities::kWalkSpeed, sdk::abilities::kDefaultWalkSpeed);
            log::info("Speed: reset leftover walk speed ({:.3f}) on your {} player", w, t.server() ? "server-side" : "client");
        }
    }
private:
    void applyAbility(sdk::PlayerTick& t, int side) {
        uint8_t* a = t.abilities();
        if (!a || !sdk::abilities::stillValid(a, 1464)) return;
        m_saved[side] = sdk::abilities::kDefaultWalkSpeed;
        sdk::abilities::setFloat(a, sdk::abilities::kWalkSpeed, sdk::abilities::kDefaultWalkSpeed * *m_mult);
    }
    int* m_mode; float* m_mult; float* m_speed;
    float m_saved[2] = { -1.f, -1.f };
    uintptr_t m_repaired[2] = { 0, 0 };
};

// ------------------------------------------------------------------ no fall damage
class NoFall final : public OpModule {
public:
    NoFall() : OpModule("move.nofall", "No Fall Damage", "You never take fall damage.", Category::Movement, gate::Scope::OpSelf) {}
    void onPlayerTick(sdk::PlayerTick& t) override {
        if (!allowed()) return;
        if (float* f = t.fallDistance()) *f = 0.f;
    }
    void onHostServerTick(sdk::PlayerTick& t) override {
        if (!allowed()) return;
        if (float* f = t.fallDistance()) *f = 0.f;   // fall damage is decided by the in-game server
    }
};

// ------------------------------------------------------------------ step-up
class StepUp final : public OpModule {
public:
    StepUp() : OpModule("move.step", "Step-Up", "Walk straight up full blocks (and higher) without jumping.", Category::Movement, gate::Scope::OpSelf) {
        m_height = &addFloat("height", "Step height", 1.f, 0.6f, 2.5f, "%.1f blocks");
    }
    void onPlayerTick(sdk::PlayerTick& t) override { apply(t, 0); }
    void onHostServerTick(sdk::PlayerTick& t) override { apply(t, 1); }
    void onPlayerTickInactive(sdk::PlayerTick& t) override {
        // Put the player's default step height back once this is switched off (also repairs leftovers).
        const int side = t.server() ? 1 : 0;
        float* s = t.maxAutoStep();
        if (!s) return;
        if (m_saved[side] >= 0 || (*s > 0.6f && *s <= 2.6f)) *s = kPlayerStep;
        m_saved[side] = -1.f;
    }
private:
    void apply(sdk::PlayerTick& t, int side) {
        if (!allowed()) return;
        float* s = t.maxAutoStep();
        if (!s) return;
        if (m_saved[side] < 0) {
            if (*s < 0.3f || *s > 2.6f) return;   // not a step height we recognise: leave it alone
            m_saved[side] = kPlayerStep;
        }
        *s = *m_height;
    }
    static constexpr float kPlayerStep = 0.5625f;
    float* m_height;
    float m_saved[2] = { -1.f, -1.f };
};

// ------------------------------------------------------------------ air jump
class AirJump final : public OpModule {
public:
    AirJump() : OpModule("move.airjump", "Air Jump", "Jump again while in the air (press Space mid-air). The in-game server gets the same jump, so it isn't pulled back.",
                         Category::Movement, gate::Scope::OpSelf) {}
    void onPlayerTick(sdk::PlayerTick& t) override {
        if (!allowed()) return;
        const uint32_t k = input::moveKeys();
        const bool jump = (k & Playing) && (k & Jump);
        if (jump && !m_wasDown && !t.onGround()) {
            if (sdk::StateVector* sv = t.stateVector()) {
                sv->posDelta.y = kJump;
                if (float* f = t.fallDistance()) *f = 0.f;
                m_serverJumpAt = GetTickCount64();    // give the in-game server the same jump
            }
        }
        m_wasDown = jump;
    }
    void onHostServerTick(sdk::PlayerTick& t) override {
        if (!allowed()) return;
        const ULONGLONG at = m_serverJumpAt.exchange(0);
        if (!at || GetTickCount64() - at > 250) return;
        if (sdk::StateVector* sv = t.stateVector()) sv->posDelta.y = kJump;
        if (float* f = t.fallDistance()) *f = 0.f;
    }
private:
    static constexpr float kJump = 0.42f;
    bool m_wasDown = false;
    std::atomic<ULONGLONG> m_serverJumpAt{0};
};

// ------------------------------------------------------------------ coordinates (QoL)
class Coordinates final : public Module {
public:
    Coordinates() : Module("hud.coords", "Coordinates", "Your position and facing. Shown in your own worlds only: on servers it stays hidden, because the client can't check whether the server allows coordinates.",
                           Category::Hud, gate::Scope::QoL) {
        addHudStyle();
        m_facing = &addBool("facing", "Show facing direction", true);
        m_decimals = &addBool("decimals", "Show decimals", false);
        m_other = &addBool("other", "Show the matching Nether / Overworld position", true);
    }
    void onHud() override {
        if (gate::mode() == gate::Mode::Server) return;   // fail-safe: unknown server rules -> hidden
        const auto p = sdk::localPlayer();
        if (!p.valid) return;
        if (hudBegin(ImVec2(0.006f, 0.190f))) {
            const float feetY = p.pos.y - 1.62f;   // player position is at eye height
            const std::string xyz = *m_decimals ? std::format("{:.1f}  {:.1f}  {:.1f}", p.pos.x, feetY, p.pos.z)
                                                : std::format("{:.0f}  {:.0f}  {:.0f}", std::floor(p.pos.x), std::floor(feetY), std::floor(p.pos.z));
            hud::labelValue("XYZ", xyz, ui::accent());
            const int dim = sdk::world::dimensionKind();
            if (*m_other && (dim == 0 || dim == 1)) {
                const float k = dim == 0 ? 1.f / 8.f : 8.f;
                hud::labelValue(dim == 0 ? "NETHER" : "OVERWORLD", std::format("{:.0f}  {:.0f}", std::floor(p.pos.x * k), std::floor(p.pos.z * k)), ImVec4(0.604f, 0.561f, 0.537f, 1));
            }
            if (*m_facing) {
                float yaw = std::fmod(p.yaw, 360.f); if (yaw < 0) yaw += 360.f;
                static const char* dirs[] = { "South (+Z)", "West (-X)", "North (-Z)", "East (+X)" };
                ImGui::TextDisabled("Facing %s", dirs[(int)std::floor((yaw + 45.f) / 90.f) % 4]);
            }
        }
        hudEnd();
    }
private:
    bool* m_facing; bool* m_decimals; bool* m_other;
};

} // namespace

std::unique_ptr<Module> makeFly() { return std::make_unique<Fly>(); }
std::unique_ptr<Module> makeSpeed() { return std::make_unique<Speed>(); }
std::unique_ptr<Module> makeNoFall() { return std::make_unique<NoFall>(); }
std::unique_ptr<Module> makeStepUp() { return std::make_unique<StepUp>(); }
std::unique_ptr<Module> makeAirJump() { return std::make_unique<AirJump>(); }
std::unique_ptr<Module> makeCoordinates() { return std::make_unique<Coordinates>(); }

} // namespace pc::features
