// Changes what the game reads from the mouse: nothing while the client menu is open, and sensitivity, wheel and click
// limits while you play.
//
// Minecraft (GDK) reads the mouse through GameInput, which gets raw input in a separate process
// (GameInputRawInputProxy.exe). The only in-process place to intercept it is the reading object the game queries:
// IGameInputReading::GetMouseState (and GetKeyCount / GetKeyState for keyboards that report through it). Ordinary key
// presses reach the game as window messages, so held and hidden keys are handled in Input.cpp.
//
// GameInput has several versions, each with its own functions in the DLL, so hooking the wrong one does nothing at all.
// The version comes from the interface ids inside the game: 1.26.71 starts with v0 and then asks it for v2.
// We never guess blindly: we take a live reading of that version and check that the documented slots behave as documented
// before hooking anything. If a check fails we log it and do nothing.
#include "pch.hpp"
#include "input/GameInputBlock.hpp"
#include "input/Input.hpp"
#include "input/InputLogic.hpp"
#include "core/GameInfo.hpp"
#include "core/Hooks.hpp"
#include "core/Log.hpp"

namespace pc::input::gameinput {
namespace {

constexpr uint32_t kKindKeyboard = 0x00000010;
constexpr uint32_t kKindMouse = 0x00000020;

// GameInputMouseState, from Microsoft's GameInput.h.
struct MouseStateV0 { uint32_t buttons; int64_t x, y, wheelX, wheelY; };
struct MouseStateV1 { uint32_t buttons, positions; int64_t x, y, screenX, screenY, wheelX, wheelY; };   // v1 to v4
static_assert(sizeof(MouseStateV0) == 40 && sizeof(MouseStateV1) == 56);

// vtable slots: IUnknown 0-2, IGameInput: 3 GetCurrentTimestamp, 4 GetCurrentReading. IGameInputReading: 3 GetInputKind.
constexpr int kSlotGetCurrentReading = 4;
constexpr int kSlotGetInputKind = 3;
struct Layout { int version; GUID iid; int getDevice, getKeyCount, getKeyState, getMouseState; };
constexpr Layout kLayouts[] = {   // newest first; the ids are IGameInput's
    { 4, { 0xF2DAAE4C, 0x4D21, 0x4250, { 0x89, 0x53, 0x4F, 0x79, 0x1E, 0x62, 0x79, 0xAB } }, 5, 12, 13, 14 },
    { 3, { 0x20EFC1C7, 0x5D9A, 0x43BA, { 0xB2, 0x6F, 0xB8, 0x07, 0xFA, 0x48, 0x60, 0x9C } }, 5, 12, 13, 14 },
    { 2, { 0xBBAA66D2, 0x837A, 0x40F7, { 0xA3, 0x03, 0x91, 0x7D, 0x50, 0x09, 0x55, 0xF4 } }, 5, 12, 13, 14 },
    { 1, { 0x40FFB7E4, 0x6150, 0x407A, { 0xB4, 0x39, 0x13, 0x2B, 0xAD, 0xC0, 0x8D, 0x2D } }, 5, 12, 13, 14 },
    { 0, { 0x11BE2A7E, 0x4254, 0x445A, { 0x9C, 0x09, 0xFF, 0xC4, 0x0F, 0x00, 0x69, 0x18 } }, 6, 14, 15, 16 },
};
const Layout* g_layout = nullptr;   // the version the game uses; set before the hooks go in

using GameInputCreate_t = HRESULT(WINAPI*)(void** gameInput);
using GameInputInitialize_t = HRESULT(WINAPI*)(REFIID iid, void** gameInput);
using GetCurrentReading_t = HRESULT(STDMETHODCALLTYPE*)(void* self, uint32_t kind, void* device, void** reading);
using GetInputKind_t = uint32_t(STDMETHODCALLTYPE*)(void* self);
using GetDevice_t = void(STDMETHODCALLTYPE*)(void* self, void** device);
using GetKeyCount_t = uint32_t(STDMETHODCALLTYPE*)(void* self);
using GetKeyState_t = uint32_t(STDMETHODCALLTYPE*)(void* self, uint32_t count, void* states);
using GetMouseState_t = bool(STDMETHODCALLTYPE*)(void* self, void* state);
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

// Tweaks (see the header): written by commitTweaks on the render thread, read by the hooks.
Tweaks g_frame;                                   // render thread only
std::atomic<float> g_mouseScale{1.f};
std::atomic<bool> g_wheel{true};
std::atomic<int> g_cpsLimit[2]{};
std::array<std::atomic<uint8_t>, 8> g_hideKeys{};
std::atomic<float> g_motionX{0}, g_motionY{0};
std::atomic<uint64_t> c_mouse{0}, c_keys{0};

// Every connected mouse has its own running position, and the game reads all of them each frame.
struct Mouse { void* device = nullptr; uint64_t used = 0; logic::MouseFeed feed; };
std::mutex g_mouseMutex;
std::array<Mouse, 16> g_mice{};
logic::ClickLog g_clicks[2];

struct KeyState { uint32_t scanCode; uint32_t codePoint; uint8_t virtualKey; bool isDeadKey; };   // the same in every version
static_assert(sizeof(KeyState) == 12);

// Left and right Shift, Ctrl and Alt all count as the plain key, which is what key messages carry.
uint8_t plainKey(uint8_t v) {
    if (v == VK_LCONTROL || v == VK_RCONTROL) return VK_CONTROL;
    if (v == VK_LSHIFT || v == VK_RSHIFT) return VK_SHIFT;
    if (v == VK_LMENU || v == VK_RMENU) return VK_MENU;
    return v;
}

void* vfn(void* obj, int slot) { return (*reinterpret_cast<void***>(obj))[slot]; }

void setStatus(std::string s) {
    log::info("GameInput block: {}", s);
    std::lock_guard lock(g_statusMutex);
    g_status = std::move(s);
}

logic::MouseFeed& feedFor(void* reading, uint64_t now) {
    void* device = nullptr;   // stays the same for as long as the mouse is connected
    reinterpret_cast<GetDevice_t>(vfn(reading, g_layout->getDevice))(reading, &device);
    if (device) reinterpret_cast<Release_t>(vfn(device, 2))(device);
    Mouse* pick = &g_mice[0];
    for (auto& m : g_mice) {
        if (m.used && m.device == device) { m.used = now; return m.feed; }
        if (m.used < pick->used) pick = &m;
    }
    *pick = Mouse{ device, now, {} };
    return pick->feed;
}

template <class State> void tweakMouse(void* reading, State& s) {
    constexpr bool screen = requires { s.screenX; };
    logic::MouseSample m{ s.buttons, s.x, s.y, 0, 0, s.wheelX, s.wheelY };
    if constexpr (screen) { m.screenX = s.screenX; m.screenY = s.screenY; }
    const logic::MouseTweaks t{ blockedNow(), std::clamp((double)g_mouseScale.load(), 0.05, 10.0), g_wheel, { g_cpsLimit[0], g_cpsLimit[1] } };
    const uint64_t now = GetTickCount64();
    float dx = 0, dy = 0;
    {
        std::lock_guard lock(g_mouseMutex);
        feedFor(reading, now).apply(m, t, now, g_clicks, dx, dy);
    }
    // Real movement (mouse-strokes HUD, quick wheel): it still counts while the game is blocked.
    if (dx != 0.f) g_motionX.fetch_add(dx);
    if (dy != 0.f) g_motionY.fetch_add(dy);
    s.buttons = m.buttons;
    s.x = m.x; s.y = m.y; s.wheelX = m.wheelX; s.wheelY = m.wheelY;
    if constexpr (screen) { s.screenX = m.screenX; s.screenY = m.screenY; }
}

bool STDMETHODCALLTYPE hk_GetMouseState(void* self, void* state) {
    const bool r = o_GetMouseState(self, state);
    if (!g_seenMouse.exchange(true)) log::info("GameInput block: the game reads the mouse here");
    if (!r || !state) return r;
    ++c_mouse;
    if (g_layout->version == 0) tweakMouse(self, *static_cast<MouseStateV0*>(state));
    else tweakMouse(self, *static_cast<MouseStateV1*>(state));
    return r;
}

uint32_t STDMETHODCALLTYPE hk_GetKeyCount(void* self) {
    if (!g_seenKeys.exchange(true)) log::info("GameInput block: the game reads the keyboard here");
    return blockedNow() ? 0 : o_GetKeyCount(self);
}

uint32_t STDMETHODCALLTYPE hk_GetKeyState(void* self, uint32_t count, void* states) {
    if (!g_seenKeys.exchange(true)) log::info("GameInput block: the game reads the keyboard here");
    ++c_keys;
    if (blockedNow()) return 0;
    const uint32_t got = std::min(o_GetKeyState(self, count, states), count);
    auto* ks = static_cast<KeyState*>(states);
    if (!ks || !g_hideKeys[0].load()) return got;
    // Keys the game shouldn't see: dropped from the list (freecam).
    uint32_t w = 0;
    for (uint32_t i = 0; i < got; ++i) {
        bool hidden = false;
        for (auto& h : g_hideKeys) hidden |= h.load() && plainKey(h.load()) == plainKey(ks[i].virtualKey);
        if (!hidden) ks[w++] = ks[i];
    }
    return w;
}

// The newest GameInput version whose interface id is in the game's read-only data.
const Layout& findLayout() {
    const auto& g = game::info();
    for (const auto& l : kLayouts) {
        const auto* id = reinterpret_cast<const uint8_t*>(&l.iid);
        const std::span<const uint8_t> data(reinterpret_cast<const uint8_t*>(g.rdataBegin), g.rdataEnd - g.rdataBegin);
        if (std::search(data.begin(), data.end(), std::boyer_moore_horspool_searcher(id, id + sizeof(GUID))) != data.end()) return l;
    }
    return kLayouts[std::size(kLayouts) - 1];
}

// Our own GameInput object of that version. Kept between tries: a new one needs a moment before it has readings.
void* g_gi = nullptr;

// Plain function (no C++ objects) so SEH can catch a bad call.
int probe(const Layout* l, GameInputCreate_t create, GameInputInitialize_t initialize, void** outReadingVtbl, uint32_t* outKind, int* outStep) {
    *outStep = 0;
    __try {
        if (!g_gi) {
            const HRESULT hr = initialize ? initialize(l->iid, &g_gi) : l->version == 0 && create ? create(&g_gi) : E_NOTIMPL;
            if (FAILED(hr) || !g_gi) { g_gi = nullptr; return -1; }
        }
        *outStep = 1;
        auto getReading = reinterpret_cast<GetCurrentReading_t>(vfn(g_gi, kSlotGetCurrentReading));
        void* reading = nullptr;
        uint32_t asked = kKindMouse;
        HRESULT hr = getReading(g_gi, kKindMouse, nullptr, &reading);
        if (FAILED(hr) || !reading) { asked = kKindKeyboard; reading = nullptr; hr = getReading(g_gi, kKindKeyboard, nullptr, &reading); }
        if (FAILED(hr) || !reading) return -2;   // no input yet: try later
        *outStep = 2;
        const uint32_t kind = reinterpret_cast<GetInputKind_t>(vfn(reading, kSlotGetInputKind))(reading);
        *outKind = kind;
        int result = 0;
        if (!(kind & asked) || kind >= 0x10000000u) result = -3;
        if (!result && asked == kKindMouse) {
            *outStep = 3;
            alignas(8) uint8_t state[128]{};   // bigger than any version's
            const bool ok = reinterpret_cast<GetMouseState_t>(vfn(reading, l->getMouseState))(reading, state);
            if (!ok || *reinterpret_cast<uint32_t*>(state) > 0xFFFF) result = -4;
        }
        if (!result) {
            *outStep = 4;
            void* device = nullptr;
            reinterpret_cast<GetDevice_t>(vfn(reading, l->getDevice))(reading, &device);
            if (device) reinterpret_cast<Release_t>(vfn(device, 2))(device);
            else result = -5;
        }
        if (!result) *outReadingVtbl = *reinterpret_cast<void**>(reading);
        reinterpret_cast<Release_t>(vfn(reading, 2))(reading);
        reinterpret_cast<Release_t>(vfn(g_gi, 2))(g_gi);
        g_gi = nullptr;
        return result;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_gi = nullptr;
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
    auto initialize = reinterpret_cast<GameInputInitialize_t>(GetProcAddress(mod, "GameInputInitialize"));
    if (!create && !initialize) { setStatus("GameInput can't be opened (no known function exported)"); return false; }
    if (!g_layout) g_layout = &findLayout();

    void* vtbl = nullptr;
    uint32_t kind = 0;
    int step = 0;
    const int r = probe(g_layout, create, initialize, &vtbl, &kind, &step);
    if (r == -2) return false;   // no reading yet (nothing pressed since start); the caller retries
    if (r != 0) {
        setStatus(std::format("GameInput v{} layout check failed (code {}, step {}, kind 0x{:X}); not hooking", g_layout->version, r, step, kind));
        g_installed = true;   // don't keep retrying something that doesn't match
        return false;
    }
    void** v = static_cast<void**>(vtbl);
    bool ok = hooks::create("GameInput GetMouseState", v[g_layout->getMouseState], &hk_GetMouseState, &o_GetMouseState);
    ok &= hooks::create("GameInput GetKeyCount", v[g_layout->getKeyCount], &hk_GetKeyCount, &o_GetKeyCount);
    ok &= hooks::create("GameInput GetKeyState", v[g_layout->getKeyState], &hk_GetKeyState, &o_GetKeyState);
    g_installed = true;
    setStatus(ok ? std::format("installed (GameInput v{}, reading kind 0x{:X})", g_layout->version, kind) : "hooks failed");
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
    for (int i = 0; i < 8; ++i) g_hideKeys[i] = g_frame.hideKeys[i];
    // In a screen or another window nothing is held or hidden: a held Shift would move whole stacks in your inventory.
    KeyWish w;
    if (blockedNow()) w.hidden.set();
    else if (input::gameplayFocus()) {
        for (uint8_t k : g_frame.holdKeys) if (k) w.held.set(plainKey(k));
        for (uint8_t k : g_frame.hideKeys) if (k) w.hidden.set(plainKey(k));
    }
    input::wishKeys(w);
    g_frame = Tweaks{};
}

Counters counters() { return { c_mouse.load(), c_keys.load(), input::heldKeyPresses() }; }

void takeMouseMotion(float& dx, float& dy) {
    dx = g_motionX.exchange(0.f);
    dy = g_motionY.exchange(0.f);
}

std::string status() {
    std::lock_guard lock(g_statusMutex);
    return g_status;
}

} // namespace pc::input::gameinput
