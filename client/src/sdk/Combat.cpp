#include "pch.hpp"
#include "sdk/Combat.hpp"
#include "sdk/Entt.hpp"
#include "core/GameInfo.hpp"
#include "core/Hooks.hpp"
#include "core/Log.hpp"
#include "Version.hpp"

namespace pc::sdk::combat {
namespace {
constexpr uintptr_t kGameModeVtblRva = 0x1046FB70;      // GameMode (1.26.71.1, tools/re/FINDINGS-2.md section 4)
constexpr uintptr_t kSurvivalModeVtblRva = 0x1046FC10;  // SurvivalMode
constexpr int kSlotAttack = 15;

using Attack_t = bool (*)(void* gm, void* target, const Vec3* hitPos);
Attack_t o_attack[2]{};
std::atomic<bool> g_ready{false};
std::string g_status = "not installed";
std::mutex g_mutex;
std::deque<Hit> g_hits;

struct Box { float mn[3], mx[3]; };

float reachTo(uintptr_t target) {
    uintptr_t reg = 0; uint32_t ent = 0;
    if (!entt::read(target + 0x10, reg) || !entt::read(target + 0x18, ent) || !reg) return -1;
    const uintptr_t pool = entt::findPool(reg, entt::ids::AABBShape);
    const void* bp = pool ? entt::get(pool, ent, 32) : nullptr;
    Box b{};
    if (!bp || !entt::safeRead(bp, &b, sizeof(b))) return -1;
    const auto me = localPlayer();
    if (!me.valid) return -1;
    const float e[3] = { me.pos.x, me.pos.y, me.pos.z };
    float d2 = 0;
    for (int i = 0; i < 3; ++i) {
        const float c = std::clamp(e[i], b.mn[i], b.mx[i]);
        d2 += (e[i] - c) * (e[i] - c);
    }
    const float d = std::sqrt(d2);
    return std::isfinite(d) && d < 64.f ? d : -1;
}

uint64_t g_hitSeq = 0;   // under g_mutex (shared by both hooks)

template <int N>
bool hk_attack(void* gm, void* target, const Vec3* hitPos) {
    uintptr_t player = 0;
    if (target && entt::read(reinterpret_cast<uintptr_t>(gm) + 0x8, player) && player && player == localActor()) {
        const float r = reachTo(reinterpret_cast<uintptr_t>(target));
        uint32_t ent = 0;
        entt::read(reinterpret_cast<uintptr_t>(target) + 0x18, ent);
        std::lock_guard lock(g_mutex);
        g_hits.push_back({ GetTickCount64(), ent, r, reinterpret_cast<uintptr_t>(target), ++g_hitSeq });
        while (g_hits.size() > 64) g_hits.pop_front();
    }
    return o_attack[N](gm, target, hitPos);
}

void* slot(uintptr_t vtblRva, int s) {
    uintptr_t fn = 0;
    if (!entt::read(game::info().base + vtblRva + 8 * s, fn)) return nullptr;
    return reinterpret_cast<void*>(fn);
}
}

void installHooks() {
    const auto& gi = game::info();
    if (gi.version != PC_TESTED_GAME_VERSION) { g_status = "not available on this game version"; return; }
    void* a = slot(kGameModeVtblRva, kSlotAttack);
    void* b = slot(kSurvivalModeVtblRva, kSlotAttack);
    const auto inText = [&](void* p) { const auto v = reinterpret_cast<uintptr_t>(p); return v >= gi.textBegin && v < gi.textEnd; };
    bool ok = a && inText(a) && hooks::create("GameMode::attack", a, &hk_attack<0>, &o_attack[0]);
    if (ok && b && b != a && inText(b)) ok = hooks::create("SurvivalMode::attack", b, &hk_attack<1>, &o_attack[1]);
    g_ready = ok;
    g_status = ok ? "ready" : "hook failed";
}

bool ready() { return g_ready; }

std::vector<Hit> recentHits(uint64_t withinMs) {
    const uint64_t now = GetTickCount64();
    std::lock_guard lock(g_mutex);
    std::vector<Hit> v;
    for (const auto& h : g_hits) if (now - h.atMs <= withinMs) v.push_back(h);
    return v;
}

std::vector<pc::sdk::Item> status() { return { { "Attack watch (combo/reach counters)", g_ready.load(), g_status } }; }

} // namespace pc::sdk::combat
