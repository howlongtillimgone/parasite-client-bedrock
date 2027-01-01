// Extra movement for your own worlds (OP, "self"): bunny hop, parkour, fast fall, fast swim, home, vclip.
// Velocity changes are mirrored to the in-game server like the other movement features. Every one checks the gate again.
#include "pch.hpp"
#include "modules/Registry.hpp"
#include "modules/FeatureLogic.hpp"
#include "modules/ModuleManager.hpp"
#include "gate/ModeGate.hpp"
#include "input/Input.hpp"
#include "sdk/Blocks.hpp"
#include "sdk/GameData.hpp"
#include "sdk/Gameplay.hpp"
#include "ui/Theme.hpp"

namespace pc::features {
namespace {
using namespace input::keys;
constexpr float kEyeHeight = 1.62f;

class OpModule : public Module {
public:
    using Module::Module;
    bool available() const override { return sdk::playerDataValid(); }
    std::string unavailableReason() const override { return "waiting for your player's game data (join a world)"; }
protected:
    bool allowed() const { return gate::allows(scope()); }
};

bool wishDir(sdk::PlayerTick& t, uint32_t k, float& dx, float& dz) {
    const float fwd = ((k & W) ? 1.f : 0.f) - ((k & S) ? 1.f : 0.f);
    const float side = ((k & D) ? 1.f : 0.f) - ((k & A) ? 1.f : 0.f);
    if (fwd == 0.f && side == 0.f) return false;
    const sdk::Rotation* r = t.rotation();
    if (!r) return false;
    const float yaw = r->yaw * 3.14159265f / 180.f;
    dx = -std::sin(yaw) * fwd - std::cos(yaw) * side;
    dz = std::cos(yaw) * fwd - std::sin(yaw) * side;
    const float len = std::sqrt(dx * dx + dz * dz);
    if (len < 1e-4f) return false;
    dx /= len; dz /= len;
    return true;
}

struct ServerMirror {
    std::atomic<ULONGLONG> at{0};
    std::atomic<float> x{0}, y{0}, z{0};
    std::atomic<bool> setX{false}, setY{false};
    void post(bool sx, float vx, float vz, bool sy, float vy) { setX = sx; x = vx; z = vz; setY = sy; y = vy; at = GetTickCount64(); }
    void apply(sdk::PlayerTick& t) {
        const ULONGLONG a = at.exchange(0);
        if (!a || GetTickCount64() - a > 250) return;
        sdk::StateVector* sv = t.stateVector();
        if (!sv) return;
        if (setX) { sv->posDelta.x = x; sv->posDelta.z = z; }
        if (setY) sv->posDelta.y = y;
        if (float* f = t.fallDistance()) *f = 0.f;
    }
};

bool passable(const std::string* n) {
    if (!n) return false;
    return *n == "minecraft:air" || *n == "minecraft:cave_air" || n->find("water") != std::string::npos ||
           *n == "minecraft:short_grass" || *n == "minecraft:tall_grass" || *n == "minecraft:snow_layer";
}

class BunnyHop final : public OpModule {
public:
    BunnyHop() : OpModule("move.bhop", "Bunny Hop", "Jumps for you whenever you're on the ground and moving, so you keep your speed.",
                          Category::Movement, gate::Scope::OpSelf) {}
    void onPlayerTick(sdk::PlayerTick& t) override {
        if (!allowed()) return;
        const uint32_t k = input::moveKeys();
        float dx = 0, dz = 0;
        const bool moving = (k & Playing) && wishDir(t, k, dx, dz);
        if (!logic::shouldBunnyHop(t.onGround(), moving, (k & Sneak) != 0)) return;
        if (sdk::StateVector* sv = t.stateVector()) {
            sv->posDelta.y = 0.42f;
            m_mirror.post(false, 0, 0, true, 0.42f);
        }
    }
    void onHostServerTick(sdk::PlayerTick& t) override { if (allowed()) m_mirror.apply(t); }
private:
    ServerMirror m_mirror;
};

class Parkour final : public OpModule {
public:
    Parkour() : OpModule("move.parkour", "Parkour", "Jumps for you when your next step is a one-block gap, so you can run across parkour.",
                         Category::Movement, gate::Scope::OpSelf) {}
    bool available() const override { return sdk::playerDataValid() && sdk::blocks::namesReady(); }
    std::string unavailableReason() const override { return "waiting for block names (move around in a world for a moment)"; }
    void onPlayerTick(sdk::PlayerTick& t) override {
        if (!allowed() || t.server() || !t.onGround()) return;
        const uint32_t k = input::moveKeys();
        float dx = 0, dz = 0;
        if (!(k & Playing) || (k & Jump) || !wishDir(t, k, dx, dz)) return;
        sdk::StateVector* sv = t.stateVector();
        void* bs = sdk::blocks::blockSource(t);
        if (!sv || !bs) return;
        const float feet = sv->pos.y - kEyeHeight;
        const int y = (int)std::floor(feet - 0.05f);
        const int nx = (int)std::floor(sv->pos.x + dx * 0.7f), nz = (int)std::floor(sv->pos.z + dz * 0.7f);
        const std::string* under = sdk::blocks::name(sdk::blocks::getBlock(bs, { nx, y, nz }));
        const std::string* ahead = sdk::blocks::name(sdk::blocks::getBlock(bs, { nx, y + 1, nz }));
        if (!passable(under) || !passable(ahead)) return;
        sv->posDelta.y = 0.42f;
        sv->posDelta.x = dx * 0.35f;
        sv->posDelta.z = dz * 0.35f;
        m_mirror.post(true, sv->posDelta.x, sv->posDelta.z, true, 0.42f);
    }
    void onHostServerTick(sdk::PlayerTick& t) override { if (allowed()) m_mirror.apply(t); }
private:
    ServerMirror m_mirror;
};

class FastFall final : public OpModule {
public:
    FastFall() : OpModule("move.fastfall", "Fast Fall", "Hold sneak in the air to drop faster.", Category::Movement, gate::Scope::OpSelf) {
        m_speed = &addFloat("speed", "Fall speed", 0.8f, 0.3f, 2.f, "%.2f blocks/tick");
    }
    void onPlayerTick(sdk::PlayerTick& t) override { if (allowed()) drop(t); }
    void onHostServerTick(sdk::PlayerTick& t) override { if (allowed()) drop(t); }
private:
    void drop(sdk::PlayerTick& t) {
        if (t.onGround() || !(input::moveKeys() & Sneak)) return;
        sdk::StateVector* sv = t.stateVector();
        if (!sv) return;
        sv->posDelta.y = logic::fastFall(sv->posDelta.y, *m_speed);
    }
    float* m_speed;
};

class FastSwim final : public OpModule {
public:
    FastSwim() : OpModule("move.fastdive", "Fast Swim", "Swim faster while you're in water.", Category::Movement, gate::Scope::OpSelf) {
        m_mult = &addFloat("mult", "Swim speed", 1.8f, 1.1f, 3.f, "%.1fx");
    }
    bool available() const override { return sdk::playerDataValid() && sdk::gameplay::statusFlagsReady(); }
    std::string unavailableReason() const override { return "waiting for your player's game data (join a world)"; }
    void onPlayerTick(sdk::PlayerTick& t) override { if (allowed()) swim(t); }
    void onHostServerTick(sdk::PlayerTick& t) override { if (allowed()) swim(t); }
private:
    void swim(sdk::PlayerTick& t) {
        const auto f = sdk::gameplay::localFlags();
        if (!f.valid || !f.swimming) return;
        sdk::StateVector* sv = t.stateVector();
        if (!sv) return;
        const float sp = std::sqrt(sv->posDelta.x * sv->posDelta.x + sv->posDelta.z * sv->posDelta.z);
        if (sp < 0.01f || sp > 0.45f) return;   // already boosted, or not swimming forward
        sv->posDelta.x *= *m_mult;
        sv->posDelta.z *= *m_mult;
    }
    float* m_mult;
};

void writePos(sdk::PlayerTick& t, float x, float y, float z) {
    sdk::StateVector* sv = t.stateVector();
    if (!sv || !logic::finitePos(x, y, z)) return;
    sv->pos.x = sv->posPrev.x = x;
    sv->pos.y = sv->posPrev.y = y;
    sv->pos.z = sv->posPrev.z = z;
    sv->posDelta = {};
    if (float* f = t.fallDistance()) *f = 0.f;
}

class Home final : public OpModule {
public:
    Home() : OpModule("move.home", "Home", "Press its key to save a home where you stand, or to go back to it. Sneak and press to save a new one.",
                      Category::Movement, gate::Scope::OpSelf) {}
    bool isAction() const override { return true; }
    void onAction() override {
        if (!allowed()) return;
        if (!enabled()) setEnabled(true);
        const auto me = sdk::localPlayer();
        if (!me.valid) return;
        const bool sneak = (input::moveKeys() & Sneak) != 0;
        if (!m_have.load() || sneak) {
            m_x = me.pos.x; m_y = me.pos.y; m_z = me.pos.z;
            m_have = true;
            modules::notify(std::format("Home saved at {:.0f} {:.0f} {:.0f}", me.pos.x, me.pos.y - kEyeHeight, me.pos.z), ui::gold());
            return;
        }
        m_left = 2;
        m_go = true;
    }
    void onPlayerTick(sdk::PlayerTick& t) override { apply(t); }
    void onHostServerTick(sdk::PlayerTick& t) override { apply(t); }
private:
    void apply(sdk::PlayerTick& t) {
        if (!allowed() || !m_go || t.offThread() || !m_have.load()) return;
        writePos(t, m_x, m_y, m_z);
        if (m_left.fetch_sub(1) <= 1) m_go = false;
    }
    std::atomic<bool> m_go{false}, m_have{false};
    std::atomic<int> m_left{0};
    std::atomic<float> m_x{0}, m_y{0}, m_z{0};
};

class VClip final : public OpModule {
public:
    VClip() : OpModule("move.vclip", "VClip", "Press its key to move straight up or down through the blocks around you.",
                       Category::Movement, gate::Scope::OpSelf) {
        m_dir = &addChoice("dir", "Direction", { "Up", "Down" }, 0);
        m_dist = &addFloat("dist", "Distance", 4.f, 1.f, 16.f, "%.0f blocks");
    }
    bool isAction() const override { return true; }
    void onAction() override {
        if (!allowed()) return;
        if (!enabled()) setEnabled(true);
        const auto me = sdk::localPlayer();
        if (!me.valid) return;
        const float dy = (*m_dir == 0 ? 1.f : -1.f) * *m_dist;
        m_x = me.pos.x; m_y = me.pos.y + dy; m_z = me.pos.z;
        if (!logic::finitePos(m_x, m_y, m_z)) return;
        m_left = 2;
        m_go = true;
    }
    void onPlayerTick(sdk::PlayerTick& t) override { apply(t); }
    void onHostServerTick(sdk::PlayerTick& t) override { apply(t); }
private:
    void apply(sdk::PlayerTick& t) {
        if (!allowed() || !m_go || t.offThread()) return;
        writePos(t, m_x, m_y, m_z);
        if (m_left.fetch_sub(1) <= 1) m_go = false;
    }
    std::atomic<int> m_left{0};
    std::atomic<float> m_x{0}, m_y{0}, m_z{0};
    int* m_dir; float* m_dist;
    std::atomic<bool> m_go{false};
};

} // namespace

void addMoreMovement(std::vector<std::unique_ptr<Module>>& v) {
    v.push_back(std::make_unique<BunnyHop>());
    v.push_back(std::make_unique<Parkour>());
    v.push_back(std::make_unique<FastFall>());
    v.push_back(std::make_unique<FastSwim>());
    v.push_back(std::make_unique<Home>());
    v.push_back(std::make_unique<VClip>());
}

} // namespace pc::features
