#include "pch.hpp"
#include "sdk/Render.hpp"
#include "sdk/Entt.hpp"
#include "sdk/Signatures.hpp"
#include "sdk/World.hpp"
#include "core/GameInfo.hpp"
#include "core/Hooks.hpp"
#include "core/Log.hpp"
#include "Version.hpp"

#include <intrin.h>

namespace pc::sdk::render {
namespace {

// Offsets inside functions found by signature (tools/re/FINDINGS-4-render.md), from each function's start.
constexpr uintptr_t kPrepCallRet = 0xE61906 - 0xE61200;      // renderLevelPrep: return from getActiveCameraComponent
constexpr uintptr_t kPrepReadPos = 0xE6190C - 0xE61200;      // ... then movsd xmm0,[rax+0x48]
constexpr uintptr_t kHandItemRet = 0x5CB9081 - 0x5CB4260;    // ItemInHandRenderer::render: return from renderItem (held item)
constexpr uintptr_t kItemCopyLen = 0x5EEE710 - 0x5EEE300;    // ItemActorRenderer stack copy, up to the next function
constexpr size_t kCamPos = 0x48;

Requests g_frame;
bool tested() { return game::info().version == PC_TESTED_GAME_VERSION; }
uintptr_t at(sigs::Id id) { return sigs::get(id); }

// Published values. Detours whose full argument list isn't known only use integer moves before calling on.
std::atomic<bool> g_freecam{false}, g_hideHand{false}, g_outline{false}, g_hurt{false}, g_vm{false}, g_physics{false};
std::atomic<uint64_t> g_fcXY{0}; std::atomic<uint32_t> g_fcZ{0};
std::atomic<uint64_t> g_realXY{0}; std::atomic<uint32_t> g_realZ{0};
std::atomic<uint64_t> g_originXY{0}; std::atomic<uint32_t> g_originZ{0};
std::atomic<bool> g_camKnown{false};
std::atomic<uint64_t> g_ocA{0}, g_ocB{0};     // outline colour (4 floats as bits)
std::atomic<uint32_t> g_width{0};             // outline half-width bits, 0 = the game's
std::atomic<int> g_swing{0}, g_partMul{1};
std::atomic<bool> g_hide[5]{};                // sky, weather, particles, entities, hand
std::mutex g_vmMutex;
float g_vmPos[3]{}, g_vmRot[3]{}, g_vmScale = 1.f;

std::atomic<uint64_t> c_cam{0}, c_fc{0}, c_hit{0}, c_oc{0}, c_edge{0}, c_hand{0}, c_vm{0}, c_flat{0}, c_swing{0}, c_part{0};
std::atomic<uint64_t> c_skip[5]{};
bool g_hCam = false, g_hHit = false, g_hMesh = false, g_hEdge = false, g_hItem = false, g_hSwing = false, g_hPart = false, g_hSkip[5]{};
uintptr_t g_prepRet = 0, g_handRet = 0, g_copyBegin = 0, g_copyEnd = 0, g_animA = 0, g_animB = 0;

uint64_t pack(float a, float b) { uint64_t r; uint32_t x, y; memcpy(&x, &a, 4); memcpy(&y, &b, 4); r = x | ((uint64_t)y << 32); return r; }
uint32_t bits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
Vec3 unpack(uint64_t xy, uint32_t z) { Vec3 v; uint32_t x = (uint32_t)xy, y = (uint32_t)(xy >> 32); memcpy(&v.x, &x, 4); memcpy(&v.y, &y, 4); memcpy(&v.z, &z, 4); return v; }

// ---- Freecam: the camera the level is drawn from (getActiveCameraComponent, read once per frame) ----
using GetCam_t = void* (*)(void* ci);
GetCam_t o_getCam = nullptr;

int sehSwapCam(uintptr_t cam, uint64_t& realXY, uint32_t& realZ, bool write, uint64_t xy, uint32_t z) {
    __try {
        realXY = *reinterpret_cast<volatile uint64_t*>(cam + kCamPos);
        realZ = *reinterpret_cast<volatile uint32_t*>(cam + kCamPos + 8);
        if (write) {
            *reinterpret_cast<volatile uint64_t*>(cam + kCamPos) = xy;
            *reinterpret_cast<volatile uint32_t*>(cam + kCamPos + 8) = z;
        }
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

// Only counts now: writing here moved the culling origin (LevelRendererPlayer+0x72C) but not the picture.
void* hk_getCam(void* ci) {
    void* cam = o_getCam(ci);
    if (cam && reinterpret_cast<uintptr_t>(_ReturnAddress()) == g_prepRet) ++c_cam;
    return cam;
}

// The drawn camera position (FINDINGS-5-freecam.md): LevelRendererPlayer::setupRenderCamera copies the render camera's
// CameraComponent+0x48 into LevelRendererPlayer+0x654 (terrain), +0x660 (entities) and +0x1024, twice a frame
// (level prep, then right before the world is drawn). Writing the free-camera position into that component first
// moves all of them, and the culling origin read later in level prep too. The camera systems recompute it each tick.
constexpr size_t kLrpClient = 0x1168;   // IClientInstance*
using SetupCam_t = void (*)(void* lrp, void* mceCamera, float a);
SetupCam_t o_setupCam = nullptr;
bool g_hSetupCam = false;

void* sehActiveCam(GetCam_t fn, void* ci) {
    __try { return fn(ci); } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}

void hk_setupCam(void* lrp, void* mceCamera, float a) {
    uintptr_t ci = 0;
    const GetCam_t getCam = o_getCam ? o_getCam : reinterpret_cast<GetCam_t>(sigs::get(sigs::Id::CamGetActive));
    if (lrp && getCam && entt::read(reinterpret_cast<uintptr_t>(lrp) + kLrpClient, ci) && ci) {
        if (void* cam = sehActiveCam(getCam, reinterpret_cast<void*>(ci))) {
            const bool fc = g_freecam.load();
            const uint64_t xy = g_fcXY.load();
            const uint32_t z = g_fcZ.load();
            uint64_t rxy = 0; uint32_t rz = 0;
            if (sehSwapCam(reinterpret_cast<uintptr_t>(cam), rxy, rz, fc, xy, z) > 0) {
                if (!fc || !g_camKnown) { g_realXY = rxy; g_realZ = rz; }   // the game's own position (freecam starts here)
                g_camKnown = true;
                g_originXY = fc ? xy : rxy; g_originZ = fc ? z : rz;
                if (fc) ++c_fc;
            }
        }
    }
    o_setupCam(lrp, mceCamera, a);
}

// ---- Block outline ----
thread_local bool t_hitSelect = false;
using Fwd8_t = uint64_t (*)(uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t);
Fwd8_t o_hit = nullptr, o_edge = nullptr, o_mesh[2]{};

uint64_t hk_hit(uintptr_t a1, uintptr_t a2, uintptr_t a3, uintptr_t a4, uintptr_t a5, uintptr_t a6, uintptr_t a7, uintptr_t a8) {
    ++c_hit;
    t_hitSelect = true;
    const uint64_t r = o_hit(a1, a2, a3, a4, a5, a6, a7, a8);
    t_hitSelect = false;
    return r;
}

int sehColour(uintptr_t sc, uint64_t a, uint64_t b) {
    __try {
        const uintptr_t c = *reinterpret_cast<volatile uintptr_t*>(sc + 0x30);
        if (!c) return 0;
        *reinterpret_cast<volatile uint64_t*>(c) = a;
        *reinterpret_cast<volatile uint64_t*>(c + 8) = b;
        *reinterpret_cast<volatile uint8_t*>(c + 0x10) = 1;
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

template <int N>
uint64_t hk_mesh(uintptr_t sc, uintptr_t a2, uintptr_t a3, uintptr_t a4, uintptr_t a5, uintptr_t a6, uintptr_t a7, uintptr_t a8) {
    if (t_hitSelect && g_outline && sc && sehColour(sc, g_ocA.load(), g_ocB.load()) > 0) ++c_oc;
    return o_mesh[N](sc, a2, a3, a4, a5, a6, a7, a8);
}

int sehWidth(uintptr_t lam, uint32_t w) {
    __try {
        const uintptr_t p = *reinterpret_cast<volatile uintptr_t*>(lam + 0x18);
        if (!p) return 0;
        *reinterpret_cast<volatile uint32_t*>(p) = w;
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

uint64_t hk_edge(uintptr_t lam, uintptr_t a2, uintptr_t a3, uintptr_t a4, uintptr_t a5, uintptr_t a6, uintptr_t a7, uintptr_t a8) {
    const uint32_t w = g_width.load();
    if (w && g_outline && lam && sehWidth(lam, w) > 0) ++c_edge;
    return o_edge(lam, a2, a3, a4, a5, a6, a7, a8);
}

// ---- Hurt colour: the batched entity renderer loads its default tint with movaps xmm6,[rip+disp]; the displacement
// is pointed at our own 16 bytes (allocated within reach of the game), which hold the game's colour while off. ----
uintptr_t g_hurtInstr = 0;
int32_t g_hurtOrigDisp = 0;
float* g_hurtBuf = nullptr;
float g_hurtDefault[4]{ 1, 0, 0, 0.25f };
bool g_hurtPatched = false, g_hurtFailed = false;

void* allocNear(uintptr_t addr) {
    SYSTEM_INFO si; GetSystemInfo(&si);
    const uintptr_t gran = si.dwAllocationGranularity;
    const uintptr_t base = addr & ~(gran - 1);
    for (uintptr_t d = gran; d < 0x70000000; d += gran) {
        if (base > d) if (void* p = VirtualAlloc(reinterpret_cast<void*>(base - d), 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)) return p;
        if (void* p = VirtualAlloc(reinterpret_cast<void*>(base + d), 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)) return p;
    }
    return nullptr;
}

bool writeDisp(int32_t disp) {
    DWORD old = 0;
    void* p = reinterpret_cast<void*>(g_hurtInstr + 3);
    if (!VirtualProtect(p, 4, PAGE_EXECUTE_READWRITE, &old)) return false;
    memcpy(p, &disp, 4);
    VirtualProtect(p, 4, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 4);
    return true;
}

bool patchHurt() {
    if (g_hurtPatched) return true;
    if (g_hurtFailed) return false;
    g_hurtFailed = true;   // until it works
    const uintptr_t ins = at(sigs::Id::HurtColourLoad);
    uint8_t op[3]{};
    if (!ins || !entt::safeRead(reinterpret_cast<void*>(ins), op, 3) || op[0] != 0x0F || op[1] != 0x28 || op[2] != 0x35) return false;
    g_hurtInstr = ins;
    if (!entt::read(ins + 3, g_hurtOrigDisp)) return false;
    entt::safeRead(reinterpret_cast<void*>(ins + 7 + (intptr_t)g_hurtOrigDisp), g_hurtDefault, 16);
    g_hurtBuf = static_cast<float*>(allocNear(ins));
    if (!g_hurtBuf) { log::warn("Render: no memory within reach for the hurt colour"); return false; }
    memcpy(g_hurtBuf, g_hurtDefault, 16);
    const int64_t disp = reinterpret_cast<intptr_t>(g_hurtBuf) - (intptr_t)(ins + 7);
    if (disp < INT32_MIN || disp > INT32_MAX || !writeDisp((int32_t)disp)) return false;
    g_hurtPatched = true;
    g_hurtFailed = false;
    log::info("Render: hurt colour redirected (game colour {:.2f} {:.2f} {:.2f} {:.2f})", g_hurtDefault[0], g_hurtDefault[1], g_hurtDefault[2], g_hurtDefault[3]);
    return true;
}

// ---- View model and dropped items: the top of the world matrix stack when renderItem runs ----
using M4 = std::array<float, 16>;   // column-major
M4 mul(const M4& a, const M4& b) {
    M4 r{};
    for (int c = 0; c < 4; ++c)
        for (int rr = 0; rr < 4; ++rr) {
            float s = 0;
            for (int k = 0; k < 4; ++k) s += a[k * 4 + rr] * b[c * 4 + k];
            r[c * 4 + rr] = s;
        }
    return r;
}
M4 ident() { return { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 }; }
M4 translate(float x, float y, float z) { M4 m = ident(); m[12] = x; m[13] = y; m[14] = z; return m; }
M4 scale(float s) { M4 m = ident(); m[0] = m[5] = m[10] = s; return m; }
M4 rotX(float a) { M4 m = ident(); const float c = std::cos(a), s = std::sin(a); m[5] = c; m[6] = s; m[9] = -s; m[10] = c; return m; }
M4 rotY(float a) { M4 m = ident(); const float c = std::cos(a), s = std::sin(a); m[0] = c; m[2] = -s; m[8] = s; m[10] = c; return m; }
M4 rotZ(float a) { M4 m = ident(); const float c = std::cos(a), s = std::sin(a); m[0] = c; m[1] = s; m[4] = -s; m[5] = c; return m; }

// World matrix stack top for this draw, or 0. `ms` gets the MatrixStacks object (dirty byte at +0x78).
uintptr_t topMatrix(uintptr_t ctx, uintptr_t& ms) {
    uintptr_t sc = 0, map = 0, top = 0;
    uint64_t mapSize = 0, off = 0, size = 0;
    if (!entt::read(ctx + 0x28, sc) || !sc || !entt::read(sc + 0x18, ms) || !ms) return 0;
    if (!entt::read(ms + 0x48, map) || !map || !entt::read(ms + 0x50, mapSize) || !entt::read(ms + 0x58, off) || !entt::read(ms + 0x60, size)) return 0;
    if (!mapSize || (mapSize & (mapSize - 1)) || mapSize > 4096 || !size || size > 256) return 0;
    if (!entt::read(map + ((off + size - 1) & (mapSize - 1)) * 8, top)) return 0;
    return top;
}

int sehWrite64b(uintptr_t dst, const float* src, uintptr_t ms) {
    __try {
        memcpy(reinterpret_cast<void*>(dst), src, 64);
        *reinterpret_cast<volatile uint8_t*>(ms + 0x78) = 1;
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

bool flatten(uintptr_t actor, M4& m) {
    uintptr_t svp = 0;
    float sv[6]{}, bob = 0;
    if (!actor || !entt::read(actor + 0x248, svp) || !svp || !entt::safeRead(reinterpret_cast<void*>(svp), sv, 24)) return false;
    if (!entt::read(actor + 0x48C, bob) || !std::isfinite(bob)) bob = 0;
    const float a = std::clamp(world::tickAlpha(), 0.f, 1.f);
    const Vec3 o = unpack(g_originXY.load(), g_originZ.load());
    const float y = sv[4] + (sv[1] - sv[4]) * a - o.y + 0.03f;   // lying on the ground: its feet, not bobbing
    if (!std::isfinite(y)) return false;
    const float s = std::sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
    if (!(s > 0.001f && s < 100.f)) return false;
    const M4 r = mul(rotY(bob), rotX(-1.5707963f));
    for (int c = 0; c < 3; ++c) for (int rr = 0; rr < 3; ++rr) m[c * 4 + rr] = r[c * 4 + rr] * s;
    m[13] = y;
    return true;
}

using RenderItem_t = uint64_t (*)(void*, uintptr_t ctx, uintptr_t actor, uintptr_t stack, uintptr_t, uintptr_t, uintptr_t, uintptr_t);
RenderItem_t o_item = nullptr;
uint64_t hk_item(void* self, uintptr_t ctx, uintptr_t actor, uintptr_t stack, uintptr_t b1, uintptr_t b2, uintptr_t b3, uintptr_t b4) {
    const uintptr_t ret = reinterpret_cast<uintptr_t>(_ReturnAddress());
    const bool hand = g_vm && ret == g_handRet && actor && actor == localActor();
    const bool dropped = !hand && g_physics && ret >= g_copyBegin && ret < g_copyEnd;
    if (!hand && !dropped) return o_item(self, ctx, actor, stack, b1, b2, b3, b4);
    uintptr_t ms = 0;
    const uintptr_t top = topMatrix(ctx, ms);
    M4 saved{};
    if (!top || !entt::safeRead(reinterpret_cast<void*>(top), saved.data(), 64)) return o_item(self, ctx, actor, stack, b1, b2, b3, b4);
    M4 m = saved;
    bool changed = false;
    if (hand) {
        float p[3], r[3], s;
        { std::lock_guard lock(g_vmMutex); memcpy(p, g_vmPos, 12); memcpy(r, g_vmRot, 12); s = g_vmScale; }
        constexpr float d2r = 3.14159265f / 180.f;
        m = mul(m, mul(translate(p[0], p[1], p[2]), mul(rotY(r[1] * d2r), mul(rotX(r[0] * d2r), mul(rotZ(r[2] * d2r), scale(s))))));
        changed = true;
        ++c_vm;
    } else if (flatten(actor, m)) {
        changed = true;
        ++c_flat;
    }
    if (!changed || sehWrite64b(top, m.data(), ms) < 0) return o_item(self, ctx, actor, stack, b1, b2, b3, b4);
    const uint64_t res = o_item(self, ctx, actor, stack, b1, b2, b3, b4);
    sehWrite64b(top, saved.data(), ms);
    return res;
}

// ---- Swing speed: what LocalPlayer::updateAttackAnim asks for your player only ----
using Swing_t = int (*)(void* mob, bool offhand);
Swing_t o_swing = nullptr;
int hk_swing(void* mob, bool offhand) {
    const int t = g_swing.load();
    if (t > 0 && mob && reinterpret_cast<uintptr_t>(mob) == localActor()) {
        const uintptr_t ret = reinterpret_cast<uintptr_t>(_ReturnAddress());
        if ((g_animA && ret >= g_animA && ret < g_animA + 0x80) || (g_animB && ret >= g_animB && ret < g_animB + 0x100)) { ++c_swing; return t; }
    }
    return o_swing(mob, offhand);
}

// ---- Particles: typed particles added more than once ----
Fwd8_t o_part = nullptr;
uint64_t hk_part(uintptr_t a1, uintptr_t a2, uintptr_t a3, uintptr_t a4, uintptr_t a5, uintptr_t a6, uintptr_t a7, uintptr_t a8) {
    const uint64_t r = o_part(a1, a2, a3, a4, a5, a6, a7, a8);
    const int n = g_partMul.load();
    for (int i = 1; i < n && i < 6; ++i) { o_part(a1, a2, a3, a4, a5, a6, a7, a8); ++c_part; }
    return r;
}

// ---- Switching whole passes off: sky, weather, particles (new, old), entities (batched, dispatcher), hand ----
constexpr int kSkips = 7;
constexpr int kSkipFlag[kSkips] = { 0, 1, 2, 2, 3, 3, 4 };
Fwd8_t o_skip[kSkips]{};
template <int N>
uint64_t hk_skip(uintptr_t a1, uintptr_t a2, uintptr_t a3, uintptr_t a4, uintptr_t a5, uintptr_t a6, uintptr_t a7, uintptr_t a8) {
    if (g_hide[kSkipFlag[N]]) { ++c_skip[kSkipFlag[N]]; return 0; }
    return o_skip[N](a1, a2, a3, a4, a5, a6, a7, a8);
}

template <class T>
bool hook(sigs::Id id, const char* name, T* detour, T** orig) {
    const uintptr_t a = at(id);
    return a && hooks::create(name, reinterpret_cast<void*>(a), detour, orig);
}

} // namespace

void installHooks() {
    if (!tested()) return;
    if (const uintptr_t prep = at(sigs::Id::RenderLevelPrep)) {
        uint8_t b[5]{};
        // Only if the read right after the call is the one we expect (movsd xmm0,[rax+0x48]).
        if (entt::safeRead(reinterpret_cast<void*>(prep + kPrepReadPos), b, 5) && b[0] == 0xF2 && b[1] == 0x0F && b[2] == 0x10 && b[3] == 0x40 && b[4] == 0x48) {
            g_prepRet = prep + kPrepCallRet;
            g_hCam = hook(sigs::Id::CamGetActive, "Camera::getActiveCameraComponent", &hk_getCam, &o_getCam);
        } else log::warn("Render: camera read in renderLevelPrep doesn't look right");
    }
    if (sigs::get(sigs::Id::CamGetActive))
        g_hSetupCam = hook(sigs::Id::SetupRenderCamera, "LevelRendererPlayer::setupRenderCamera", &hk_setupCam, &o_setupCam);
    g_hHit = hook(sigs::Id::RenderHitSelect, "LevelRendererPlayer::renderHitSelect", &hk_hit, &o_hit);
    const bool m1 = hook(sigs::Id::RenderMeshLambda, "MeshHelpers::renderMeshImmediately(lambda)", &hk_mesh<0>, &o_mesh[0]);
    const bool m2 = hook(sigs::Id::RenderMesh, "MeshHelpers::renderMeshImmediately", &hk_mesh<1>, &o_mesh[1]);
    g_hMesh = m1 && m2;
    g_hEdge = hook(sigs::Id::OutlineEdgeBuilder, "OutlineEdgeBuilder", &hk_edge, &o_edge);
    if (const uintptr_t hand = at(sigs::Id::ItemInHandRender)) g_handRet = hand + kHandItemRet;
    if (const uintptr_t copy = at(sigs::Id::ItemActorRenderCopy)) { g_copyBegin = copy; g_copyEnd = copy + kItemCopyLen; }
    g_hItem = hook(sigs::Id::RenderItem, "ItemInHandRenderer::renderItem", &hk_item, &o_item);
    g_animA = at(sigs::Id::LocalUpdateAttackAnim);
    g_animB = at(sigs::Id::MobUpdateAttackAnim);
    g_hSwing = (g_animA || g_animB) && hook(sigs::Id::SwingDuration, "Mob::getCurrentSwingDuration", &hk_swing, &o_swing);
    g_hPart = hook(sigs::Id::ParticleAdd, "ParticleListener::addParticle", &hk_part, &o_part);
    g_hSkip[0] = hook(sigs::Id::RenderSky, "LevelRendererCamera::renderSky", &hk_skip<0>, &o_skip[0]);
    g_hSkip[1] = hook(sigs::Id::RenderWeather, "WeatherRenderer::render", &hk_skip<1>, &o_skip[1]);
    g_hSkip[2] = hook(sigs::Id::ParticleRenderNew, "ParticleRenderer::render(new)", &hk_skip<2>, &o_skip[2]) &&
                 hook(sigs::Id::ParticleRenderOld, "ParticleRenderer::render(old)", &hk_skip<3>, &o_skip[3]);
    g_hSkip[3] = hook(sigs::Id::RenderEntitiesBatched, "BatchedActorRenderer::render", &hk_skip<4>, &o_skip[4]) &&
                 hook(sigs::Id::RenderEntitiesDispatch, "ActorRenderDispatcher::renderBatched", &hk_skip<5>, &o_skip[5]);
    g_hSkip[4] = hook(sigs::Id::ItemInHandRender, "ItemInHandRenderer::render", &hk_skip<6>, &o_skip[6]);
}

void shutdown() {
    if (g_hurtPatched && g_hurtInstr) {
        if (g_hurtBuf) memcpy(g_hurtBuf, g_hurtDefault, 16);
        writeDisp(g_hurtOrigDisp);   // the buffer is left allocated: a frame in flight may still read it
        g_hurtPatched = false;
    }
}

Requests& frameRequests() { return g_frame; }

void commit() {
    const Requests& r = g_frame;
    if (r.freecam) { g_fcXY = pack(r.freecamPos.x, r.freecamPos.y); g_fcZ = bits(r.freecamPos.z); }
    g_freecam = r.freecam && g_hSetupCam;
    g_ocA = pack(r.outlineColour[0], r.outlineColour[1]);
    g_ocB = pack(r.outlineColour[2], r.outlineColour[3]);
    g_width = r.outlineWidth > 0 ? bits(r.outlineWidth) : 0u;
    g_outline = r.outline;
    if (r.hurtColour && patchHurt()) memcpy(g_hurtBuf, r.hurt, 16);
    else if (g_hurtPatched) memcpy(g_hurtBuf, g_hurtDefault, 16);
    g_hurt = r.hurtColour;
    {
        std::lock_guard lock(g_vmMutex);
        memcpy(g_vmPos, r.vmPos, 12); memcpy(g_vmRot, r.vmRot, 12); g_vmScale = r.vmScale;
    }
    g_vm = r.viewModel;
    g_physics = r.itemPhysics;
    g_swing = std::clamp(r.swingTicks, 0, 60);
    g_partMul = std::clamp(r.particleMul, 1, 5);
    g_hide[0] = r.hideSky; g_hide[1] = r.hideWeather; g_hide[2] = r.hideParticles; g_hide[3] = r.hideEntities; g_hide[4] = r.hideHand;
    g_frame = Requests{};
}

bool cameraKnown() { return g_camKnown; }
Vec3 cameraPos() { return unpack(g_realXY.load(), g_realZ.load()); }
Vec3 drawnFrom() { return unpack(g_originXY.load(), g_originZ.load()); }

bool freecamReady() { return g_hSetupCam; }
bool freecamWorks() { return g_hSetupCam; }
bool outlineReady() { return g_hHit && g_hMesh; }
bool hurtColourReady() { return at(sigs::Id::HurtColourLoad) && !g_hurtFailed; }
bool viewModelReady() { return g_hItem && g_handRet; }
bool itemPhysicsReady() { return g_hItem && g_copyBegin; }
bool swingReady() { return g_hSwing; }
bool particlesReady() { return g_hPart; }
bool togglesReady() { return g_hSkip[0] && g_hSkip[1] && g_hSkip[2] && g_hSkip[3] && g_hSkip[4]; }

Counters counters() {
    return { c_cam.load(), c_fc.load(), c_hit.load(), c_oc.load(), c_edge.load(), c_skip[4].load(), c_vm.load(), c_flat.load(), c_swing.load(),
             c_part.load(), c_skip[0].load(), c_skip[1].load(), c_skip[2].load(), c_skip[3].load(), g_hurtPatched };
}

std::vector<pc::sdk::Item> status() {
    auto yes = [](bool b) { return b ? std::string("hooked") : std::string("not found"); };
    return {
        { "Freecam camera", g_hSetupCam, yes(g_hSetupCam) },
        { "Block outline", outlineReady(), yes(outlineReady()) },
        { "Hurt colour", hurtColourReady(), g_hurtPatched ? "redirected" : hurtColourReady() ? "found" : "not found" },
        { "Held item / dropped items", g_hItem, yes(g_hItem) },
        { "Swing speed", g_hSwing, yes(g_hSwing) },
        { "Particles", g_hPart, yes(g_hPart) },
        { "Render passes", togglesReady(), togglesReady() ? "hooked" : "not all found" },
    };
}

} // namespace pc::sdk::render
