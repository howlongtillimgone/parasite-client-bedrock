#pragma once

// Thin MinHook wrapper. Every hook is named (for the log) and removed on unload.
namespace pc::hooks {
    bool init();
    // Creates and enables a hook. `original` receives the trampoline.
    bool create(const char* name, void* target, void* detour, void** original);
    void removeAll();

    template <class T>
    bool create(const char* name, void* target, T* detour, T** original) {
        return create(name, target, reinterpret_cast<void*>(detour), reinterpret_cast<void**>(original));
    }
}
