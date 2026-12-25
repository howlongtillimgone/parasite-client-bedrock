#pragma once
#include "sdk/GameData.hpp"

#include <vector>

// What the game draws (tools/re/FINDINGS-4-render.md, 1.26.70.3 and 1.26.71.1). All visual and client side only:
// freecam's camera position, the block outline, the hurt colour, the hand / held item (view model), dropped items
// (item physics), how fast your arm swings, particles, and switching sky / weather / particles / entities / hand off.
//
// Features fill frameRequests() every frame on the render thread; commit() publishes them once per frame and clears
// them, so a feature that stops asking stops changing anything.
namespace pc::sdk::render {

struct Requests {
    bool freecam = false;
    Vec3 freecamPos{};              // world position of the camera
    bool hideHand = false;
    bool outline = false;
    float outlineColour[4]{ 0, 0, 0, 1 };
    float outlineWidth = 0.f;       // half-width in blocks for the classic outline, 0 = the game's
    bool hurtColour = false;
    float hurt[4]{ 1, 0, 0, 0.25f };
    bool viewModel = false;
    float vmPos[3]{}, vmRot[3]{};   // blocks, degrees (x, y, z)
    float vmScale = 1.f;
    bool itemPhysics = false;
    int swingTicks = 0;             // 0 = the game's (6)
    int particleMul = 1;            // typed particles: 1 = the game's, 2..5 more
    bool hideSky = false, hideWeather = false, hideParticles = false, hideEntities = false;
};

void installHooks();                // after signatures
void shutdown();                    // puts the code patch back (unloading)
Requests& frameRequests();          // render thread
void commit();                      // render thread, once per frame

bool cameraKnown();
Vec3 cameraPos();                   // the game's own camera position this frame (before freecam)
Vec3 drawnFrom();                   // where the level was drawn from last frame (the free camera while it's on)

bool freecamReady();
// The drawn position is set in LevelRendererPlayer::setupRenderCamera (FINDINGS-5-freecam.md); true when that's hooked.
// (Writing at the old renderLevelPrep read only moved the culling origin, LevelRendererPlayer+0x72C.)
bool freecamWorks();
bool outlineReady();
bool hurtColourReady();
bool viewModelReady();
bool itemPhysicsReady();
bool swingReady();
bool particlesReady();
bool togglesReady();

struct Counters {
    uint64_t camCalls, freecamWrites, hitSelect, outlineColoured, edgeWidths, handSkips, viewModels, itemsFlattened, swingOverrides,
             particlesAdded, skySkips, weatherSkips, particleSkips, entitySkips;
    bool hurtPatched;
};
Counters counters();
std::vector<pc::sdk::Item> status();

} // namespace pc::sdk::render
