#include "pch.hpp"
#include "sdk/Blocks.hpp"
#include "sdk/Entt.hpp"
#include "core/GameInfo.hpp"
#include "core/Log.hpp"
#include "Version.hpp"

namespace pc::sdk::blocks {
namespace {

constexpr uint32_t kBlockSourceComp = entt::typeId("BlockSourceComponent");
constexpr uintptr_t kGameModeVtblRva = 0x1046FB70;      // GameMode (1.26.71.1)
constexpr uintptr_t kSurvivalModeVtblRva = 0x1046FC10;  // SurvivalMode wrapper
constexpr int kSlotGetBlock = 2, kSlotDestroyBlock = 2, kSlotAttack = 15;

std::atomic<int> g_nameOffset{-1};
std::mutex g_statusMutex;
std::string g_status = "not used yet";
thread_local std::unordered_map<const void*, std::string> t_names;   // block type -> name, per game thread

void* vfn(void* obj, int slot) { return (*reinterpret_cast<void***>(obj))[slot]; }

// ---- SEH-guarded calls into the game (plain functions, no C++ objects inside __try) ----
const void* sehGetBlock(void* bs, const BlockPos* p) {
    using Fn = const void* (*)(void*, const BlockPos*);
    __try {
        return reinterpret_cast<Fn>(vfn(bs, kSlotGetBlock))(bs, p);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

int sehDestroy(void* gm, const BlockPos* p, uint8_t face) {
    using Fn = bool (*)(void*, const BlockPos*, uint8_t);
    __try {
        return reinterpret_cast<Fn>(vfn(gm, kSlotDestroyBlock))(gm, p, face) ? 1 : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

int sehAttack(void* gm, void* target, const Vec3* pos) {
    using Fn = bool (*)(void*, void*, const Vec3*);
    __try {
        return reinterpret_cast<Fn>(vfn(gm, kSlotAttack))(gm, target, pos) ? 1 : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

// MSVC std::string at `p`: { union { char buf[16]; char* ptr; }; size_t size; size_t cap; }
bool readStdString(uintptr_t p, std::string& out) {
    uint64_t size = 0, cap = 0;
    if (!entt::read(p + 0x10, size) || !entt::read(p + 0x18, cap)) return false;
    if (size == 0 || size > 96 || cap < size || cap > 4096) return false;
    char buf[97]{};
    if (cap < 16) { if (!entt::safeRead(reinterpret_cast<void*>(p), buf, (size_t)size)) return false; }
    else {
        uintptr_t ptr = 0;
        if (!entt::read(p, ptr) || !ptr || !entt::safeRead(reinterpret_cast<void*>(ptr), buf, (size_t)size)) return false;
    }
    out.assign(buf, (size_t)size);
    for (char c : out) if ((unsigned char)c < 0x20 || (unsigned char)c > 0x7E) return false;
    return true;
}

uintptr_t blockType(const void* block) {
    uintptr_t legacy = 0;
    entt::read(reinterpret_cast<uintptr_t>(block) + 0x68, legacy);
    return legacy;
}

// Learns where the "minecraft:..." name sits inside a block type: it must work for two different types.
void calibrate(uintptr_t legacy) {
    static std::mutex m;
    static uintptr_t first = 0;
    static int firstOff = -1;
    std::lock_guard lock(m);
    if (g_nameOffset >= 0) return;
    for (int k = 0; k < 0x300; k += 8) {
        std::string s;
        if (!readStdString(legacy + k, s) || s.rfind("minecraft:", 0) != 0) continue;
        if (!first) { first = legacy; firstOff = k; return; }
        if (legacy != first && k == firstOff) {
            g_nameOffset = k;
            std::lock_guard sl(g_statusMutex);
            g_status = std::format("block names found (offset +0x{:X})", k);
            log::info("Blocks: names at block type +0x{:X} (e.g. {})", k, s);
            return;
        }
    }
}

} // namespace

void* blockSource(PlayerTick& t) {
    void* comp = entt::component(t.registry(), t.entity(), kBlockSourceComp, 16);
    uintptr_t ptr = 0, ctrl = 0;
    if (!comp || !entt::read(reinterpret_cast<uintptr_t>(comp), ptr) || !entt::read(reinterpret_cast<uintptr_t>(comp) + 8, ctrl) || !ptr || !ctrl) return nullptr;
    int32_t uses = 0;
    if (!entt::read(ctrl + 8, uses) || uses <= 0) return nullptr;   // the weak_ptr has expired
    return reinterpret_cast<void*>(ptr);
}

const void* getBlock(void* bs, const BlockPos& p) {
    if (!bs || p.y < -64 || p.y > 320) return nullptr;
    return sehGetBlock(bs, &p);
}

const std::string* name(const void* block) {
    if (!block) return nullptr;
    const uintptr_t legacy = blockType(block);
    if (!legacy) return nullptr;
    auto it = t_names.find(reinterpret_cast<const void*>(legacy));
    if (it != t_names.end()) return it->second.empty() ? nullptr : &it->second;
    if (g_nameOffset < 0) { calibrate(legacy); if (g_nameOffset < 0) return nullptr; }
    std::string s;
    if (!readStdString(legacy + g_nameOffset, s) || s.rfind("minecraft:", 0) != 0) s.clear();
    if (t_names.size() > 4096) t_names.clear();
    auto& slot = t_names[reinterpret_cast<const void*>(legacy)];
    slot = std::move(s);
    return slot.empty() ? nullptr : &slot;
}

bool namesReady() { return g_nameOffset >= 0; }

std::string status() {
    std::lock_guard lock(g_statusMutex);
    return g_status;
}

void* gameMode(uintptr_t player) {
    if (!player || game::info().version != PC_TESTED_GAME_VERSION) return nullptr;
    uintptr_t gm = 0, vt = 0, owner = 0;
    if (!entt::read(player + 0xAE0, gm) || !gm || !entt::read(gm, vt) || !entt::read(gm + 8, owner)) return nullptr;
    const uintptr_t base = game::info().base;
    if (vt != base + kGameModeVtblRva && vt != base + kSurvivalModeVtblRva) {   // not a GameMode we know
        static std::atomic<bool> logged{false};
        if (!logged.exchange(true)) log::warn("Blocks: your GameMode has an unknown class (vtable +0x{:X}); nuker/kill aura stay off", vt - base);
        return nullptr;
    }
    if (owner != player) return nullptr;
    return reinterpret_cast<void*>(gm);
}

bool destroyBlock(void* gm, const BlockPos& p, uint8_t face) {
    if (!gm) return false;
    const int r = sehDestroy(gm, &p, face);
    if (r < 0) log::warn("Blocks: destroyBlock failed at {} {} {}", p.x, p.y, p.z);
    return r > 0;
}

bool attack(void* gm, uintptr_t target, const Vec3& hitPos) {
    if (!gm || !target) return false;
    const int r = sehAttack(gm, reinterpret_cast<void*>(target), &hitPos);
    if (r < 0) log::warn("Blocks: attack failed");
    return r > 0;
}

} // namespace pc::sdk::blocks
