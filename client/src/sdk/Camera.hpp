#pragma once
#include "sdk/GameData.hpp"
#include <string>
#include <vector>

// Client-side camera and world look (tools/re/FINDINGS-3-camera.md), all visual only: field of view, perspective,
// freelook (the camera turns, your player doesn't), hurt cam, view bob, time of day, weather and fog colour on
// the client's own dimension. Nothing here is sent to a server.
//
// Features fill frameRequests() every frame on the render thread; commit() publishes them once per frame and
// clears them, so a feature that stops asking stops changing anything.
namespace pc::sdk::camera {

struct Requests {
    float fovMultiplier = 1.f;      // zoom: < 1 zooms in
    float fovDegrees = 0.f;         // FOV changer: 0 = the game's own
    bool fovKeepEffects = true;     // keep sprint/speed FOV changes on top of fovDegrees
    float gameFov = 70.f;           // your FOV setting (options.txt), for fovKeepEffects
    int perspective = -1;           // -1 = the game's, 0 first person, 1 third (back), 2 third (front)
    bool freezePlayer = false;      // freelook: the camera turns, your player keeps facing the same way
    bool noHurtCam = false;
    bool noViewBob = false;
    float timeOfDay = -1.f;         // ticks 0..24000, -1 = the game's
    int weather = -1;               // -1 = the game's, 0 clear, 1 rain, 2 thunder
    bool fog = false;
    float fogColour[4]{};
};

void installHooks();                // after signatures
Requests& frameRequests();          // render thread
void commit();                      // render thread, once per frame

bool fovReady();
bool perspectiveReady();
bool freelookReady();
bool bobReady();
bool timeReady();
bool weatherReady();
bool fogReady();
int gamePerspective();              // what the game itself wants (your F5 setting), -1 unknown
// Where the first-person camera looks (radians, the game's yaw/pitch convention), freelook included.
bool lookAngles(float& yawRad, float& pitchRad);

// How often each hook ran and changed something (self-test).
struct Counters {
    uint64_t fovCalls = 0; float fovLastOrig = 0, fovLastResult = 0;
    uint64_t perspCalls = 0; int perspLast = -1;
    uint64_t freezeSkips = 0, lookCalls = 0, lookRestores = 0;
    uint64_t hurtCalls = 0, hurtSkips = 0, bobCalls = 0, bobSkips = 0;
    uint64_t timeCalls = 0, timeOverrides = 0, weatherCalls = 0, weatherOverrides = 0, fogCalls = 0, fogOverrides = 0;
};
Counters counters();
std::vector<pc::sdk::Item> status();

} // namespace pc::sdk::camera
