// Exploring and building helpers for your own worlds (OP, "self"): Path Trail, Portal Calculator, Safe Walk, Hotbar Refill.
// Each one checks the gate again right before it draws or acts.
#include "pch.hpp"
#include "modules/Registry.hpp"
#include "modules/FeatureLogic.hpp"
#include "modules/HudText.hpp"
#include "core/GameOptions.hpp"
#include "gate/ModeGate.hpp"
#include "input/GameInputBlock.hpp"
#include "input/Input.hpp"
#include "render/Draw3D.hpp"
#include "sdk/Blocks.hpp"
#include "sdk/Entt.hpp"
#include "sdk/GameData.hpp"
#include "sdk/Gameplay.hpp"
#include "sdk/World.hpp"

namespace pc::features {
namespace {
using sdk::Vec3;
constexpr float kEyeHeight = 1.62f;

// ------------------------------------------------------------------ Path Trail
class PathTrail final : public Module {
public:
    PathTrail() : Module("vision.trail", "Path Trail", "Draws a line where you've walked, so you can find your way back. Switch it off and on to start a new one.",
                         Category::Vision, gate::Scope::OpSelf) {
        m_length = &addInt("length", "Longest trail (blocks)", 1000, 100, 5000);
        m_range = &addFloat("range", "Show within", 64.f, 16.f, 160.f, "%.0f blocks");
        m_thick = &addFloat("thickness", "Thickness", 2.5f, 1.f, 8.f, "%.1f px");
        m_colour = &addColor("colour", "Colour", ImVec4(0.831f, 0.647f, 0.173f, 0.9f));
        m_start = &addBool("start", "Mark where it starts", true);
    }
    bool available() const override { return draw3d::ready(); }
    std::string unavailableReason() const override { return "waiting for the camera (join a world)"; }
    void onEnable() override { m_clear = true; }
    void onFrame() override {
        const auto me = sdk::localPlayer();
        const std::string world = gate::snapshot().worldId;
        if (m_clear.exchange(false) || world != m_world) { m_points.clear(); m_world = world; }
        const int dim = sdk::world::dimensionKind();
        if (!me.valid || dim < 0 || !gate::allows(scope())) return;
        const Vec3 p{ me.pos.x, me.pos.y - kEyeHeight + 0.1f, me.pos.z };
        bool joined = false;
        if (!m_points.empty() && m_points.back().dim == dim) {
            const float d = distance(m_points.back().pos, p);
            if (d < 1.f) return;
            joined = d < 12.f;   // further than that is a teleport: start a new stretch
        }
        m_points.push_back({ p, dim, joined });
        while (m_points.size() > (size_t)*m_length) m_points.pop_front();
    }
    void onHud() override {
        if (!gate::allows(scope()) || m_points.empty()) return;
        const auto me = sdk::localPlayer();
        const int dim = sdk::world::dimensionKind();
        if (!me.valid) return;
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        const size_t n = m_points.size();
        for (size_t i = 1; i < n; ++i) {
            const Point &a = m_points[i - 1], &b = m_points[i];
            if (!b.joined || b.dim != dim || distance(b.pos, me.pos) > *m_range) continue;
            draw3d::line(dl, a.pos, b.pos, hud::col(*m_colour, 0.35f + 0.65f * i / n), *m_thick);   // older parts are fainter
        }
        const Point& first = m_points.front();
        if (*m_start && first.dim == dim && distance(first.pos, me.pos) <= *m_range)
            draw3d::label(dl, { first.pos.x, first.pos.y + 0.6f, first.pos.z }, "Trail start", ImGui::GetColorU32(*m_colour));
    }
private:
    struct Point { Vec3 pos; int dim; bool joined; };
    static float distance(const Vec3& a, const Vec3& b) {
        const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
        return std::sqrt(x * x + y * y + z * z);
    }
    int* m_length; float *m_range, *m_thick; ImVec4* m_colour; bool* m_start;
    std::deque<Point> m_points;
    std::string m_world;
    std::atomic<bool> m_clear{false};
};

// ------------------------------------------------------------------ Portal Calculator
class PortalCalculator final : public Module {
public:
    PortalCalculator() : Module("world.portalcalc", "Portal Calculator", "Shows where to build the matching portal in the Nether or the Overworld, for the spot you're standing on.",
                                Category::World, gate::Scope::OpSelf) {
        addHudStyle();
    }
    bool available() const override { return sdk::world::cameraReady(); }
    std::string unavailableReason() const override { return "waiting for the camera (join a world)"; }
    void onHud() override {
        if (!gate::allows(scope())) return;
        const auto me = sdk::localPlayer();
        const int dim = sdk::world::dimensionKind();
        const auto spot = logic::otherPortal(dim, me.pos.x, me.pos.z);
        if (!me.valid || !spot.ok) return;   // no portals to calculate in the End
        if (hudBegin(ImVec2(0.42f, 0.085f)))
            labelValue(dim == 0 ? "PORTAL IN THE NETHER" : "PORTAL IN THE OVERWORLD", std::format("X {}   Z {}", spot.x, spot.z),
                       dim == 0 ? ImVec4(0.863f, 0.165f, 0.133f, 1) : ImVec4(0.310f, 0.749f, 0.416f, 1));
        hudEnd();
    }
private:
    static void labelValue(const char* l, const std::string& v, const ImVec4& c) { hud::labelValue(l, v, c); }
};

// ------------------------------------------------------------------ Safe Walk
// Holds your sneak key for you while the block under your next steps is missing, so the game's own edge stop works the
// same on your client and in the in-game server.
std::atomic<uint64_t> g_edgeScans{0};
std::atomic<uint32_t> g_edgeMask{0};
std::atomic<float> g_edgeFeet{0};

bool noFloor(const std::string& block) {
    static constexpr const char* kThrough[] = { "minecraft:air", "minecraft:lava", "minecraft:flowing_lava", "minecraft:fire", "minecraft:soul_fire",
        "minecraft:short_grass", "minecraft:tall_grass", "minecraft:fern", "minecraft:large_fern", "minecraft:light_block", "minecraft:vine",
        "minecraft:torch", "minecraft:soul_torch", "minecraft:redstone_wire", "minecraft:structure_void" };
    for (const char* n : kThrough) if (block == n) return true;
    return false;
}

class SafeWalk final : public Module {
public:
    SafeWalk() : Module("move.safewalk", "Safe Walk", "Stops you walking off the edge of a block: it sneaks for you when the next step is a drop. Jump to go over the edge.",
                        Category::Movement, gate::Scope::OpSelf) {
        m_drop = &addInt("drop", "Smallest drop to stop at (blocks)", 2, 1, 10, "1 also stops you at single steps, so you can't walk down stairs.");
    }
    bool available() const override { return sdk::playerDataValid() && sdk::blocks::namesReady(); }
    std::string unavailableReason() const override { return "waiting for block names (move around in a world for a moment)"; }
    void onDisable() override { m_mask = 0; }
    void onPlayerTickInactive(sdk::PlayerTick&) override { m_mask = 0; }
    void onPlayerTick(sdk::PlayerTick& t) override {
        const sdk::StateVector* sv = t.stateVector();
        if (t.server() || t.offThread() || !gate::allows(scope()) || !sv || !t.onGround()) { m_mask = 0; return; }
        // Your feet, from your collision box: unlike your eye height it stays put while you sneak.
        float box[8]{};
        const void* bp = sdk::entt::component(t.registry(), t.entity(), sdk::entt::ids::AABBShape, 32);
        void* bs = sdk::blocks::blockSource(t);
        if (!bs || !bp || !sdk::entt::safeRead(bp, box, sizeof(box)) || std::abs(sv->pos.y - box[1]) > 3.f) { m_mask = 0; return; }
        const int top = (int)std::floor(box[1] - 0.05f), drop = *m_drop;
        const auto open = [&](float x, float z) {
            for (int i = 0; i < drop; ++i) {
                const std::string* n = sdk::blocks::name(sdk::blocks::getBlock(bs, { (int)std::floor(x), top - i, (int)std::floor(z) }));
                if (!n || !noFloor(*n)) return false;
            }
            return true;
        };
        const uint32_t m = logic::edges(open, sv->pos.x, sv->pos.z, sv->pos.x - sv->posPrev.x, sv->pos.z - sv->posPrev.z);
        m_mask = m;
        m_at = GetTickCount64();
        g_edgeMask = m;
        g_edgeFeet = box[1];
        ++g_edgeScans;
    }
    void onFrame() override {
        const uint64_t now = GetTickCount64();
        if (!gate::allows(scope()) || !input::gameplayFocus() || input::menuOpen()) { m_until = 0; return; }
        const uint32_t m = now - m_at < 250 ? m_mask.load() : 0;
        if (m) {
            const auto down = [](const char* action, int def) { return input::keyDown(gameoptions::key(action, def)) ? 1.f : 0.f; };
            const float fwd = down("forward", 'W') - down("back", 'S'), side = down("right", 'D') - down("left", 'A');
            const float yaw = sdk::localPlayer().yaw * 3.14159265f / 180.f;
            const bool keys = fwd != 0.f || side != 0.f;
            const float dx = keys ? -std::sin(yaw) * fwd - std::cos(yaw) * side : 0.f, dz = keys ? std::cos(yaw) * fwd - std::sin(yaw) * side : 0.f;
            if (logic::holdAtEdge(m, dx, dz)) m_until = now + 150;   // long enough to reach the game's next tick
        }
        if (now < m_until) {
            const int sneak = gameoptions::key("sneak", VK_SHIFT);
            input::gameinput::frameTweaks().hold(sneak > 0 && sneak < 256 ? sneak : VK_SHIFT);
        }
    }
private:
    int* m_drop;
    std::atomic<uint32_t> m_mask{0};
    std::atomic<uint64_t> m_at{0};
    uint64_t m_until = 0;
};

// ------------------------------------------------------------------ Hotbar Refill
class HotbarRefill final : public Module {
public:
    HotbarRefill() : Module("world.refill", "Hotbar Refill", "When the stack in your hand runs out, takes more of the same item from your inventory.", Category::World, gate::Scope::OpSelf) {
        m_tools = &addBool("tools", "Broken tools too", true, "Swaps in another tool of the same kind when yours breaks.");
    }
    bool available() const override { return sdk::gameplay::serverReady(); }
    std::string unavailableReason() const override { return "moving items isn't available (join one of your own worlds)"; }
    void onEnable() override { m_forget = true; }
    void onFrame() override {
        if (input::keyDown(gameoptions::key("drop", 'Q'))) m_droppedAt = GetTickCount64();
    }
    void onHostServerTick(sdk::PlayerTick& t) override {
        if (!gate::allows(scope()) || m_parity++ % 2 || t.offThread()) return;
        // In an inventory screen you move items yourself: start again afterwards.
        if (m_forget.exchange(false) || !(input::moveKeys() & input::keys::Playing)) { m_have = false; return; }
        namespace gp = sdk::gameplay;
        gp::Inventory now;
        if (!gp::readInventory(t, now) || now.selected < 0) { m_have = false; return; }
        if (m_have && m_was.selected == now.selected) {
            const auto was = m_was.slots[now.selected];
            const bool threw = GetTickCount64() - m_droppedAt < 700;   // you threw it away yourself
            if (!threw && (was.maxDamage == 0 || *m_tools) &&
                logic::usedUp(was.count, now.slots[now.selected].empty(), total(m_was, was.name), total(now, was.name))) {
                const int from = logic::refillSource(now.slots, was);
                if (from >= 0 && gate::allows(scope())) gp::swapSlots(t, from, now.selected);
                m_have = false;
                return;
            }
        }
        m_was = std::move(now);
        m_have = true;
    }
private:
    static int total(const sdk::gameplay::Inventory& inv, const std::string& name) {
        int n = 0;
        for (const auto& s : inv.slots) if (!s.empty() && s.name == name) n += s.count;
        if (!inv.offhand.empty() && inv.offhand.name == name) n += inv.offhand.count;
        return n;
    }
    bool* m_tools;
    std::atomic<bool> m_forget{false};
    std::atomic<uint64_t> m_droppedAt{0};
    uint32_t m_parity = 0;
    bool m_have = false;
    sdk::gameplay::Inventory m_was;
};

} // namespace

SafeWalkScan safeWalkScan() { return { g_edgeScans.load(), g_edgeMask.load(), g_edgeFeet.load() }; }

void addSafeWalk(std::vector<std::unique_ptr<Module>>& v) { v.push_back(std::make_unique<SafeWalk>()); }
void addPathTrail(std::vector<std::unique_ptr<Module>>& v) { v.push_back(std::make_unique<PathTrail>()); }
void addExploreWorld(std::vector<std::unique_ptr<Module>>& v) {
    v.push_back(std::make_unique<PortalCalculator>());
    v.push_back(std::make_unique<HotbarRefill>());
}

} // namespace pc::features
