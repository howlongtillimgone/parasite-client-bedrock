#include "pch.hpp"
#include "sdk/Options.hpp"
#include "sdk/Entt.hpp"
#include "core/GameInfo.hpp"
#include "core/Log.hpp"
#include "Version.hpp"

#include <map>

// FloatOption (1.26.70.3): vtable RVA 0x10351260; +0x08 impl* (holds the option id), +0x10 min, +0x14 max, +0x18 value.
// Field of view = id 0x2F (range 30..110), gamma = id 0x32 (range 0..1).
namespace pc::sdk::options {
namespace {

constexpr uintptr_t kFloatOptionVtblRva = 0x10351260;
constexpr uint32_t kFovId = 0x2F, kGammaId = 0x32;

std::atomic<bool> g_started{false}, g_done{false};
std::thread g_thread;
std::atomic<uintptr_t> g_fov{0}, g_gamma{0};
std::atomic<int> g_valOff{0x18};
std::mutex g_mutex;
std::string g_status = "not searched yet";

struct FloatOpt { uintptr_t vtbl; uintptr_t impl; float min, max, value; };

bool readOpt(uintptr_t p, FloatOpt& o) {
    uintptr_t vt = 0, impl = 0;
    float f[3]{};
    if (!entt::read(p, vt) || !entt::read(p + 8, impl) || !entt::safeRead(reinterpret_cast<void*>(p + 0x10), f, 12)) return false;
    o = { vt, impl, f[0], f[1], f[2] };
    return true;
}

// Finds `id` as a dword inside the option's impl object; returns its offset or -1.
int idOffset(uintptr_t impl, uint32_t id) {
    uint32_t buf[64];
    if (!impl || !entt::safeRead(reinterpret_cast<void*>(impl), buf, sizeof(buf))) return -1;
    for (int i = 0; i < 64; ++i) if (buf[i] == id) return i * 4;
    return -1;
}

void setStatus(std::string s) {
    log::info("Options: {}", s);
    std::lock_guard lock(g_mutex);
    g_status = std::move(s);
}

void search() {
    if (game::info().version != PC_TESTED_GAME_VERSION) { setStatus("not available on this game version"); g_done = true; return; }
    const uintptr_t vtbl = game::info().base + kFloatOptionVtblRva;
    std::vector<uintptr_t> found;
    MEMORY_BASIC_INFORMATION mbi{};
    uintptr_t addr = 0x10000;
    const auto t0 = GetTickCount64();
    while (VirtualQuery(reinterpret_cast<void*>(addr), &mbi, sizeof(mbi)) == sizeof(mbi)) {
        const uintptr_t base = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
        const size_t size = mbi.RegionSize;
        if (mbi.State == MEM_COMMIT && mbi.Type == MEM_PRIVATE && (mbi.Protect & PAGE_READWRITE) && !(mbi.Protect & PAGE_GUARD) && size < (512ull << 20)) {
            std::vector<uintptr_t> chunk(4096);
            for (size_t off = 0; off < size; off += chunk.size() * 8) {
                const size_t n = std::min(chunk.size(), (size - off) / 8);
                if (!entt::safeRead(reinterpret_cast<void*>(base + off), chunk.data(), n * 8)) break;
                for (size_t i = 0; i < n; ++i)
                    if (chunk[i] == vtbl) found.push_back(base + off + i * 8);
            }
        }
        addr = base + size;
        if (addr < base) break;
    }
    // Field of view: the option whose floats include the range 30..110 followed by its value.
    // The value offset is learned from it, then brightness is the 0..1 option whose impl holds id 0x32 where
    // the field of view's impl holds 0x2F.
    uintptr_t fov = 0, gamma = 0;
    int idOff = -1, valOff = 0x18;
    std::map<std::string, int> shapes;
    for (uintptr_t p : found) {
        float f[16]{};
        if (!entt::safeRead(reinterpret_cast<void*>(p + 0x08), f, sizeof(f))) continue;
        int minAt = -1;
        for (int k = 0; k + 2 < 16; ++k) if (f[k] == 30.f && f[k + 1] == 110.f && f[k + 2] >= 30.f && f[k + 2] <= 110.f) { minAt = k; break; }
        if (shapes.size() < 40) { auto key = std::format("{:g}/{:g}", f[2], f[3]); ++shapes[key]; }
        if (minAt < 0 || fov) continue;
        uintptr_t impl = 0;
        entt::read(p + 8, impl);
        const int k = idOffset(impl, kFovId);
        fov = p; idOff = k; valOff = 0x08 + (minAt + 2) * 4;
        log::info("Options: field of view at +0x{:X} (min/max at +0x{:X}), id {}", valOff, 0x08 + minAt * 4, k >= 0 ? std::format("at impl+0x{:X}", k) : "not found");
    }
    if (fov) {
        for (uintptr_t p : found) {
            float f[16]{};
            if (!entt::safeRead(reinterpret_cast<void*>(p + 0x08), f, sizeof(f))) continue;
            const int minAt = (valOff - 0x08) / 4 - 2;
            if (minAt < 0 || f[minAt] != 0.f || f[minAt + 1] != 1.f) continue;
            uintptr_t impl = 0;
            uint32_t id = 0;
            entt::read(p + 8, impl);
            if (idOff >= 0 && entt::read(impl + idOff, id) && id == kGammaId) { gamma = p; break; }
        }
    }
    {
        std::string sh;
        for (auto& [k, n] : shapes) sh += std::format(" {}x{}", k, n);
        log::info("Options: ranges seen at +0x10/+0x14:{}", sh);
    }
    g_valOff = valOff;
    g_fov = fov;
    g_gamma = gamma;
    setStatus(std::format("{} float options seen in {} ms; field of view {}, brightness {}", found.size(), GetTickCount64() - t0,
                          fov ? "found" : "NOT found", gamma ? "found" : "NOT found"));
    g_done = true;
}

bool getAt(uintptr_t p, float& v) { return p && entt::safeRead(reinterpret_cast<void*>(p + g_valOff.load()), &v, 4) && std::isfinite(v); }
bool setAt(uintptr_t p, float v) {
    if (!p || !std::isfinite(v)) return false;
    FloatOpt o;
    if (!readOpt(p, o) || o.vtbl != game::info().base + kFloatOptionVtblRva) return false;   // still the same object?
    *reinterpret_cast<float*>(p + g_valOff.load()) = v;
    return true;
}

} // namespace

void startSearch() {
    if (g_started.exchange(true)) return;
    g_thread = std::thread(search);
}

void shutdown() { if (g_thread.joinable()) g_thread.join(); }

bool ready() { return g_done && g_fov && g_gamma; }

std::string status() {
    std::lock_guard lock(g_mutex);
    return g_status;
}

bool getFov(float& v) { return getAt(g_fov, v); }
bool setFov(float v) { return setAt(g_fov, v); }
bool getGamma(float& v) { return getAt(g_gamma, v); }
bool setGamma(float v) { return setAt(g_gamma, v); }

} // namespace pc::sdk::options
