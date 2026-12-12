// Parasite Client - entry point.
#include "pch.hpp"
#include "core/Config.hpp"
#include "core/GameInfo.hpp"
#include "core/Hooks.hpp"
#include "core/Log.hpp"
#include "core/Paths.hpp"
#include "gate/ModeGate.hpp"
#include "input/Input.hpp"
#include "modules/ModuleManager.hpp"
#include "net/Net.hpp"
#include "rules/ServerRules.hpp"
#include "ipc/IpcServer.hpp"
#include "render/Overlay.hpp"
#include "sdk/GameData.hpp"
#include "sdk/Options.hpp"
#include "sdk/Render.hpp"
#include "sdk/Chat.hpp"
#include "ui/Ui.hpp"
#include "ui/Art.hpp"
#include "ui/Sound.hpp"
#include "Version.hpp"

namespace {

HMODULE g_self = nullptr;
HANDLE g_instanceMutex = nullptr;
HANDLE g_unloadEvent = nullptr;   // the launcher's Unload / Reload buttons signal this

DWORD WINAPI mainThread(LPVOID) {
    using namespace pc;
    paths::init(g_self);
    log::init();
    log::info("Parasite Client {} starting in process {}", PC_VERSION, GetCurrentProcessId());
    log::info("Data folder: {}", toUtf8(paths::dataDir().wstring()));

    game::init();
    if (game::info().version != PC_TESTED_GAME_VERSION)
        log::warn("Minecraft {} is not the tested version ({}); features without game data will be greyed out", game::info().version, PC_TESTED_GAME_VERSION);

    config::load();
    bool ok = hooks::init();
    if (ok) {
        gate::init();
        net::init();
        rules::init();
        sdk::init();
        modules::init();
        overlay::Callbacks cb;
        cb.setup = &ui::onSetup;
        cb.preFrame = &ui::onPreFrame;
        cb.frame = &ui::onFrame;
        ok = overlay::install(cb);
        if (!ok) log::error("Overlay hooks failed; unloading");
        else ipc::start();
    }

    const std::wstring evName = L"Local\\ParasiteClientUnload_" + std::to_wstring(GetCurrentProcessId());
    g_unloadEvent = CreateEventW(nullptr, TRUE, FALSE, evName.c_str());
    while (ok && !ui::unloadRequested()) {
        if (g_unloadEvent && WaitForSingleObject(g_unloadEvent, 100) == WAIT_OBJECT_0) { log::info("Unload requested by the launcher"); break; }
        if (!g_unloadEvent) Sleep(100);
    }

    log::info("Unloading...");
    ipc::stop();
    // Let overpowered features put the game's own values back (step height, abilities...) while the
    // tick hooks are still in place: a few game ticks are enough.
    modules::releaseGameChanges();
    Sleep(300);
    sdk::restoreLocalChanges("unloading");   // in case the game is paused and didn't tick
    input::setMenuOpen(false);
    overlay::requestShutdown();
    const bool renderReleased = overlay::waitShutdown(3000);
    if (!renderReleased) log::warn("Render thread did not release the overlay in time");
    else ui::art::release();   // the ImGui context (and its GPU copies) are gone: free the pictures
    ui::sound::shutdown();
    input::detach();
    gate::shutdown();
    sdk::shutdown();
    sdk::options::shutdown();
    sdk::chat::shutdown();
    sdk::render::shutdown();   // the hurt-colour code patch goes back
    hooks::removeAll();
    modules::shutdown();
    Sleep(250);   // let any call already inside our hooks return
    log::info("Unloaded");
    log::shutdown();
    if (g_unloadEvent) { CloseHandle(g_unloadEvent); g_unloadEvent = nullptr; }
    if (g_instanceMutex) { CloseHandle(g_instanceMutex); g_instanceMutex = nullptr; }
    const bool helpersDone = ui::backgroundIdle(2000);
    if (!renderReleased || !helpersDone) return 0;   // safer to stay loaded than free code that might still run
    FreeLibraryAndExitThread(g_self, 0);
}

} // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        const std::wstring name = L"Local\\ParasiteClient_" + std::to_wstring(GetCurrentProcessId());
        g_instanceMutex = CreateMutexW(nullptr, FALSE, name.c_str());
        if (!g_instanceMutex || GetLastError() == ERROR_ALREADY_EXISTS) {
            if (g_instanceMutex) CloseHandle(g_instanceMutex);
            return FALSE;   // already injected
        }
        g_self = module;
        HANDLE t = CreateThread(nullptr, 0, &mainThread, nullptr, 0, nullptr);
        if (t) CloseHandle(t);
    }
    return TRUE;
}
