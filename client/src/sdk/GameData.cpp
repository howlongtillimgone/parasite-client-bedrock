#include "pch.hpp"
#include "sdk/GameData.hpp"
#include "sdk/Entt.hpp"
#include "sdk/Signatures.hpp"
#include "sdk/Abilities.hpp"
#include "sdk/Blocks.hpp"
#include "sdk/World.hpp"
#include "sdk/Combat.hpp"
#include "sdk/Stats.hpp"
#include "sdk/Camera.hpp"
#include "sdk/GameUi.hpp"
#include "sdk/Gameplay.hpp"
#include "sdk/Render.hpp"
#include "sdk/Chat.hpp"
#include "sdk/Options.hpp"
#include "core/Hooks.hpp"
#include "core/Log.hpp"
#include "gate/ModeGate.hpp"
#include "modules/ModuleManager.hpp"

namespace pc::sdk {
namespace {

using Fn4 = uintptr_t (*)(void*, void*, void*, void*);

Fn4 o_tickWorld = nullptr;
Fn4 o_subTick = nullptr;
Fn4 o_leaveGame = nullptr;

bool g_hookTick = false, g_hookServer = false;
std::atomic<uintptr_t> g_localActor{0}, g_hostActor{0};
// Last ticks of your player in your own world, so changes can be put back later from another thread.
struct LastTick { uintptr_t actor = 0, reg = 0; uint32_t entity = 0; ULONGLONG at = 0; };
std::mutex g_lastMutex;
LastTick g_lastLocalClient, g_lastHost;
constexpr uint32_t kAbilities = entt::typeId("AbilitiesComponent");
constexpr uint32_t kMoveAbilities = entt::typeId("MovementAbilitiesComponent");
constexpr uint32_t kMoveSettings = entt::typeId("PlayerMovementSettingsComponent");

// Logs which bytes of a component changed since last time (to learn layouts from what the game does).
struct DiffWatch {
    const char* name;
    std::vector<uint8_t> last;
    ULONGLONG lastLog = 0;
    void check(const void* p, size_t n) {
        std::vector<uint8_t> cur(n);
        if (!p || !entt::safeRead(p, cur.data(), n)) return;
        if (last.size() != n) { last = cur; log::info("{}: first read ({} bytes): {}", name, n, hex(cur, 0, std::min<size_t>(n, 64))); return; }
        if (cur == last) return;
        const ULONGLONG now = GetTickCount64();
        if (now - lastLog < 500) return;
        lastLog = now;
        std::string d;
        int shown = 0;
        for (size_t i = 0; i < n && shown < 24; ++i)
            if (cur[i] != last[i]) { d += std::format(" +0x{:X}:{:02X}->{:02X}", i, last[i], cur[i]); ++shown; }
        log::info("{} changed:{}", name, d);
        last = cur;
    }
    static std::string hex(const std::vector<uint8_t>& v, size_t from, size_t to) {
        std::string s;
        for (size_t i = from; i < to; ++i) s += std::format("{:02X}{}", v[i], (i % 4 == 3) ? " " : "");
        return s;
    }
};
DiffWatch g_watchMoveAbilClient{ "MovementAbilities (client)" }, g_watchMoveAbilServer{ "MovementAbilities (server)" };
DiffWatch g_watchAbilClient{ "Abilities (client)" };
bool g_dumpedMoveSettings = false;
ULONGLONG g_lastCalib = 0;
uintptr_t g_repairedClient = 0, g_repairedHost = 0;
ULONGLONG g_lastNameTry = 0;
std::atomic<bool> g_seenSubTick{false}, g_seenServerPlayer{false}, g_seenHost{false};

// Local player (client thread)
std::mutex g_snapMutex;
LocalSnapshot g_snap;
std::atomic<ULONGLONG> g_lastLocalTick{0};
std::atomic<int64_t> g_localUniqueId{0};
std::atomic<int> g_saneSamples{0};
std::atomic<bool> g_dataValid{false};
std::atomic<int> g_badSamples{0};
ULONGLONG g_lastSampleLog = 0;

// Rates for Diagnostics
std::atomic<uint32_t> g_cntLocal{0}, g_cntServerPlayer{0}, g_cntSubTick{0};
std::atomic<uint32_t> g_rateLocal{0}, g_rateServerPlayer{0}, g_rateSubTick{0};
std::atomic<int> g_serverPlayers{-1};
ULONGLONG g_rateAt = 0;

bool finite3(const Vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

// Called from the render thread (Diagnostics); turns tick counts into per-second rates.
void updateRates() {
    const ULONGLONG now = GetTickCount64();
    const ULONGLONG el = now - g_rateAt;
    if (el < 1000) return;
    g_rateAt = now;
    g_rateLocal = (uint32_t)(g_cntLocal.exchange(0) * 1000 / el);
    g_rateServerPlayer = (uint32_t)(g_cntServerPlayer.exchange(0) * 1000 / el);
    g_rateSubTick = (uint32_t)(g_cntSubTick.exchange(0) * 1000 / el);
}

int64_t readUniqueId(uintptr_t reg, uint32_t e) {
    void* p = entt::component(reg, e, entt::ids::ActorUniqueID, 8);
    int64_t id = 0;
    if (!p || !entt::safeRead(p, &id, 8)) return 0;
    return id;
}

// Sanity checks on the local player's components; features that change game data stay unavailable until they pass.
void checkAndSnapshot(PlayerTick& t) {
    StateVector sv{};
    StateVector* svp = t.stateVector();
    if (!svp || !entt::safeRead(svp, &sv, sizeof(sv))) { ++g_badSamples; return; }
    Rotation rot{};
    Rotation* rp = t.rotation();
    const bool haveRot = rp && entt::safeRead(rp, &rot, sizeof(rot));
    float fall = 0;
    float* fp = t.fallDistance();
    const bool haveFall = fp && entt::safeRead(fp, &fall, 4);

    const bool sane = finite3(sv.pos) && finite3(sv.posDelta) && finite3(sv.posPrev) &&
                      std::fabs(sv.pos.x) < 3.0e7f && std::fabs(sv.pos.z) < 3.0e7f && sv.pos.y > -2048.f && sv.pos.y < 4096.f &&
                      std::fabs(sv.posDelta.x) < 50.f && std::fabs(sv.posDelta.y) < 50.f && std::fabs(sv.posDelta.z) < 50.f &&
                      (!haveRot || (rot.pitch >= -90.5f && rot.pitch <= 90.5f && std::isfinite(rot.yaw))) &&
                      (!haveFall || (std::isfinite(fall) && fall >= -1.f && fall < 100000.f));
    if (sane) {
        if (++g_saneSamples >= 20 && !g_dataValid) { g_dataValid = true; log::info("Game data: player component checks passed"); }
    } else {
        g_saneSamples = 0;
        if (g_dataValid) { g_dataValid = false; log::warn("Game data: player component check failed; features that change the game are paused"); }
    }

    const ULONGLONG now = GetTickCount64();
    if (now - g_lastSampleLog > 10000) {
        g_lastSampleLog = now;
        log::info("Local player: pos {:.2f} {:.2f} {:.2f} prev {:.2f} {:.2f} {:.2f} delta {:.3f} {:.3f} {:.3f} rot {} fall {} ground {} step {} sane {}",
                  sv.pos.x, sv.pos.y, sv.pos.z, sv.posPrev.x, sv.posPrev.y, sv.posPrev.z, sv.posDelta.x, sv.posDelta.y, sv.posDelta.z,
                  haveRot ? std::format("{:.1f}/{:.1f}", rot.pitch, rot.yaw) : std::string("n/a"),
                  haveFall ? std::format("{:.2f}", fall) : std::string("n/a"), t.onGround(),
                  t.maxAutoStep() ? std::format("{:.3f}", *t.maxAutoStep()) : std::string("n/a"), sane);
    }

    std::lock_guard lock(g_snapMutex);
    g_snap.valid = sane;
    g_snap.pos = sv.pos;
    g_snap.velocity = sv.posDelta;
    g_snap.pitch = haveRot ? rot.pitch : 0.f;
    g_snap.yaw = haveRot ? rot.yaw : 0.f;
    g_snap.fallDistance = haveFall ? fall : 0.f;
    g_snap.onGround = t.onGround();
}

enum class Kind { Other, Local, Server };

Kind classify(void* self, uintptr_t& reg, uint32_t& e) {
    const auto base = reinterpret_cast<uintptr_t>(self);
    if (!entt::read(base + 0x10, reg) || !entt::read(base + 0x18, e) || !reg) return Kind::Other;
    if (entt::has(reg, e, entt::ids::LocalPlayer)) return Kind::Local;
    if (entt::has(reg, e, entt::ids::ServerPlayer)) return Kind::Server;
    return Kind::Other;
}

uintptr_t hk_tickWorld(void* self, void* a2, void* a3, void* a4) {
    uintptr_t reg = 0;
    uint32_t e = 0;
    const Kind kind = classify(self, reg, e);
    const auto actor = reinterpret_cast<uintptr_t>(self);

    if (kind == Kind::Local) {
        ++g_cntLocal;
        g_lastLocalTick = GetTickCount64();
        gate::reportClientTick();
        const int64_t uid = readUniqueId(reg, e);
        if (uid) g_localUniqueId = uid;
        g_localActor = actor;
        PlayerTick t(actor, reg, e, false);
        // Learn the abilities table layout from the game's own defaults (once).
        if (g_dataValid && !abilities::layout().ok && GetTickCount64() - g_lastCalib > 1000) {
            g_lastCalib = GetTickCount64();
            uint8_t buf[1464];
            if (uint8_t* a = t.abilities(); a && entt::safeRead(a, buf, sizeof(buf))) {
                const auto L = abilities::calibrate(buf, sizeof(buf));
                static bool logged = false;
                if (!L.ok && !logged) { logged = true; log::warn("Abilities: {}; dump: {}", L.why, DiffWatch::hex(std::vector<uint8_t>(buf, buf + sizeof(buf)), 0, 320)); }
            }
        }
        if (gate::mode() != gate::Mode::Server && abilities::layout().ok && g_repairedClient != actor) {
            g_repairedClient = actor;
            if (uint8_t* a = t.abilities()) if (int n = abilities::repairOwnDamage(a, 1464)) log::info("Abilities: repaired {} value(s) on your client player", n);
        }
        // Learn block names from the blocks at your feet and head (first world only; needs two block types).
        if (g_dataValid && !blocks::namesReady() && GetTickCount64() - g_lastNameTry > 500) {
            g_lastNameTry = GetTickCount64();
            if (void* bs = blocks::blockSource(t); bs && t.stateVector()) {
                const auto& p = t.stateVector()->pos;
                const int x = (int)std::floor(p.x), y = (int)std::floor(p.y - 1.62f), z = (int)std::floor(p.z);
                for (int dy : { -1, 0, 1, 2, -2 }) blocks::name(blocks::getBlock(bs, { x, y + dy, z }));
            }
        }
        if (g_dataValid) { stats::collect(t); gameplay::collect(t); chat::tick(t); modules::playerTick(t); gameplay::applyBrake(t); }
        if (gate::mode() != gate::Mode::Server) { std::lock_guard lock(g_lastMutex); g_lastLocalClient = { actor, reg, e, GetTickCount64() }; }
        const uintptr_t r = o_tickWorld(self, a2, a3, a4);
        checkAndSnapshot(t);
        g_watchMoveAbilClient.check(t.movementAbilities(), 16);
        g_watchAbilClient.check(t.abilities(), 1464);
        world::collectEntities(reg, e);
        return r;
    }

    if (kind == Kind::Server) {
        if (!g_seenServerPlayer.exchange(true)) log::info("Game data: first player seen on the in-game server");
        ++g_cntServerPlayer;
        const int players = entt::liveCount(entt::findPool(reg, entt::ids::ServerPlayer));
        if (players >= 0) { g_serverPlayers = players; gate::reportServerPlayers(players); }
        // Is this your own player on the in-game server? Same unique id as the local player,
        // or the only player when the id can't be read.
        const int64_t uid = readUniqueId(reg, e);
        const int64_t mine = g_localUniqueId.load();
        const bool host = (uid != 0 && uid == mine) || (players == 1 && mine != 0 && uid == 0);
        if (host && !g_seenHost.exchange(true)) log::info("Game data: your player on the in-game server identified ({} player(s) there)", players);
        if (host) {
            g_hostActor = actor;
            { std::lock_guard lock(g_lastMutex); g_lastHost = { actor, reg, e, GetTickCount64() }; }
            PlayerTick ts(actor, reg, e, true);
            if (abilities::layout().ok && g_repairedHost != actor) {
                g_repairedHost = actor;
                if (uint8_t* a = ts.abilities()) if (int n = abilities::repairOwnDamage(a, 1464)) log::info("Abilities: repaired {} value(s) on your server-side player", n);
            }
            g_watchMoveAbilServer.check(ts.movementAbilities(), 16);
            if (!g_dumpedMoveSettings) {
                g_dumpedMoveSettings = true;
                uint8_t ms[56];
                void* p = entt::component(reg, e, kMoveSettings, 56);
                if (p && entt::safeRead(p, ms, sizeof(ms))) log::info("PlayerMovementSettings (server, your player): {}", DiffWatch::hex(std::vector<uint8_t>(ms, ms + 56), 0, 56));
                else log::info("PlayerMovementSettings: not on your server-side player");
            }
        }
        if (host && g_dataValid) {
            PlayerTick t(actor, reg, e, true);
            modules::hostServerTick(t);
            gameplay::serverTick(t);
            const uintptr_t r = o_tickWorld(self, a2, a3, a4);
            modules::hostServerTick(t);   // again after the game's own movement step
            return r;
        }
    }
    return o_tickWorld(self, a2, a3, a4);
}

uintptr_t hk_subTick(void* self, void* a2, void* a3, void* a4) {
    if (!g_seenSubTick.exchange(true)) log::info("Game data: in-game server is ticking (local world)");
    ++g_cntSubTick;
    gate::reportServerLevelTick();
    return o_subTick(self, a2, a3, a4);
}

uintptr_t hk_leaveGame(void* self, void* a2, void* a3, void* a4) {
    restoreLocalChanges("leaving the world");   // the world (and our pointers) are still valid here
    gate::reportLeftWorld();
    log::info("Game: leaving the world");
    return o_leaveGame(self, a2, a3, a4);
}

} // namespace

// ---------------------------------------------------------------- PlayerTick
StateVector* PlayerTick::stateVector() { return static_cast<StateVector*>(entt::component(m_reg, m_entity, entt::ids::StateVector, 36)); }
Rotation* PlayerTick::rotation() { return static_cast<Rotation*>(entt::component(m_reg, m_entity, entt::ids::ActorRotation, 16)); }
float* PlayerTick::fallDistance() { return static_cast<float*>(entt::component(m_reg, m_entity, entt::ids::FallDistance, 4)); }
float* PlayerTick::maxAutoStep() { return static_cast<float*>(entt::component(m_reg, m_entity, entt::ids::MaxAutoStep, 4)); }
bool PlayerTick::onGround() { return entt::has(m_reg, m_entity, entt::ids::OnGroundFlag); }
uint8_t* PlayerTick::abilities() { return static_cast<uint8_t*>(entt::component(m_reg, m_entity, kAbilities, 1464)); }
int PlayerTick::gameType() {
    int32_t v = -1;
    void* p = entt::component(m_reg, m_entity, entt::ids::ActorGameType, 4);
    if (!p || !entt::safeRead(p, &v, 4) || v < 0 || v > 6) return -1;
    return v;
}
uint8_t* PlayerTick::movementAbilities() { return static_cast<uint8_t*>(entt::component(m_reg, m_entity, kMoveAbilities, 16)); }

// ---------------------------------------------------------------- lifecycle
void init() {
    sigs::scanAll();
    if (auto a = sigs::get(sigs::Id::PlayerTickWorld))
        g_hookTick = hooks::create("Player::tickWorld", reinterpret_cast<void*>(a), &hk_tickWorld, &o_tickWorld);
    if (auto a = sigs::get(sigs::Id::ServerLevelSubTick))
        g_hookServer = hooks::create("ServerLevel::_subTick", reinterpret_cast<void*>(a), &hk_subTick, &o_subTick);
    bool leave = false;
    if (auto a = sigs::get(sigs::Id::ClientRequestLeaveGame))
        leave = hooks::create("ClientInstance::requestLeaveGame", reinterpret_cast<void*>(a), &hk_leaveGame, &o_leaveGame);
    // MinecraftGame::joinMultiplayerWithAddress is NOT used as a join signal: the game also calls it when you open
    // your own world (it connects to its in-process server), so it can't tell a server from a local world.
    gate::setGameDataHooks(g_hookTick, g_hookServer && g_hookTick);
    world::installHooks();
    combat::installHooks();
    camera::installHooks();
    chat::installHooks();
    gameplay::installHooks();
    gameui::installHooks();
    render::installHooks();
    log::info("Game data: player tick {}, in-game server tick {}, leave {}",
              g_hookTick ? "hooked" : "MISSING", g_hookServer ? "hooked" : "MISSING", leave ? "hooked" : "missing");
}

void shutdown() {}

Status status() {
    updateRates();
    Status s;
    for (const auto& e : sigs::entries()) s.items.push_back({ e.name, e.found, e.detail });
    s.items.push_back({ "Your player ticks", g_rateLocal > 0, std::format("{} / s", g_rateLocal.load()) });
    s.items.push_back({ "Server-side player ticks", g_rateServerPlayer > 0, std::format("{} / s, {} player(s) on the in-game server", g_rateServerPlayer.load(), g_serverPlayers.load()) });
    s.items.push_back({ "In-game server ticks", g_rateSubTick > 0, std::format("{} / s", g_rateSubTick.load()) });
    s.items.push_back({ "Player data checks", g_dataValid.load(), g_dataValid ? "passed" : std::format("waiting ({} good samples)", g_saneSamples.load()) });
    s.items.push_back({ "Ability layout", abilities::layout().ok, abilities::layout().ok ? abilities::layout().why : "not found yet" });
    for (auto& it : world::status()) s.items.push_back(it);
    for (auto& it : combat::status()) s.items.push_back(it);
    for (auto& it : stats::status()) s.items.push_back(it);
    for (auto& it : camera::status()) s.items.push_back(it);
    for (auto& it : chat::status()) s.items.push_back(it);
    for (auto& it : gameplay::status()) s.items.push_back(it);
    for (auto& it : gameui::status()) s.items.push_back(it);
    for (auto& it : render::status()) s.items.push_back(it);
    s.items.push_back({ "Block names (x-ray, nuker)", blocks::namesReady(), blocks::status() });
    return s;
}

LocalSnapshot localPlayer() {
    std::lock_guard lock(g_snapMutex);
    LocalSnapshot s = g_snap;
    s.valid = s.valid && GetTickCount64() - g_lastLocalTick.load() < 1500;
    return s;
}

bool playerDataValid() { return g_dataValid; }
uintptr_t localActor() { return GetTickCount64() - g_lastLocalTick.load() < 2000 ? g_localActor.load() : 0; }
uintptr_t hostServerActor() { return g_hostActor.load(); }

void restoreLocalChanges(const char* why) {
    LastTick c, h;
    { std::lock_guard lock(g_lastMutex); c = g_lastLocalClient; h = g_lastHost; g_lastLocalClient = {}; g_lastHost = {}; }
    const ULONGLONG now = GetTickCount64();
    // Only pointers seen recently in this world; a world that's gone must not be written to.
    const bool cOk = c.reg && now - c.at < 60000 && entt::has(c.reg, c.entity, entt::ids::LocalPlayer);
    const bool hOk = h.reg && now - h.at < 60000 && entt::has(h.reg, h.entity, entt::ids::ServerPlayer);
    if (!cOk && !hOk) return;
    PlayerTick ct(c.actor, c.reg, c.entity, false), ht(h.actor, h.reg, h.entity, true);
    ct.setOffThread();
    ht.setOffThread();
    modules::restoreAll(cOk ? &ct : nullptr, hOk ? &ht : nullptr);
    log::info("Put back game values ({})", why);
}

} // namespace pc::sdk
