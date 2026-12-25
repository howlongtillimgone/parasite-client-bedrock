#pragma once
#include <string>

// Hides the mouse and keyboard from the game while the menu is open, and applies the input features' tweaks.
namespace pc::input::gameinput {
    bool tryInstall();            // safe to call repeatedly; checks the reading layout before hooking
    void setBlocked(bool blocked);
    void setWheelBlocked(bool blocked);   // quick wheel open: the game sees no mouse or keys (separate from the menu)
    std::string status();

    // Input tweaks for QoL features, applied to what the game reads. Features fill frameTweaks() every frame
    // (render thread); commitTweaks() publishes them once per frame and clears them, so a feature that stops
    // asking stops affecting the game.
    struct Tweaks {
        float mouseScale = 1.f;            // sensitivity multiplier
        bool wheel = true;                 // false: the game sees no mouse wheel
        int cpsLimit[2] = { 0, 0 };        // most clicks per second (left, right), 0 = no limit
        uint8_t holdKeys[4] = {};          // keys the game should see held (toggle sprint / sneak)
        void hold(int vk) { for (auto& k : holdKeys) { if (k == vk) return; if (!k) { k = (uint8_t)vk; return; } } }
        uint8_t hideKeys[8] = {};          // keys the game should see released (freecam moves instead of your player)
        void hide(int vk) { if (vk <= 0 || vk > 255) return; for (auto& k : hideKeys) { if (k == vk) return; if (!k) { k = (uint8_t)vk; return; } } }
    };
    Tweaks& frameTweaks();
    void commitTweaks();
    void takeMouseMotion(float& dx, float& dy);   // raw mouse movement since the last call
    struct Counters { uint64_t mouseReads, keyReads, keysHeld; };   // readings the game took here; presses sent for held keys
    Counters counters();                          // self-test
}
