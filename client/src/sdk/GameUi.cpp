#include "pch.hpp"
#include "sdk/GameUi.hpp"
#include "sdk/Entt.hpp"
#include "sdk/Signatures.hpp"
#include "core/GameInfo.hpp"
#include "core/Hooks.hpp"
#include "core/Log.hpp"
#include "input/Input.hpp"
#include "Version.hpp"

#include <ctime>
#include <set>

namespace pc::sdk::gameui {
namespace {

// tools/re/FINDINGS-4-ui.md
constexpr size_t kEntry = 0x118, kHistBegin = 0x178, kHistEnd = 0x180, kHudTaken = 0x7E;
constexpr size_t kEntryText = 0x90, kEntryFiltered = 0xB0, kEntryFilteredOn = 0xD0;
constexpr size_t kHudRefresh = 0x11B0;
constexpr size_t kTree = 0x50, kRoot = 0x08;
constexpr size_t kCtlAbs = 0x10, kCtlName = 0x20, kCtlPos = 0x40, kCtlSize = 0x48, kCtlChildren = 0x98;
constexpr size_t kCscHoverColl = 0x1048, kCscHoverSlot = 0x1068;

bool tested() { return game::info().version == PC_TESTED_GAME_VERSION; }

std::atomic<int> g_tsFormat{-1};
std::atomic<bool> g_clearPending{false}, g_hideSidebar{false}, g_hotkeys{false};
std::atomic<uint16_t> g_lock{0};
std::atomic<void*> g_gui{nullptr};
std::atomic<uint64_t> c_stamped{0}, c_clears{0}, c_sidebar{0}, c_setup{0}, c_moved{0}, c_hovered{0}, c_swaps{0}, c_blocked{0};
bool g_hAdd = false, g_hHud = false, g_hSide = false, g_hSetup = false, g_hCsc = false;
std::atomic<bool> g_chatBroken{false}, g_uiBroken{false};

// ---- SEH-guarded calls (no C++ objects inside __try) ----
int sehAssign(uintptr_t fn, void* str, const char* text) {
    using F = void* (*)(void*, const char*);
    __try { reinterpret_cast<F>(fn)(str, text); return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
int sehCall1(uintptr_t fn, void* a) {
    using F = void (*)(void*);
    __try { reinterpret_cast<F>(fn)(a); return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
int sehWrite8(void* p, uint8_t v) { __try { *static_cast<uint8_t*>(p) = v; return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; } }
int sehWrite64(void* p, uint64_t v) { __try { *static_cast<uint64_t*>(p) = v; return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; } }
int sehWriteVec2(void* p, float x, float y) {
    __try { static_cast<float*>(p)[0] = x; static_cast<float*>(p)[1] = y; return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

// MSVC std::string at p (the game's layout is the same as ours).
bool readStr(uintptr_t p, std::string& out, size_t maxLen = 4096) {
    uint64_t size = 0, cap = 0;
    if (!entt::read(p + 0x10, size) || !entt::read(p + 0x18, cap) || size > maxLen || cap < size) return false;
    out.resize((size_t)size);
    if (!size) return true;
    if (cap < 16) return entt::safeRead(reinterpret_cast<void*>(p), out.data(), (size_t)size);
    uintptr_t d = 0;
    return entt::read(p, d) && d && entt::safeRead(reinterpret_cast<void*>(d), out.data(), (size_t)size);
}

// ---- Chat history ----
std::string stamp(int fmt) {
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &now);
    if (fmt == 1) return std::format("[{:02}:{:02}:{:02}] ", tm.tm_hour, tm.tm_min, tm.tm_sec);
    if (fmt == 2) return std::format("[{}:{:02} {}] ", tm.tm_hour % 12 ? tm.tm_hour % 12 : 12, tm.tm_min, tm.tm_hour < 12 ? "am" : "pm");
    return std::format("[{:02}:{:02}] ", tm.tm_hour, tm.tm_min);
}

bool history(uintptr_t gd, uintptr_t& b, uintptr_t& e) {
    if (!entt::read(gd + kHistBegin, b) || !entt::read(gd + kHistEnd, e) || !b || e < b || (e - b) % kEntry || (e - b) / kEntry > 100) return false;
    return true;
}

void prefix(uintptr_t field, const std::string& ts, uintptr_t assign) {
    std::string old;
    if (!readStr(field, old) || old.empty()) return;
    const std::string text = ts + old;
    if (sehAssign(assign, reinterpret_cast<void*>(field), text.c_str()) < 0 && !g_chatBroken.exchange(true))
        log::warn("Game UI: writing a chat line faulted; chat timestamps are off this session");
}

using Add_t = void (*)(void* gd, void* entry, int x);
Add_t o_add = nullptr;
void hk_add(void* gd, void* entry, int x) {
    o_add(gd, entry, x);
    g_gui = gd;
    const int fmt = g_tsFormat.load();
    const uintptr_t assign = sigs::get(sigs::Id::StringAssignCStr);
    if (fmt < 0 || !assign || g_chatBroken) return;
    uintptr_t b = 0, e = 0;
    if (!history(reinterpret_cast<uintptr_t>(gd), b, e) || e == b) return;
    const uintptr_t last = e - kEntry;   // the new line: the trim removes from the front
    uint32_t type = 0;
    if (!entt::read(last, type) || type < 1 || type > 8) return;
    const std::string ts = stamp(fmt);
    prefix(last + kEntryText, ts, assign);
    uint8_t filtered = 0;
    if (entt::read(last + kEntryFilteredOn, filtered) && filtered == 1) prefix(last + kEntryFiltered, ts, assign);
    ++c_stamped;
}

void clearChat() {
    const uintptr_t gd = reinterpret_cast<uintptr_t>(g_gui.load());
    const uintptr_t dtor = sigs::get(sigs::Id::ChatEntryDtor);
    uintptr_t b = 0, e = 0;
    if (!gd || !dtor || !history(gd, b, e)) return;
    for (uintptr_t p = b; p < e; p += kEntry)
        if (sehCall1(dtor, reinterpret_cast<void*>(p)) < 0) { log::warn("Game UI: clearing the chat faulted"); g_chatBroken = true; return; }
    sehWrite64(reinterpret_cast<void*>(gd + kHistEnd), b);
    sehWrite8(reinterpret_cast<void*>(gd + kHudTaken), 0);
    ++c_clears;
}

using HudTick_t = uint64_t (*)(void*, uintptr_t, uintptr_t, uintptr_t);
HudTick_t o_hudTick = nullptr;
uint64_t hk_hudTick(void* hud, uintptr_t a, uintptr_t b, uintptr_t c) {
    if (g_clearPending.exchange(false) && !g_chatBroken) {
        clearChat();
        sehWrite8(static_cast<uint8_t*>(hud) + kHudRefresh, 1);   // the HUD rebuilds its chat lines from the (now empty) list
    }
    return o_hudTick(hud, a, b, c);
}

// ---- Scoreboard sidebar ----
using Side_t = bool (*)(void*);
Side_t o_side = nullptr;
bool hk_side(void* helper) {
    if (g_hideSidebar) { ++c_sidebar; return false; }
    return o_side(helper);
}

// ---- Vanilla HUD controls ----
std::mutex g_tweakMutex;
std::vector<ControlTweak> g_tweaks;
std::atomic<bool> g_tweaksOn{false}, g_restore{false};
// What we wrote into each control, so we never take our own value for the game's (that made controls run away
// when another HUD-named screen was drawn in between) and can put it back. Kept per screen root; UI thread only.
struct Moved { float origX, origY, wroteX, wroteY; uintptr_t root; ULONGLONG seen; };
std::unordered_map<uintptr_t, Moved> g_moved;
std::unordered_map<uintptr_t, std::vector<ControlSeen>> g_seenByRoot;   // guarded by g_tweakMutex
std::set<std::string> g_roots;
std::set<std::string> g_loggedRoots;   // UI thread only
bool g_loggedMove = false;

void markDirty(uintptr_t c) {
    const uintptr_t fn = sigs::get(sigs::Id::UiMarkPositionDirty);
    if (fn && sehCall1(fn, reinterpret_cast<void*>(c)) < 0 && !g_uiBroken.exchange(true))
        log::warn("Game UI: moving a HUD control faulted; movable vanilla HUD is off this session");
}

template <class F>
void walk(uintptr_t root, F&& visit) {
    static thread_local std::vector<std::pair<uintptr_t, int>> stack;
    stack.clear();
    stack.push_back({ root, 0 });
    int n = 0;
    while (!stack.empty() && n++ < 4000) {
        auto [c, depth] = stack.back();
        stack.pop_back();
        std::string name;
        if (!readStr(c + kCtlName, name, 96)) continue;
        visit(c, name, depth);
        if (depth >= 24) continue;
        uintptr_t b = 0, e = 0;
        if (!entt::read(c + kCtlChildren, b) || !entt::read(c + kCtlChildren + 8, e) || e < b || (e - b) % 0x10 || (e - b) / 0x10 > 512) continue;
        for (uintptr_t p = b; p < e; p += 0x10) {
            uintptr_t child = 0;
            if (entt::read(p, child) && child) stack.push_back({ child, depth + 1 });
        }
    }
}

void applyTweaks(uintptr_t root, const std::string& rootName) {
    std::vector<ControlTweak> tweaks;
    { std::lock_guard lock(g_tweakMutex); tweaks = g_tweaks; }
    const bool restoring = g_restore.exchange(false) || tweaks.empty();
    const ULONGLONG now = GetTickCount64();
    std::vector<ControlSeen> seen;
    std::vector<std::string> topNames;
    walk(root, [&](uintptr_t c, const std::string& name, int depth) {
        if (depth == 1 && topNames.size() < 40) topNames.push_back(name);
        const ControlTweak* tw = nullptr;
        for (const auto& t : tweaks) if (t.name == name) { tw = &t; break; }
        auto it = g_moved.find(c);
        if (it != g_moved.end() && it->second.root != root) it = g_moved.end();   // a stale entry from a screen that's gone
        if (!tw && it == g_moved.end()) return;
        float cur[2]{}, abs[2]{}, size[2]{};
        if (!entt::safeRead(reinterpret_cast<void*>(c + kCtlPos), cur, 8) || !std::isfinite(cur[0]) || !std::isfinite(cur[1])) return;
        entt::safeRead(reinterpret_cast<void*>(c + kCtlAbs), abs, 8);
        entt::safeRead(reinterpret_cast<void*>(c + kCtlSize), size, 8);
        Moved m{ cur[0], cur[1], cur[0], cur[1], root, now };
        if (it != g_moved.end()) {
            m = it->second;
            m.seen = now;
            if (cur[0] != m.wroteX || cur[1] != m.wroteY) { m.origX = cur[0]; m.origY = cur[1]; }   // the game laid it out again
        }
        if (!tw || restoring) {   // put it back where the game wants it, and forget it
            if (it != g_moved.end()) {
                if (cur[0] == m.wroteX && cur[1] == m.wroteY && !g_uiBroken && sehWriteVec2(reinterpret_cast<void*>(c + kCtlPos), m.origX, m.origY) > 0) markDirty(c);
                g_moved.erase(it);
            }
            if (tw) seen.push_back({ name, abs[0], abs[1], size[0], size[1], false });
            return;
        }
        const float tx = m.origX + tw->dx, ty = m.origY + tw->dy + (tw->hide ? -20000.f : 0.f);
        if ((cur[0] != tx || cur[1] != ty) && !g_uiBroken && sehWriteVec2(reinterpret_cast<void*>(c + kCtlPos), tx, ty) > 0) {
            markDirty(c);
            ++c_moved;
            if (!g_loggedMove) {
                g_loggedMove = true;
                log::info("Game UI: moved '{}' from {:.1f},{:.1f} to {:.1f},{:.1f} (size {:.0f}x{:.0f})", name, m.origX, m.origY, tx, ty, size[0], size[1]);
            }
        }
        m.wroteX = tx; m.wroteY = ty;
        g_moved[c] = m;
        seen.push_back({ name, abs[0], abs[1], size[0], size[1], true });
    });
    // Controls of a screen that's no longer drawn: forget them after a while (never written to again).
    for (auto it = g_moved.begin(); it != g_moved.end();) it = now - it->second.seen > 5000 ? g_moved.erase(it) : std::next(it);
    if (g_loggedRoots.size() < 8 && g_loggedRoots.insert(rootName).second) {
        std::string s;
        for (const auto& n : topNames) s += (s.empty() ? "" : ", ") + n;
        log::info("Game UI: screen '{}' has {} top control(s): {}", rootName, topNames.size(), s.empty() ? "none" : s);
    }
    std::lock_guard lock(g_tweakMutex);
    if (seen.empty()) g_seenByRoot.erase(root);
    else g_seenByRoot[root] = std::move(seen);
}

// ---- HUD editor probe: the game's own HUD parts, read only ----
std::atomic<bool> g_probe{false};
std::vector<VanillaRect> g_vanilla;   // guarded by g_tweakMutex
float g_uiScale = 0.f;
constexpr const char* kVanillaControls[] = { "centered_gui_elements_at_bottom_middle", "chat_panel", "sidebar", "boss_health_grid", "hud_title_text" };

void probeRects(uintptr_t root) {
    float rootSize[2]{};
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    if (!entt::safeRead(reinterpret_cast<void*>(root + kCtlSize), rootSize, 8) || rootSize[0] < 50.f || rootSize[1] < 50.f) return;
    const float scale = ds.x / rootSize[0];
    std::vector<VanillaRect> found;
    walk(root, [&](uintptr_t c, const std::string& name, int) {
        for (const char* want : kVanillaControls) {
            if (name != want) continue;
            float abs[2]{}, size[2]{};
            if (!entt::safeRead(reinterpret_cast<void*>(c + kCtlAbs), abs, 8) || !entt::safeRead(reinterpret_cast<void*>(c + kCtlSize), size, 8)) return;
            if (!std::isfinite(abs[0]) || !std::isfinite(abs[1]) || size[0] <= 0.f || size[1] <= 0.f || size[0] > rootSize[0] * 1.5f) return;
            found.push_back({ name, abs[0] * scale, abs[1] * scale, size[0] * scale, size[1] * scale });
        }
    });
    std::lock_guard lock(g_tweakMutex);
    g_vanilla = std::move(found);
    g_uiScale = scale;
}

using Setup_t = uint64_t (*)(void*, void*, uintptr_t, uintptr_t);
Setup_t o_setup = nullptr;
uint64_t hk_setup(void* sv, void* ctx, uintptr_t a, uintptr_t b) {
    ++c_setup;
    if ((g_tweaksOn || !g_moved.empty() || g_probe) && !g_uiBroken && sv) {
        uintptr_t tree = 0, root = 0;
        std::string rootName;
        if (entt::read(reinterpret_cast<uintptr_t>(sv) + kTree, tree) && tree && entt::read(tree + kRoot, root) && root && readStr(root + kCtlName, rootName, 96)) {
            {
                std::lock_guard lock(g_tweakMutex);
                if (g_roots.size() < 32) g_roots.insert(rootName);
            }
            if ((g_tweaksOn || !g_moved.empty()) && rootName.find("hud") != std::string::npos) applyTweaks(root, rootName);
            if (g_probe && rootName == "hud_screen") probeRects(root);
        }
    }
    return o_setup(sv, ctx, a, b);
}

// ---- Container screens ----
using Hover_t = uint64_t (*)(void* csc, const void* coll, int slot);
using Click_t = uint64_t (*)(void* csc, const void* coll, int slot);
using CscTick_t = uint64_t (*)(void*, uintptr_t, uintptr_t, uintptr_t);
Hover_t o_hover = nullptr;
Click_t o_take = nullptr, o_place = nullptr, o_placeOne = nullptr;
CscTick_t o_cscTick = nullptr;
std::atomic<void*> g_hoverCsc{nullptr};

bool lockedSlot(const void* coll, int slot) {
    const uint16_t mask = g_lock.load();
    if (!mask || slot < 0 || slot > 8) return false;
    std::string c;
    if (!coll || !readStr(reinterpret_cast<uintptr_t>(coll), c, 96)) return false;
    return (c == "hotbar_items" || c == "combined_hotbar_and_inventory_items") && (mask & (1u << slot));
}

uint64_t hk_hover(void* csc, const void* coll, int slot) {
    ++c_hovered;
    g_hoverCsc = csc;
    return o_hover(csc, coll, slot);
}
uint64_t hk_take(void* csc, const void* coll, int slot) { if (lockedSlot(coll, slot)) { ++c_blocked; return 0; } return o_take(csc, coll, slot); }
uint64_t hk_place(void* csc, const void* coll, int slot) { if (lockedSlot(coll, slot)) { ++c_blocked; return 0; } return o_place(csc, coll, slot); }
uint64_t hk_placeOne(void* csc, const void* coll, int slot) { if (lockedSlot(coll, slot)) { ++c_blocked; return 0; } return o_placeOne(csc, coll, slot); }

int sehClick(Click_t fn, void* csc, const void* coll, int slot) {
    __try { fn(csc, coll, slot); return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

bool g_keyPrev[9]{};
void hotkeys(void* csc) {
    int pressed = -1;
    for (int i = 0; i < 9; ++i) {
        const bool down = input::keyDown('1' + i);
        if (down && !g_keyPrev[i]) pressed = i;
        g_keyPrev[i] = down;
    }
    if (pressed < 0 || !g_hotkeys || csc != g_hoverCsc.load() || !o_take || !o_place) return;
    std::string coll;
    int32_t slot = -1;
    const uintptr_t p = reinterpret_cast<uintptr_t>(csc);
    if (!entt::read(p + kCscHoverSlot, slot) || slot < 0 || !readStr(p + kCscHoverColl, coll, 96) || coll.empty()) return;
    const std::string hotbar = "hotbar_items";
    if ((coll == hotbar && slot == pressed) || (g_lock.load() & (1u << pressed))) return;
    if (lockedSlot(&coll, slot)) return;
    // Take the hovered stack, put it in the hotbar slot (swapping), then put what came back where the stack was.
    if (sehClick(o_take, csc, &coll, slot) < 0 || sehClick(o_place, csc, &hotbar, pressed) < 0 || sehClick(o_place, csc, &coll, slot) < 0) {
        log::warn("Game UI: an inventory hotkey swap faulted; inventory hotkeys are off this session");
        g_hotkeys = false;
        return;
    }
    ++c_swaps;
}

uint64_t hk_cscTick(void* csc, uintptr_t a, uintptr_t b, uintptr_t c) {
    const uint64_t r = o_cscTick(csc, a, b, c);
    if (g_hotkeys) hotkeys(csc);
    return r;
}

template <class T>
bool hook(sigs::Id id, const char* name, T* detour, T** orig) {
    const uintptr_t a = sigs::get(id);
    return a && hooks::create(name, reinterpret_cast<void*>(a), detour, orig);
}

} // namespace

void installHooks() {
    if (!tested()) return;
    g_hAdd = hook(sigs::Id::GuiAddToMessageList, "GuiData::_addToMessageList", &hk_add, &o_add);
    g_hHud = hook(sigs::Id::HudTick, "HudScreenController::tick", &hk_hudTick, &o_hudTick);
    g_hSide = hook(sigs::Id::HudSidebarVisible, "HudSidebar::isSidebarVisible", &hk_side, &o_side);
    g_hSetup = hook(sigs::Id::ScreenSetupAndRender, "ScreenView::setupAndRender", &hk_setup, &o_setup);
    const bool h1 = hook(sigs::Id::CscHovered, "ContainerScreenController::_onContainerSlotHovered", &hk_hover, &o_hover);
    const bool h2 = hook(sigs::Id::CscTakeAll, "ContainerScreenController::_handleTakeAll", &hk_take, &o_take);
    const bool h3 = hook(sigs::Id::CscPlaceAll, "ContainerScreenController::_handlePlaceAll", &hk_place, &o_place);
    const bool h4 = hook(sigs::Id::CscPlaceOne, "ContainerScreenController::_handlePlaceOne", &hk_placeOne, &o_placeOne);
    const bool h5 = hook(sigs::Id::CscTick, "ContainerScreenController::tick", &hk_cscTick, &o_cscTick);
    g_hCsc = h1 && h2 && h3 && h4 && h5;
}

void setTimestamps(int f) { g_tsFormat = f; }
bool timestampsReady() { return g_hAdd && sigs::get(sigs::Id::StringAssignCStr) && !g_chatBroken; }
void requestClearChat() { g_clearPending = true; }
bool clearChatReady() { return g_hAdd && g_hHud && sigs::get(sigs::Id::ChatEntryDtor) && !g_chatBroken; }
void setHideSidebar(bool h) { g_hideSidebar = h; }
bool sidebarReady() { return g_hSide; }

void setControlTweaks(const std::vector<ControlTweak>& t) {
    std::lock_guard lock(g_tweakMutex);
    if (t.empty() && !g_tweaks.empty()) g_restore = true;
    g_tweaks = t;
    g_tweaksOn = !t.empty();
}
bool hudControlsReady() { return g_hSetup && sigs::get(sigs::Id::UiMarkPositionDirty) && !g_uiBroken; }
std::vector<ControlSeen> controlsSeen() {
    std::lock_guard lock(g_tweakMutex);
    std::vector<ControlSeen> all;
    for (const auto& [root, v] : g_seenByRoot) all.insert(all.end(), v.begin(), v.end());
    return all;
}
std::vector<std::string> rootsSeen() { std::lock_guard lock(g_tweakMutex); return { g_roots.begin(), g_roots.end() }; }
void setProbe(bool on) { g_probe = on; if (!on) { std::lock_guard lock(g_tweakMutex); g_vanilla.clear(); } }
std::vector<VanillaRect> vanillaRects() { std::lock_guard lock(g_tweakMutex); return g_vanilla; }
float uiScale() { std::lock_guard lock(g_tweakMutex); return g_uiScale; }

void setInventoryHotkeys(bool on) { g_hotkeys = on; }
void setLockedHotbar(uint16_t mask) { g_lock = mask; }
bool containerReady() { return g_hCsc; }

Counters counters() {
    return { c_stamped.load(), c_clears.load(), c_sidebar.load(), c_setup.load(), c_moved.load(), c_hovered.load(), c_swaps.load(), c_blocked.load() };
}

std::vector<pc::sdk::Item> status() {
    return {
        { "Chat history", g_hAdd, g_chatBroken ? "a write faulted - off this session" : g_hAdd ? "hooked" : "not found" },
        { "Scoreboard sidebar", g_hSide, g_hSide ? "hooked" : "not found" },
        { "Vanilla HUD controls", g_hSetup, g_uiBroken ? "a write faulted - off this session" : g_hSetup ? "hooked" : "not found" },
        { "Container screens", g_hCsc, g_hCsc ? "hooked" : "not all found" },
    };
}

} // namespace pc::sdk::gameui
