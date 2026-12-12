// Blocks the game's GameInput mouse/keyboard readings while the client menu is open.
//
// Minecraft (GDK) reads mouse and keyboard through GameInput, which gets raw input in a separate process
// (GameInputRawInputProxy.exe). The only in-process place to intercept it is the reading object the game
// queries: IGameInputReading::GetMouseState / GetKeyCount / GetKeyState (documented GameInput v0 layout).
//
// We never guess blindly: we create our own GameInput instance, take a live reading and check that the
// documented slots behave as documented before hooking anything. If a check fails we log it and do nothing.
#include "pch.hpp"
#include "input/GameInputBlock.hpp"
#include "core/Hooks.hpp"
#include "core/Log.hpp"

namespace pc::input::gameinput {
namespace {

// GameInput v0 (GDK GameInput.h) enum values and structs we rely on.
constexpr uint32_t kKindKeyboard = 0x00000010;
constexpr uint32_t kKindMouse = 0x00000020;

struct MouseState {
    uint32_t buttons;
    int64_t positionX;
    int64_t positionY;
    int64_t wheelX;
    int64_t wheelY;
};

// vtable slots: IUnknown 0-2, IGameInput: 3 GetCurrentTimestamp, 4 GetCurrentReading.
// IGameInputReading: 3 GetInputKind ... 14 GetKeyCount, 15 GetKeyState, 16 GetMouseState.
constexpr int kSlotGetCurrentReading = 4;
constexpr int kSlotGetInputKind = 3;
constexpr int kSlotGetKeyCount = 14;
constexpr int kSlotGetKeyState = 15;
constexpr int kSlotGetMouseState = 16;

using GameInputCreate_t = HRESULT(WINAPI*)(void** gameInput);
using GetCurrentReading_t = HRESULT(STDMETHODCALLTYPE*)(void* self, uint32_t kind, void* device, void** reading);
using GetInputKind_t = uint32_t(STDMETHODCALLTYPE*)(void* self);
using GetKeyCount_t = uint32_t(STDMETHODCALLTYPE*)(void* self);
using GetKeyState_t = uint32_t(STDMETHODCALLTYPE*)(void* self, uint32_t count, void* states);
using GetMouseState_t = bool(STDMETHODCALLTYPE*)(void* self, MouseState* state);
using Release_t = ULONG(STDMETHODCALLTYPE*)(void* self);

GetKeyCount_t o_GetKeyCount = nullptr;
GetKeyState_t o_GetKeyState = nullptr;
GetMouseState_t o_GetMouseState = nullptr;

std::atomic<bool> g_block{false};
std::atomic<bool> g_wheelBlock{false};   // the quick wheel is open: the game sees no mouse or keys
bool blockedNow() { return g_block || g_wheelBlock; }
std::atomic<bool> g_installed{false};
std::atomic<bool> g_seenMouse{false}, g_seenKeys{false};
std::string g_status = "not checked yet";
std::mutex g_statusMutex;

// Position bookkeeping so the game sees no movement while blocked and no jump afterwards.
std::mutex g_mouseMutex;
bool g_wasBlocked = false;
int64_t g_offX = 0, g_offY = 0, g_offWX = 0, g_offWY = 0;
int64_t g_frozenX = 0, g_frozenY = 0, g_frozenWX = 0, g_frozenWY = 0;

// Tweaks (see the header): written by commitTweaks on the render thread, read by the hooks.
Tweaks g_frame;                                   // render thread only
std::atomic<float> g_mouseScale{1.f};
std::atomic<bool> g_wheel{true};
std::atomic<int> g_cpsLimit[2]{};
std::array<std::atomic<uint8_t>, 4> g_holdKeys{};
std::array<std::atomic<uint8_t>, 8> g_hideKeys{};
std::atomic<uint64_t> c_hidden{0};
std::atomic<float> g_motionX{0}, g_motionY{0};
std::atomic<uint64_t> c_mouse{0}, c_keys{0}, c_added{0};

// Sensitivity: output position = base + scale * (raw - rawBase); re-based whenever the scale changes.
struct Axis {
    bool init = false;
    int64_t lastRaw = 0, lastOut = 0, rawBase = 0, outBase = 0;
    double scale = 1.0;
    int64_t apply(int64_t raw, double want) {
        if (!init) { init = true; lastRaw = rawBase = raw; lastOut = outBase = raw; scale = want; }
        if (want != scale) { rawBase = lastRaw; outBase = lastOut; scale = want; }
        lastRaw = raw;
        lastOut = outBase + (int64_t)std::llround((double)(raw - rawBase) * scale);
        return lastOut;
    }
};
Axis g_ax, g_ay, g_awx, g_awy;
int64_t g_motionLastX = 0, g_motionLastY = 0;
bool g_motionInit = false;

// Click limiter state (left, right).
bool g_rawPrev[2]{}, g_suppress[2]{};
std::deque<ULONGLONG> g_clicks[2];

// Keys the game sees: GameInputKeyState (GameInput v0), 12 bytes.
struct KeyState { uint32_t scanCode; uint32_t codePoint; uint8_t virtualKey; bool isDeadKey; };
static_assert(sizeof(KeyState) == 12);
std::mutex g_keyMutex;
std::array<KeyState, 256> g_keyTemplate{};
std::array<bool, 256> g_keyKnown{};

bool sameKey(uint8_t a, uint8_t b) {
    if (a == b) return true;
    auto generic = [](uint8_t v) -> uint8_t {
        if (v == VK_LCONTROL || v == VK_RCONTROL) return VK_CONTROL;
        if (v == VK_LSHIFT || v == VK_RSHIFT) return VK_SHIFT;
        if (v == VK_LMENU || v == VK_RMENU) return VK_MENU;
        return v;
    };
    return generic(a) == generic(b);
}

KeyState keyFor(uint8_t vk) {
    std::lock_guard lock(g_keyMutex);
    if (g_keyKnown[vk]) return g_keyTemplate[vk];
    for (int v = 0; v < 256; ++v)
        if (g_keyKnown[v] && sameKey((uint8_t)v, vk)) return g_keyTemplate[v];   // e.g. learned Left Ctrl for Ctrl
    return { MapVirtualKeyW(vk, MAPVK_VK_TO_VSC), 0, vk, false };
}

void* vfn(void* obj, int slot) { return (*reinterpret_cast<void***>(obj))[slot]; }

void setStatus(std::string s) {
    log::info("GameInput block: {}", s);
    std::lock_guard lock(g_statusMutex);
    g_status = std::move(s);
}

bool STDMETHODCALLTYPE hk_GetMouseState(void* self, MouseState* s) {
    const bool r = o_GetMouseState(self, s);
    if (!g_seenMouse.exchange(true)) log::info("GameInput block: the game reads the mouse here");
    if (!r || !s) return r;
    ++c_mouse;
    std::lock_guard lock(g_mouseMutex);
    // Raw movement (mouse-strokes HUD, quick wheel), taken before blocking so it still counts while the game is blocked.
    if (!g_motionInit) { g_motionInit = true; g_motionLastX = s->positionX; g_motionLastY = s->positionY; }
    {
        const int64_t mdx = s->positionX - g_motionLastX, mdy = s->positionY - g_motionLastY;
        g_motionLastX = s->positionX; g_motionLastY = s->positionY;
        if (mdx || mdy) { g_motionX = g_motionX + (float)mdx; g_motionY = g_motionY + (float)mdy; }
    }
    const bool block = blockedNow();
    if (block) {
        if (!g_wasBlocked) {
            g_frozenX = s->positionX - g_offX; g_frozenY = s->positionY - g_offY;
            g_frozenWX = s->wheelX - g_offWX; g_frozenWY = s->wheelY - g_offWY;
            g_wasBlocked = true;
        }
        g_offX = s->positionX - g_frozenX; g_offY = s->positionY - g_frozenY;
        g_offWX = s->wheelX - g_frozenWX; g_offWY = s->wheelY - g_frozenWY;
        s->buttons = 0;
    } else {
        g_wasBlocked = false;
    }
    s->positionX -= g_offX; s->positionY -= g_offY;
    s->wheelX -= g_offWX; s->wheelY -= g_offWY;

    // Sensitivity and wheel.
    const double scale = std::clamp((double)g_mouseScale.load(), 0.05, 10.0);
    s->positionX = g_ax.apply(s->positionX, scale);
    s->positionY = g_ay.apply(s->positionY, scale);
    const double wheel = g_wheel ? 1.0 : 0.0;
    s->wheelX = g_awx.apply(s->wheelX, wheel);
    s->wheelY = g_awy.apply(s->wheelY, wheel);

    // Click limiter: a press beyond the limit is held back until the button is released.
    const ULONGLONG now = GetTickCount64();
    for (int b = 0; b < 2; ++b) {
        const uint32_t bit = 1u << b;
        const bool raw = (s->buttons & bit) != 0;
        const int limit = g_cpsLimit[b];
        auto& q = g_clicks[b];
        while (!q.empty() && now - q.front() > 1000) q.pop_front();
        if (raw && !g_rawPrev[b]) {
            if (limit > 0 && (int)q.size() >= limit) g_suppress[b] = true;
            else { g_suppress[b] = false; q.push_back(now); }
        }
        if (!raw) g_suppress[b] = false;
        g_rawPrev[b] = raw;
        if (g_suppress[b]) s->buttons &= ~bit;
    }
    return r;
}

int heldCount() {
    int n = 0;
    for (auto& k : g_holdKeys) if (k.load()) ++n;
    return n;
}

uint32_t STDMETHODCALLTYPE hk_GetKeyCount(void* self) {
    if (!g_seenKeys.exchange(true)) log::info("GameInput block: the game reads the keyboard here");
    if (blockedNow()) return 0;
    return o_GetKeyCount(self) + (uint32_t)heldCount();
}

uint32_t STDMETHODCALLTYPE hk_GetKeyState(void* self, uint32_t count, void* states) {
    if (blockedNow()) return 0;
    uint32_t got = o_GetKeyState(self, count, states);
    ++c_keys;
    auto* ks = static_cast<KeyState*>(states);
    if (!ks) return got;
    got = std::min(got, count);
    {
        // Learn what real keys look like, so held keys we add look exactly the same.
        std::lock_guard lock(g_keyMutex);
        for (uint32_t i = 0; i < got; ++i) {
            const uint8_t vk = ks[i].virtualKey;
            if (!g_keyKnown[vk]) {
                g_keyKnown[vk] = true;
                g_keyTemplate[vk] = ks[i];
                if (vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_SHIFT || vk == VK_LSHIFT)
                    log::info("GameInput: key vk 0x{:X} scan 0x{:X}", vk, ks[i].scanCode);
            }
        }
    }
    // Keys the game shouldn't see: dropped from the list (freecam).
    if (g_hideKeys[0].load()) {
        uint32_t w = 0;
        for (uint32_t i = 0; i < got; ++i) {
            bool hidden = false;
            for (auto& h : g_hideKeys) { const uint8_t vk = h.load(); if (vk && sameKey(ks[i].virtualKey, vk)) { hidden = true; break; } }
            if (hidden) { ++c_hidden; continue; }
            ks[w++] = ks[i];
        }
        got = w;
    }
    for (auto& h : g_holdKeys) {
        const uint8_t vk = h.load();
        if (!vk || got >= count) continue;
        bool present = false;
        for (uint32_t i = 0; i < got && !present; ++i) present = sameKey(ks[i].virtualKey, vk);
        if (!present) { ks[got++] = keyFor(vk); ++c_added; }
    }
    return got;
}

// Plain function (no C++ objects) so SEH can catch a bad call.
int probe(GameInputCreate_t create, void** outReadingVtbl, uint32_t* outKind, int* outStep) {
    *outStep = 0;
    void* gi = nullptr;
    __try {
        if (FAILED(create(&gi)) || !gi) return -1;
        *outStep = 1;
        auto getReading = reinterpret_cast<GetCurrentReading_t>(vfn(gi, kSlotGetCurrentReading));
        void* reading = nullptr;
        uint32_t asked = kKindMouse;
        HRESULT hr = getReading(gi, kKindMouse, nullptr, &reading);
        if (FAILED(hr) || !reading) { asked = kKindKeyboard; reading = nullptr; hr = getReading(gi, kKindKeyboard, nullptr, &reading); }
        if (FAILED(hr) || !reading) { reinterpret_cast<Release_t>(vfn(gi, 2))(gi); return -2; }   // no input yet: try later
        *outStep = 2;
        const uint32_t kind = reinterpret_cast<GetInputKind_t>(vfn(reading, kSlotGetInputKind))(reading);
        *outKind = kind;
        int result = 0;
        if (!(kind & asked) || kind >= 0x10000000u) result = -3;
        if (!result && asked == kKindMouse) {
            *outStep = 3;
            MouseState ms{};
            const bool ok = reinterpret_cast<GetMouseState_t>(vfn(reading, kSlotGetMouseState))(reading, &ms);
            if (!ok || ms.buttons > 0xFFFF) result = -4;
        }
        if (!result) *outReadingVtbl = *reinterpret_cast<void**>(reading);
        reinterpret_cast<Release_t>(vfn(reading, 2))(reading);
        reinterpret_cast<Release_t>(vfn(gi, 2))(gi);
        return result;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -10;
    }
}

} // namespace

bool tryInstall() {
    if (g_installed) return true;
    HMODULE mod = GetModuleHandleW(L"GameInputRedist.dll");
    if (!mod) mod = GetModuleHandleW(L"GameInput.dll");
    if (!mod) { setStatus("GameInput is not loaded in the game"); return false; }
    auto create = reinterpret_cast<GameInputCreate_t>(GetProcAddress(mod, "GameInputCreate"));
    if (!create) { setStatus("GameInputCreate not exported"); return false; }

    void* vtbl = nullptr;
    uint32_t kind = 0;
    int step = 0;
    const int r = probe(create, &vtbl, &kind, &step);
    if (r == -2) return false;   // no reading yet (nothing pressed since start); the caller retries
    if (r != 0) {
        setStatus(std::format("layout check failed (code {}, step {}, kind 0x{:X}); not hooking", r, step, kind));
        g_installed = true;   // don't keep retrying something that doesn't match
        return false;
    }
    void** v = static_cast<void**>(vtbl);
    bool ok = hooks::create("GameInput GetMouseState", v[kSlotGetMouseState], &hk_GetMouseState, &o_GetMouseState);
    ok &= hooks::create("GameInput GetKeyCount", v[kSlotGetKeyCount], &hk_GetKeyCount, &o_GetKeyCount);
    ok &= hooks::create("GameInput GetKeyState", v[kSlotGetKeyState], &hk_GetKeyState, &o_GetKeyState);
    g_installed = true;
    setStatus(ok ? std::format("installed (reading kind 0x{:X})", kind) : "hooks failed");
    return ok;
}

void setBlocked(bool blocked) { g_block = blocked; }
void setWheelBlocked(bool blocked) { g_wheelBlock = blocked; }

Tweaks& frameTweaks() { return g_frame; }

void commitTweaks() {
    g_mouseScale = g_frame.mouseScale;
    g_wheel = g_frame.wheel;
    g_cpsLimit[0] = g_frame.cpsLimit[0];
    g_cpsLimit[1] = g_frame.cpsLimit[1];
    for (int i = 0; i < 4; ++i) g_holdKeys[i] = blockedNow() ? (uint8_t)0 : g_frame.holdKeys[i];
    for (int i = 0; i < 8; ++i) g_hideKeys[i] = g_frame.hideKeys[i];
    g_frame = Tweaks{};
}

Counters counters() {
    int learned = 0;
    { std::lock_guard lock(g_keyMutex); for (bool k : g_keyKnown) learned += k ? 1 : 0; }
    return { c_mouse.load(), c_keys.load(), c_added.load(), c_hidden.load(), learned };
}

void takeMouseMotion(float& dx, float& dy) {
    dx = g_motionX.exchange(0.f);
    dy = g_motionY.exchange(0.f);
}

std::string status() {
    std::lock_guard lock(g_statusMutex);
    return g_status;
}

} // namespace pc::input::gameinput
