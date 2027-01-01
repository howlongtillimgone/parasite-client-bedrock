#include "pch.hpp"
#include "modules/Registry.hpp"

namespace pc::modules::registry {

std::vector<std::unique_ptr<Module>> createAll() {
    std::vector<std::unique_ptr<Module>> v;
    // HUD (QoL)
    v.push_back(features::makeModeBadge());
    v.push_back(features::makeFps());
    v.push_back(features::makeCps());
    v.push_back(features::makeClock());
    v.push_back(features::makeKeystrokes());
    v.push_back(features::makeCoordinates());
    v.push_back(features::makePing());
    features::addHudInfo(v);
    features::addItemHud(v);
    features::addSocial(v);          // tab list, notifier, hit ping, opponent reach + chat timestamps, clear chat
    features::addHudExtra(v);        // Active Features, Key Binds
    features::addEverydayHud(v);     // Session Stats, Low Item Warning
    features::addMoreHud(v);
    // Visuals (QoL, and server-rules features)
    features::addCamera(v);
    v.push_back(features::makeCrosshair());
    features::addHitMarker(v);
    v.push_back(features::makeScreenshot());
    v.push_back(features::makeScreenshotMode());
    features::addVisuals(v);
    features::addScreenFx(v);
    features::addWorldVisuals(v);    // outline, hurt colour, view model, swing, item physics, particles, render options
    features::addMoreEveryday(v);    // perspective, auto walk, chat extras, notes, panic
    // Input (QoL)
    features::addInputTweaks(v);
    features::addVanillaUi(v);       // movable vanilla HUD, clear scoreboard, inventory hotkeys / lock
    v.push_back(features::makeQuickWheel());
    // Chat (QoL)
    v.push_back(features::makeServerAddress());
    v.push_back(features::makeAutoReconnect());
    features::addChat(v);
    // Extras (QoL)
    features::addExtras(v);
    features::addFpsSaver(v);
    // Movement (OP, your own worlds only)
    v.push_back(features::makeFly());
    v.push_back(features::makeSpeed());
    v.push_back(features::makeNoFall());
    v.push_back(features::makeStepUp());
    v.push_back(features::makeAirJump());
    features::addMovementExtra(v);
    features::addSafeWalk(v);
    features::addMoreMovement(v);
    // Vision (OP)
    v.push_back(features::makeEsp());
    v.push_back(features::makeTracers());
    v.push_back(features::makePlayerEsp());
    v.push_back(features::makeXRay());
    features::addPathTrail(v);
    v.push_back(features::makeFullbright());
    features::addMoreVision(v);
    // World (OP)
    v.push_back(features::makeInstantBreak());
    v.push_back(features::makeNuker());
    features::addExploreWorld(v);
    // Combat (OP)
    v.push_back(features::makeReach());
    v.push_back(features::makeKillAura());
    // Building, survival and freecam (OP): scaffold, fast place, auto tool / eat / armour, no knockback, auto totem, freecam
    features::addBuildCombat(v);
    features::addMoreWorld(v);
    return v;
}

} // namespace pc::modules::registry
