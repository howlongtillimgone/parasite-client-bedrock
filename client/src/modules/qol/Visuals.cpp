// Visual features drawn over the world: chunk borders (QoL), and the server-rules features hitboxes,
// waypoints and the TNT timer (your worlds, and servers whose rules don't ban them).
#include "pch.hpp"
#include "modules/Registry.hpp"
#include "modules/HudText.hpp"
#include "modules/ModuleManager.hpp"
#include "core/Config.hpp"
#include "core/Log.hpp"
#include "core/Paths.hpp"
#include "gate/ModeGate.hpp"
#include "net/Net.hpp"
#include "render/Draw3D.hpp"
#include "rules/ServerRules.hpp"
#include "sdk/World.hpp"
#include "sdk/Stats.hpp"
#include "Json.hpp"

#include <fstream>
#include <sstream>

namespace pc::features {
namespace {
using sdk::Vec3;
using sdk::world::Entity;
using sdk::world::EntityKind;

constexpr float kEyeHeight = 1.62f;

Vec3 lerp(const Vec3& a, const Vec3& b, float t) { return { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t }; }

void smoothBox(const Entity& e, float alpha, Vec3& mn, Vec3& mx) {
    const Vec3 at = lerp(e.prevPos, e.pos, alpha);
    const Vec3 off{ at.x - e.pos.x, at.y - e.pos.y, at.z - e.pos.z };
    mn = { e.boxMin.x + off.x, e.boxMin.y + off.y, e.boxMin.z + off.z };
    mx = { e.boxMax.x + off.x, e.boxMax.y + off.y, e.boxMax.z + off.z };
}

// ------------------------------------------------------------------ chunk borders
class ChunkBorders final : public Module {
public:
    ChunkBorders() : Module("view.chunkborders", "Chunk Borders", "Outlines the 16x16 chunk you're standing in, and the corners of the ones around it.", Category::View, gate::Scope::QoL) {
        m_grid = &addBool("grid", "Grid on the walls", true);
        m_neighbours = &addBool("neighbours", "Corners of nearby chunks", true);
        m_colour = &addColor("colour", "Colour", ImVec4(0.831f, 0.647f, 0.173f, 0.85f));
    }
    bool available() const override { return draw3d::ready(); }
    std::string unavailableReason() const override { return "waiting for the camera"; }
    void onHud() override {
        const auto me = sdk::localPlayer();
        if (!me.valid || !draw3d::ready()) return;
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        const float feet = me.pos.y - kEyeHeight;
        const float x0 = std::floor(me.pos.x / 16.f) * 16.f, z0 = std::floor(me.pos.z / 16.f) * 16.f;
        const float lo = std::floor(feet) - 8.f, hi = std::floor(feet) + 10.f;
        const ImU32 c = ImGui::GetColorU32(*m_colour);
        const ImU32 faint = hud::col(*m_colour, 0.35f);
        for (float x : { x0, x0 + 16 })
            for (float z : { z0, z0 + 16 }) draw3d::line(dl, { x, lo - 24, z }, { x, hi + 24, z }, c, 2.f);
        if (*m_grid) {
            for (float y = lo; y <= hi; y += 2.f) {
                draw3d::line(dl, { x0, y, z0 }, { x0 + 16, y, z0 }, faint, 1.f);
                draw3d::line(dl, { x0, y, z0 + 16 }, { x0 + 16, y, z0 + 16 }, faint, 1.f);
                draw3d::line(dl, { x0, y, z0 }, { x0, y, z0 + 16 }, faint, 1.f);
                draw3d::line(dl, { x0 + 16, y, z0 }, { x0 + 16, y, z0 + 16 }, faint, 1.f);
            }
            for (float d = 2; d < 16; d += 2) {
                draw3d::line(dl, { x0 + d, lo, z0 }, { x0 + d, hi, z0 }, faint, 1.f);
                draw3d::line(dl, { x0 + d, lo, z0 + 16 }, { x0 + d, hi, z0 + 16 }, faint, 1.f);
                draw3d::line(dl, { x0, lo, z0 + d }, { x0, hi, z0 + d }, faint, 1.f);
                draw3d::line(dl, { x0 + 16, lo, z0 + d }, { x0 + 16, hi, z0 + d }, faint, 1.f);
            }
        }
        if (*m_neighbours)
            for (float x = x0 - 16; x <= x0 + 32; x += 16)
                for (float z = z0 - 16; z <= z0 + 32; z += 16)
                    if (!((x == x0 || x == x0 + 16) && (z == z0 || z == z0 + 16))) draw3d::line(dl, { x, lo, z }, { x, hi, z }, faint, 1.5f);
    }
private:
    bool *m_grid, *m_neighbours; ImVec4* m_colour;
};

// ------------------------------------------------------------------ hitboxes (server rules)
class Hitboxes final : public Module {
public:
    Hitboxes() : Module("view.hitboxes", "Hitboxes", "Outlines the hitbox of players and mobs near you, like Java's F3+B.", Category::View, gate::Scope::Restricted) {
        m_range = &addFloat("range", "Range", 24, 4, 64, "%.0f blocks");
        m_items = &addBool("items", "Dropped items too", false);
        m_colour = &addColor("colour", "Colour", ImVec4(1, 1, 1, 0.85f));
    }
    bool available() const override { return draw3d::ready(); }
    std::string unavailableReason() const override { return "waiting for the camera"; }
    void onHud() override {
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        const float alpha = sdk::world::tickAlpha();
        const ImU32 c = ImGui::GetColorU32(*m_colour);
        for (const auto& e : sdk::world::entities()) {
            if (e.distance > *m_range) break;
            if (e.kind == EntityKind::Item && !*m_items) continue;
            Vec3 mn, mx;
            smoothBox(e, alpha, mn, mx);
            draw3d::box(dl, mn, mx, c, 1.2f);
        }
    }
private:
    float* m_range; bool* m_items; ImVec4* m_colour;
};

// ------------------------------------------------------------------ waypoints (server rules)
struct Waypoint { std::string name; Vec3 pos; ImVec4 colour; };

class WaypointStore {
public:
    // Waypoints belong to one world (your worlds) or one server.
    static std::string currentKey() {
        if (gate::mode() != gate::Mode::Server) {
            const auto s = gate::snapshot();
            return s.worldId.empty() ? std::string() : "world:" + s.worldId;
        }
        const auto id = rules::identity();
        if (!id.known) return {};
        const auto n = net::info();
        return "server:" + (id.hostName.empty() ? id.ip : id.hostName) + ":" + std::to_string(n.port);
    }
    std::vector<Waypoint> list(const std::string& key) {
        load();
        std::lock_guard lock(m_mutex);
        const auto it = m_all.find(key);
        return it == m_all.end() ? std::vector<Waypoint>{} : it->second;
    }
    void add(const std::string& key, Waypoint w) {
        load();
        std::lock_guard lock(m_mutex);
        m_all[key].push_back(std::move(w));
        saveLocked();
    }
    void replaceAll(const std::string& key, std::vector<Waypoint> v) {
        load();
        std::lock_guard lock(m_mutex);
        m_all[key] = std::move(v);
        saveLocked();
    }
    bool removeNearest(const std::string& key, const Vec3& at) {
        load();
        std::lock_guard lock(m_mutex);
        auto& v = m_all[key];
        if (v.empty()) return false;
        auto best = v.begin();
        float bd = FLT_MAX;
        for (auto it = v.begin(); it != v.end(); ++it) {
            const float dx = it->pos.x - at.x, dy = it->pos.y - at.y, dz = it->pos.z - at.z, d = dx * dx + dy * dy + dz * dz;
            if (d < bd) { bd = d; best = it; }
        }
        v.erase(best);
        saveLocked();
        return true;
    }
private:
    std::filesystem::path file() const { return paths::dataDir() / L"waypoints.json"; }
    void load() {
        std::lock_guard lock(m_mutex);
        if (m_loaded) return;
        m_loaded = true;
        std::string text;
        {
            std::ifstream f(file(), std::ios::binary);
            if (!f) return;
            std::stringstream ss; ss << f.rdbuf();
            text = ss.str();
        }
        std::string err;
        const auto v = json::parse(text, &err);
        if (!v || !v->object()) {
            // Keep the broken file: the next waypoint you add would otherwise replace every waypoint in it.
            const std::wstring kept = paths::setAside(file());
            if (!kept.empty()) log::warn("Waypoints: waypoints.json unreadable ({}); the old file is kept as {}", err.empty() ? "not a JSON object" : err, toUtf8(kept));
            else { m_noSave = true; log::warn("Waypoints: waypoints.json unreadable and couldn't be set aside; new waypoints won't be saved until the game restarts"); }
            return;
        }
        for (const auto& [key, arr] : *v->object()) {
            if (!arr.array()) continue;
            for (const auto& w : *arr.array()) {
                const auto* p = w.find("pos");
                const auto* c = w.find("colour");
                if (!p || !p->array() || p->array()->size() != 3) continue;
                Waypoint wp;
                wp.name = w.find("name") ? w.find("name")->asString() : "Waypoint";
                wp.pos = { (float)(*p->array())[0].asNumber(), (float)(*p->array())[1].asNumber(), (float)(*p->array())[2].asNumber() };
                wp.colour = c && c->array() && c->array()->size() == 3 ? ImVec4((float)(*c->array())[0].asNumber(), (float)(*c->array())[1].asNumber(), (float)(*c->array())[2].asNumber(), 1)
                                                                       : ImVec4(0.863f, 0.165f, 0.133f, 1);
                m_all[key].push_back(wp);
            }
        }
    }
    void saveLocked() {
        if (m_noSave) return;
        json::Object root;
        for (const auto& [key, v] : m_all) {
            if (v.empty()) continue;
            json::Array arr;
            for (const auto& w : v) {
                json::Object o;
                o["name"] = w.name;
                o["pos"] = json::Array{ json::Value((double)w.pos.x), json::Value((double)w.pos.y), json::Value((double)w.pos.z) };
                o["colour"] = json::Array{ json::Value((double)w.colour.x), json::Value((double)w.colour.y), json::Value((double)w.colour.z) };
                arr.emplace_back(std::move(o));
            }
            root[key] = std::move(arr);
        }
        // Write a new file, then swap it in, so a crash mid-write can't leave half a file.
        const auto path = file();
        const auto tmp = std::filesystem::path(path).concat(L".tmp");
        {
            std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
            if (!f) { log::warn("Waypoints: can't write {}", toUtf8(path.wstring())); return; }
            f << json::dump(json::Value(std::move(root)));
        }
        std::error_code ec;
        std::filesystem::rename(tmp, path, ec);
        if (ec) log::warn("Waypoints: can't save ({})", ec.message());
    }
    std::mutex m_mutex;
    bool m_loaded = false;
    bool m_noSave = false;   // an unreadable waypoints.json that couldn't be set aside: never save over it
    std::map<std::string, std::vector<Waypoint>> m_all;
};

WaypointStore& store() { static WaypointStore s; return s; }

} // namespace

// Waypoint manager API (pipe commands from the launcher).
namespace waypoints {
std::string currentKey() { return WaypointStore::currentKey(); }
std::vector<Entry> list(const std::string& key) {
    std::vector<Entry> v;
    for (const auto& w : store().list(key)) v.push_back({ w.name, w.pos.x, w.pos.y, w.pos.z, w.colour });
    return v;
}
void replace(const std::string& key, const std::vector<Entry>& entries) {
    std::vector<Waypoint> v;
    for (const auto& e : entries) v.push_back({ e.name, { e.x, e.y, e.z }, e.colour });
    store().replaceAll(key, std::move(v));
}
} // namespace waypoints

namespace {

class Waypoints final : public Module {
public:
    Waypoints() : Module("view.waypoints", "Waypoints", "Shows your waypoints in the world with their distance. Add them with the Add Waypoint key; they're saved per world and per server.", Category::View, gate::Scope::Restricted) {
        m_range = &addFloat("range", "Show up to", 2000, 50, 10000, "%.0f blocks");
        m_beam = &addBool("beam", "Light beam", true);
        m_coords = &addBool("coords", "Show coordinates", false);
        m_death = &addBool("death", "Add a waypoint where you die", true);
    }
    bool available() const override { return draw3d::ready(); }
    std::string unavailableReason() const override { return "waiting for the camera"; }
    void onHud() override {
        const auto me = sdk::localPlayer();
        const std::string key = WaypointStore::currentKey();
        if (!me.valid || key.empty()) return;
        // Death waypoints (from the death logger's record of where you died).
        const auto deaths = sdk::stats::deaths();
        if (deaths.size() > m_deathsSeen) {
            if (*m_death && m_seenOnce) {
                const auto& d = deaths.back();
                store().add(key, { "Death", { std::floor(d.pos.x) + 0.5f, std::floor(d.pos.y - 1.62f), std::floor(d.pos.z) + 0.5f }, ImVec4(0.863f, 0.165f, 0.133f, 1) });
                m_readAt = 0;
            }
            m_deathsSeen = deaths.size();
        }
        m_seenOnce = true;
        if (key != m_key || GetTickCount64() - m_readAt > 1000) { m_cache = store().list(key); m_key = key; m_readAt = GetTickCount64(); }
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        for (const auto& w : m_cache) {
            const float dx = w.pos.x - me.pos.x, dy = w.pos.y - me.pos.y, dz = w.pos.z - me.pos.z;
            const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (d > *m_range) continue;
            // Far waypoints are drawn closer along the same direction so they stay on screen.
            const float k = d > 96.f ? 96.f / d : 1.f;
            const Vec3 at{ me.pos.x + dx * k, me.pos.y + dy * k, me.pos.z + dz * k };
            if (*m_beam && d <= 96.f) draw3d::line(dl, { w.pos.x, w.pos.y, w.pos.z }, { w.pos.x, w.pos.y + 40, w.pos.z }, hud::col(w.colour, 0.6f), 3.f);
            const std::string text = *m_coords ? std::format("{}  {:.0f} m  ({:.0f} {:.0f} {:.0f})", w.name, d, w.pos.x, w.pos.y, w.pos.z) : std::format("{}  {:.0f} m", w.name, d);
            draw3d::label(dl, { at.x, at.y + 1.2f * k, at.z }, text.c_str(), ImGui::GetColorU32(w.colour));
        }
    }
    void refresh() { m_readAt = 0; }
private:
    float* m_range; bool* m_beam; bool* m_coords; bool* m_death;
    size_t m_deathsSeen = 0; bool m_seenOnce = false;
    std::string m_key;
    std::vector<Waypoint> m_cache;
    ULONGLONG m_readAt = 0;
};

class AddWaypoint final : public Module {
public:
    AddWaypoint() : Module("view.addwaypoint", "Add Waypoint", "Press its key to drop a waypoint where you stand.", Category::View, gate::Scope::Restricted) {}
    bool isAction() const override { return true; }
    bool alwaysOn() const override { return true; }
    void onAction() override {
        const auto me = sdk::localPlayer();
        const std::string key = WaypointStore::currentKey();
        if (!me.valid || key.empty()) { modules::notify("Can't add a waypoint here", ui::gold()); return; }
        static const ImVec4 kColours[] = { { 0.863f, 0.165f, 0.133f, 1 }, { 0.831f, 0.647f, 0.173f, 1 }, { 0.310f, 0.749f, 0.416f, 1 }, { 0.435f, 0.659f, 1, 1 }, { 0.8f, 0.45f, 0.95f, 1 } };
        const int n = (int)store().list(key).size() + 1;
        Waypoint w{ std::format("Waypoint {}", n), { std::floor(me.pos.x) + 0.5f, std::floor(me.pos.y - kEyeHeight), std::floor(me.pos.z) + 0.5f }, kColours[(n - 1) % 5] };
        store().add(key, w);
        modules::notify(std::format("{} added at {:.0f} {:.0f} {:.0f}", w.name, w.pos.x, w.pos.y, w.pos.z), w.colour);
    }
};

class RemoveWaypoint final : public Module {
public:
    RemoveWaypoint() : Module("view.removewaypoint", "Remove Nearest Waypoint", "Press its key to delete the waypoint closest to you.", Category::View, gate::Scope::Restricted) {}
    bool isAction() const override { return true; }
    bool alwaysOn() const override { return true; }
    void onAction() override {
        const auto me = sdk::localPlayer();
        const std::string key = WaypointStore::currentKey();
        if (me.valid && !key.empty() && store().removeNearest(key, me.pos)) modules::notify("Nearest waypoint removed", ui::gold());
    }
};

// ------------------------------------------------------------------ TNT timer (server rules)
class TntTimer final : public Module {
public:
    TntTimer() : Module("view.tnttimer", "TNT Timer", "Shows the seconds left on lit TNT near you.", Category::View, gate::Scope::Restricted) {
        m_fuse = &addFloat("fuse", "Fuse length", 4.0f, 1.f, 10.f, "%.1f s", "Used when the game's own fuse count isn't available (some servers). Vanilla TNT burns for 4 seconds.");
    }
    bool available() const override { return draw3d::ready(); }
    std::string unavailableReason() const override { return "waiting for the camera"; }
    void onHud() override {
        const ULONGLONG now = GetTickCount64();
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        const float alpha = sdk::world::tickAlpha();
        std::unordered_map<uint32_t, ULONGLONG> seen;
        std::unordered_map<uint32_t, Fuse> fuses;
        for (const auto& e : sdk::world::entities()) {
            if (e.type != kPrimedTnt || e.distance > 48.f) continue;
            const auto it = m_firstSeen.find(e.id);
            const ULONGLONG at = it == m_firstSeen.end() ? now : it->second;
            seen[e.id] = at;
            float left = *m_fuse - (now - at) / 1000.f;
            // The game's own fuse count, when it's ticking on this side (your worlds; on servers it may not move).
            if (e.fuse >= 0) {
                auto f = m_fuses.count(e.id) ? m_fuses[e.id] : Fuse{ e.fuse, now, false };
                if (e.fuse != f.value) { f.moving = f.value > e.fuse; f.value = e.fuse; f.changedAt = now; }
                fuses[e.id] = f;
                if (f.moving) left = f.value / 20.f - (now - f.changedAt) / 1000.f;
            }
            if (left < -0.5f) continue;
            const Vec3 p = lerp(e.prevPos, e.pos, alpha);
            const ImVec4 c = left < 1.f ? ImVec4(0.863f, 0.165f, 0.133f, 1) : left < 2.f ? ui::gold() : ImVec4(0.953f, 0.929f, 0.906f, 1);
            draw3d::label(dl, { p.x, e.boxMax.y + (p.y - e.pos.y) + 0.6f, p.z }, std::format("{:.1f} s", std::max(0.f, left)).c_str(), ImGui::GetColorU32(c));
        }
        m_firstSeen = std::move(seen);
        m_fuses = std::move(fuses);
    }
private:
    static constexpr uint32_t kPrimedTnt = 0x41;   // ActorType::PrimedTnt
    struct Fuse { int value; ULONGLONG changedAt; bool moving; };
    float* m_fuse;
    std::unordered_map<uint32_t, ULONGLONG> m_firstSeen;
    std::unordered_map<uint32_t, Fuse> m_fuses;
};

} // namespace

void addVisuals(std::vector<std::unique_ptr<Module>>& v) {
    v.push_back(std::make_unique<ChunkBorders>());
    v.push_back(std::make_unique<Hitboxes>());
    v.push_back(std::make_unique<Waypoints>());
    v.push_back(std::make_unique<AddWaypoint>());
    v.push_back(std::make_unique<RemoveWaypoint>());
    v.push_back(std::make_unique<TntTimer>());
}

} // namespace pc::features
