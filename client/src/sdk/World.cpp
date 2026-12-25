#include "pch.hpp"
#include "sdk/World.hpp"
#include "sdk/Entt.hpp"
#include "sdk/Signatures.hpp"
#include "core/GameInfo.hpp"
#include "core/Hooks.hpp"
#include "core/Log.hpp"
#include "gate/ModeGate.hpp"

// Layouts from tools/re/FINDINGS-2.md (1.26.70.3 and 1.26.71.1).
namespace pc::sdk::world {
namespace {

constexpr uint32_t kActorType = entt::typeId("ActorTypeComponent");
constexpr uint32_t kIsDead = entt::typeId("IsDeadFlagComponent");
constexpr uint32_t kExplode = entt::typeId("ExplodeComponent");   // +0x00 int fuse ticks left, +0x10 bool lit (FINDINGS-3-items.md)
constexpr uint32_t kActorTypePrimedTnt = 0x41;
constexpr uint32_t kActorTypePlayer = 0x13F;

// ---------------------------------------------------------------- entities
std::mutex g_entMutex;
std::vector<Entity> g_entities;
LARGE_INTEGER g_lastTickQpc{}, g_qpf{};

// ---------------------------------------------------------------- camera
struct Camera {
    bool valid = false;
    Vec3 origin{};
    float planes[6][4]{};
};
std::mutex g_camMutex;
Camera g_cam;
std::atomic<int> g_camFrames{0};
std::atomic<uintptr_t> g_lrp{0}, g_clientDim{0};
bool g_loggedCam = false;

// Plane roles, worked out from the camera's own orientation each frame.
struct Roles { int left = -1, right = -1, bottom = -1, top = -1, nearP = -1; };

// ---------------------------------------------------------------- GameMode hooks
using PickRange_t = float (*)(void*, void*, bool);
using ContinueDestroy_t = uintptr_t (*)(void*, void*, uint8_t, void*, void*);
using Fn4 = uintptr_t (*)(void*, void*, void*, void*);
PickRange_t o_pickRange = nullptr;
ContinueDestroy_t o_continueDestroy = nullptr;
Fn4 o_preRender = nullptr;
std::atomic<float> g_reach{0.f};
std::atomic<bool> g_instantBreak{false};
std::atomic<bool> g_hookCam{false}, g_hookReach{false}, g_hookBreak{false};
std::atomic<bool> g_breakLayoutBad{false};

bool isOwnGameMode(void* gm) {
    uintptr_t player = 0;
    if (!entt::read(reinterpret_cast<uintptr_t>(gm) + 0x8, player) || !player) return false;
    return player == localActor() || player == hostServerActor();
}

float hk_pickRange(void* gm, void* inputMode, bool b) {
    const float r = o_pickRange(gm, inputMode, b);
    const float want = g_reach.load();
    if (want > 0.f && r > 3.f && r < 14.f && gate::allows(gate::Scope::OpSolo) && isOwnGameMode(gm))
        return std::max(r, want);
    return r;
}

uintptr_t hk_continueDestroy(void* gm, void* pos, uint8_t face, void* playerPos, void* out) {
    if (g_instantBreak && !g_breakLayoutBad && gate::allows(gate::Scope::OpSelf) && isOwnGameMode(gm)) {
        float* progress = reinterpret_cast<float*>(reinterpret_cast<uintptr_t>(gm) + 0x24);
        float cur = 0;
        if (entt::safeRead(progress, &cur, 4) && std::isfinite(cur) && cur >= 0.f && cur <= 1.01f) *progress = 1.f;
        else if (!g_breakLayoutBad.exchange(true)) log::warn("Instant break: destroy progress doesn't look right ({}); turned off for safety", cur);
    }
    return o_continueDestroy(gm, pos, face, playerPos, out);
}

uintptr_t hk_preRender(void* self, void* a2, void* a3, void* a4) {
    const uintptr_t r = o_preRender(self, a2, a3, a4);
    Camera c;
    const auto base = reinterpret_cast<uintptr_t>(self);
    if (entt::safeRead(reinterpret_cast<void*>(base + 0x72C), &c.origin, sizeof(Vec3)) &&
        entt::safeRead(reinterpret_cast<void*>(base + 0x66C), c.planes, sizeof(c.planes))) {
        bool ok = std::isfinite(c.origin.x) && std::isfinite(c.origin.y) && std::isfinite(c.origin.z);
        for (auto& p : c.planes) for (float f : p) ok = ok && std::isfinite(f);
        // only the camera that follows your player (other renderers exist, e.g. for UI)
        const auto lp = localPlayer();
        if (ok && lp.valid) {
            const float dx = c.origin.x - lp.pos.x, dy = c.origin.y - lp.pos.y, dz = c.origin.z - lp.pos.z;
            ok = dx * dx + dy * dy + dz * dz < 64.f * 64.f;
        }
        c.valid = ok;
        if (ok) {
            ++g_camFrames;
            g_lrp = base;
            uintptr_t dim = 0;
            if (entt::read(base + 0x990, dim)) g_clientDim = dim;
            if (!g_loggedCam) {
                g_loggedCam = true;
                log::info("Camera: origin {:.2f} {:.2f} {:.2f}; plane0 {:.3f} {:.3f} {:.3f} {:.3f}; plane4 {:.3f} {:.3f} {:.3f} {:.3f}",
                          c.origin.x, c.origin.y, c.origin.z, c.planes[0][0], c.planes[0][1], c.planes[0][2], c.planes[0][3],
                          c.planes[4][0], c.planes[4][1], c.planes[4][2], c.planes[4][3]);
            }
            std::lock_guard lock(g_camMutex);
            g_cam = c;
        }
    }
    return r;
}

float dot3(const float* n, const Vec3& v) { return n[0] * v.x + n[1] * v.y + n[2] * v.z; }

Roles rolesFor(const Camera& c) {
    // Camera basis from your player's rotation (yaw 0 = +Z, pitch > 0 looks down).
    const auto lp = localPlayer();
    const float yaw = lp.yaw * 3.14159265f / 180.f, pitch = lp.pitch * 3.14159265f / 180.f;
    const Vec3 f{ -std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch) };
    const Vec3 r{ -std::cos(yaw), 0.f, -std::sin(yaw) };
    const Vec3 u{ r.y * f.z - r.z * f.y, r.z * f.x - r.x * f.z, r.x * f.y - r.y * f.x };
    Roles ro;
    float bestNear = -2.f;
    for (int i = 0; i < 6; ++i) {
        const float len = std::sqrt(c.planes[i][0] * c.planes[i][0] + c.planes[i][1] * c.planes[i][1] + c.planes[i][2] * c.planes[i][2]);
        if (len < 1e-6f) continue;
        const float df = dot3(c.planes[i], f) / len;
        if (df > bestNear) { bestNear = df; ro.nearP = i; }
    }
    // Left plane leans most toward +right, right toward -right, bottom toward +up, top toward -up.
    float bl = -2, br = 2, bb = -2, bt = 2;
    for (int i = 0; i < 6; ++i) {
        if (i == ro.nearP) continue;
        const float len = std::sqrt(c.planes[i][0] * c.planes[i][0] + c.planes[i][1] * c.planes[i][1] + c.planes[i][2] * c.planes[i][2]);
        if (len < 1e-6f) continue;
        const float dr = dot3(c.planes[i], r) / len, du = dot3(c.planes[i], u) / len, df = dot3(c.planes[i], f) / len;
        if (df < -0.9f) continue;   // far plane
        if (std::fabs(dr) >= std::fabs(du)) {
            if (dr > bl) { bl = dr; ro.left = i; }
            if (dr < br) { br = dr; ro.right = i; }
        } else {
            if (du > bb) { bb = du; ro.bottom = i; }
            if (du < bt) { bt = du; ro.top = i; }
        }
    }
    return ro;
}

} // namespace

// ---------------------------------------------------------------- entities
void collectEntities(uintptr_t reg, uint32_t localEntity) {
    const uintptr_t typePool = entt::findPool(reg, kActorType);
    if (!typePool) return;
    static uint32_t ids[1024];
    const int n = entt::entities(typePool, ids, 1024);
    const uintptr_t svPool = entt::findPool(reg, entt::ids::StateVector);
    const uintptr_t boxPool = entt::findPool(reg, entt::ids::AABBShape);
    const uintptr_t deadPool = entt::findPool(reg, kIsDead);
    const uintptr_t explodePool = entt::findPool(reg, kExplode);
    const auto me = localPlayer();
    std::vector<Entity> out;
    out.reserve(n);
    for (int i = 0; i < n; ++i) {
        const uint32_t e = ids[i];
        if (e == localEntity) continue;
        if (deadPool && entt::contains(deadPool, e)) continue;
        uint32_t type = 0;
        StateVector sv{};
        float box[8]{};
        const void* tp = entt::get(typePool, e, 4);
        const void* sp = entt::get(svPool, e, sizeof(StateVector));
        const void* bp = entt::get(boxPool, e, 32);
        if (!tp || !sp || !bp) continue;
        if (!entt::safeRead(tp, &type, 4) || !entt::safeRead(sp, &sv, sizeof(sv)) || !entt::safeRead(bp, box, sizeof(box))) continue;
        Entity en;
        en.id = e;
        en.type = type;
        en.pos = sv.pos;
        en.prevPos = sv.posPrev;
        en.boxMin = { box[0], box[1], box[2] };
        en.boxMax = { box[3], box[4], box[5] };
        if (!std::isfinite(en.boxMin.x) || !std::isfinite(en.boxMax.y) || en.boxMax.x < en.boxMin.x || en.boxMax.y < en.boxMin.y ||
            en.boxMax.x - en.boxMin.x > 20.f || en.boxMax.y - en.boxMin.y > 20.f) continue;
        en.kind = type == kActorTypePlayer ? EntityKind::Player
                : type == 0x40 ? EntityKind::Item
                : (type & 0xB00) == 0xB00 ? EntityKind::Hostile
                : (type & 0x1300) == 0x1300 ? EntityKind::Animal
                : EntityKind::Other;
        if (type == kActorTypePrimedTnt && explodePool) {
            if (const void* xp = entt::get(explodePool, e, 0x30)) {
                int32_t fuse = -1; uint8_t lit = 0;
                if (entt::safeRead(xp, &fuse, 4) && entt::safeRead(static_cast<const uint8_t*>(xp) + 0x10, &lit, 1) && lit == 1 && fuse >= 0 && fuse < 20 * 60) en.fuse = fuse;
            }
        }
        const float dx = en.pos.x - me.pos.x, dy = en.pos.y - me.pos.y, dz = en.pos.z - me.pos.z;
        en.distance = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (en.distance > 256.f) continue;
        out.push_back(en);
    }
    std::sort(out.begin(), out.end(), [](const Entity& a, const Entity& b) { return a.distance < b.distance; });
    if (out.size() > 300) out.resize(300);

    static ULONGLONG lastLog = 0;
    if (GetTickCount64() - lastLog > 15000 && !out.empty()) {
        lastLog = GetTickCount64();
        std::string s;
        for (size_t i = 0; i < std::min<size_t>(out.size(), 6); ++i)
            s += std::format(" [type 0x{:X} at {:.0f},{:.0f},{:.0f} box {:.1f}x{:.1f} d{:.0f}]", out[i].type, out[i].pos.x, out[i].pos.y, out[i].pos.z,
                             out[i].boxMax.x - out[i].boxMin.x, out[i].boxMax.y - out[i].boxMin.y, out[i].distance);
        log::info("Entities: {} nearby{}", out.size(), s);
    }

    std::lock_guard lock(g_entMutex);
    g_entities.swap(out);
    QueryPerformanceCounter(&g_lastTickQpc);
}

std::vector<Entity> entities() {
    std::lock_guard lock(g_entMutex);
    return g_entities;
}

float tickAlpha() {
    if (!g_qpf.QuadPart) QueryPerformanceFrequency(&g_qpf);
    LARGE_INTEGER now; QueryPerformanceCounter(&now);
    LARGE_INTEGER last;
    { std::lock_guard lock(g_entMutex); last = g_lastTickQpc; }
    if (!last.QuadPart) return 1.f;
    const float ms = float(now.QuadPart - last.QuadPart) * 1000.f / float(g_qpf.QuadPart);
    return std::clamp(ms / 50.f, 0.f, 1.f);
}

// ---------------------------------------------------------------- camera
bool cameraReady() {
    std::lock_guard lock(g_camMutex);
    return g_cam.valid;
}

Vec3 cameraOrigin() {
    std::lock_guard lock(g_camMutex);
    return g_cam.origin;
}

bool project(const Vec3& w, ImVec2& out) {
    // Camera and plane roles are worked out once per frame (project() runs on the render thread only).
    static int frame = -1;
    static Camera c;
    static Roles ro;
    if (ImGui::GetFrameCount() != frame) {
        frame = ImGui::GetFrameCount();
        { std::lock_guard lock(g_camMutex); c = g_cam; }
        if (c.valid) ro = rolesFor(c);
    }
    if (!c.valid) return false;
    if (ro.left < 0 || ro.right < 0 || ro.bottom < 0 || ro.top < 0 || ro.nearP < 0) return false;
    const Vec3 p{ w.x - c.origin.x, w.y - c.origin.y, w.z - c.origin.z };
    auto d = [&](int i) { return c.planes[i][0] * p.x + c.planes[i][1] * p.y + c.planes[i][2] * p.z + c.planes[i][3]; };
    if (d(ro.nearP) < 0.f) return false;   // behind the camera
    const float dl = d(ro.left), dr = d(ro.right), db = d(ro.bottom), dt = d(ro.top);
    if (std::fabs(dl + dr) < 1e-6f || std::fabs(db + dt) < 1e-6f) return false;
    const float nx = (dl - dr) / (dl + dr), ny = (db - dt) / (db + dt);
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    out = ImVec2((nx + 1.f) * 0.5f * ds.x, (1.f - ny) * 0.5f * ds.y);
    return std::isfinite(out.x) && std::isfinite(out.y);
}

bool projectBox(const Vec3& mn, const Vec3& mx, ImVec2& omin, ImVec2& omax) {
    omin = ImVec2(FLT_MAX, FLT_MAX);
    omax = ImVec2(-FLT_MAX, -FLT_MAX);
    for (int i = 0; i < 8; ++i) {
        const Vec3 c{ (i & 1) ? mx.x : mn.x, (i & 2) ? mx.y : mn.y, (i & 4) ? mx.z : mn.z };
        ImVec2 s;
        if (!project(c, s)) return false;
        omin.x = std::min(omin.x, s.x); omin.y = std::min(omin.y, s.y);
        omax.x = std::max(omax.x, s.x); omax.y = std::max(omax.y, s.y);
    }
    return true;
}

// ---------------------------------------------------------------- switches + hooks
void setReach(float blocks) { g_reach = blocks; }
void setInstantBreak(bool on) { g_instantBreak = on; }

void installHooks() {
    QueryPerformanceFrequency(&g_qpf);
    if (auto a = sigs::get(sigs::Id::PreRenderUpdate))
        g_hookCam = hooks::create("LevelRendererPlayer::preRenderUpdate", reinterpret_cast<void*>(a), &hk_preRender, &o_preRender);
    if (auto a = sigs::get(sigs::Id::GmGetPickRange))
        g_hookReach = hooks::create("GameMode::getPickRange", reinterpret_cast<void*>(a), &hk_pickRange, &o_pickRange);
    if (auto a = sigs::get(sigs::Id::GmContinueDestroy))
        g_hookBreak = hooks::create("GameMode::continueDestroyBlock", reinterpret_cast<void*>(a), &hk_continueDestroy, &o_continueDestroy);
}

uintptr_t levelRendererPlayer() { return g_lrp; }
uintptr_t clientDimension() { return g_clientDim; }

int dimensionKind() {
    // Dimension vtables (tools/re/FINDINGS-3-camera.md section 4), 1.26.71.1.
    const uintptr_t d = g_clientDim;
    uintptr_t vt = 0;
    if (!d || !entt::read(d, vt)) return -1;
    const uintptr_t r = vt - game::info().base;
    return r == 0x105FE990 ? 0 : r == 0x105FE700 ? 1 : r == 0x105FEB00 ? 2 : -1;
}

std::vector<Item> status() {
    std::vector<Item> v;
    v.push_back({ "Camera (for ESP)", g_hookCam && cameraReady(), g_hookCam ? std::format("{} frames captured", g_camFrames.load()) : "hook missing" });
    { std::lock_guard lock(g_entMutex); v.push_back({ "Nearby entities", !g_entities.empty(), std::format("{}", g_entities.size()) }); }
    v.push_back({ "Reach hook", g_hookReach.load(), g_hookReach ? "ready" : "missing" });
    v.push_back({ "Instant-break hook", g_hookBreak && !g_breakLayoutBad, g_breakLayoutBad ? "layout mismatch, off" : g_hookBreak ? "ready" : "missing" });
    return v;
}

} // namespace pc::sdk::world
