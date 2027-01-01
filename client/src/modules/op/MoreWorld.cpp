// Extra world and combat for your own worlds: vein miner, tower, auto potion, tunneller (self), trigger bot (solo).
// Actions run on the in-game server's tick for your player. Every one checks the gate again.
#include "pch.hpp"
#include "modules/Registry.hpp"
#include "modules/FeatureLogic.hpp"
#include "gate/ModeGate.hpp"
#include "input/Input.hpp"
#include "sdk/Blocks.hpp"
#include "sdk/Entt.hpp"
#include "sdk/GameData.hpp"
#include "sdk/Gameplay.hpp"
#include "sdk/Stats.hpp"
#include "sdk/World.hpp"

#include <queue>
#include <set>
#include <tuple>

namespace pc::features {
namespace {
namespace gp = sdk::gameplay;
using sdk::blocks::BlockPos;

bool unbreakable(const std::string& n) {
    static const char* skip[] = {
        "minecraft:air", "minecraft:cave_air", "minecraft:void_air", "minecraft:bedrock", "minecraft:barrier",
        "minecraft:command_block", "minecraft:water", "minecraft:lava", "minecraft:portal", "minecraft:end_portal" };
    for (const char* s : skip) if (n == s) return true;
    return false;
}

bool passable(const std::string& block) {
    return block == "minecraft:air" || block.find("water") != std::string::npos || block.find("lava") != std::string::npos ||
           block == "minecraft:short_grass" || block == "minecraft:tall_grass";
}

bool placeable(const std::string& item) {
    if (item.empty()) return false;
    static const char* kNot[] = { "bucket", "sword", "pickaxe", "axe", "shovel", "hoe", "bow", "potion", "food" };
    for (const char* n : kNot) if (item.find(n) != std::string::npos) return false;
    return true;
}

class VeinMiner final : public Module {
public:
    VeinMiner() : Module("world.veinminer", "Vein Miner", "When you mine an ore, also breaks the connected ores of the same kind.",
                         Category::World, gate::Scope::OpSelf) {
        m_max = &addInt("max", "Most extra blocks", 12, 1, 32);
    }
    bool available() const override { return sdk::playerDataValid() && sdk::blocks::namesReady(); }
    std::string unavailableReason() const override { return "waiting for block names (move around in a world for a moment)"; }
    void onFrame() override {
        const auto s = sdk::stats::get();
        const bool mining = input::gameplayFocus() && !input::menuOpen() && input::keyDown(VK_LBUTTON) && s.lookType == 0;
        std::lock_guard lock(m_mutex);
        m_mining = mining;
        if (mining) m_pos = { s.lookPos[0], s.lookPos[1], s.lookPos[2] };
    }
    void onHostServerTick(sdk::PlayerTick& t) override {
        if (!gate::allows(scope()) || m_parity++ % 2 || t.offThread()) return;
        bool mining; BlockPos pos;
        { std::lock_guard lock(m_mutex); mining = m_mining; pos = m_pos; }
        if (!mining) return;
        void* gm = sdk::blocks::gameMode(t.actor());
        void* bs = sdk::blocks::blockSource(t);
        if (!gm || !bs) return;
        const std::string* start = sdk::blocks::name(sdk::blocks::getBlock(bs, pos));
        if (!start || !logic::oreBlock(*start)) return;
        const std::string want = *start;
        std::queue<BlockPos> q;
        std::set<std::tuple<int, int, int>> seen;
        q.push(pos);
        seen.insert({ pos.x, pos.y, pos.z });
        int done = 0;
        static constexpr int kN[6][3] = { {1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1} };
        while (!q.empty() && done < *m_max) {
            const BlockPos p = q.front(); q.pop();
            if (!(p.x == pos.x && p.y == pos.y && p.z == pos.z)) {
                if (sdk::blocks::destroyBlock(gm, p, 1)) ++done;
            }
            for (const auto& d : kN) {
                BlockPos n{ p.x + d[0], p.y + d[1], p.z + d[2] };
                if (!seen.insert({ n.x, n.y, n.z }).second) continue;
                const std::string* name = sdk::blocks::name(sdk::blocks::getBlock(bs, n));
                if (name && logic::sameVein(want, *name)) q.push(n);
            }
        }
    }
private:
    int* m_max;
    std::mutex m_mutex;
    bool m_mining = false;
    BlockPos m_pos{};
    uint32_t m_parity = 0;
};

class Tower final : public Module {
public:
    Tower() : Module("world.tower", "Tower", "Places the block you're holding under you while you jump, so you can tower straight up. Hold a block.",
                     Category::World, gate::Scope::OpSelf) {}
    bool available() const override { return gp::serverReady(); }
    std::string unavailableReason() const override { return "placing blocks isn't available (join one of your own worlds)"; }
    void onHostServerTick(sdk::PlayerTick& t) override {
        if (!gate::allows(scope()) || m_parity++ % 2 || t.offThread()) return;
        if (!(input::moveKeys() & input::keys::Jump) || !(input::moveKeys() & input::keys::Playing)) return;
        void* bs = sdk::blocks::blockSource(t);
        sdk::StateVector* sv = t.stateVector();
        if (!bs || !sv) return;
        const int fx = (int)std::floor(sv->pos.x), fz = (int)std::floor(sv->pos.z);
        const int feet = (int)std::floor(sv->pos.y - 1.62f + 0.001f);
        const BlockPos p{ fx, feet - 1, fz };
        const std::string* below = sdk::blocks::name(sdk::blocks::getBlock(bs, p));
        if (!below || !passable(*below)) return;
        gp::Inventory inv;
        if (!gp::readInventory(t, inv) || inv.selected < 0) return;
        if (inv.slots[inv.selected].empty() || !placeable(inv.slots[inv.selected].name)) return;
        static constexpr int kN[5][4] = { { 0, -1, 0, 1 }, { -1, 0, 0, 5 }, { 1, 0, 0, 4 }, { 0, 0, -1, 3 }, { 0, 0, 1, 2 } };
        for (const auto& n : kN) {
            const BlockPos q{ p.x + n[0], p.y + n[1], p.z + n[2] };
            const std::string* nb = sdk::blocks::name(sdk::blocks::getBlock(bs, q));
            if (!nb || passable(*nb)) continue;
            gp::placeBlock(t, q, (uint8_t)n[3]);
            return;
        }
    }
private:
    uint32_t m_parity = 0;
};

class AutoPotion final : public Module {
public:
    AutoPotion() : Module("world.autopotion", "Auto Potion", "Drinks a potion from your hotbar when your health is low, then goes back to your slot.",
                          Category::World, gate::Scope::OpSelf) {
        m_health = &addInt("health", "Drink at or below health", 10, 1, 19);
    }
    bool available() const override { return gp::serverReady(); }
    std::string unavailableReason() const override { return "drinking isn't available on this game version"; }
    void onHostServerTick(sdk::PlayerTick& t) override {
        if (!gate::allows(scope()) || m_parity++ % 2 || t.offThread() || ++m_ticks < 20) return;
        const auto s = sdk::stats::get();
        if (!s.attributes || s.health > *m_health) return;
        m_ticks = 0;
        gp::Inventory inv;
        if (!gp::readInventory(t, inv)) return;
        for (int k = 0; k < 9; ++k) {
            if (inv.slots[k].empty() || !logic::drinkablePotion(inv.slots[k].name)) continue;
            if (!gp::eatSlot(t, k)) m_ticks = -40;
            return;
        }
    }
private:
    int* m_health;
    uint32_t m_parity = 0;
    int m_ticks = 0;
};

class Tunneller final : public Module {
public:
    Tunneller() : Module("world.tunneller", "Tunneller", "Breaks a two-block-high tunnel in the direction you're facing, a few blocks at a time.",
                         Category::World, gate::Scope::OpSelf) {
        m_depth = &addInt("depth", "How far ahead", 3, 1, 6);
        m_per = &addInt("per", "Blocks per tick", 2, 1, 6);
    }
    bool available() const override { return sdk::playerDataValid() && sdk::blocks::namesReady(); }
    std::string unavailableReason() const override { return "waiting for block names (move around in a world for a moment)"; }
    void onHostServerTick(sdk::PlayerTick& t) override {
        if (!gate::allows(scope()) || m_parity++ % 2 || t.offThread()) return;
        void* gm = sdk::blocks::gameMode(t.actor());
        void* bs = sdk::blocks::blockSource(t);
        sdk::StateVector* sv = t.stateVector();
        sdk::Rotation* rot = t.rotation();
        if (!gm || !bs || !sv || !rot) return;
        int dx = 0, dz = 0;
        logic::facingStep(logic::facing4(rot->yaw), dx, dz);
        const int fx = (int)std::floor(sv->pos.x), fy = (int)std::floor(sv->pos.y - 1.62f), fz = (int)std::floor(sv->pos.z);
        int done = 0;
        for (int i = 1; i <= *m_depth && done < *m_per; ++i) {
            for (int h = 0; h < 2 && done < *m_per; ++h) {
                const BlockPos p{ fx + dx * i, fy + h, fz + dz * i };
                const std::string* n = sdk::blocks::name(sdk::blocks::getBlock(bs, p));
                if (!n || unbreakable(*n)) continue;
                if (sdk::blocks::destroyBlock(gm, p, 1)) ++done;
            }
        }
    }
private:
    int *m_depth, *m_per;
    uint32_t m_parity = 0;
};

class TriggerBot final : public Module {
public:
    TriggerBot() : Module("combat.trigger", "Trigger Bot", "Hits a hostile mob when your crosshair is on it. Mobs only, never players; only while you're alone in your world.",
                          Category::Combat, gate::Scope::OpSolo) {
        m_range = &addFloat("range", "Range", 4.f, 2.f, 6.f, "%.1f blocks");
        m_rate = &addInt("rate", "Hits per second", 6, 1, 10);
    }
    bool available() const override { return sdk::playerDataValid(); }
    std::string unavailableReason() const override { return "waiting for your player's game data (join a world)"; }
    void onHostServerTick(sdk::PlayerTick& t) override {
        if (!gate::allows(scope()) || m_parity++ % 2) return;
        if (++m_ticks < 20 / std::max(1, *m_rate)) return;
        const auto s = sdk::stats::get();
        if (s.lookType != 1 || !s.lookEntity) return;
        sdk::Vec3 want{};
        bool saw = false;
        for (const auto& e : sdk::world::entities())
            if (e.id == s.lookEntity && e.kind == sdk::world::EntityKind::Hostile) { want = e.pos; saw = true; break; }
        if (!saw) return;
        m_ticks = 0;
        void* gm = sdk::blocks::gameMode(t.actor());
        sdk::StateVector* me = t.stateVector();
        if (!gm || !me) return;
        const uintptr_t typePool = sdk::entt::findPool(t.registry(), sdk::entt::typeId("ActorTypeComponent"));
        const uintptr_t svPool = sdk::entt::findPool(t.registry(), sdk::entt::ids::StateVector);
        const uintptr_t ownerPool = sdk::entt::findPool(t.registry(), sdk::entt::ids::ActorOwner);
        if (!typePool || !svPool || !ownerPool) return;
        static uint32_t ids[1024];
        const int n = sdk::entt::entities(typePool, ids, 1024);
        uintptr_t target = 0;
        sdk::Vec3 targetPos{};
        float best = 1.6f * 1.6f;
        for (int i = 0; i < n; ++i) {
            const uint32_t e = ids[i];
            if (e == t.entity()) continue;
            uint32_t type = 0;
            if (!sdk::entt::safeRead(sdk::entt::get(typePool, e, 4), &type, 4)) continue;
            if (type == 0x13F || (type & 0xB00) != 0xB00) continue;   // never players; hostile only
            sdk::StateVector sv{};
            if (!sdk::entt::safeRead(sdk::entt::get(svPool, e, sizeof(sv)), &sv, sizeof(sv))) continue;
            const float dx = sv.pos.x - want.x, dy = sv.pos.y - want.y, dz = sv.pos.z - want.z;
            const float d2 = dx * dx + dy * dy + dz * dz;
            if (d2 >= best) continue;
            const float mx = sv.pos.x - me->pos.x, my = sv.pos.y - (me->pos.y - 1.0f), mz = sv.pos.z - me->pos.z;
            if (!logic::triggerInRange(std::sqrt(mx * mx + my * my + mz * mz), *m_range)) continue;
            uintptr_t actor = 0;
            if (!sdk::entt::safeRead(sdk::entt::get(ownerPool, e, 8), &actor, 8) || !actor) continue;
            best = d2; target = actor; targetPos = sv.pos;
        }
        if (target) sdk::blocks::attack(gm, target, targetPos);
    }
private:
    float* m_range; int* m_rate;
    uint32_t m_parity = 0;
    int m_ticks = 0;
};

} // namespace

void addMoreWorld(std::vector<std::unique_ptr<Module>>& v) {
    v.push_back(std::make_unique<VeinMiner>());
    v.push_back(std::make_unique<Tower>());
    v.push_back(std::make_unique<AutoPotion>());
    v.push_back(std::make_unique<Tunneller>());
    v.push_back(std::make_unique<TriggerBot>());
}

} // namespace pc::features
