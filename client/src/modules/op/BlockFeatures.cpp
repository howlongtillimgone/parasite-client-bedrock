// Features that read blocks or act through your own GameMode, in your own worlds only:
// X-Ray (ore and container finder, self), Nuker (self) and Kill Aura (mobs, solo).
// Nuker and Kill Aura act on the in-game server's own GameMode for your player, so the world updates normally.
#include "pch.hpp"
#include "modules/Registry.hpp"
#include "core/Log.hpp"
#include "gate/ModeGate.hpp"
#include "input/Input.hpp"
#include "sdk/Blocks.hpp"
#include "sdk/Entt.hpp"
#include "sdk/World.hpp"
#include "ui/Theme.hpp"

namespace pc::features {
namespace {

using sdk::blocks::BlockPos;

bool endsWith(const std::string& s, const char* suf) {
    const size_t n = strlen(suf);
    return s.size() >= n && s.compare(s.size() - n, n, suf) == 0;
}

// ------------------------------------------------------------------ X-Ray
enum class Find : int { Diamond, Emerald, Gold, Iron, Redstone, Lapis, Common, Debris, Container, Spawner, Count };

int classify(const std::string& n) {
    if (n.find("diamond_ore") != std::string::npos) return (int)Find::Diamond;
    if (n.find("emerald_ore") != std::string::npos) return (int)Find::Emerald;
    if (n.find("gold_ore") != std::string::npos) return (int)Find::Gold;
    if (n.find("iron_ore") != std::string::npos) return (int)Find::Iron;
    if (n.find("redstone_ore") != std::string::npos) return (int)Find::Redstone;
    if (n.find("lapis_ore") != std::string::npos) return (int)Find::Lapis;
    if (n == "minecraft:ancient_debris") return (int)Find::Debris;
    if (endsWith(n, "_ore")) return (int)Find::Common;   // coal, copper, quartz
    if (endsWith(n, "chest") || n == "minecraft:barrel" || endsWith(n, "shulker_box")) return (int)Find::Container;
    if (n == "minecraft:mob_spawner" || n == "minecraft:trial_spawner") return (int)Find::Spawner;
    return -1;
}

class XRay final : public Module {
public:
    XRay() : Module("vision.xray", "X-Ray", "Outlines ores, chests and spawners around you, through walls.", Category::Vision, gate::Scope::OpSelf) {
        m_radius = &addInt("radius", "Search radius", 16, 6, 32);
        m_max = &addInt("max", "Most outlines shown", 150, 20, 600);
        const char* names[] = { "Diamond", "Emerald", "Gold", "Iron", "Redstone", "Lapis", "Coal, copper & quartz", "Ancient debris", "Chests & barrels", "Spawners" };
        const ImVec4 cols[] = { {0.3f,0.95f,1,1}, {0.2f,0.95f,0.35f,1}, {1,0.85f,0.2f,1}, {0.85f,0.7f,0.55f,1}, {1,0.2f,0.2f,1},
                                {0.25f,0.4f,1,1}, {0.6f,0.6f,0.62f,1}, {0.65f,0.35f,0.9f,1}, {1,0.6f,0.2f,1}, {0.95f,0.3f,0.85f,1} };
        const bool defOn[] = { true, true, true, false, false, false, false, true, true, true };
        for (int i = 0; i < (int)Find::Count; ++i) {
            m_on[i] = &addBool(std::format("on{}", i).c_str(), names[i], defOn[i]);
            m_col[i] = cols[i];
        }
    }
    bool available() const override { return sdk::playerDataValid() && sdk::world::cameraReady(); }
    std::string unavailableReason() const override { return "waiting for your player and the camera (join a world)"; }
    void onDisable() override {
        { std::lock_guard lock(m_mutex); m_found.clear(); }
        m_restart = true;   // the game thread resets its own scan state
    }

    void onPlayerTick(sdk::PlayerTick& t) override {
        if (!gate::allows(scope())) return;
        if (m_restart.exchange(false)) { m_cursor = -1; m_scan.clear(); }
        void* bs = sdk::blocks::blockSource(t);
        sdk::StateVector* sv = t.stateVector();
        if (!bs || !sv) return;
        const int r = *m_radius;
        if (m_cursor < 0) {   // start a sweep around where you are now
            m_cx = (int)std::floor(sv->pos.x); m_cy = (int)std::floor(sv->pos.y - 1.62f); m_cz = (int)std::floor(sv->pos.z);
            m_r = r; m_cursor = 0; m_scan.clear();
        }
        const int side = 2 * m_r + 1;
        const long total = (long)side * side * side;
        int budget = 6000;
        while (budget-- > 0 && m_cursor < total) {
            const long i = m_cursor++;
            const BlockPos p{ m_cx - m_r + (int)(i % side), m_cy - m_r + (int)((i / side) % side), m_cz - m_r + (int)(i / ((long)side * side)) };
            const void* b = sdk::blocks::getBlock(bs, p);
            const std::string* n = sdk::blocks::name(b);
            if (!n) continue;
            const int k = classify(*n);
            if (k >= 0) m_scan.push_back({ p, k });
        }
        if (m_cursor >= total) {
            std::lock_guard lock(m_mutex);
            m_found.swap(m_scan);
            m_cursor = -1;
        }
    }

    void onHud() override {
        if (!gate::allows(scope())) return;
        std::vector<Hit> found;
        { std::lock_guard lock(m_mutex); found = m_found; }
        const auto me = sdk::localPlayer();
        auto dist2 = [&](const Hit& h) { const float dx = h.p.x + 0.5f - me.pos.x, dy = h.p.y + 0.5f - me.pos.y, dz = h.p.z + 0.5f - me.pos.z; return dx * dx + dy * dy + dz * dz; };
        std::sort(found.begin(), found.end(), [&](const Hit& a, const Hit& b) { return dist2(a) < dist2(b); });
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        int shown = 0;
        for (const auto& h : found) {
            if (!*m_on[h.kind]) continue;
            if (shown++ >= *m_max) break;
            ImVec2 a, b;
            if (!sdk::world::projectBox({ (float)h.p.x, (float)h.p.y, (float)h.p.z }, { h.p.x + 1.f, h.p.y + 1.f, h.p.z + 1.f }, a, b)) continue;
            const ImU32 c = ImGui::GetColorU32(m_col[h.kind]);
            dl->AddRect(ImVec2(a.x - 1, a.y - 1), ImVec2(b.x + 1, b.y + 1), IM_COL32(0, 0, 0, 120), 0.f, 0, 3.f);
            dl->AddRect(a, b, c, 0.f, 0, 1.6f);
        }
    }
private:
    struct Hit { BlockPos p; int kind; };
    int* m_radius; int* m_max;
    bool* m_on[(int)Find::Count]{};
    ImVec4 m_col[(int)Find::Count]{};
    std::mutex m_mutex;
    std::vector<Hit> m_found, m_scan;
    long m_cursor = -1;
    int m_cx = 0, m_cy = 0, m_cz = 0, m_r = 16;
    std::atomic<bool> m_restart{false};
};

// ------------------------------------------------------------------ Nuker
bool unbreakable(const std::string& n) {
    static const char* skip[] = {
        "minecraft:air", "minecraft:cave_air", "minecraft:void_air", "minecraft:bedrock", "minecraft:barrier",
        "minecraft:command_block", "minecraft:chain_command_block", "minecraft:repeating_command_block",
        "minecraft:structure_block", "minecraft:structure_void", "minecraft:jigsaw", "minecraft:end_portal_frame",
        "minecraft:end_portal", "minecraft:portal", "minecraft:end_gateway", "minecraft:water", "minecraft:flowing_water",
        "minecraft:lava", "minecraft:flowing_lava", "minecraft:allow", "minecraft:deny", "minecraft:border_block",
        "minecraft:reinforced_deepslate", "minecraft:light_block" };
    for (const char* s : skip) if (n == s) return true;
    return n.rfind("minecraft:light_block", 0) == 0;
}

class Nuker final : public Module {
public:
    Nuker() : Module("world.nuker", "Nuker", "Breaks the blocks around you, a few per tick. Never touches bedrock, liquids, portals or command blocks.",
                     Category::World, gate::Scope::OpSelf) {
        m_radius = &addInt("radius", "Radius", 3, 1, 5);
        m_perTick = &addInt("pertick", "Blocks per tick", 4, 1, 20);
        m_floor = &addBool("floor", "Keep the floor under you", true);
    }
    bool available() const override { return sdk::playerDataValid() && sdk::blocks::namesReady(); }
    std::string unavailableReason() const override {
        return sdk::playerDataValid() ? "block names not learned yet - switch on X-Ray for a moment in a world" : "waiting for your player's game data (join a world)";
    }
    void onHostServerTick(sdk::PlayerTick& t) override {
        if (!gate::allows(scope()) || m_tickParity++ % 2) return;   // the host tick runs twice per server tick
        void* gm = sdk::blocks::gameMode(t.actor());
        void* bs = sdk::blocks::blockSource(t);
        sdk::StateVector* sv = t.stateVector();
        if (!gm || !bs || !sv) { if (!m_warned) { m_warned = true; log::warn("Nuker: your server-side GameMode or blocks aren't available"); } return; }
        const int r = *m_radius;
        const int fx = (int)std::floor(sv->pos.x), fy = (int)std::floor(sv->pos.y - 1.62f), fz = (int)std::floor(sv->pos.z);
        int done = 0;
        for (int dy = r; dy >= -r && done < *m_perTick; --dy) {   // top down
            if (*m_floor && dy < 0) break;
            for (int dx = -r; dx <= r && done < *m_perTick; ++dx)
                for (int dz = -r; dz <= r && done < *m_perTick; ++dz) {
                    if (dx * dx + dy * dy + dz * dz > r * r + 1) continue;
                    const BlockPos p{ fx + dx, fy + dy, fz + dz };
                    const std::string* n = sdk::blocks::name(sdk::blocks::getBlock(bs, p));
                    if (!n || unbreakable(*n)) continue;
                    if (sdk::blocks::destroyBlock(gm, p, 1)) ++done;
                }
        }
    }
private:
    int* m_radius; int* m_perTick; bool* m_floor;
    uint32_t m_tickParity = 0;
    bool m_warned = false;
};

// ------------------------------------------------------------------ Kill Aura (mobs only)
class KillAura final : public Module {
public:
    KillAura() : Module("combat.killaura", "Kill Aura", "Automatically hits the nearest hostile mob in range. Mobs only, never players; only while you're alone in your world.",
                        Category::Combat, gate::Scope::OpSolo) {
        m_range = &addFloat("range", "Range", 4.5f, 2.f, 6.f, "%.1f blocks");
        m_rate = &addInt("rate", "Hits per second", 5, 1, 10);
        m_animals = &addBool("animals", "Also animals", false);
    }
    bool available() const override { return sdk::playerDataValid(); }
    std::string unavailableReason() const override { return "waiting for your player's game data (join a world)"; }
    void onHostServerTick(sdk::PlayerTick& t) override {
        if (!gate::allows(scope()) || m_tickParity++ % 2) return;   // once per server tick
        if (++m_ticks < 20 / std::max(1, *m_rate)) return;
        m_ticks = 0;
        void* gm = sdk::blocks::gameMode(t.actor());
        sdk::StateVector* me = t.stateVector();
        if (!gm || !me) return;
        const uintptr_t reg = t.registry();
        const uintptr_t typePool = sdk::entt::findPool(reg, sdk::entt::typeId("ActorTypeComponent"));
        const uintptr_t svPool = sdk::entt::findPool(reg, sdk::entt::ids::StateVector);
        const uintptr_t ownerPool = sdk::entt::findPool(reg, sdk::entt::ids::ActorOwner);
        const uintptr_t deadPool = sdk::entt::findPool(reg, sdk::entt::typeId("IsDeadFlagComponent"));
        if (!typePool || !svPool || !ownerPool) return;
        static uint32_t ids[1024];
        const int n = sdk::entt::entities(typePool, ids, 1024);
        float best = *m_range * *m_range;
        uintptr_t target = 0;
        sdk::Vec3 targetPos{};
        for (int i = 0; i < n; ++i) {
            const uint32_t e = ids[i];
            if (e == t.entity() || (deadPool && sdk::entt::contains(deadPool, e))) continue;
            uint32_t type = 0;
            if (!sdk::entt::safeRead(sdk::entt::get(typePool, e, 4), &type, 4)) continue;
            const bool hostile = (type & 0xB00) == 0xB00, animal = (type & 0x1300) == 0x1300;
            if (type == 0x13F || !(hostile || (*m_animals && animal))) continue;   // never players
            sdk::StateVector sv{};
            if (!sdk::entt::safeRead(sdk::entt::get(svPool, e, sizeof(sv)), &sv, sizeof(sv))) continue;
            const float dx = sv.pos.x - me->pos.x, dy = sv.pos.y - (me->pos.y - 1.0f), dz = sv.pos.z - me->pos.z;
            const float d2 = dx * dx + dy * dy + dz * dz;
            if (d2 >= best) continue;
            uintptr_t actor = 0;
            if (!sdk::entt::safeRead(sdk::entt::get(ownerPool, e, 8), &actor, 8) || !actor) continue;
            best = d2; target = actor; targetPos = sv.pos;
        }
        if (target) sdk::blocks::attack(gm, target, targetPos);
    }
private:
    float* m_range; int* m_rate; bool* m_animals;
    uint32_t m_tickParity = 0;
    int m_ticks = 0;
};

} // namespace

std::unique_ptr<Module> makeXRay() { return std::make_unique<XRay>(); }
std::unique_ptr<Module> makeNuker() { return std::make_unique<Nuker>(); }
std::unique_ptr<Module> makeKillAura() { return std::make_unique<KillAura>(); }

} // namespace pc::features
