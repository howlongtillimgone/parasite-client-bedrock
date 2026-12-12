#include "pch.hpp"
#include "core/Hooks.hpp"
#include "core/Log.hpp"

#include "MinHook.h"

namespace pc::hooks {
namespace {
    std::mutex g_mutex;
    std::vector<void*> g_targets;
    bool g_init = false;
}

bool init() {
    std::lock_guard lock(g_mutex);
    if (g_init) return true;
    const MH_STATUS s = MH_Initialize();
    if (s != MH_OK && s != MH_ERROR_ALREADY_INITIALIZED) {
        log::error("MinHook init failed: {}", MH_StatusToString(s));
        return false;
    }
    g_init = true;
    return true;
}

bool create(const char* name, void* target, void* detour, void** original) {
    std::lock_guard lock(g_mutex);
    if (!g_init || !target) {
        log::error("Hook {}: no target", name);
        return false;
    }
    MH_STATUS s = MH_CreateHook(target, detour, original);
    if (s != MH_OK) {
        log::error("Hook {}: create failed ({})", name, MH_StatusToString(s));
        return false;
    }
    s = MH_EnableHook(target);
    if (s != MH_OK) {
        log::error("Hook {}: enable failed ({})", name, MH_StatusToString(s));
        MH_RemoveHook(target);
        return false;
    }
    g_targets.push_back(target);
    log::info("Hook {} installed at {}", name, target);
    return true;
}

void removeAll() {
    std::lock_guard lock(g_mutex);
    if (!g_init) return;
    MH_DisableHook(MH_ALL_HOOKS);
    for (void* t : g_targets) MH_RemoveHook(t);
    g_targets.clear();
    MH_Uninitialize();
    g_init = false;
}

} // namespace pc::hooks
