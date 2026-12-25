#include "pch.hpp"
#include "sdk/Stats.hpp"
#include "sdk/Entt.hpp"
#include "sdk/Signatures.hpp"
#include "sdk/Blocks.hpp"
#include "core/GameInfo.hpp"
#include "core/Log.hpp"
#include "gate/ModeGate.hpp"
#include "rules/ServerRules.hpp"
#include "Version.hpp"

namespace pc::sdk::stats {
namespace {

// FNV-1 64 (multiply, then xor), the hash of HashedString in this build.
constexpr uint64_t fnv1_64(std::string_view s) {
    uint64_t h = 0xCBF29CE484222325ull;
    for (char c : s) { h *= 0x100000001B3ull; h ^= (uint8_t)c; }
    return h;
}
constexpr uint64_t kHealth = fnv1_64("minecraft:health");
constexpr uint64_t kAbsorption = fnv1_64("minecraft:absorption");
constexpr uint64_t kHunger = fnv1_64("minecraft:player.hunger");
constexpr uint64_t kSaturation = fnv1_64("minecraft:player.saturation");
constexpr uint64_t kExhaustion = fnv1_64("minecraft:player.exhaustion");
constexpr uint64_t kLevel = fnv1_64("minecraft:player.level");
constexpr uint64_t kExperience = fnv1_64("minecraft:player.experience");
// Cross-checked against the constants found in the game's code (FINDINGS-3-items.md section 1).
static_assert(kHealth == 0xB1A77EE7B920668Eull && kHunger == 0x3C90C06ED4382C12ull && kExperience == 0xD5C6A6B9319A39CBull);

constexpr uint32_t kAttributesComponent = entt::typeId("AttributesComponent");
constexpr uint32_t kEquipmentComponent = entt::typeId("ActorEquipmentComponent");
static_assert(kAttributesComponent == 0xFD3B0613u && kEquipmentComponent == 0xB06141A9u);

constexpr uint32_t kHitResultComponent = entt::typeId("HitResultComponent");
static_assert(kHitResultComponent == 0x5AF5CF0Eu);
constexpr uintptr_t kHitHolderVtblRva = 0x104949B0;   // FINDINGS-3-camera.md section 6

constexpr uintptr_t kAttrInstanceVtblRva = 0x10355E30;
constexpr size_t kAttrInstanceSize = 0x88, kItemStackSize = 0x98;
constexpr size_t kPlayerInventoryOff = 0x5F8;

std::mutex g_mutex;
Snapshot g_snap;
std::vector<Death> g_deaths;
bool g_wasAlive = false;
std::atomic<bool> g_attrOk{false}, g_itemsOk{false};
bool g_attrBad = false, g_itemsBad = false, g_loggedAttr = false, g_loggedItems = false;
std::string g_attrStatus = "waiting for a world", g_itemStatus = "waiting for a world";
thread_local std::unordered_map<uintptr_t, std::string> g_names;   // Item* -> full name (per game thread: client and in-game server)

bool tested() { return game::info().version == PC_TESTED_GAME_VERSION; }

// MSVC std::string at p.
bool readString(uintptr_t p, std::string& out) {
    uint64_t size = 0, cap = 0;
    if (!entt::read(p + 0x10, size) || !entt::read(p + 0x18, cap) || size == 0 || size > 128 || cap < size) return false;
    char buf[129]{};
    if (cap < 16) { if (!entt::safeRead(reinterpret_cast<void*>(p), buf, (size_t)size)) return false; }
    else { uintptr_t d = 0; if (!entt::read(p, d) || !d || !entt::safeRead(reinterpret_cast<void*>(d), buf, (size_t)size)) return false; }
    out.assign(buf, (size_t)size);
    return true;
}

// Text of a HashedString's storage (std::variant<std::string, std::string_view>, index at +0x20).
bool readHashedText(uintptr_t storage, std::string& out) {
    uint8_t idx = 0xFF;
    if (!entt::read(storage + 0x20, idx)) return false;
    if (idx == 0) return readString(storage, out);
    if (idx == 1) {
        uintptr_t d = 0; uint64_t n = 0;
        if (!entt::read(storage, d) || !entt::read(storage + 8, n) || !d || n == 0 || n > 128) return false;
        char buf[129]{};
        if (!entt::safeRead(reinterpret_cast<void*>(d), buf, (size_t)n)) return false;
        out.assign(buf, (size_t)n);
        return true;
    }
    return false;
}

using GetDamage_t = int16_t (*)(const void*);
int sehDamage(GetDamage_t fn, const void* stack) {
    __try { return fn(stack); } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

bool readItem(uintptr_t stack, ItemInfo& out, bool withDamage) {
    out = {};
    uintptr_t ctr = 0, item = 0;
    uint8_t count = 0;
    if (!entt::read(stack + 0x08, ctr) || !entt::read(stack + 0x22, count)) return false;
    if (!ctr || count == 0) return true;                    // empty slot
    if (!entt::read(ctr, item) || !item) return true;
    auto it = g_names.find(item);
    if (it == g_names.end()) {
        std::string n;
        uint64_t hash = 0;
        if (!readHashedText(item + 0x130, n) || !entt::read(item + 0x128, hash) || fnv1_64(n) != hash) return false;   // name must match its own hash
        if (g_names.size() > 4096) g_names.clear();
        it = g_names.emplace(item, std::move(n)).first;
    }
    out.name = it->second;
    out.count = count;
    int16_t aux = 0;
    entt::read(stack + 0x20, aux);
    out.aux = aux;
    int16_t maxDamage = 0;
    entt::read(item + 0x160, maxDamage);
    out.maxDamage = maxDamage > 0 && maxDamage < 32000 ? maxDamage : 0;
    if (withDamage && out.maxDamage > 0) {
        if (const uintptr_t fn = sigs::get(sigs::Id::ItemGetDamageValue)) {
            const int d = sehDamage(reinterpret_cast<GetDamage_t>(fn), reinterpret_cast<const void*>(stack));
            if (d >= 0 && d <= out.maxDamage) out.damage = d;
        }
    }
    return true;
}

// A std::vector<ItemStack> (begin, end) with the expected number of slots.
bool slots(uintptr_t vecBegin, size_t want, uintptr_t& begin) {
    uintptr_t b = 0, e = 0;
    if (!entt::read(vecBegin, b) || !entt::read(vecBegin + 8, e) || !b || e < b) return false;
    if ((e - b) % kItemStackSize || (e - b) / kItemStackSize < want) return false;
    begin = b;
    return true;
}

bool readAttributes(PlayerTick& t, Snapshot& s) {
    const uintptr_t pool = entt::findPool(t.registry(), kAttributesComponent);
    const void* comp = pool ? entt::get(pool, t.entity(), 0x50) : nullptr;
    if (!comp) { g_attrStatus = "no attributes on your player"; return false; }
    const auto c = reinterpret_cast<uintptr_t>(comp);
    uintptr_t kb = 0, ke = 0, vb = 0, ve = 0;
    if (!entt::read(c + 0x00, kb) || !entt::read(c + 0x08, ke) || !entt::read(c + 0x18, vb) || !entt::read(c + 0x20, ve)) return false;
    const size_t n = ke > kb ? (ke - kb) / 4 : 0;
    if (n == 0 || n > 64 || (ke - kb) % 4 || ve < vb || ve - vb != n * kAttrInstanceSize) { g_attrStatus = std::format("attribute map doesn't look right ({} keys)", n); return false; }
    const uintptr_t vtbl = game::info().base + kAttrInstanceVtblRva;
    int found = 0;
    std::string ids;
    for (size_t i = 0; i < n; ++i) {
        const uintptr_t inst = vb + i * kAttrInstanceSize;
        uintptr_t v = 0, attr = 0; uint32_t key = 0, id = 0; uint64_t hash = 0; float cur = 0, mx = 0;
        if (!entt::read(inst, v) || v != vtbl) { g_attrStatus = "attribute instance doesn't match"; return false; }
        if (!entt::read(inst + 0x08, attr) || !attr || !entt::read(kb + i * 4, key) || !entt::read(attr + 4, id) || key != id) { g_attrStatus = "attribute ids don't match"; return false; }
        if (!entt::read(attr + 8, hash) || !entt::read(inst + 0x7C, cur) || !entt::read(inst + 0x78, mx) || !std::isfinite(cur) || !std::isfinite(mx)) return false;
        if (!g_loggedAttr) ids += std::format(" {}={:X}", id, hash >> 48);
        switch (hash) {
        case kHealth: s.health = cur; s.maxHealth = mx; ++found; break;
        case kAbsorption: s.absorption = cur; break;
        case kHunger: s.hunger = cur; ++found; break;
        case kSaturation: s.saturation = cur; break;
        case kExhaustion: s.exhaustion = cur; break;
        case kLevel: s.level = cur; break;
        case kExperience: s.progress = cur; break;
        default: break;
        }
    }
    if (found < 2 || s.maxHealth <= 0 || s.maxHealth > 2048 || s.health < 0 || s.health > s.maxHealth + 0.01f || s.hunger < 0 || s.hunger > 20.01f) {
        g_attrStatus = std::format("health/hunger not found or out of range (health {}/{}, hunger {})", s.health, s.maxHealth, s.hunger);
        return false;
    }
    if (!g_loggedAttr) {
        g_loggedAttr = true;
        log::info("Stats: {} attributes; health {:.1f}/{:.1f}, hunger {:.0f}, saturation {:.1f}, level {:.0f} ({:.0f}%); ids{}", n, s.health, s.maxHealth, s.hunger, s.saturation, s.level, s.progress * 100, ids);
    }
    g_attrStatus = "ready";
    return true;
}

bool readItems(PlayerTick& t, Snapshot& s) {
    // Main inventory and selected slot: Player+0x5F8 = PlayerInventory*, +0x10 slot, +0xB8 Inventory* (items at +0x198).
    uintptr_t pinv = 0, inv = 0, invBegin = 0;
    int sel = -1;
    if (!entt::read(t.actor() + kPlayerInventoryOff, pinv) || !pinv || !entt::read(pinv + 0x10, sel) || sel < 0 || sel > 8 ||
        !entt::read(pinv + 0xB8, inv) || !inv || !slots(inv + 0x198, 36, invBegin)) { g_itemStatus = "inventory doesn't look right"; return false; }
    s.selectedSlot = sel;
    s.inventory.resize(36);
    for (int i = 0; i < 36; ++i)
        if (!readItem(invBegin + i * kItemStackSize, s.inventory[i], false)) { g_itemStatus = std::format("inventory slot {} unreadable", i); return false; }
    if (!readItem(invBegin + sel * kItemStackSize, s.mainHand, true)) return false;
    // Offhand and armour: ActorEquipmentComponent = { hand container*, armour container* }, items at +0x1A0.
    const uintptr_t pool = entt::findPool(t.registry(), kEquipmentComponent);
    const void* comp = pool ? entt::get(pool, t.entity(), 16) : nullptr;
    uintptr_t hand = 0, armour = 0, hb = 0, ab = 0;
    if (!comp || !entt::read(reinterpret_cast<uintptr_t>(comp), hand) || !entt::read(reinterpret_cast<uintptr_t>(comp) + 8, armour) ||
        !hand || !armour || !slots(hand + 0x1A0, 2, hb) || !slots(armour + 0x1A0, 4, ab)) { g_itemStatus = "equipment doesn't look right"; return false; }
    if (!readItem(hb + 1 * kItemStackSize, s.offHand, true)) return false;
    for (int k = 0; k < 4; ++k) if (!readItem(ab + k * kItemStackSize, s.armour[k], true)) return false;
    if (!g_loggedItems) {
        g_loggedItems = true;
        log::info("Stats: items readable; slot {} holds {} x{} ({}/{}), head {}, offhand {}", sel, s.mainHand.name.empty() ? "nothing" : s.mainHand.name,
                  s.mainHand.count, s.mainHand.maxDamage - s.mainHand.damage, s.mainHand.maxDamage, s.armour[0].name.empty() ? "nothing" : s.armour[0].name,
                  s.offHand.name.empty() ? "nothing" : s.offHand.name);
    }
    g_itemStatus = "ready";
    return true;
}

bool g_lookBad = false, g_lookLogged = false;
std::string g_lookDiag = "not read yet";

void readLook(PlayerTick& t, Snapshot& s) {
    if (g_lookBad) return;
    const uintptr_t pool = entt::findPool(t.registry(), kHitResultComponent);
    const void* comp = pool ? entt::get(pool, t.entity(), 8) : nullptr;
    uintptr_t holder = 0, vt = 0, b = 0, e = 0;
    if (!comp || !entt::read(reinterpret_cast<uintptr_t>(comp), holder) || !holder) return;
    if (!entt::read(holder, vt) || vt != game::info().base + kHitHolderVtblRva || !entt::read(holder + 8, b) || !entt::read(holder + 0x10, e) ||
        !b || e < b || (e - b) % 0x110 || (e - b) / 0x110 > 64) {
        g_lookBad = true;
        uint64_t q[8]{};
        entt::safeRead(reinterpret_cast<void*>(holder), q, sizeof(q));
        std::lock_guard lock(g_mutex);
        g_lookDiag = std::format("holder vtable +0x{:X} (want +0x{:X}), begin 0x{:X}, end 0x{:X} (size 0x{:X}); holder qwords {:X} {:X} {:X} {:X} {:X} {:X}",
                                 vt - game::info().base, kHitHolderVtblRva, b, e, e > b ? e - b : 0, q[0] - game::info().base, q[1], q[2], q[3], q[4], q[5]);
        log::warn("Stats: what-you're-looking-at data doesn't look right; that feature is off this session ({})", g_lookDiag);
        return;
    }
    { std::lock_guard lock(g_mutex); g_lookDiag = "ok"; }
    if (e == b) { s.lookType = 3; return; }   // an empty list: the crosshair is on nothing
    int32_t type = -1; uint8_t face = 0; int32_t pos[3]{}; uint32_t ent = 0;
    if (!entt::read(b + 0x18, type) || type < 0 || type > 3 || !entt::read(b + 0x1C, face) || !entt::safeRead(reinterpret_cast<void*>(b + 0x20), pos, 12) ||
        !entt::read(b + 0x48, ent)) return;
    s.lookType = type;
    s.lookFace = face;
    memcpy(s.lookPos, pos, sizeof(pos));
    s.lookEntity = ent;
    if (type == 0) {
        if (void* bs = blocks::blockSource(t))
            if (const std::string* n = blocks::name(blocks::getBlock(bs, { pos[0], pos[1], pos[2] }))) s.lookBlock = *n;
    }
    if (!g_lookLogged && type == 0) {
        g_lookLogged = true;
        log::info("Stats: looking at {} at {} {} {} (face {})", s.lookBlock.empty() ? "a block" : s.lookBlock, pos[0], pos[1], pos[2], face);
    }
}

} // namespace

bool readStack(uintptr_t stack, ItemInfo& out, bool withDamage) { return readItem(stack, out, withDamage); }
bool stackSlots(uintptr_t vec, size_t want, uintptr_t& begin) { return slots(vec, want, begin); }

std::string ItemInfo::shortName() const {
    std::string n = name.substr(name.find(':') == std::string::npos ? 0 : name.find(':') + 1);
    bool up = true;
    for (char& c : n) {
        if (c == '_') { c = ' '; up = true; }
        else if (up) { c = (char)std::toupper((unsigned char)c); up = false; }
    }
    return n;
}

int Snapshot::countOf(const char* name) const {
    int n = 0;
    for (const auto& i : inventory) if (!i.empty() && i.name == name) n += i.count;
    if (!offHand.empty() && offHand.name == name) n += offHand.count;
    return n;
}

void collect(PlayerTick& t) {
    if (t.server() || t.offThread() || !tested()) return;
    Snapshot s;
    s.atMs = GetTickCount64();
    if (!g_attrBad) {
        s.attributes = readAttributes(t, s);
        if (!s.attributes && !g_attrOk) { g_attrBad = true; log::warn("Stats: attributes off for this session - {}", g_attrStatus); }
        g_attrOk = s.attributes;
    }
    if (!g_itemsBad) {
        s.items = readItems(t, s);
        if (!s.items && !g_itemsOk) { g_itemsBad = true; log::warn("Stats: items off for this session - {}", g_itemStatus); }
        g_itemsOk = s.items;
    }
    readLook(t, s);
    // Deaths: health dropping to zero.
    if (s.attributes) {
        const bool alive = s.health > 0.f;
        if (g_wasAlive && !alive) {
            const auto me = localPlayer();
            std::string place = rules::identityText();
            if (place.empty()) place = gate::snapshot().worldName;
            std::lock_guard lock(g_mutex);
            g_deaths.push_back({ s.atMs, me.pos, place });
            if (g_deaths.size() > 50) g_deaths.erase(g_deaths.begin());
        }
        g_wasAlive = alive;
    }
    std::lock_guard lock(g_mutex);
    g_snap = std::move(s);
}

Snapshot get() { std::lock_guard lock(g_mutex); return g_snap; }
std::vector<Death> deaths() { std::lock_guard lock(g_mutex); return g_deaths; }
bool attributesReady() { return g_attrOk; }
bool itemsReady() { return g_itemsOk; }
std::string lookDiagnostic() { std::lock_guard lock(g_mutex); return g_lookDiag; }

std::vector<pc::sdk::Item> status() {
    return { { "Stats (health, hunger, XP)", g_attrOk.load(), g_attrStatus }, { "Items (armour, inventory)", g_itemsOk.load(), g_itemStatus } };
}

} // namespace pc::sdk::stats
