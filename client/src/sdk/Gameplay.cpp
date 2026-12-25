#include "pch.hpp"
#include "sdk/Gameplay.hpp"
#include "sdk/Entt.hpp"
#include "sdk/Signatures.hpp"
#include "core/GameInfo.hpp"
#include "core/Hooks.hpp"
#include "core/Log.hpp"
#include "gate/ModeGate.hpp"
#include "Version.hpp"

namespace pc::sdk::gameplay {
namespace {

// tools/re/FINDINGS-4-gameplay.md
constexpr uintptr_t kServerPlayerVtblRva = 0x103A9B40;
constexpr int kSlotSetArmor = 71, kSlotSetSelected = 76, kSlotSetOffhand = 78, kSlotSendArmor = 159, kSlotSendInventory = 165;
constexpr int kGmSlotUseItemOn = 13, kContainerSetItem = 12;
constexpr int kItemCanDestroySpecial = 32, kItemGetDestroySpeed = 87;
constexpr size_t kStack = 0x98;
constexpr size_t kPlayerInventory = 0x5F8, kGameMode = 0xAE0, kItemInUse = 0x770, kItemInUseContainer = 0x808;
constexpr size_t kLevel = 0x200, kPlayerList = 0x4E0, kPlayerName = 0xC00, kHurtCache = 0x460;
constexpr uint32_t kEquipment = entt::typeId("ActorEquipmentComponent");
constexpr uint32_t kPassenger = entt::typeId("PassengerComponent");

void* vfn(void* o, int slot) { return (*reinterpret_cast<void***>(o))[slot]; }
bool tested() { return game::info().version == PC_TESTED_GAME_VERSION; }

struct alignas(16) StackBuf { uint8_t b[kStack + 8]; };

std::atomic<bool> g_serverBroken{false};   // a server call faulted: those features stay off this session
std::atomic<float> g_knockKeep{-1.f}, g_placeScale{-1.f};
std::atomic<uint64_t> c_knock{0}, c_knockChanged{0}, c_build{0}, c_buildChanged{0}, c_placed{0}, c_eaten{0}, c_moved{0}, c_tool{0};
bool g_hKnock = false, g_hBuild = false;
std::mutex g_reqMutex;
bool g_probeWanted = false, g_swapWanted = false;
Probe g_probe;
SwapTest g_swapTest;
std::vector<blocks::BlockPos> g_placed, g_toBreak;

void broken(const char* what) {
    if (!g_serverBroken.exchange(true)) log::warn("Gameplay: {} faulted; placing, eating and inventory moves are off for this session", what);
}

// ---- SEH-guarded calls (plain functions, no C++ objects inside __try) ----
using Copy_t = void* (*)(void* dst, const void* src);
int sehCopy(uintptr_t fn, void* dst, const void* src) {
    __try { reinterpret_cast<Copy_t>(fn)(dst, src); return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
int sehDestroy(void* stack) {
    using F = void (*)(void*, uint32_t);
    __try { reinterpret_cast<F>(vfn(stack, 0))(stack, 0); return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
int sehUseItemOn(void* gm, uint8_t* out, void* item, const blocks::BlockPos* pos, uint8_t face, const Vec3* click) {
    using F = void* (*)(void*, uint8_t*, void*, const blocks::BlockPos*, uint8_t, const Vec3*, uint8_t, const void*, bool);
    __try { reinterpret_cast<F>(vfn(gm, kGmSlotUseItemOn))(gm, out, item, pos, face, click, 0, nullptr, true); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
int sehCallStack(void* obj, int slot, const void* stack) {
    using F = void (*)(void*, const void*);
    __try { reinterpret_cast<F>(vfn(obj, slot))(obj, stack); return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
int sehSetArmor(void* sp, int slot, const void* stack) {
    using F = void (*)(void*, int, const void*);
    __try { reinterpret_cast<F>(vfn(sp, kSlotSetArmor))(sp, slot, stack); return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
int sehSetItem(void* container, int slot, const void* stack) {
    using F = void (*)(void*, int, const void*);
    __try { reinterpret_cast<F>(vfn(container, kContainerSetItem))(container, slot, stack); return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
int sehSendInventory(void* sp, bool select) {
    using F = void (*)(void*, bool);
    __try { reinterpret_cast<F>(vfn(sp, kSlotSendInventory))(sp, select); return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
int sehSendArmor(void* sp, uint32_t mask) {
    using F = void (*)(void*, uint32_t);
    __try { reinterpret_cast<F>(vfn(sp, kSlotSendArmor))(sp, mask); return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
int sehSelect(uintptr_t fn, void* pinv, int slot) {
    using F = void* (*)(void*, int, int);
    __try { reinterpret_cast<F>(fn)(pinv, slot, 0); return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
int sehUseItem(uintptr_t fn, void* gm, uint8_t* out, void* stack) {
    using F = void* (*)(void*, uint8_t*, void*, uint8_t);
    __try { reinterpret_cast<F>(fn)(gm, out, stack, 0); return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
int sehComplete(uintptr_t fn, void* sp) {
    using F = void (*)(void*);
    __try { reinterpret_cast<F>(fn)(sp); return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
// Item::getDestroySpeed(ItemStackBase const&, Block const&) and Item::canDestroySpecial(Block const&).
int sehToolSpeed(void* item, const void* stack, const void* block, float* speed, bool* special) {
    using Speed_t = float (*)(void*, const void*, const void*);
    using Special_t = bool (*)(void*, const void*);
    __try {
        *speed = reinterpret_cast<Speed_t>(vfn(item, kItemGetDestroySpeed))(item, stack, block);
        *special = reinterpret_cast<Special_t>(vfn(item, kItemCanDestroySpecial))(item, block);
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
int sehFlag(uintptr_t fn, const void* ctx, int flag) {
    using F = bool (*)(const void*, int);
    __try { return reinterpret_cast<F>(fn)(ctx, flag) ? 1 : 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

// ---- Your server player and its containers ----
struct Server {
    void* sp = nullptr, *gm = nullptr, *pinv = nullptr, *inv = nullptr;
    uintptr_t items = 0, hand = 0, armour = 0;   // first ItemStack of each container
    void* handC = nullptr, *armourC = nullptr;
    int selected = -1;
};

bool server(PlayerTick& t, Server& s) {
    if (!t.server() || t.offThread() || g_serverBroken || !tested()) return false;
    const uintptr_t sp = t.actor();
    uintptr_t vt = 0, pinv = 0, inv = 0, gm = 0;
    if (!entt::read(sp, vt) || vt != game::info().base + kServerPlayerVtblRva) return false;
    if (!entt::read(sp + kPlayerInventory, pinv) || !pinv || !entt::read(pinv + 0x10, s.selected) || s.selected < 0 || s.selected > 8 ||
        !entt::read(pinv + 0xB8, inv) || !inv || !stats::stackSlots(inv + 0x198, 36, s.items)) return false;
    s.gm = blocks::gameMode(sp);
    if (!s.gm || !entt::read(sp + kGameMode, gm)) return false;
    const void* comp = entt::component(t.registry(), t.entity(), kEquipment, 16);
    uintptr_t hand = 0, armour = 0;
    if (!comp || !entt::read(reinterpret_cast<uintptr_t>(comp), hand) || !entt::read(reinterpret_cast<uintptr_t>(comp) + 8, armour) || !hand || !armour ||
        !stats::stackSlots(hand + 0x1A0, 2, s.hand) || !stats::stackSlots(armour + 0x1A0, 4, s.armour)) return false;
    s.sp = reinterpret_cast<void*>(sp);
    s.pinv = reinterpret_cast<void*>(pinv);
    s.inv = reinterpret_cast<void*>(inv);
    s.handC = reinterpret_cast<void*>(hand);
    s.armourC = reinterpret_cast<void*>(armour);
    return true;
}

bool copyStack(void* dst, uintptr_t src) {
    const uintptr_t fn = sigs::get(sigs::Id::ItemStackCopy);
    if (!fn) return false;
    if (sehCopy(fn, dst, reinterpret_cast<const void*>(src)) < 0) { broken("copying an item"); return false; }
    return true;
}
void destroyStack(void* s) { if (sehDestroy(s) < 0) broken("freeing an item copy"); }

bool sendInventory(Server& s, bool select) {
    if (sehSendInventory(s.sp, select) < 0) { broken("sendInventory"); return false; }
    return true;
}

// ---- Hooks ----
using Knock_t = void (*)(void* self, void* source, float damage, float dx, float dz, const void* params);
Knock_t o_knock = nullptr;
void hk_knock(void* self, void* source, float damage, float dx, float dz, const void* params) {
    ++c_knock;
    const float keep = g_knockKeep.load();
    if (keep >= 0.f && self && reinterpret_cast<uintptr_t>(self) == hostServerActor() && gate::allows(gate::Scope::OpSolo)) {
        ++c_knockChanged;
        if (keep <= 0.001f || !params) return;   // no knockback at all
        alignas(16) uint8_t copy[0x20];
        if (entt::safeRead(params, copy, sizeof(copy))) {
            reinterpret_cast<float*>(copy)[0] *= keep;   // horizontal strength
            reinterpret_cast<float*>(copy)[1] *= keep;   // vertical strength
            return o_knock(self, source, damage, dx, dz, copy);
        }
    }
    o_knock(self, source, damage, dx, dz, params);
}

using Build_t = bool (*)(void* gm, const void* pos, uint8_t face, uint8_t hand, float scale);
Build_t o_build = nullptr;
bool hk_build(void* gm, const void* pos, uint8_t face, uint8_t hand, float scale) {
    ++c_build;
    const float s = g_placeScale.load();
    if (s >= 0.f && gm) {
        uintptr_t owner = 0;
        if (entt::read(reinterpret_cast<uintptr_t>(gm) + 8, owner) && owner && owner == localActor() && gate::allows(gate::Scope::OpSelf)) {
            ++c_buildChanged;
            scale *= s;
        }
    }
    return o_build(gm, pos, face, hand, scale);
}

// ---- Client snapshots ----
std::mutex g_mutex;
std::vector<ListedPlayer> g_players;
bool g_playersOk = false, g_playersBad = false, g_playersLogged = false;
std::string g_playersStatus = "waiting for a world";
LocalFlags g_flags;
uint32_t g_collectTick = 0;

bool readName(uintptr_t p, std::string& out) {
    uint64_t size = 0, cap = 0;
    if (!entt::read(p + 0x10, size) || !entt::read(p + 0x18, cap) || size == 0 || size > 64 || cap < size) return false;
    char buf[65]{};
    if (cap < 16) { if (!entt::safeRead(reinterpret_cast<void*>(p), buf, (size_t)size)) return false; }
    else { uintptr_t d = 0; if (!entt::read(p, d) || !d || !entt::safeRead(reinterpret_cast<void*>(d), buf, (size_t)size)) return false; }
    out.assign(buf, (size_t)size);
    for (char c : out) if ((unsigned char)c < 0x20) return false;
    return true;
}

// PlayerList = MSVC unordered_map<mce::UUID, PlayerListEntry>: list head at +0x08, count at +0x10;
// node = { next, prev, UUID (16), PlayerListEntry } with the name at entry+0x18 (node+0x38).
bool readPlayers(uintptr_t local, std::vector<ListedPlayer>& out, std::string& why) {
    uintptr_t level = 0, pl = 0, head = 0;
    uint64_t count = 0;
    if (!entt::read(local + kLevel, level) || !level || !entt::read(level + kPlayerList, pl) || !pl) { why = "no player list yet"; return false; }
    if (!entt::read(pl + 0x08, head) || !head || !entt::read(pl + 0x10, count) || count > 1000) { why = "player list doesn't look right"; return false; }
    std::string me;
    readName(local + kPlayerName, me);
    uintptr_t n = 0;
    if (!entt::read(head, n)) { why = "player list unreadable"; return false; }
    for (uint64_t i = 0; i < count; ++i) {
        if (!n || n == head) { why = "player list shorter than its count"; return false; }
        ListedPlayer p;
        if (!readName(n + 0x38, p.name)) { why = "a player name is unreadable"; return false; }
        p.you = !me.empty() && p.name == me;
        out.push_back(std::move(p));
        if (!entt::read(n, n)) { why = "player list unreadable"; return false; }
    }
    if (n != head) { why = "player list longer than its count"; return false; }
    return true;
}

template <class T>
bool hook(sigs::Id id, const char* name, T* detour, T** orig) {
    const uintptr_t a = sigs::get(id);
    return a && hooks::create(name, reinterpret_cast<void*>(a), detour, orig);
}

} // namespace

void installHooks() {
    if (!tested()) return;
    g_hKnock = hook(sigs::Id::ServerPlayerKnockback, "ServerPlayer::knockback", &hk_knock, &o_knock);
    g_hBuild = hook(sigs::Id::GmContinueBuild, "GameMode::continueBuildBlock", &hk_build, &o_build);
}

bool serverReady() {
    return tested() && !g_serverBroken && sigs::get(sigs::Id::ItemStackCopy) && sigs::get(sigs::Id::InventorySelectSlot);
}

bool readInventory(PlayerTick& t, Inventory& out) {
    Server s;
    if (!server(t, s)) return false;
    out.selected = s.selected;
    for (int i = 0; i < 36; ++i) if (!stats::readStack(s.items + i * kStack, out.slots[i])) return false;
    if (!stats::readStack(s.hand + kStack, out.offhand)) return false;
    for (int k = 0; k < 4; ++k) if (!stats::readStack(s.armour + k * kStack, out.armour[k])) return false;
    return true;
}

bool placeBlock(PlayerTick& t, const blocks::BlockPos& clicked, uint8_t face) {
    Server s;
    if (!serverReady() || !server(t, s)) return false;
    const uintptr_t held = s.items + s.selected * kStack;
    stats::ItemInfo info;
    if (!stats::readStack(held, info) || info.empty()) return false;
    StackBuf c{};
    if (!copyStack(c.b, held)) return false;
    // Aim at the middle of the clicked face, in world coordinates (the game subtracts the block position itself).
    static constexpr float kFace[6][3] = { { .5f, 0, .5f }, { .5f, 1, .5f }, { .5f, .5f, 0 }, { .5f, .5f, 1 }, { 0, .5f, .5f }, { 1, .5f, .5f } };
    const Vec3 hit{ clicked.x + kFace[face % 6][0], clicked.y + kFace[face % 6][1], clicked.z + kFace[face % 6][2] };
    alignas(8) uint8_t out[16]{};
    const int r = sehUseItemOn(s.gm, out, c.b, &clicked, face, &hit);
    bool placed = false;
    if (r < 0) broken("useItemOn");
    else if (out[0] & 1) {
        placed = true;
        ++c_placed;
        static constexpr int kOff[6][3] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } };
        {
            std::lock_guard lock(g_reqMutex);
            g_placed.push_back({ clicked.x + kOff[face % 6][0], clicked.y + kOff[face % 6][1], clicked.z + kOff[face % 6][2] });
            if (g_placed.size() > 32) g_placed.erase(g_placed.begin());
        }
        uint8_t before = 0, after = 0;
        entt::read(held + 0x22, before);
        entt::read(reinterpret_cast<uintptr_t>(c.b) + 0x22, after);
        if (after != before && sehCallStack(s.sp, kSlotSetSelected, c.b) < 0) broken("setSelectedItem");
    }
    destroyStack(c.b);
    if (placed) sendInventory(s, false);
    return placed;
}

bool selectSlot(PlayerTick& t, int slot) {
    Server s;
    const uintptr_t fn = sigs::get(sigs::Id::InventorySelectSlot);
    if (slot < 0 || slot > 8 || !fn || !serverReady() || !server(t, s)) return false;
    if (slot == s.selected) return true;
    if (sehSelect(fn, s.pinv, slot) < 0) { broken("selectSlot"); return false; }
    ++c_tool;
    return sendInventory(s, true);
}

bool eatSlot(PlayerTick& t, int slot) {
    Server s;
    const uintptr_t sel = sigs::get(sigs::Id::InventorySelectSlot), use = sigs::get(sigs::Id::GmUseItem), done = sigs::get(sigs::Id::PlayerCompleteUsingItem);
    if (slot < 0 || slot > 8 || !sel || !use || !done || !serverReady() || !server(t, s)) return false;
    const int prev = s.selected;
    if (slot != prev && sehSelect(sel, s.pinv, slot) < 0) { broken("selectSlot"); return false; }
    StackBuf c{};
    bool ok = false;
    if (copyStack(c.b, s.items + slot * kStack)) {
        alignas(8) uint8_t out[16]{};
        if (sehUseItem(use, s.gm, out, c.b) < 0) broken("useItem");
        else {
            // Started using it (the copy sits at Player+0x770 with a count, from your inventory): finish at once.
            uint8_t count = 0; int32_t container = -1;
            entt::read(reinterpret_cast<uintptr_t>(s.sp) + kItemInUse + 0x22, count);
            entt::read(reinterpret_cast<uintptr_t>(s.sp) + kItemInUseContainer, container);
            if (count > 0 && container == 0) {
                if (sehComplete(done, s.sp) < 0) broken("completeUsingItem");
                else { ok = true; ++c_eaten; }
            }
        }
        destroyStack(c.b);
    }
    if (slot != prev && sehSelect(sel, s.pinv, prev) < 0) broken("selectSlot");
    sendInventory(s, true);
    return ok;
}

bool swapToOffhand(PlayerTick& t, int invSlot) {
    Server s;
    if (invSlot < 0 || invSlot > 35 || !serverReady() || !server(t, s)) return false;
    StackBuf a{}, o{};
    if (!copyStack(a.b, s.items + invSlot * kStack)) return false;
    if (!copyStack(o.b, s.hand + kStack)) { destroyStack(a.b); return false; }
    bool ok = sehCallStack(s.sp, kSlotSetOffhand, a.b) > 0;   // sends the offhand to your client itself
    if (ok) ok = sehSetItem(s.inv, invSlot, o.b) > 0;
    if (!ok) broken("moving an item to the offhand");
    destroyStack(a.b); destroyStack(o.b);
    if (ok) { ++c_moved; sendInventory(s, false); }
    return ok;
}

bool swapToArmour(PlayerTick& t, int invSlot, int armourSlot) {
    Server s;
    if (invSlot < 0 || invSlot > 35 || armourSlot < 0 || armourSlot > 3 || !serverReady() || !server(t, s)) return false;
    StackBuf a{}, o{};
    if (!copyStack(a.b, s.items + invSlot * kStack)) return false;
    if (!copyStack(o.b, s.armour + armourSlot * kStack)) { destroyStack(a.b); return false; }
    bool ok = sehSetArmor(s.sp, armourSlot, a.b) > 0;
    if (ok) ok = sehSetItem(s.inv, invSlot, o.b) > 0;
    if (!ok) broken("moving armour");
    destroyStack(a.b); destroyStack(o.b);
    if (ok) {
        ++c_moved;
        if (sehSendArmor(s.sp, 1u << armourSlot) < 0) broken("sendArmor");
        sendInventory(s, false);
    }
    return ok;
}

bool swapSlots(PlayerTick& t, int a, int b) {
    Server s;
    if (a == b || a < 0 || a > 35 || b < 0 || b > 35 || !serverReady() || !server(t, s)) return false;
    StackBuf x{}, y{};
    if (!copyStack(x.b, s.items + a * kStack)) return false;
    if (!copyStack(y.b, s.items + b * kStack)) { destroyStack(x.b); return false; }
    bool ok = sehSetItem(s.inv, b, x.b) > 0;
    if (ok) ok = sehSetItem(s.inv, a, y.b) > 0;
    if (!ok) broken("moving an item");
    destroyStack(x.b); destroyStack(y.b);
    if (ok) { ++c_moved; sendInventory(s, false); }
    return ok;
}

int bestToolSlot(PlayerTick& t, const void* block, int current) {
    Server s;
    if (!block || !server(t, s)) return -1;
    uintptr_t legacy = 0;
    uint8_t flags = 0;
    if (!entt::read(reinterpret_cast<uintptr_t>(block) + 0x68, legacy) || !legacy || !entt::read(legacy + 0x175, flags)) return -1;
    const bool needsTool = (flags & 2) != 0;
    float score[9]{};
    for (int i = 0; i < 9; ++i) {
        const uintptr_t stack = s.items + i * kStack;
        uintptr_t ctr = 0, item = 0;
        uint8_t count = 0;
        float speed = 1.f;
        bool special = false;
        if (entt::read(stack + 0x08, ctr) && ctr && entt::read(stack + 0x22, count) && count && entt::read(ctr, item) && item) {
            if (sehToolSpeed(reinterpret_cast<void*>(item), reinterpret_cast<const void*>(stack), block, &speed, &special) < 0) return -1;
            if (!std::isfinite(speed) || speed < 0 || speed > 10000) speed = 1.f;
        }
        score[i] = speed + (needsTool && special ? 100000.f : 0.f);
    }
    int best = current >= 0 && current < 9 ? current : 0;
    for (int i = 0; i < 9; ++i) if (score[i] > score[best] + 0.01f) best = i;
    return best == current ? -1 : best;
}

void requestProbe() { std::lock_guard lock(g_reqMutex); g_probeWanted = true; g_probe = Probe{}; }
Probe probe() { std::lock_guard lock(g_reqMutex); return g_probe; }
void requestSwapTest() { std::lock_guard lock(g_reqMutex); g_swapWanted = true; g_swapTest = SwapTest{}; }
SwapTest swapTest() { std::lock_guard lock(g_reqMutex); return g_swapTest; }

static SwapTest runSwapTest(PlayerTick& t) {
    SwapTest r;
    r.done = true;
    Inventory before, moved, after;
    if (!readInventory(t, before)) { r.detail = "your server-side inventory isn't readable"; return r; }
    int full = -1, empty = -1;
    for (int i = 35; i >= 0; --i) (before.slots[i].empty() ? empty : full) = i;
    if (full < 0 || empty < 0) { r.detail = "it needs one item and one empty slot in your inventory"; return r; }
    r.tried = true;
    const auto same = [](const stats::ItemInfo& a, const stats::ItemInfo& b) { return a.empty() == b.empty() && a.name == b.name && a.count == b.count && a.aux == b.aux; };
    const bool there = swapSlots(t, full, empty) && readInventory(t, moved) && moved.slots[full].empty() && same(moved.slots[empty], before.slots[full]);
    const bool back = swapSlots(t, empty, full) && readInventory(t, after) && after.slots[empty].empty() && same(after.slots[full], before.slots[full]);
    r.ok = there && back;
    r.detail = std::format("{} x{} from slot {} to {} {}, and back {}", before.slots[full].name, before.slots[full].count, full + 1, empty + 1, there ? "ok" : "FAILED", back ? "ok" : "FAILED");
    return r;
}
std::vector<blocks::BlockPos> placedLog() { std::lock_guard lock(g_reqMutex); return g_placed; }
void requestBreak(const std::vector<blocks::BlockPos>& p) { std::lock_guard lock(g_reqMutex); g_toBreak.insert(g_toBreak.end(), p.begin(), p.end()); }
std::atomic<ULONGLONG> g_brakeUntil{0};
void requestBrake(uint32_t ms) { g_brakeUntil = GetTickCount64() + ms; }
// Runs after the features on each tick, so it wins over a boost they just gave.
void applyBrake(PlayerTick& t) {
    if (GetTickCount64() >= g_brakeUntil.load() || !gate::allows(gate::Scope::OpSelf)) return;
    if (StateVector* sv = t.stateVector()) { sv->posDelta.x = 0.f; sv->posDelta.z = 0.f; }
}

void serverTick(PlayerTick& t) {
    if (!t.server() || t.offThread()) return;
    applyBrake(t);
    bool wantProbe, wantSwap;
    std::vector<blocks::BlockPos> breaks;
    {
        std::lock_guard lock(g_reqMutex);
        wantProbe = g_probeWanted;
        g_probeWanted = false;
        wantSwap = g_swapWanted && gate::allows(gate::Scope::OpSelf);
        if (wantSwap) g_swapWanted = false;
        if (!g_toBreak.empty() && gate::allows(gate::Scope::OpSelf)) breaks.swap(g_toBreak);
    }
    if (!breaks.empty()) {
        void* gm = blocks::gameMode(t.actor());
        for (auto it = breaks.rbegin(); it != breaks.rend(); ++it) if (gm) blocks::destroyBlock(gm, *it, 1);   // newest (highest) first
    }
    if (wantSwap) {
        const SwapTest r = runSwapTest(t);
        std::lock_guard lock(g_reqMutex);
        g_swapTest = r;
    }
    if (!wantProbe) return;
    Probe p;
    p.done = true;
    Inventory inv;
    p.inventory = readInventory(t, inv);
    if (!p.inventory) p.why = serverReady() ? "your server-side inventory isn't readable" : "server-side calls not found";
    else {
        p.selected = inv.selected;
        for (const auto& s : inv.slots) if (!s.empty()) ++p.filled;
        p.held = inv.slots[inv.selected].name;
        if (void* bs = blocks::blockSource(t)) if (StateVector* sv = t.stateVector()) {
            const blocks::BlockPos under{ (int)std::floor(sv->pos.x), (int)std::floor(sv->pos.y - 1.62f + 0.001f) - 1, (int)std::floor(sv->pos.z) };
            const void* b = blocks::getBlock(bs, under);
            if (const std::string* n = blocks::name(b)) p.under = *n;
            p.best = bestToolSlot(t, b, -1);
        }
    }
    std::lock_guard lock(g_reqMutex);
    g_probe = p;
}

void setKnockbackKept(float f) { g_knockKeep = f; }
void setPlaceDelayScale(float s) { g_placeScale = s; }
bool knockbackReady() { return g_hKnock; }
bool fastPlaceReady() { return g_hBuild; }

Counters counters() {
    return { c_knock.load(), c_knockChanged.load(), c_build.load(), c_buildChanged.load(), c_placed.load(), c_eaten.load(), c_moved.load(), c_tool.load() };
}

bool statusFlagsReady() { return tested() && sigs::get(sigs::Id::ActorGetStatusFlag); }

bool statusFlag(uintptr_t actor, int f) {
    const uintptr_t fn = sigs::get(sigs::Id::ActorGetStatusFlag);
    if (!actor || !fn || !tested() || f < 0 || f >= 192) return false;
    uintptr_t reg = 0;
    if (!entt::read(actor + 0x10, reg) || !reg) return false;
    return sehFlag(fn, reinterpret_cast<const void*>(actor + 8), f) == 1;
}

int hurtTime(uintptr_t actor) {
    uintptr_t p = 0;
    int32_t v = -1;
    if (!actor || !tested() || !entt::read(actor + kHurtCache, p) || !p || !entt::read(p, v) || v < 0 || v > 40) return -1;
    return v;
}

bool setHurtTime(uintptr_t actor, int ticks) {
    uintptr_t p = 0;
    if (hurtTime(actor) < 0 || !entt::read(actor + kHurtCache, p) || !p) return false;
    __try { *reinterpret_cast<int32_t*>(p) = ticks; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

void collect(PlayerTick& t) {
    if (t.server() || !tested()) return;
    LocalFlags f;
    if (statusFlagsReady()) {
        f.valid = true;
        f.sneaking = statusFlag(t.actor(), flag::Sneaking);
        f.sprinting = statusFlag(t.actor(), flag::Sprinting);
        f.gliding = statusFlag(t.actor(), flag::Gliding);
        f.swimming = statusFlag(t.actor(), flag::Swimming);
        f.sleeping = statusFlag(t.actor(), flag::Sleeping);
        f.crawling = statusFlag(t.actor(), flag::Crawling);
        f.riding = statusFlag(t.actor(), flag::Riding) || entt::has(t.registry(), t.entity(), kPassenger);
    }
    f.hurtTime = hurtTime(t.actor());
    std::vector<ListedPlayer> list;
    std::string why;
    const bool doList = !g_playersBad && g_collectTick++ % 10 == 0;
    const bool ok = doList && readPlayers(t.actor(), list, why);
    std::lock_guard lock(g_mutex);
    g_flags = f;
    if (!doList) return;
    if (ok) {
        g_players = std::move(list);
        g_playersOk = true;
        g_playersStatus = std::format("{} player(s) listed", g_players.size());
        if (!g_playersLogged) { g_playersLogged = true; log::info("Gameplay: player list readable ({} player(s))", g_players.size()); }
    } else {
        g_playersStatus = why;
        if (why.find("look") != std::string::npos || why.find("shorter") != std::string::npos || why.find("longer") != std::string::npos) {
            g_playersBad = true;
            log::warn("Gameplay: {}; the tab list and player notifier are off this session", why);
        }
    }
}

std::vector<ListedPlayer> players() { std::lock_guard lock(g_mutex); return g_players; }
bool playersReady() { std::lock_guard lock(g_mutex); return g_playersOk && !g_playersBad; }
bool playerListUsable() { std::lock_guard lock(g_mutex); return tested() && !g_playersBad; }
LocalFlags localFlags() { std::lock_guard lock(g_mutex); return g_flags; }

std::vector<pc::sdk::Item> status() {
    std::vector<pc::sdk::Item> v;
    const bool tv = tested();
    v.push_back({ "Placing, eating, item moves", serverReady(), g_serverBroken ? "a call faulted - off this session" : serverReady() ? "ready (your own worlds)" : "calls not found" });
    v.push_back({ "Knockback hook", g_hKnock, g_hKnock ? "installed" : "not found" });
    v.push_back({ "Place delay hook", g_hBuild, g_hBuild ? "installed" : "not found" });
    v.push_back({ "Status flags", tv && statusFlagsReady(), statusFlagsReady() ? "ready" : "not found" });
    std::lock_guard lock(g_mutex);
    v.push_back({ "Player list", g_playersOk && !g_playersBad, g_playersStatus });
    return v;
}

} // namespace pc::sdk::gameplay
