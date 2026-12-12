#include "pch.hpp"
#include "sdk/Camera.hpp"
#include "sdk/Entt.hpp"
#include "sdk/Signatures.hpp"
#include "sdk/World.hpp"
#include "core/Hooks.hpp"
#include "core/Log.hpp"

namespace pc::sdk::camera {
namespace {

Requests g_frame;                                   // render thread
// Published requests (read by the hooks on the client thread).
std::atomic<float> g_fovMul{1.f}, g_fovDeg{0.f}, g_gameFov{70.f};
std::atomic<bool> g_fovKeep{true};
std::atomic<int> g_persp{-1};
std::atomic<bool> g_freeze{false}, g_noHurt{false}, g_noBob{false};
std::atomic<float> g_time{-1.f};
std::atomic<int> g_weather{-1};
std::atomic<bool> g_fog{false};
std::mutex g_fogMutex;
float g_fogColour[4]{};

// Freelook: put the first-person camera back where it was when freelook started.
std::atomic<bool> g_restoreLook{false};
std::atomic<float> g_lastYaw{0.f}, g_lastPitch{0.f}, g_savedYaw{0.f}, g_savedPitch{0.f};
std::atomic<float> g_curYaw{0.f}, g_curPitch{0.f};
std::atomic<bool> g_haveCur{false};
std::atomic<bool> g_haveLook{false};
bool g_wasFrozen = false;
std::atomic<int> g_gamePersp{-1};

std::atomic<bool> g_hFov{false}, g_hPersp{false}, g_hFreeze{false}, g_hLook{false}, g_hHurt{false}, g_hBob{false},
    g_hTime{false}, g_hWeather{false}, g_hFog{false};
std::atomic<bool> g_loggedFov{false};
std::atomic<uint64_t> c_fov{0}, c_persp{0}, c_freeze{0}, c_look{0}, c_restore{0}, c_hurt{0}, c_hurtSkip{0}, c_bob{0}, c_bobSkip{0},
    c_time{0}, c_timeOv{0}, c_weather{0}, c_weatherOv{0}, c_fog{0}, c_fogOv{0};
std::atomic<float> c_fovOrig{0}, c_fovResult{0};
std::atomic<int> c_perspLast{-1};

using GetFov_t = float (*)(void* lrp, float a, bool applyEffects);
using GetPersp_t = int (*)(void* api);
using UpdatePlayer_t = void (*)(void* cam, void* comp, void* actor);
using ApplyLook_t = void (*)(void* cam, float* dl);
using Bob_t = void (*)(void* cam, void* ref, void* api);
using TimeOfDay_t = float (*)(void* dim, int time, float a);
using WeatherTick_t = void (*)(void* weather);
using Fog_t = float* (*)(void* dim, float* out, const float* base, float brightness);

GetFov_t o_getFov = nullptr;
GetPersp_t o_getPersp = nullptr;
UpdatePlayer_t o_updatePlayer = nullptr;
ApplyLook_t o_applyLook = nullptr;
Bob_t o_hurtBob = nullptr, o_viewBob = nullptr;
TimeOfDay_t o_timeOverworld = nullptr, o_timeGeneric = nullptr;
WeatherTick_t o_weatherTick = nullptr;
Fog_t o_fogOverworld = nullptr, o_fogGeneric = nullptr;

float hk_getFov(void* lrp, float a, bool applyEffects) {
    float r = o_getFov(lrp, a, applyEffects);
    if (!applyEffects || !std::isfinite(r)) return r;            // the hand's projection stays as it is
    if (!g_loggedFov.exchange(true)) log::info("Camera: field of view {:.1f} (hook working)", r);
    ++c_fov;
    c_fovOrig = r;
    const float want = g_fovDeg.load();
    if (want > 0.f) {
        const float base = std::clamp(g_gameFov.load(), 30.f, 110.f);
        r = g_fovKeep ? r * want / base : want;
    }
    r *= std::clamp(g_fovMul.load(), 0.02f, 4.f);
    r = std::clamp(r, 1.f, 170.f);
    c_fovResult = r;
    return r;
}

int hk_getPersp(void* api) {
    const int r = o_getPersp(api);
    g_gamePersp = r;
    const int want = g_persp.load();
    const int out = want >= 0 && want <= 2 ? want : r;
    ++c_persp;
    c_perspLast = out;
    return out;
}

void hk_updatePlayer(void* cam, void* comp, void* actor) {
    if (g_freeze && actor && reinterpret_cast<uintptr_t>(actor) == localActor()) { ++c_freeze; return; }   // freelook: the player keeps its rotation
    o_updatePlayer(cam, comp, actor);
}

void hk_applyLook(void* cam, float* dl) {
    ++c_look;
    if (dl) {
        if (g_restoreLook.exchange(false) && g_haveLook) {
            dl[0] = g_savedYaw; dl[1] = g_savedPitch; dl[2] = 0.f;   // yaw, pitch (radians), pending yaw
            ++c_restore;
        }
        o_applyLook(cam, dl);
        {
            float cy = 0, cp = 0;   // where the camera looks now (freelook included)
            if (entt::safeRead(dl, &cy, 4) && entt::safeRead(dl + 1, &cp, 4) && std::isfinite(cy) && std::isfinite(cp)) { g_curYaw = cy; g_curPitch = cp; g_haveCur = true; }
        }
        if (!g_freeze) {
            float y = 0, p = 0;
            if (entt::safeRead(dl, &y, 4) && entt::safeRead(dl + 1, &p, 4) && std::isfinite(y) && std::isfinite(p)) {
                g_lastYaw = y; g_lastPitch = p; g_haveLook = true;
            }
        }
        return;
    }
    o_applyLook(cam, dl);
}

void hk_hurtBob(void* cam, void* ref, void* api) { ++c_hurt; if (!g_noHurt) o_hurtBob(cam, ref, api); else ++c_hurtSkip; }
void hk_viewBob(void* cam, void* ref, void* api) { ++c_bob; if (!g_noBob) o_viewBob(cam, ref, api); else ++c_bobSkip; }

float timeOfDay(TimeOfDay_t orig, void* dim, int time, float a) {
    const float want = g_time.load();
    ++c_time;
    if (want >= 0.f && reinterpret_cast<uintptr_t>(dim) == world::clientDimension()) { ++c_timeOv; return orig(dim, (int)want, 0.f); }
    return orig(dim, time, a);
}
float hk_timeOverworld(void* dim, int time, float a) { return timeOfDay(o_timeOverworld, dim, time, a); }
float hk_timeGeneric(void* dim, int time, float a) { return timeOfDay(o_timeGeneric, dim, time, a); }

void hk_weatherTick(void* w) {
    o_weatherTick(w);
    ++c_weather;
    const int want = g_weather.load();
    if (want < 0 || !w) return;
    uintptr_t dim = 0;
    if (!entt::read(reinterpret_cast<uintptr_t>(w) + 0x58, dim) || !dim || dim != world::clientDimension()) return;
    auto* f = reinterpret_cast<float*>(reinterpret_cast<uintptr_t>(w) + 0x34);
    float cur[5]{};
    if (!entt::safeRead(f, cur, sizeof(cur))) return;
    // Only the four values we write must look like 0..1 levels (+0x3C between them is something else; during real rain
    // it isn't 0..1, which made this give up once).
    for (int i : { 0, 1, 3, 4 })
        if (!std::isfinite(cur[i]) || cur[i] < -0.01f || cur[i] > 1.01f) {   // not the layout we expect: leave it alone
            static bool logged = false;
            if (!logged) { logged = true; log::warn("Weather changer: unexpected values {:.3f} {:.3f} {:.3f} {:.3f} {:.3f}; left alone", cur[0], cur[1], cur[2], cur[3], cur[4]); }
            return;
        }
    const float rain = want >= 1 ? 1.f : 0.f, thunder = want == 2 ? 1.f : 0.f;
    f[0] = f[1] = rain;          // +0x34 previous, +0x38 current rain
    f[3] = f[4] = thunder;       // +0x40 previous, +0x44 current lightning
    ++c_weatherOv;
}

float* fog(Fog_t orig, void* dim, float* out, const float* base, float brightness) {
    float* r = orig(dim, out, base, brightness);
    ++c_fog;
    if (g_fog && out && reinterpret_cast<uintptr_t>(dim) == world::clientDimension()) {
        ++c_fogOv;
        std::lock_guard lock(g_fogMutex);
        for (int i = 0; i < 4; ++i) out[i] = g_fogColour[i] * (i < 3 ? std::clamp(brightness, 0.15f, 1.f) : 1.f);
    }
    return r;
}
float* hk_fogOverworld(void* dim, float* out, const float* base, float b) { return fog(o_fogOverworld, dim, out, base, b); }
float* hk_fogGeneric(void* dim, float* out, const float* base, float b) { return fog(o_fogGeneric, dim, out, base, b); }

template <class T>
bool hook(sigs::Id id, const char* name, T* detour, T** orig) {
    const uintptr_t a = sigs::get(id);
    return a && hooks::create(name, reinterpret_cast<void*>(a), detour, orig);
}

} // namespace

void installHooks() {
    g_hFov = hook(sigs::Id::CamGetFov, "LevelRendererPlayer::getFov", &hk_getFov, &o_getFov);
    g_hPersp = hook(sigs::Id::CamGetPerspective, "VanillaCameraAPI::getPlayerViewPerspective", &hk_getPersp, &o_getPersp);
    g_hFreeze = hook(sigs::Id::CamUpdatePlayer, "VanillaCamera::updatePlayerFromCamera", &hk_updatePlayer, &o_updatePlayer);
    g_hLook = hook(sigs::Id::CamApplyLook, "CameraDirectLook::applyLook", &hk_applyLook, &o_applyLook);
    g_hHurt = hook(sigs::Id::CamHurtBob, "CameraBob::applyHurtBob", &hk_hurtBob, &o_hurtBob);
    g_hBob = hook(sigs::Id::CamViewBob, "CameraBob::applyViewBob", &hk_viewBob, &o_viewBob);
    const bool t1 = hook(sigs::Id::TimeOfDayOverworld, "OverworldDimension::getTimeOfDay", &hk_timeOverworld, &o_timeOverworld);
    const bool t2 = hook(sigs::Id::TimeOfDayGeneric, "Dimension::getTimeOfDay", &hk_timeGeneric, &o_timeGeneric);
    g_hTime = t1 || t2;
    g_hWeather = hook(sigs::Id::WeatherTick, "Weather::tick", &hk_weatherTick, &o_weatherTick);
    const bool f1 = hook(sigs::Id::FogOverworld, "OverworldDimension::getBrightnessDependentFogColor", &hk_fogOverworld, &o_fogOverworld);
    const bool f2 = hook(sigs::Id::FogGeneric, "Dimension::getBrightnessDependentFogColor", &hk_fogGeneric, &o_fogGeneric);
    g_hFog = f1 || f2;
}

Requests& frameRequests() { return g_frame; }

void commit() {
    const Requests& r = g_frame;
    g_fovMul = r.fovMultiplier;
    g_fovDeg = r.fovDegrees;
    g_fovKeep = r.fovKeepEffects;
    g_gameFov = r.gameFov;
    g_persp = r.perspective;
    // Freelook start/end: remember the first-person look, and put it back when freelook ends.
    if (r.freezePlayer && !g_wasFrozen) { g_savedYaw = g_lastYaw.load(); g_savedPitch = g_lastPitch.load(); }
    if (!r.freezePlayer && g_wasFrozen) g_restoreLook = true;
    g_wasFrozen = r.freezePlayer;
    g_freeze = r.freezePlayer;
    g_noHurt = r.noHurtCam;
    g_noBob = r.noViewBob;
    g_time = r.timeOfDay;
    g_weather = r.weather;
    {
        std::lock_guard lock(g_fogMutex);
        memcpy(g_fogColour, r.fogColour, sizeof(g_fogColour));
    }
    g_fog = r.fog;
    g_frame = Requests{};
}

bool lookAngles(float& yawRad, float& pitchRad) {
    if (!g_haveCur) return false;
    yawRad = g_curYaw; pitchRad = g_curPitch;
    return true;
}

bool fovReady() { return g_hFov; }
bool perspectiveReady() { return g_hPersp; }
bool freelookReady() { return g_hPersp && g_hFreeze && g_hLook; }
bool bobReady() { return g_hHurt && g_hBob; }
bool timeReady() { return g_hTime && world::levelRendererPlayer() != 0; }
bool weatherReady() { return g_hWeather && world::levelRendererPlayer() != 0; }
bool fogReady() { return g_hFog && world::levelRendererPlayer() != 0; }
int gamePerspective() { return g_gamePersp; }

Counters counters() {
    Counters c;
    c.fovCalls = c_fov; c.fovLastOrig = c_fovOrig; c.fovLastResult = c_fovResult;
    c.perspCalls = c_persp; c.perspLast = c_perspLast;
    c.freezeSkips = c_freeze; c.lookCalls = c_look; c.lookRestores = c_restore;
    c.hurtCalls = c_hurt; c.hurtSkips = c_hurtSkip; c.bobCalls = c_bob; c.bobSkips = c_bobSkip;
    c.timeCalls = c_time; c.timeOverrides = c_timeOv; c.weatherCalls = c_weather; c.weatherOverrides = c_weatherOv;
    c.fogCalls = c_fog; c.fogOverrides = c_fogOv;
    return c;
}

std::vector<pc::sdk::Item> status() {
    return {
        { "Camera: field of view (zoom, FOV)", g_hFov.load(), g_hFov ? (g_loggedFov ? "working" : "hooked, not called yet") : "not found" },
        { "Camera: perspective + freelook", freelookReady(), freelookReady() ? "hooked" : "not found" },
        { "Camera: hurt cam / view bob", bobReady(), bobReady() ? "hooked" : "not found" },
        { "World look: time, weather, fog", g_hTime && g_hWeather && g_hFog, std::format("time {}, weather {}, fog {}", g_hTime ? "ok" : "missing", g_hWeather ? "ok" : "missing", g_hFog ? "ok" : "missing") },
    };
}

} // namespace pc::sdk::camera
