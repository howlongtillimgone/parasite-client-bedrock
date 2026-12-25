#include "pch.hpp"
#include "sdk/Effects.hpp"
#include "sdk/Entt.hpp"
#include "core/GameInfo.hpp"
#include "core/Log.hpp"
#include "Version.hpp"

// 1.26.71.1 (found through the /effect command, tools/re): see Effects.hpp.
namespace pc::sdk::effects {
namespace {

struct Fn { uintptr_t rva; uint8_t prologue[12]; };
constexpr Fn kAdd{ 0x1C09900, { 0x55, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x53 } };
constexpr Fn kRemove{ 0x1C0A940, { 0x55, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x53 } };
constexpr Fn kGet{ 0x1C0B4D0, { 0x48, 0x83, 0xEC, 0x28, 0x8B, 0x42, 0x08, 0x48, 0x8B, 0x51, 0x10, 0x8B } };
constexpr uintptr_t kEffectTableRva = 0x139CCF88;   // MobEffect* table indexed by effect id (0..38)
constexpr size_t kMobEffectInstanceSize = 0xA8;     // the game's effect object (see add())

int g_ready = -1;   // -1 unchecked, 0 no, 1 yes
std::string g_status = "not checked";

bool check() {
    if (g_ready >= 0) return g_ready == 1;
    const auto& gi = game::info();
    if (gi.version != PC_TESTED_GAME_VERSION) { g_ready = 0; g_status = "not available on this game version"; return false; }
    for (const Fn* f : { &kAdd, &kRemove, &kGet }) {
        uint8_t b[12];
        if (!entt::safeRead(reinterpret_cast<void*>(gi.base + f->rva), b, 12) || memcmp(b, f->prologue, 12) != 0) {
            g_ready = 0; g_status = std::format("function at +0x{:X} doesn't match", f->rva);
            log::warn("Effects: {}", g_status);
            return false;
        }
    }
    g_ready = 1;
    g_status = "ready";
    return true;
}

uintptr_t mobEffect(int id) {
    if (id < 1 || id > 38) return 0;
    uintptr_t p = 0;
    entt::read(game::info().base + kEffectTableRva + (uintptr_t)id * 8, p);
    uint32_t storedId = 0;
    if (!p || !entt::read(p + 8, storedId) || (int)storedId != id) return 0;   // the table entry must be this effect
    return p;
}

// SEH-guarded calls (plain functions).
int sehAdd(uintptr_t fn, uintptr_t actor, const void* inst) {
    __try { reinterpret_cast<void (*)(uintptr_t, const void*)>(fn)(actor, inst); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
int sehRemove(uintptr_t fn, uintptr_t actor, int id) {
    __try { reinterpret_cast<void (*)(uintptr_t, int)>(fn)(actor, id); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
const void* sehGet(uintptr_t fn, uintptr_t actor, uintptr_t effect) {
    __try { return reinterpret_cast<const void* (*)(uintptr_t, uintptr_t)>(fn)(actor, effect); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}

} // namespace

bool ready() { return check(); }
std::string status() { check(); return g_status; }

bool add(uintptr_t actor, int id, int duration, int amplifier, bool particles) {
    if (!actor || !check() || !mobEffect(id)) return false;
    // MobEffectInstance as the game builds it (0xC9C410): id, duration, three empty optional durations, amplifier,
    // an empty vector of hidden effects at +0x28, flags, "show particles" at +0x43, the floats 0.0 / 1.0 at +0x4C,
    // then an empty std::function at +0x58 (its pointer at +0x90 must be null) and zeros up to +0xA8.
    // The whole object is kMobEffectInstanceSize bytes (the stride of the actor's effect list, addEffect +0x193).
    // It was 0x70 here once: addEffect then read +0x90 off our stack and called through it - a Control Flow Guard
    // crash whenever that stack slot wasn't zero (self-test 2026-12-11).
    alignas(16) uint8_t inst[kMobEffectInstanceSize + 0x40]{};
    const uint32_t uid = (uint32_t)id;
    const float factors[2] = { 0.f, 1.f };
    memcpy(inst + 0x00, &uid, 4);
    memcpy(inst + 0x04, &duration, 4);
    memcpy(inst + 0x20, &amplifier, 4);
    inst[0x43] = particles ? 1 : 0;
    memcpy(inst + 0x4C, factors, 8);
    const int r = sehAdd(game::info().base + kAdd.rva, actor, inst);
    if (r < 0) { log::warn("Effects: addEffect failed"); g_ready = 0; g_status = "addEffect failed"; }
    return r > 0;
}

bool remove(uintptr_t actor, int id) {
    if (!actor || !check() || !mobEffect(id)) return false;
    const int r = sehRemove(game::info().base + kRemove.rva, actor, id);
    if (r < 0) { log::warn("Effects: removeEffect failed"); g_ready = 0; g_status = "removeEffect failed"; }
    return r > 0;
}

bool info(uintptr_t actor, int id, int& ticks, int& amplifier) {
    const uintptr_t eff = mobEffect(id);
    if (!actor || !check() || !eff) return false;
    const void* inst = sehGet(game::info().base + kGet.rva, actor, eff);
    if (!inst) return false;
    const auto* p = reinterpret_cast<const uint8_t*>(inst);
    int32_t d = -1, a = 0;
    if (!entt::safeRead(p + 4, &d, 4) || !entt::safeRead(p + 0x20, &a, 4)) return false;
    if (d <= 0 || a < 0 || a > 255) return false;
    ticks = d;
    amplifier = a;
    return true;
}

const char* name(int id) {
    static constexpr const char* kNames[] = { "",
        "Speed", "Slowness", "Haste", "Mining Fatigue", "Strength", "Instant Health", "Instant Damage", "Jump Boost",
        "Nausea", "Regeneration", "Resistance", "Fire Resistance", "Water Breathing", "Invisibility", "Blindness",
        "Night Vision", "Hunger", "Weakness", "Poison", "Wither", "Health Boost", "Absorption", "Saturation",
        "Levitation", "Fatal Poison", "Conduit Power", "Slow Falling", "Bad Omen", "Hero of the Village", "Darkness",
        "Trial Omen", "Wind Charged", "Weaving", "Oozing", "Infested", "Raid Omen", "Breath of the Nautilus", "Effect 38" };
    return id >= 0 && id < (int)std::size(kNames) ? kNames[id] : "";
}

int remaining(uintptr_t actor, int id) {
    const uintptr_t eff = mobEffect(id);
    if (!actor || !check() || !eff) return -1;
    const void* inst = sehGet(game::info().base + kGet.rva, actor, eff);
    int32_t d = -1;
    if (!inst || !entt::safeRead(reinterpret_cast<const uint8_t*>(inst) + 4, &d, 4)) return -1;
    return d;
}

} // namespace pc::sdk::effects
