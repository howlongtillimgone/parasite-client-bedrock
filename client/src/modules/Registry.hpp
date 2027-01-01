#pragma once
#include "modules/Module.hpp"

#include <memory>
#include <vector>

namespace pc::modules::registry {
    std::vector<std::unique_ptr<Module>> createAll();
}

// Factories, one per feature file.
namespace pc::features {
    std::unique_ptr<Module> makeModeBadge();
    std::unique_ptr<Module> makeFps();
    std::unique_ptr<Module> makeCps();
    std::unique_ptr<Module> makeClock();
    std::unique_ptr<Module> makeKeystrokes();
    std::unique_ptr<Module> makeCrosshair();
    std::unique_ptr<Module> makeScreenshot();
    std::unique_ptr<Module> makeScreenshotMode();
    std::unique_ptr<Module> makeCoordinates();
    std::unique_ptr<Module> makePing();
    std::unique_ptr<Module> makeServerAddress();
    std::unique_ptr<Module> makeAutoReconnect();
    std::unique_ptr<Module> makeFly();
    std::unique_ptr<Module> makeSpeed();
    std::unique_ptr<Module> makeNoFall();
    std::unique_ptr<Module> makeStepUp();
    std::unique_ptr<Module> makeAirJump();
    std::unique_ptr<Module> makeEsp();
    std::unique_ptr<Module> makeTracers();
    std::unique_ptr<Module> makePlayerEsp();
    std::unique_ptr<Module> makeInstantBreak();
    std::unique_ptr<Module> makeReach();
    std::unique_ptr<Module> makeFullbright();
    std::unique_ptr<Module> makeXRay();
    std::unique_ptr<Module> makeNuker();
    std::unique_ptr<Module> makeKillAura();

    // Feature groups added together (one file each).
    void addHudInfo(std::vector<std::unique_ptr<Module>>& v);
    void addItemHud(std::vector<std::unique_ptr<Module>>& v);
    void addVisuals(std::vector<std::unique_ptr<Module>>& v);
    void addCamera(std::vector<std::unique_ptr<Module>>& v);
    void addScreenFx(std::vector<std::unique_ptr<Module>>& v);
    void addInputTweaks(std::vector<std::unique_ptr<Module>>& v);
    void addChat(std::vector<std::unique_ptr<Module>>& v);
    void addExtras(std::vector<std::unique_ptr<Module>>& v);
    void addMovementExtra(std::vector<std::unique_ptr<Module>>& v);
    void addBuildCombat(std::vector<std::unique_ptr<Module>>& v);
    void addWorldVisuals(std::vector<std::unique_ptr<Module>>& v);
    void addSocial(std::vector<std::unique_ptr<Module>>& v);
    void addHudExtra(std::vector<std::unique_ptr<Module>>& v);    // Active Features, Key Binds
    std::unique_ptr<Module> makeQuickWheel();
    void addVanillaUi(std::vector<std::unique_ptr<Module>>& v);
    void addEverydayHud(std::vector<std::unique_ptr<Module>>& v);   // Session Stats, Low Item Warning
    void addHitMarker(std::vector<std::unique_ptr<Module>>& v);
    void addFpsSaver(std::vector<std::unique_ptr<Module>>& v);
    void addSafeWalk(std::vector<std::unique_ptr<Module>>& v);
    void addPathTrail(std::vector<std::unique_ptr<Module>>& v);
    void addExploreWorld(std::vector<std::unique_ptr<Module>>& v);  // Portal Calculator, Hotbar Refill
    void addMoreHud(std::vector<std::unique_ptr<Module>>& v);
    void addMoreEveryday(std::vector<std::unique_ptr<Module>>& v);
    void addMoreMovement(std::vector<std::unique_ptr<Module>>& v);
    void addMoreVision(std::vector<std::unique_ptr<Module>>& v);
    void addMoreWorld(std::vector<std::unique_ptr<Module>>& v);
    struct SafeWalkScan { uint64_t scans; uint32_t edges; float feet; };
    SafeWalkScan safeWalkScan();                                    // Safe Walk's last look at the ground (self-test)
    bool scaffoldPlaceable(const std::string& itemName);   // Scaffold would place this held item (self-test)

    // Waypoints of the world or server you're in (the launcher's waypoint manager).
    namespace waypoints {
        struct Entry { std::string name; float x, y, z; ImVec4 colour; };
        std::string currentKey();                  // "" when not in a world
        std::vector<Entry> list(const std::string& key);
        void replace(const std::string& key, const std::vector<Entry>& entries);
    }
}
