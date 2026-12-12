// Building, survival and camera features for your own worlds (tools/re/FINDINGS-4-*.md):
// Scaffold, Fast Place, Auto Tool, Auto Eat, Auto Armour and Freecam (self), No Knockback and Auto Totem (alone only).
// Server-side actions run inside the in-game server's tick for your player, through the calls the server itself makes
// for your inputs; every one checks the gate again on the game thread.
#include "pch.hpp"
#include "modules/Registry.hpp"
#include "modules/ModuleManager.hpp"
#include "gate/ModeGate.hpp"
#include "core/GameOptions.hpp"
#include "core/Log.hpp"
#include "input/GameInputBlock.hpp"
#include "input/Input.hpp"
#include "sdk/Camera.hpp"
#include "sdk/Gameplay.hpp"
#include "sdk/Render.hpp"
#include "sdk/Stats.hpp"
#include "ui/Theme.hpp"

namespace pc::features {
namespace {
namespace gp = sdk::gameplay;
using sdk::blocks::BlockPos;

bool contains(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }

// Items that do something else when used on a block (light fires, pour, till, strip, spawn...): never placed by Scaffold.
bool placeable(const std::string& item) {
    static const char* kNot[] = { "bucket", "flint_and_steel", "fire_charge", "spawn_egg", "bone_meal", "_hoe", "_shovel", "_axe", "_sword", "shears",
        "boat", "minecart", "armor_stand", "lead", "name_tag", "egg", "snowball", "potion", "bow", "trident", "ender_pearl", "ender_eye", "end_crystal",
        "firework", "bottle", "book", "map", "compass", "clock", "fishing_rod", "_on_a_stick", "brush", "spyglass", "horn", "totem", "_helmet",
        "_chestplate", "_leggings", "_boots", "elytra", "shield", "bundle", "honeycomb", "dye", "ink_sac", "wind_charge", "mace", "arrow", "stick" };
    if (item.empty()) return false;
    for (const char* n : kNot) if (contains(item, n)) return false;
    return true;
}

bool passable(const std::string& block) {
    return block == "minecraft:air" || contains(block, "water") || contains(block, "lava") || block == "minecraft:fire" ||
           block == "minecraft:short_grass" || block == "minecraft:tall_grass" || block == "minecraft:light_block";
}

// ------------------------------------------------------------------ Scaffold
class Scaffold final : public Module {
public:
    Scaffold() : Module("world.scaffold", "Scaffold", "Places the block you're holding under your feet as you walk, so you never step into the air. Hold a block.",
                        Category::World, gate::Scope::OpSelf) {
        m_sneak = &addBool("sneak", "Pause while sneaking", true);
    }
    bool available() const override { return gp::serverReady(); }
    std::string unavailableReason() const override { return "placing blocks isn't available (join one of your own worlds)"; }
    void onHostServerTick(sdk::PlayerTick& t) override {
        if (!gate::allows(scope()) || m_parity++ % 2 || t.offThread()) return;
        if (*m_sneak && (input::moveKeys() & input::keys::Sneak)) return;
        if (m_cool > 0) { --m_cool; return; }
        void* bs = sdk::blocks::blockSource(t);
        sdk::StateVector* sv = t.stateVector();
        if (!bs || !sv) return;
        const int fx = (int)std::floor(sv->pos.x), fz = (int)std::floor(sv->pos.z);
        const int feet = (int)std::floor(sv->pos.y - 1.62f + 0.001f);
        const BlockPos p{ fx, feet - 1, fz };
        const std::string* below = sdk::blocks::name(sdk::blocks::getBlock(bs, p));
        if (!sdk::blocks::namesReady()) {   // learn block names from what's around (two different types are enough)
            sdk::blocks::name(sdk::blocks::getBlock(bs, { fx, feet - 2, fz }));
            sdk::blocks::name(sdk::blocks::getBlock(bs, { fx, feet, fz }));
            return;
        }
        if (!below || !passable(*below) || below->find("water") != std::string::npos) return;
        gp::Inventory inv;
        if (!gp::readInventory(t, inv) || inv.selected < 0) return;
        const auto& held = inv.slots[inv.selected];
        if (held.empty() || !placeable(held.name)) return;
        // Against a solid neighbour: below first, then the four sides (face = the side of the neighbour facing us).
        static constexpr int kN[5][4] = { { 0, -1, 0, 1 }, { -1, 0, 0, 5 }, { 1, 0, 0, 4 }, { 0, 0, -1, 3 }, { 0, 0, 1, 2 } };
        for (const auto& n : kN) {
            const BlockPos q{ p.x + n[0], p.y + n[1], p.z + n[2] };
            const std::string* nb = sdk::blocks::name(sdk::blocks::getBlock(bs, q));
            if (!nb || passable(*nb)) continue;
            if (gp::placeBlock(t, q, (uint8_t)n[3])) { m_fails = 0; return; }
            if (++m_fails >= 10) { m_fails = 0; m_cool = 40; }   // the game keeps saying no: wait 2 seconds
            return;
        }
    }
private:
    bool* m_sneak;
    uint32_t m_parity = 0;
    int m_fails = 0, m_cool = 0;
};

// ------------------------------------------------------------------ Fast Place
class FastPlace final : public Module {
public:
    FastPlace() : Module("world.fastplace", "Fast Place", "Holding right-click places blocks without the game's wait between them.", Category::World, gate::Scope::OpSelf) {
        m_delay = &addInt("delay", "Wait between blocks (%)", 0, 0, 100, "Percent of the game's own wait; 0 = none.");
    }
    bool available() const override { return gp::fastPlaceReady(); }
    std::string unavailableReason() const override { return "the block-placing hook isn't available on this game version"; }
    void onFrame() override { gp::setPlaceDelayScale(*m_delay / 100.f); }
    void onDisable() override { gp::setPlaceDelayScale(-1.f); }
    void onPause() override { gp::setPlaceDelayScale(-1.f); }
private:
    int* m_delay;
};

// ------------------------------------------------------------------ Auto Tool
class AutoTool final : public Module {
public:
    AutoTool() : Module("world.autotool", "Auto Tool", "Switches to the best tool in your hotbar for the block you're mining, using the game's own mining speeds.",
                        Category::World, gate::Scope::OpSelf) {
        m_back = &addBool("back", "Switch back when you stop", true);
    }
    bool available() const override { return gp::serverReady(); }
    std::string unavailableReason() const override { return "switching slots isn't available (join one of your own worlds)"; }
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
        gp::Inventory inv;
        if (!mining) {
            if (m_prev >= 0 && ++m_idle > 6) {   // stopped mining for a moment
                if (*m_back && gp::readInventory(t, inv) && inv.selected == m_switched) gp::selectSlot(t, m_prev);
                m_prev = m_switched = -1;
            }
            return;
        }
        m_idle = 0;
        void* bs = sdk::blocks::blockSource(t);
        if (!bs || !gp::readInventory(t, inv)) return;
        const int best = gp::bestToolSlot(t, sdk::blocks::getBlock(bs, pos), inv.selected);
        if (best < 0) return;
        if (m_prev < 0) m_prev = inv.selected;
        if (gp::selectSlot(t, best)) m_switched = best;
    }
    void onDisable() override { m_prev = m_switched = -1; }
private:
    bool* m_back;
    std::mutex m_mutex;
    bool m_mining = false;
    BlockPos m_pos{};
    uint32_t m_parity = 0;
    int m_prev = -1, m_switched = -1, m_idle = 0;
};

// ------------------------------------------------------------------ No Knockback (alone only)
class NoKnockback final : public Module {
public:
    NoKnockback() : Module("combat.noknockback", "No Knockback", "Hits don't push you back. Only while you're alone in your world.", Category::Combat, gate::Scope::OpSolo) {
        m_keep = &addInt("keep", "Knockback kept (%)", 0, 0, 100, "0 = none at all.");
    }
    bool available() const override { return gp::knockbackReady(); }
    std::string unavailableReason() const override { return "the knockback hook isn't available on this game version"; }
    void onFrame() override { gp::setKnockbackKept(*m_keep / 100.f); }
    void onDisable() override { gp::setKnockbackKept(-1.f); }
    void onPause() override { gp::setKnockbackKept(-1.f); }
private:
    int* m_keep;
};

// ------------------------------------------------------------------ Auto Totem (alone only)
class AutoTotem final : public Module {
public:
    AutoTotem() : Module("combat.autototem", "Auto Totem", "Keeps a Totem of Undying in your offhand, from your inventory. Only while you're alone in your world.",
                         Category::Combat, gate::Scope::OpSolo) {
        m_health = &addInt("health", "Only at or below health", 20, 1, 20, "20 = always keep a totem in your offhand.");
    }
    bool available() const override { return gp::serverReady(); }
    std::string unavailableReason() const override { return "moving items isn't available (join one of your own worlds)"; }
    void onHostServerTick(sdk::PlayerTick& t) override {
        if (!gate::allows(scope()) || m_parity++ % 2 || t.offThread() || ++m_ticks < 5) return;
        m_ticks = 0;
        const auto s = sdk::stats::get();
        if (*m_health < 20 && (!s.attributes || s.health > *m_health)) return;
        gp::Inventory inv;
        if (!gp::readInventory(t, inv) || inv.offhand.name == "minecraft:totem_of_undying") return;
        for (int k = 0; k < 36; ++k)
            if (inv.slots[k].name == "minecraft:totem_of_undying") { gp::swapToOffhand(t, k); return; }
    }
private:
    int* m_health;
    uint32_t m_parity = 0;
    int m_ticks = 0;
};

// ------------------------------------------------------------------ Auto Eat
int foodRank(const std::string& n, bool golden) {
    static const char* kGood[] = { "golden_carrot", "cooked_beef", "cooked_porkchop", "cooked_mutton", "cooked_salmon", "rabbit_stew", "cooked_chicken",
        "cooked_rabbit", "cooked_cod", "mushroom_stew", "beetroot_soup", "baked_potato", "bread", "pumpkin_pie", "apple", "carrot", "beef", "porkchop",
        "mutton", "rabbit", "melon_slice", "sweet_berries", "glow_berries", "cookie", "dried_kelp", "honey_bottle", "potato", "beetroot", "salmon", "cod" };
    if (golden && (n == "minecraft:golden_apple" || n == "minecraft:enchanted_golden_apple")) return 1;
    for (int i = 0; i < (int)std::size(kGood); ++i) if (n == std::string("minecraft:") + kGood[i]) return 2 + i;
    return -1;   // not food we'd pick (rotten flesh, spider eyes, raw chicken, pufferfish, chorus fruit...)
}

class AutoEat final : public Module {
public:
    AutoEat() : Module("world.autoeat", "Auto Eat", "Eats the best food in your hotbar when you get hungry, at once, then goes back to your slot.",
                       Category::World, gate::Scope::OpSelf) {
        m_hunger = &addInt("hunger", "Eat at hunger (out of 20)", 14, 1, 19);
        m_golden = &addBool("golden", "Golden apples too", false);
    }
    bool available() const override { return gp::serverReady(); }
    std::string unavailableReason() const override { return "eating isn't available on this game version"; }
    void onHostServerTick(sdk::PlayerTick& t) override {
        if (!gate::allows(scope()) || m_parity++ % 2 || t.offThread() || ++m_ticks < 20) return;
        const auto s = sdk::stats::get();
        if (!s.attributes || s.hunger > *m_hunger) return;
        m_ticks = 0;
        gp::Inventory inv;
        if (!gp::readInventory(t, inv)) return;
        int best = -1, bestRank = 1 << 30;
        for (int k = 0; k < 9; ++k) {
            const int r = inv.slots[k].empty() ? -1 : foodRank(inv.slots[k].name, *m_golden);
            if (r >= 0 && r < bestRank) { best = k; bestRank = r; }
        }
        if (best >= 0 && !gp::eatSlot(t, best)) m_ticks = -60;   // didn't work (full?): wait a few seconds
    }
private:
    int* m_hunger; bool* m_golden;
    uint32_t m_parity = 0;
    int m_ticks = 0;
};

// ------------------------------------------------------------------ Auto Armour
int armourSlot(const std::string& n) {
    if (contains(n, "_helmet")) return 0;
    if (contains(n, "_chestplate")) return 1;
    if (contains(n, "_leggings")) return 2;
    if (contains(n, "_boots")) return 3;
    return -1;
}
int armourTier(const std::string& n) {
    static const char* kTier[] = { "leather_", "golden_", "turtle_", "copper_", "chainmail_", "iron_", "diamond_", "netherite_" };
    for (int i = (int)std::size(kTier) - 1; i >= 0; --i) if (contains(n, kTier[i])) return i + 1;
    return 0;
}

class AutoArmour final : public Module {
public:
    AutoArmour() : Module("world.autoarmour", "Auto Armour", "Puts on armour from your inventory: empty slots first, and better armour when you pick it up.",
                          Category::World, gate::Scope::OpSelf) {
        m_upgrade = &addBool("upgrade", "Swap for better armour", true);
    }
    bool available() const override { return gp::serverReady(); }
    std::string unavailableReason() const override { return "moving items isn't available (join one of your own worlds)"; }
    void onHostServerTick(sdk::PlayerTick& t) override {
        if (!gate::allows(scope()) || m_parity++ % 2 || t.offThread() || ++m_ticks < 10) return;
        m_ticks = 0;
        gp::Inventory inv;
        if (!gp::readInventory(t, inv)) return;
        for (int a = 0; a < 4; ++a) {
            const auto& worn = inv.armour[a];
            if (worn.name == "minecraft:elytra") continue;   // never take your elytra off
            const int cur = worn.empty() ? -1 : armourTier(worn.name);
            if (!worn.empty() && !*m_upgrade) continue;
            int best = -1, bestTier = cur;
            for (int k = 0; k < 36; ++k) {
                const auto& it = inv.slots[k];
                if (it.empty() || armourSlot(it.name) != a) continue;
                const int tier = armourTier(it.name);
                if (tier > bestTier) { best = k; bestTier = tier; }
            }
            if (best >= 0) { gp::swapToArmour(t, best, a); return; }   // one piece per check
        }
    }
private:
    bool* m_upgrade;
    uint32_t m_parity = 0;
    int m_ticks = 0;
};

// ------------------------------------------------------------------ Freecam
class Freecam final : public Module {
public:
    Freecam() : Module("vision.freecam", "Freecam", "Fly the camera around with your movement keys while your player stays where it is.", Category::Vision, gate::Scope::OpSelf) {
        m_speed = &addFloat("speed", "Speed", 8.f, 1.f, 40.f, "%.0f blocks/s");
        m_hand = &addBool("hand", "Hide your hand", true);
    }
    bool available() const override { return sdk::render::freecamWorks() && sdk::render::freecamReady() && sdk::camera::freelookReady(); }
    std::string unavailableReason() const override {
        return sdk::render::freecamWorks() ? "the camera hooks aren't available on this game version"
                                           : "not working yet: the game's picture doesn't follow the free camera on this version";
    }
    void onEnable() override { m_started = false; }
    void onFrame() override {
        if (!m_started) {
            if (!sdk::render::cameraKnown()) return;
            m_pos = sdk::render::cameraPos();
            m_started = true;
        }
        const int fwd = gameoptions::key("forward", 'W'), back = gameoptions::key("back", 'S'), left = gameoptions::key("left", 'A'),
                  right = gameoptions::key("right", 'D'), up = gameoptions::key("jump", VK_SPACE), down = gameoptions::key("sneak", VK_SHIFT),
                  fast = gameoptions::key("sprint", VK_CONTROL);
        auto& tw = input::gameinput::frameTweaks();
        for (int k : { fwd, back, left, right, up, down, fast }) tw.hide(k);   // your player doesn't move
        float yaw = 0, pitch = 0;
        if (sdk::camera::lookAngles(yaw, pitch)) {
            namespace K = input::keys;
            const bool playing = input::gameplayFocus() && !input::menuOpen();
            const uint32_t mk = input::moveKeys();   // also what the self-test "presses"
            auto down_ = [&](int vk, uint32_t bit) { return (playing && vk > 0 && input::keyDown(vk)) || (mk & bit); };
            const float f = (down_(fwd, K::W) ? 1.f : 0.f) - (down_(back, K::S) ? 1.f : 0.f);
            const float s = (down_(right, K::D) ? 1.f : 0.f) - (down_(left, K::A) ? 1.f : 0.f);
            const float u = (down_(up, K::Jump) ? 1.f : 0.f) - (down_(down, K::Sneak) ? 1.f : 0.f);
            const float step = *m_speed * (down_(fast, K::Sprint) ? 3.f : 1.f) * std::min(ImGui::GetIO().DeltaTime, 0.1f);
            const float cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), spch = std::sin(pitch);
            m_pos.x += (-sy * cp * f + -cy * s) * step;
            m_pos.y += (-spch * f + u) * step;
            m_pos.z += (cy * cp * f + -sy * s) * step;
        }
        auto& r = sdk::render::frameRequests();
        r.freecam = true;
        r.freecamPos = m_pos;
        r.hideHand = r.hideHand || *m_hand;
        auto& c = sdk::camera::frameRequests();
        c.freezePlayer = true;
        c.perspective = 0;
    }
private:
    float* m_speed; bool* m_hand;
    bool m_started = false;
    sdk::Vec3 m_pos{};
};

} // namespace

bool scaffoldPlaceable(const std::string& itemName) { return placeable(itemName); }

void addBuildCombat(std::vector<std::unique_ptr<Module>>& v) {
    v.push_back(std::make_unique<Scaffold>());
    v.push_back(std::make_unique<FastPlace>());
    v.push_back(std::make_unique<AutoTool>());
    v.push_back(std::make_unique<AutoEat>());
    v.push_back(std::make_unique<AutoArmour>());
    v.push_back(std::make_unique<NoKnockback>());
    v.push_back(std::make_unique<AutoTotem>());
    v.push_back(std::make_unique<Freecam>());
}

} // namespace pc::features
