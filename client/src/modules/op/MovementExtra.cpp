// More movement for your own worlds (OP, "self"): high jump, long jump, spider, jesus, glide, anti-void.
// Like Air Jump they change your velocity on your client AND on your player inside the in-game server, so the
// server agrees and nothing snaps back. Every one of them checks the gate again on the game thread.
#include "pch.hpp"
#include "modules/Registry.hpp"
#include "gate/ModeGate.hpp"
#include "input/Input.hpp"
#include "sdk/Blocks.hpp"
#include "sdk/GameData.hpp"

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

// A velocity change decided on your client tick, handed to the in-game server's tick for your player.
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

// ------------------------------------------------------------------ high jump
class HighJump final : public OpModule {
public:
    HighJump() : OpModule("move.highjump", "High Jump", "Jump much higher from the ground.", Category::Movement, gate::Scope::OpSelf) {
        m_power = &addFloat("power", "Jump height", 3.f, 1.5f, 10.f, "%.1f blocks");
    }
    void onPlayerTick(sdk::PlayerTick& t) override {
        if (!allowed()) return;
        const uint32_t k = input::moveKeys();
        const bool jump = (k & Playing) && (k & Jump);
        if (jump && !m_wasDown && t.onGround())
            if (sdk::StateVector* sv = t.stateVector()) {
                // v ~ sqrt(2 g h) with Minecraft's 0.08 blocks/tick^2 gravity, plus a little for drag.
                const float v = std::sqrt(2.f * 0.08f * *m_power) * 1.06f;
                sv->posDelta.y = v;
                m_mirror.post(false, 0, 0, true, v);
            }
        m_wasDown = jump;
    }
    void onHostServerTick(sdk::PlayerTick& t) override { if (allowed()) m_mirror.apply(t); }
private:
    float* m_power; bool m_wasDown = false; ServerMirror m_mirror;
};

// ------------------------------------------------------------------ long jump
class LongJump final : public OpModule {
public:
    LongJump() : OpModule("move.longjump", "Long Jump", "A big forward leap when you jump while moving.", Category::Movement, gate::Scope::OpSelf) {
        m_boost = &addFloat("boost", "Leap", 1.2f, 0.4f, 3.f, "%.1f blocks/tick");
    }
    void onPlayerTick(sdk::PlayerTick& t) override {
        if (!allowed()) return;
        const uint32_t k = input::moveKeys();
        const bool jump = (k & Playing) && (k & Jump);
        float dx = 0, dz = 0;
        if (jump && !m_wasDown && t.onGround() && wishDir(t, k, dx, dz))
            if (sdk::StateVector* sv = t.stateVector()) {
                sv->posDelta.x = dx * *m_boost;
                sv->posDelta.z = dz * *m_boost;
                sv->posDelta.y = 0.42f;
                m_mirror.post(true, sv->posDelta.x, sv->posDelta.z, true, 0.42f);
            }
        m_wasDown = jump;
    }
    void onHostServerTick(sdk::PlayerTick& t) override { if (allowed()) m_mirror.apply(t); }
private:
    float* m_boost; bool m_wasDown = false; ServerMirror m_mirror;
};

// ------------------------------------------------------------------ spider
class Spider final : public OpModule {
public:
    Spider() : OpModule("move.spider", "Spider", "Climb straight up walls: walk into a wall to go up.", Category::Movement, gate::Scope::OpSelf) {
        m_speed = &addFloat("speed", "Climb speed", 0.25f, 0.1f, 0.6f, "%.2f blocks/tick");
    }
    void onPlayerTick(sdk::PlayerTick& t) override {
        if (!allowed()) return;
        const uint32_t k = input::moveKeys();
        sdk::StateVector* sv = t.stateVector();
        if (!sv || !(k & Playing) || !(k & (W | A | S | D))) return;
        // Pressing a direction but hardly moving sideways: something is in the way.
        const float mx = sv->pos.x - sv->posPrev.x, mz = sv->pos.z - sv->posPrev.z;
        if (mx * mx + mz * mz < 0.0004f) {
            sv->posDelta.y = *m_speed;
            if (float* f = t.fallDistance()) *f = 0.f;
            m_mirror.post(false, 0, 0, true, *m_speed);
        }
    }
    void onHostServerTick(sdk::PlayerTick& t) override { if (allowed()) m_mirror.apply(t); }
private:
    float* m_speed; ServerMirror m_mirror;
};

// ------------------------------------------------------------------ jesus (walk on water)
bool isLiquid(const std::string* n) {
    if (!n) return false;
    return *n == "minecraft:water" || *n == "minecraft:flowing_water" || *n == "minecraft:lava" || *n == "minecraft:flowing_lava";
}

class Jesus final : public OpModule {
public:
    Jesus() : OpModule("move.jesus", "Jesus", "Walk on water (and lava) instead of sinking. Hold your sneak key to go in.", Category::Movement, gate::Scope::OpSelf) {
        m_lava = &addBool("lava", "Lava too", true);
    }
    bool available() const override { return sdk::playerDataValid() && sdk::blocks::namesReady(); }
    std::string unavailableReason() const override { return "waiting for block names (move around in a world for a moment)"; }
    void onPlayerTick(sdk::PlayerTick& t) override { if (allowed()) hold(t, !(input::moveKeys() & Sneak)); }
    // The in-game server decides with its own blocks; sneaking comes from your client's keys.
    void onHostServerTick(sdk::PlayerTick& t) override { if (allowed()) hold(t, !(input::moveKeys() & Sneak)); }
private:
    void hold(sdk::PlayerTick& t, bool on) {
        if (!on) return;
        sdk::StateVector* sv = t.stateVector();
        void* bs = sdk::blocks::blockSource(t);
        if (!sv || !bs) return;
        const float feet = sv->pos.y - kEyeHeight;
        const int x = (int)std::floor(sv->pos.x), z = (int)std::floor(sv->pos.z);
        const std::string* below = sdk::blocks::name(sdk::blocks::getBlock(bs, { x, (int)std::floor(feet - 0.05f), z }));
        const std::string* at = sdk::blocks::name(sdk::blocks::getBlock(bs, { x, (int)std::floor(feet + 0.1f), z }));
        auto liquid = [&](const std::string* n) { return isLiquid(n) && (*m_lava || n->find("lava") == std::string::npos); };
        if (liquid(at)) { sv->posDelta.y = 0.12f; }                       // in it: float up to the surface
        else if (liquid(below) && sv->posDelta.y < 0.f) { sv->posDelta.y = 0.f; }   // on it: don't sink
        else return;
        if (float* f = t.fallDistance()) *f = 0.f;
    }
    bool* m_lava;
};

// ------------------------------------------------------------------ glide (slow fall)
class Glide final : public OpModule {
public:
    Glide() : OpModule("move.glide", "Glide", "Fall slowly, like slow falling.", Category::Movement, gate::Scope::OpSelf) {
        m_speed = &addFloat("speed", "Fall speed", 0.08f, 0.02f, 0.4f, "%.2f blocks/tick");
    }
    void onPlayerTick(sdk::PlayerTick& t) override { if (allowed()) slow(t); }
    void onHostServerTick(sdk::PlayerTick& t) override { if (allowed()) slow(t); }
private:
    void slow(sdk::PlayerTick& t) {
        sdk::StateVector* sv = t.stateVector();
        if (!sv || t.onGround()) return;
        if (sv->posDelta.y < -*m_speed) sv->posDelta.y = -*m_speed;
        if (float* f = t.fallDistance()) *f = 0.f;
    }
    float* m_speed;
};

// ------------------------------------------------------------------ anti-void
class AntiVoid final : public OpModule {
public:
    AntiVoid() : OpModule("move.antivoid", "Anti-Void", "If you fall out of the world, you're lifted back up to the last place you stood.", Category::Movement, gate::Scope::OpSelf) {
        m_below = &addFloat("below", "Catch below Y", -66.f, -128.f, 0.f, "%.0f");
    }
    void onEnable() override { m_haveSafe = false; m_rescuing = false; }
    void onPlayerTick(sdk::PlayerTick& t) override {
        if (!allowed()) return;
        sdk::StateVector* sv = t.stateVector();
        if (!sv) return;
        const float feet = sv->pos.y - kEyeHeight;
        if (t.onGround() && feet > *m_below + 2.f) { m_safeY = feet; m_haveSafe = true; m_rescuing = false; }
        if (feet < *m_below) m_rescuing = m_haveSafe;
        if (m_rescuing) {
            if (feet < m_safeY + 1.f) {
                sv->posDelta.y = 1.2f;
                if (float* f = t.fallDistance()) *f = 0.f;
                m_mirror.post(false, 0, 0, true, 1.2f);
            } else m_rescuing = false;
        }
    }
    void onHostServerTick(sdk::PlayerTick& t) override { if (allowed()) m_mirror.apply(t); }
private:
    float* m_below; ServerMirror m_mirror;
    float m_safeY = 0; bool m_haveSafe = false, m_rescuing = false;
};

} // namespace

void addMovementExtra(std::vector<std::unique_ptr<Module>>& v) {
    v.push_back(std::make_unique<HighJump>());
    v.push_back(std::make_unique<LongJump>());
    v.push_back(std::make_unique<Spider>());
    v.push_back(std::make_unique<Jesus>());
    v.push_back(std::make_unique<Glide>());
    v.push_back(std::make_unique<AntiVoid>());
}

} // namespace pc::features
