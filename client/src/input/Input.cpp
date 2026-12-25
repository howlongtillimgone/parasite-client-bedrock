#include "pch.hpp"
#include "input/Input.hpp"
#include "input/GameInputBlock.hpp"
#include "input/InputLogic.hpp"
#include "core/Hooks.hpp"
#include "core/Log.hpp"
#include "render/Overlay.hpp"

namespace pc::input {
namespace {

struct Event {
    enum class Type { Button, Wheel, Key, Char, Focus } type;
    int a = 0;      // button index / vk / char / focus
    int b = 0;      // down
    float f = 0;    // wheel delta
};

std::mutex g_mutex;
std::vector<Event> g_events;
std::atomic<bool> g_menuOpen{false};
HWND g_hwnd = nullptr;
struct Sub { HWND hwnd; WNDPROC orig; };
std::vector<Sub> g_subs;

using ClipCursor_t = BOOL(WINAPI*)(const RECT*);
ClipCursor_t o_ClipCursor = nullptr;
std::mutex g_clipMutex;
bool g_gameClipSet = false;
RECT g_gameClip{};

// Raw input: Minecraft (GDK) reads mouse and keyboard through GameInput, which pulls raw input on its own
// hidden window. While the menu is open every raw mouse event is emptied and key presses become releases,
// so the game sees no movement, clicks or keys - whatever window or thread reads them.
using GetRawInputData_t = UINT(WINAPI*)(HRAWINPUT, UINT, LPVOID, PUINT, UINT);
using GetRawInputBuffer_t = UINT(WINAPI*)(PRAWINPUT, PUINT, UINT);
using SetCursorPos_t = BOOL(WINAPI*)(int, int);
GetRawInputData_t o_GetRawInputData = nullptr;
GetRawInputBuffer_t o_GetRawInputBuffer = nullptr;
SetCursorPos_t o_SetCursorPos = nullptr;
SetCursorPos_t o_SetPhysicalCursorPos = nullptr;

std::mutex g_cpsMutex;
std::deque<ULONGLONG> g_clicks[2];
ULONGLONG g_lastRawClick = 0;

bool g_capturing = false;
std::atomic<uint32_t> g_moveKeys{0};
std::atomic<bool> g_seenRawMouse{false}, g_seenRawKeys{false}, g_seenKeyMsg{false}, g_seenClickMsg{false}, g_seenClip{false};

void once(std::atomic<bool>& flag, const char* what) {
    if (!flag.exchange(true)) log::info("Input: first {} seen", what);
}
bool g_heldAtCapture[256]{};

std::string callerModule(void* ret) {
    HMODULE m = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCWSTR>(ret), &m)) return "?";
    wchar_t name[MAX_PATH]{};
    GetModuleFileNameW(m, name, MAX_PATH);
    return toUtf8(std::filesystem::path(name).filename().wstring());
}

void neutralise(RAWINPUT* ri, UINT bytes) {
    if (bytes < sizeof(RAWINPUTHEADER)) return;
    if (ri->header.dwType == RIM_TYPEMOUSE && bytes >= sizeof(RAWINPUTHEADER) + sizeof(RAWMOUSE)) {
        RAWMOUSE& m = ri->data.mouse;
        if (!(m.usFlags & MOUSE_MOVE_ABSOLUTE)) { m.lLastX = 0; m.lLastY = 0; }
        m.usButtonFlags = 0;
        m.usButtonData = 0;
        m.ulRawButtons = 0;
    } else if (ri->header.dwType == RIM_TYPEKEYBOARD && bytes >= sizeof(RAWINPUTHEADER) + sizeof(RAWKEYBOARD)) {
        RAWKEYBOARD& k = ri->data.keyboard;
        if (!(k.Flags & RI_KEY_BREAK)) {
            k.Flags |= RI_KEY_BREAK;     // a press becomes a release: nothing reaches the game, nothing sticks
            k.Message = k.Message == WM_SYSKEYDOWN ? WM_SYSKEYUP : WM_KEYUP;
        }
    }
}

std::atomic<bool> g_seenRawData{false}, g_seenRawBuffer{false}, g_seenSetCursor{false};

UINT WINAPI hk_GetRawInputData(HRAWINPUT h, UINT cmd, LPVOID data, PUINT size, UINT hdr) {
    if (!g_seenRawData.exchange(true)) log::info("Input: GetRawInputData used by {}", callerModule(_ReturnAddress()));
    const UINT r = o_GetRawInputData(h, cmd, data, size, hdr);
    if (g_menuOpen && cmd == RID_INPUT && data && r != (UINT)-1) neutralise(static_cast<RAWINPUT*>(data), r);
    return r;
}

UINT WINAPI hk_GetRawInputBuffer(PRAWINPUT data, PUINT size, UINT hdr) {
    if (!g_seenRawBuffer.exchange(true)) log::info("Input: GetRawInputBuffer used by {}", callerModule(_ReturnAddress()));
    const UINT n = o_GetRawInputBuffer(data, size, hdr);
    if (g_menuOpen && data && n != (UINT)-1) {
        RAWINPUT* p = data;
        for (UINT i = 0; i < n; ++i) {
            neutralise(p, p->header.dwSize);
            p = reinterpret_cast<RAWINPUT*>((reinterpret_cast<ULONG_PTR>(p) + p->header.dwSize + 7) & ~ULONG_PTR(7));   // NEXTRAWINPUTBLOCK
        }
    }
    return n;
}

BOOL WINAPI hk_SetCursorPos(int x, int y) {
    if (!g_seenSetCursor.exchange(true)) log::info("Input: SetCursorPos used by {}", callerModule(_ReturnAddress()));
    if (g_menuOpen) return TRUE;          // the game may not re-centre the cursor while our menu is open
    return o_SetCursorPos(x, y);
}

BOOL WINAPI hk_SetPhysicalCursorPos(int x, int y) {
    if (!g_seenSetCursor.exchange(true)) log::info("Input: SetPhysicalCursorPos used by {}", callerModule(_ReturnAddress()));
    if (g_menuOpen) return TRUE;
    return o_SetPhysicalCursorPos(x, y);
}

WNDPROC origFor(HWND h) {
    for (auto& s : g_subs) if (s.hwnd == h) return s.orig;
    return nullptr;
}

void push(Event e) {
    std::lock_guard lock(g_mutex);
    if (g_events.size() < 512) g_events.push_back(e);
}

void click(int button, bool raw) {
    const ULONGLONG now = GetTickCount64();
    if (raw) g_lastRawClick = now;
    else if (now - g_lastRawClick < 2000) return;   // raw input already counts these
    if (g_menuOpen) return;
    std::lock_guard lock(g_cpsMutex);
    g_clicks[button].push_back(now);
}

// Held and hidden keys (Toggle Sneak, Safe Walk, Freecam...). The game follows the key messages its window gets, so the
// extra ones go to its own window procedure, on its window thread, exactly like real ones.
UINT g_keyWishMsg = 0;                    // set in attach()
std::mutex g_wishMutex;
KeyWish g_wish;
logic::KeyFeed g_keyFeed;                 // window thread only
std::atomic<uint64_t> c_heldPresses{0};

LPARAM keyMessageBits(uint8_t vk, bool down) {
    return (LPARAM)(1u | ((MapVirtualKeyW(vk, MAPVK_VK_TO_VSC) & 0xFFu) << 16) | (down ? 0u : 0xC0000000u));
}

void applyKeyWish(HWND h, WNDPROC orig) {
    KeyWish w;
    { std::lock_guard lock(g_wishMutex); w = g_wish; }
    const auto physical = [](int vk) { return gameForeground() && keyDown(vk); };
    for (const auto& e : g_keyFeed.wish(w.held, w.hidden, physical)) {
        if (e.down && w.held[e.vk]) ++c_heldPresses;
        if (orig) CallWindowProcW(orig, h, e.down ? WM_KEYDOWN : WM_KEYUP, e.vk, keyMessageBits(e.vk, e.down));
    }
}

LRESULT CALLBACK hkWndProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    WNDPROC orig = origFor(h);
    const bool open = g_menuOpen;
    if (msg == g_keyWishMsg && msg) { applyKeyWish(h, orig); return 0; }
    switch (msg) {
    case WM_INPUT: {
        RAWINPUT ri{};
        UINT size = sizeof(ri);
        if (GetRawInputData(reinterpret_cast<HRAWINPUT>(l), RID_INPUT, &ri, &size, sizeof(RAWINPUTHEADER)) != (UINT)-1) {
            if (ri.header.dwType == RIM_TYPEMOUSE) {
                once(g_seenRawMouse, "raw mouse input");
                const USHORT f = ri.data.mouse.usButtonFlags;
                if (f & RI_MOUSE_LEFT_BUTTON_DOWN) click(0, true);
                if (f & RI_MOUSE_RIGHT_BUTTON_DOWN) click(1, true);
                if (open) return DefWindowProcW(h, msg, w, l);     // no camera movement / clicks while the menu is open
            } else if (ri.header.dwType == RIM_TYPEKEYBOARD) {
                once(g_seenRawKeys, "raw keyboard input");
                if (open && !(ri.data.keyboard.Flags & RI_KEY_BREAK)) return DefWindowProcW(h, msg, w, l);  // key-ups still pass
            }
        }
        break;
    }
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: once(g_seenClickMsg, "mouse button message"); click(0, false); if (open) { push({ Event::Type::Button, 0, 1 }); return 0; } break;
    case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: click(1, false); if (open) { push({ Event::Type::Button, 1, 1 }); return 0; } break;
    case WM_MBUTTONDOWN: case WM_MBUTTONDBLCLK: if (open) { push({ Event::Type::Button, 2, 1 }); return 0; } break;
    case WM_LBUTTONUP: if (open) push({ Event::Type::Button, 0, 0 }); break;   // ups always pass
    case WM_RBUTTONUP: if (open) push({ Event::Type::Button, 1, 0 }); break;
    case WM_MBUTTONUP: if (open) push({ Event::Type::Button, 2, 0 }); break;
    case WM_MOUSEWHEEL:
        if (open) { push({ Event::Type::Wheel, 0, 0, (float)GET_WHEEL_DELTA_WPARAM(w) / (float)WHEEL_DELTA }); return 0; }
        break;
    case WM_MOUSEMOVE:
        if (open) return 0;
        break;
    case WM_KEYDOWN: case WM_SYSKEYDOWN:
        once(g_seenKeyMsg, "key message");
        if (open) {
            push({ Event::Type::Key, (int)w, 1 });
            if (msg == WM_SYSKEYDOWN && w == VK_F4) break;    // Alt+F4 still closes the game
            return 0;
        }
        if (w < 256 && !(msg == WM_SYSKEYDOWN && w == VK_F4) && !g_keyFeed.pass((uint8_t)w, true)) return 0;
        break;
    case WM_KEYUP: case WM_SYSKEYUP:
        if (open) push({ Event::Type::Key, (int)w, 0 });
        if (w < 256 && !g_keyFeed.pass((uint8_t)w, false)) return 0;   // still held for you
        break;
    case WM_CHAR:
        if (open) { push({ Event::Type::Char, (int)w, 0 }); return 0; }
        break;
    case WM_SETFOCUS: push({ Event::Type::Focus, 1 }); break;
    case WM_KILLFOCUS: push({ Event::Type::Focus, 0 }); break;
    default: break;
    }
    return orig ? CallWindowProcW(orig, h, msg, w, l) : DefWindowProcW(h, msg, w, l);
}

BOOL WINAPI hk_ClipCursor(const RECT* r) {
    once(g_seenClip, "ClipCursor call from the game");
    {
        std::lock_guard lock(g_clipMutex);
        g_gameClipSet = r != nullptr;
        if (r) g_gameClip = *r;
    }
    if (g_menuOpen) return TRUE;    // keep the cursor free while our menu is open
    return o_ClipCursor(r);
}

void subclass(HWND h) {
    if (!h || origFor(h)) return;
    SetLastError(0);
    auto prev = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(h, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&hkWndProc)));
    if (!prev && GetLastError()) { log::error("Input: subclass of 0x{:X} failed ({})", (uintptr_t)h, GetLastError()); return; }
    g_subs.push_back({ h, prev });
    wchar_t cls[128]{};
    GetClassNameW(h, cls, 128);
    log::info("Input: listening on window 0x{:X} class '{}'", (uintptr_t)h, toUtf8(cls));
}

ImGuiKey toImGuiKey(int vk) {
    if (vk >= '0' && vk <= '9') return (ImGuiKey)(ImGuiKey_0 + (vk - '0'));
    if (vk >= 'A' && vk <= 'Z') return (ImGuiKey)(ImGuiKey_A + (vk - 'A'));
    if (vk >= VK_F1 && vk <= VK_F12) return (ImGuiKey)(ImGuiKey_F1 + (vk - VK_F1));
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return (ImGuiKey)(ImGuiKey_Keypad0 + (vk - VK_NUMPAD0));
    switch (vk) {
    case VK_TAB: return ImGuiKey_Tab;
    case VK_LEFT: return ImGuiKey_LeftArrow;
    case VK_RIGHT: return ImGuiKey_RightArrow;
    case VK_UP: return ImGuiKey_UpArrow;
    case VK_DOWN: return ImGuiKey_DownArrow;
    case VK_PRIOR: return ImGuiKey_PageUp;
    case VK_NEXT: return ImGuiKey_PageDown;
    case VK_HOME: return ImGuiKey_Home;
    case VK_END: return ImGuiKey_End;
    case VK_INSERT: return ImGuiKey_Insert;
    case VK_DELETE: return ImGuiKey_Delete;
    case VK_BACK: return ImGuiKey_Backspace;
    case VK_SPACE: return ImGuiKey_Space;
    case VK_RETURN: return ImGuiKey_Enter;
    case VK_ESCAPE: return ImGuiKey_Escape;
    case VK_OEM_MINUS: return ImGuiKey_Minus;
    case VK_OEM_PERIOD: return ImGuiKey_Period;
    case VK_OEM_COMMA: return ImGuiKey_Comma;
    case VK_SHIFT: case VK_LSHIFT: return ImGuiKey_LeftShift;
    case VK_RSHIFT: return ImGuiKey_RightShift;
    case VK_CONTROL: case VK_LCONTROL: return ImGuiKey_LeftCtrl;
    case VK_RCONTROL: return ImGuiKey_RightCtrl;
    case VK_MENU: case VK_LMENU: return ImGuiKey_LeftAlt;
    case VK_RMENU: return ImGuiKey_RightAlt;
    default: return ImGuiKey_None;
    }
}

RECT clientRectOnScreen(HWND h) {
    RECT r{};
    GetClientRect(h, &r);
    POINT a{ r.left, r.top }, b{ r.right, r.bottom };
    ClientToScreen(h, &a);
    ClientToScreen(h, &b);
    return { a.x, a.y, b.x, b.y };
}

bool cursorShowing() {
    CURSORINFO ci{ sizeof(ci) };
    return GetCursorInfo(&ci) && (ci.flags & CURSOR_SHOWING) && ci.hCursor != nullptr;
}

} // namespace

void attach(HWND swapchainWindow) {
    if (g_hwnd) return;
    g_hwnd = swapchainWindow;
    g_keyWishMsg = RegisterWindowMessageW(L"ParasiteClient.KeyWish");
    subclass(swapchainWindow);
    HWND root = GetAncestor(swapchainWindow, GA_ROOT);
    if (root && root != swapchainWindow) subclass(root);
    if (!o_ClipCursor) {
        HMODULE u = GetModuleHandleW(L"user32.dll");
        auto fn = [u](const char* n) { return reinterpret_cast<void*>(GetProcAddress(u, n)); };
        hooks::create("user32!ClipCursor", fn("ClipCursor"), &hk_ClipCursor, &o_ClipCursor);
        hooks::create("user32!GetRawInputData", fn("GetRawInputData"), &hk_GetRawInputData, &o_GetRawInputData);
        hooks::create("user32!GetRawInputBuffer", fn("GetRawInputBuffer"), &hk_GetRawInputBuffer, &o_GetRawInputBuffer);
        hooks::create("user32!SetCursorPos", fn("SetCursorPos"), &hk_SetCursorPos, &o_SetCursorPos);
        if (fn("SetPhysicalCursorPos") != fn("SetCursorPos"))   // they can share one implementation
            hooks::create("user32!SetPhysicalCursorPos", fn("SetPhysicalCursorPos"), &hk_SetPhysicalCursorPos, &o_SetPhysicalCursorPos);
    }
}

void detach() {
    if (g_menuOpen) setMenuOpen(false);
    KeyWish last;
    { std::lock_guard lock(g_wishMutex); std::swap(last, g_wish); }
    for (auto& s : g_subs) {
        if (reinterpret_cast<WNDPROC>(GetWindowLongPtrW(s.hwnd, GWLP_WNDPROC)) == &hkWndProc)
            SetWindowLongPtrW(s.hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(s.orig));
        else
            log::warn("Input: window 0x{:X} was re-subclassed by the game; leaving it", (uintptr_t)s.hwnd);
    }
    // Let go of keys held for you. Posted after the window has its own procedure back, so nothing keeps these from the game.
    for (int vk = 1; vk < 256; ++vk) if (last.held[vk]) PostMessageW(g_hwnd, WM_KEYUP, (WPARAM)vk, keyMessageBits((uint8_t)vk, false));
    // g_subs is kept: a message already inside hkWndProc may still need its original.
}

HWND window() { return g_hwnd; }

void setMenuOpen(bool open) {
    if (g_menuOpen == open) return;
    g_menuOpen = open;
    gameinput::setBlocked(open);
    if (!g_hwnd || !o_ClipCursor) return;
    if (open) {
        const RECT r = clientRectOnScreen(g_hwnd);
        o_ClipCursor(&r);
        (o_SetCursorPos ? o_SetCursorPos : &SetCursorPos)((r.left + r.right) / 2, (r.top + r.bottom) / 2);
    } else {
        std::lock_guard lock(g_clipMutex);
        o_ClipCursor(g_gameClipSet ? &g_gameClip : nullptr);
    }
    std::lock_guard lock(g_mutex);
    g_events.clear();
}

bool menuOpen() { return g_menuOpen; }

void wishKeys(const KeyWish& w) {
    static uint64_t sentAt = 0;
    const uint64_t now = GetTickCount64();
    {
        // Held keys are pressed again now and then, like a real key repeating, in case the game dropped them.
        std::lock_guard lock(g_wishMutex);
        if (!g_hwnd || (w == g_wish && !(w.held.any() && now - sentAt > 250))) return;
        g_wish = w;
    }
    sentAt = now;
    PostMessageW(g_hwnd, g_keyWishMsg, 0, 0);
}
uint64_t heldKeyPresses() { return c_heldPresses; }

void preFrame() {
    {
        uint32_t k = 0;
        if (gameplayFocus() && !g_menuOpen) {
            k |= keys::Playing;
            if (keyDown('W')) k |= keys::W;
            if (keyDown('A')) k |= keys::A;
            if (keyDown('S')) k |= keys::S;
            if (keyDown('D')) k |= keys::D;
            if (keyDown(VK_SPACE)) k |= keys::Jump;
            if (keyDown(VK_LSHIFT)) k |= keys::Sneak;
            if (keyDown(VK_LCONTROL)) k |= keys::Sprint;
        }
        g_moveKeys = k;
    }
    static ULONGLONG lastTry = 0;
    static bool giDone = false;
    if (!giDone && GetTickCount64() - lastTry > 1000) { lastTry = GetTickCount64(); giDone = gameinput::tryInstall(); if (!giDone && gameinput::status().find("layout") != std::string::npos) giDone = true; }
    ImGuiIO& io = ImGui::GetIO();
    std::vector<Event> evs;
    {
        std::lock_guard lock(g_mutex);
        evs.swap(g_events);
    }
    const bool open = g_menuOpen;
    for (const auto& e : evs) {
        switch (e.type) {
        case Event::Type::Button: io.AddMouseButtonEvent(e.a, e.b != 0); break;
        case Event::Type::Wheel: io.AddMouseWheelEvent(0, e.f); break;
        case Event::Type::Key: {
            const ImGuiKey k = toImGuiKey(e.a);
            if (k != ImGuiKey_None) io.AddKeyEvent(k, e.b != 0);
            if (e.a == VK_CONTROL || e.a == VK_LCONTROL || e.a == VK_RCONTROL) io.AddKeyEvent(ImGuiMod_Ctrl, e.b != 0);
            if (e.a == VK_SHIFT || e.a == VK_LSHIFT || e.a == VK_RSHIFT) io.AddKeyEvent(ImGuiMod_Shift, e.b != 0);
            if (e.a == VK_MENU) io.AddKeyEvent(ImGuiMod_Alt, e.b != 0);
            break;
        }
        case Event::Type::Char: if (e.a > 0 && e.a < 0x10000) io.AddInputCharacterUTF16((ImWchar16)e.a); break;
        case Event::Type::Focus: io.AddFocusEvent(e.a != 0); break;
        }
    }
    if (!open) {
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        io.MouseDrawCursor = false;
        // release any buttons ImGui still thinks are held
        for (int b = 0; b < 3; ++b) if (io.MouseDown[b]) io.AddMouseButtonEvent(b, false);
        return;
    }
    POINT p;
    if (g_hwnd && GetCursorPos(&p) && ScreenToClient(g_hwnd, &p)) {
        RECT cr; GetClientRect(g_hwnd, &cr);
        const float cw = (float)std::max(1L, cr.right - cr.left), ch = (float)std::max(1L, cr.bottom - cr.top);
        io.AddMousePosEvent(p.x * io.DisplaySize.x / cw, p.y * io.DisplaySize.y / ch);
    }
    io.MouseDrawCursor = !cursorShowing();
}

bool gameForeground() {
    HWND fg = GetForegroundWindow();
    return fg && g_hwnd && (fg == g_hwnd || fg == GetAncestor(g_hwnd, GA_ROOT));
}

bool gameplayFocus() {
    const bool v = gameForeground() && !cursorShowing();
    static bool last = false;
    if (v != last) { last = v; log::info("Input: {}", v ? "playing (cursor hidden)" : "cursor visible / game not in front"); }
    return v;
}

std::atomic<uint32_t> g_testKeys{0};
std::atomic<uint64_t> g_testUntil{0};
uint32_t moveKeys() {
    const uint32_t k = g_moveKeys.load();
    return g_testUntil.load() > GetTickCount64() ? k | g_testKeys.load() : k;
}
void setTestKeys(uint32_t keys, uint64_t untilMs) { g_testKeys = keys; g_testUntil = untilMs; }

bool keyDown(int vk) { return vk > 0 && vk < 256 && (GetAsyncKeyState(vk) & 0x8000) != 0; }

float cps(int button) {
    std::lock_guard lock(g_cpsMutex);
    auto& q = g_clicks[button & 1];
    const ULONGLONG now = GetTickCount64();
    while (!q.empty() && now - q.front() > 1000) q.pop_front();
    return (float)q.size();
}

void recordClick(int button) {
    std::lock_guard lock(g_cpsMutex);
    g_clicks[button & 1].push_back(GetTickCount64());
}

void beginCapture() {
    g_capturing = true;
    for (int vk = 1; vk < 256; ++vk) g_heldAtCapture[vk] = keyDown(vk);
}

int pollCapture() {
    if (!g_capturing) return -1;
    for (int vk = 1; vk < 256; ++vk) {
        const bool down = keyDown(vk);
        if (g_heldAtCapture[vk]) { if (!down) g_heldAtCapture[vk] = false; continue; }
        if (!down) continue;
        if (vk == VK_LBUTTON || vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU) continue;   // generic modifiers: use the left/right ones
        g_capturing = false;
        return vk == VK_ESCAPE ? -1 : vk;
    }
    return 0;
}

std::string keyName(int vk) {
    switch (vk) {
    case 0: return "None";
    case VK_LBUTTON: return "Mouse 1";
    case VK_RBUTTON: return "Mouse 2";
    case VK_MBUTTON: return "Mouse 3";
    case VK_XBUTTON1: return "Mouse 4";
    case VK_XBUTTON2: return "Mouse 5";
    case VK_LSHIFT: return "Left Shift";
    case VK_RSHIFT: return "Right Shift";
    case VK_LCONTROL: return "Left Ctrl";
    case VK_RCONTROL: return "Right Ctrl";
    case VK_LMENU: return "Left Alt";
    case VK_RMENU: return "Right Alt";
    default: break;
    }
    UINT sc = MapVirtualKeyW((UINT)vk, MAPVK_VK_TO_VSC);
    switch (vk) {
    case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN: case VK_PRIOR: case VK_NEXT:
    case VK_END: case VK_HOME: case VK_INSERT: case VK_DELETE: case VK_DIVIDE: case VK_NUMLOCK:
        sc |= 0x100; break;
    default: break;
    }
    wchar_t name[64]{};
    if (GetKeyNameTextW((LONG)(sc << 16), name, 64) > 0) return toUtf8(name);
    return std::format("Key {}", vk);
}

} // namespace pc::input
