#include "pch.hpp"
#include "ui/Ui.hpp"
#include "ui/Theme.hpp"
#include "ui/HudKit.hpp"
#include "ui/Art.hpp"
#include "ui/Sound.hpp"
#include "ui/Splash.hpp"
#include "ui/HudEditor.hpp"
#include "core/Config.hpp"
#include "core/Log.hpp"
#include "input/Input.hpp"
#include "input/GameInputBlock.hpp"
#include "sdk/Render.hpp"
#include "sdk/Camera.hpp"
#include "test/GameTest.hpp"
#include "modules/ModuleManager.hpp"
#include "render/Overlay.hpp"
#include "ipc/IpcServer.hpp"
#include "Ipc.hpp"

namespace pc::ui {
namespace {
    std::atomic<bool> g_unload{false};
    bool g_menuKeyWasDown = false;
    ULONGLONG g_menuKeyDownAt = 0;
    bool g_holdFired = false;
    bool g_welcomeShown = false;
    bool g_insertWasDown = false;
}

void onSetup(HWND gameWindow) {
    loadSettings();
    setup();
    art::init();     // the emblem, smoke and veins (decoded in the background)
    sound::init();   // sound effects (built in the background)
    input::attach(gameWindow);
    log::info("UI ready");
}

void onPreFrame() { input::preFrame(); }

void requestUnload() { g_unload = true; }
bool unloadRequested() { return g_unload; }

namespace {
// The launcher's main window: a top-level window titled "Parasite Client" whose process is ParasiteLauncher.exe.
BOOL CALLBACK findLauncherProc(HWND h, LPARAM out) {
    wchar_t title[64]{};
    if (GetWindowTextW(h, title, 64) <= 0 || wcscmp(title, ipc::kLauncherWindowTitle) != 0) return TRUE;
    if (GetWindow(h, GW_OWNER)) return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (!pid || pid == GetCurrentProcessId()) return TRUE;
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!p) return TRUE;
    wchar_t path[MAX_PATH]{};
    DWORD n = MAX_PATH;
    const bool ok = QueryFullProcessImageNameW(p, 0, path, &n) != 0;
    CloseHandle(p);
    if (!ok) return TRUE;
    const wchar_t* name = wcsrchr(path, L'\\');
    if (_wcsicmp(name ? name + 1 : path, ipc::kLauncherExe) != 0) return TRUE;
    *reinterpret_cast<HWND*>(out) = h;
    return FALSE;
}

HWND findLauncher() {
    HWND found = nullptr;
    EnumWindows(findLauncherProc, reinterpret_cast<LPARAM>(&found));
    return found;
}

// Right Shift: show the launcher. Without the launcher, the in-game menu opens instead.
// Done on a short background thread with ShowWindowAsync: restoring another program's window with ShowWindow waits
// for that program, and a busy launcher once froze the game's drawing that way (2026-12-11).
std::atomic<bool> g_activating{false}, g_fallbackMenu{false};
void openMenu() {
    if (g_activating.exchange(true)) return;
    std::thread([] {
        if (HWND launcher = findLauncher()) {
            if (IsIconic(launcher)) ShowWindowAsync(launcher, SW_RESTORE);
            SetForegroundWindow(launcher);   // allowed: the game is the foreground process right now
        } else g_fallbackMenu = true;
        g_activating = false;
    }).detach();
}
}

bool backgroundIdle(unsigned ms) {
    const ULONGLONG until = GetTickCount64() + ms;
    while (g_activating && GetTickCount64() < until) Sleep(10);
    return !g_activating;
}

void onFrame() {
    ipc::process();
    art::frame();

    // Menu key: tap Right Shift while playing (or to close the in-game menu / HUD editing).
    // Holding it for 0.6 s works anywhere, e.g. on the title screen.
    const bool down = input::keyDown(VK_RSHIFT);
    const ULONGLONG now = GetTickCount64();
    if (down && !g_menuKeyWasDown) {
        g_menuKeyDownAt = now;
        g_holdFired = false;
        if (input::gameForeground()) {
            if (hudeditor::active()) { hudeditor::stop(); g_holdFired = true; }
            else if (input::menuOpen()) { input::setMenuOpen(false); g_holdFired = true; }
            else if (input::gameplayFocus()) { openMenu(); g_holdFired = true; }
        }
    } else if (down && !g_holdFired && now - g_menuKeyDownAt > 600 && input::gameForeground() && !input::menuOpen()) {
        openMenu();
        g_holdFired = true;
    }
    g_menuKeyWasDown = down;
    if (g_fallbackMenu.exchange(false)) input::setMenuOpen(true);   // Right Shift found no launcher window

    // Insert: the in-game menu, open or closed (not while editing the HUD).
    const bool ins = input::keyDown(VK_INSERT);
    if (ins && !g_insertWasDown && input::gameForeground() && !hudeditor::active()) input::setMenuOpen(!input::menuOpen());
    g_insertWasDown = ins;

    if (!g_welcomeShown && overlay::status().frames > 30) {
        g_welcomeShown = true;
        modules::notify("Parasite Client loaded - Insert: menu, Right Shift: launcher", accent());
    }

    modules::frame();
    gametest::frame();                  // the in-game self-test, when the launcher asks for it
    input::gameinput::commitTweaks();   // what the input features asked for this frame
    sdk::camera::commit();              // what the camera features asked for this frame
    sdk::render::commit();              // what the render features asked for this frame

    if (!overlay::hidden()) {
        modules::hud();
        hudkit::toasts();   // bottom right
    }
    hudeditor::frame();   // the live HUD editor while it's on (launcher's "Edit in game", the menu, or the quick wheel)
    if (!hudeditor::active()) drawMenu();   // animates in and out by itself
    splash::frame();      // over everything, when the client has just loaded
    config::tick();
}

} // namespace pc::ui
