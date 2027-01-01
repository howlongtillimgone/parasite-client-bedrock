// Extra vision for your own worlds: mob radar, mob nametags, block search (self), player radar (solo).
// Drawing only; nothing in the game is changed. Each one checks the gate again before it draws.
#include "pch.hpp"
#include "modules/Registry.hpp"
#include "modules/FeatureLogic.hpp"
#include "modules/HudText.hpp"
#include "gate/ModeGate.hpp"
#include "sdk/Blocks.hpp"
#include "sdk/GameData.hpp"
#include "sdk/World.hpp"
#include "ui/HudKit.hpp"
#include "ui/Theme.hpp"

namespace pc::features {
namespace {
using sdk::world::Entity;
using sdk::world::EntityKind;

class VisionModule : public Module {
public:
    using Module::Module;
    bool available() const override { return sdk::world::cameraReady(); }
    std::string unavailableReason() const override { return "waiting for the camera (join a world)"; }
};

void drawRadar(Module& self, float range, float size, bool players, bool mobs, ImVec4 mobCol, ImVec4 playerCol) {
    const auto me = sdk::localPlayer();
    if (!me.valid) return;
    if (!self.hudBegin(ImVec2(0.86f, 0.28f))) { self.hudEnd(); return; }
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float r = size * 0.5f;
    const ImVec2 c(p.x + r, p.y + r);
    dl->AddCircleFilled(c, r, IM_COL32(0, 0, 0, 90), 32);
    dl->AddCircle(c, r, ImGui::GetColorU32(ui::accent()), 32, 1.2f);
    dl->AddLine(ImVec2(c.x, c.y - r + 2), ImVec2(c.x, c.y + r - 2), IM_COL32(255, 255, 255, 40));
    dl->AddLine(ImVec2(c.x - r + 2, c.y), ImVec2(c.x + r - 2, c.y), IM_COL32(255, 255, 255, 40));
    dl->AddCircleFilled(c, 2.5f, ImGui::GetColorU32(ui::accent()));
    for (const auto& e : sdk::world::entities()) {
        if (e.distance > range) break;
        const bool isPlayer = e.kind == EntityKind::Player;
        if (isPlayer && !players) continue;
        if (!isPlayer && !mobs) continue;
        if (!isPlayer && e.kind == EntityKind::Item) continue;
        float rx = 0, ry = 0;
        logic::radarDot(e.pos.x - me.pos.x, e.pos.z - me.pos.z, me.yaw, range, rx, ry);
        const ImU32 col = ImGui::GetColorU32(isPlayer ? playerCol : mobCol);
        dl->AddCircleFilled(ImVec2(c.x + rx * (r - 4), c.y + ry * (r - 4)), isPlayer ? 3.2f : 2.4f, col);
    }
    ImGui::Dummy(ImVec2(size, size));
    self.hudEnd();
}

class MobRadar final : public VisionModule {
public:
    MobRadar() : VisionModule("vision.radar", "Mob Radar", "A round radar of nearby mobs. Forward is up. Players are under Player Radar.",
                              Category::Vision, gate::Scope::OpSelf) {
        addHudStyle();
        m_range = &addFloat("range", "Range", 48.f, 16.f, 128.f, "%.0f blocks");
        m_size = &addFloat("size", "Size", 110, 70, 180, "%.0f px");
        m_colour = &addColor("colour", "Mob colour", ImVec4(1.f, 0.35f, 0.30f, 1.f));
    }
    void onHud() override {
        if (!gate::allows(scope())) return;
        drawRadar(*this, *m_range, *m_size, false, true, *m_colour, *m_colour);
    }
private:
    float *m_range, *m_size; ImVec4* m_colour;
};

class PlayerRadar final : public VisionModule {
public:
    PlayerRadar() : VisionModule("vision.playerradar", "Player Radar", "A round radar of other players. Only while you're alone in your world, so it's off as soon as anyone joins.",
                                 Category::Vision, gate::Scope::OpSolo) {
        addHudStyle();
        m_range = &addFloat("range", "Range", 64.f, 16.f, 160.f, "%.0f blocks");
        m_size = &addFloat("size", "Size", 110, 70, 180, "%.0f px");
        m_colour = &addColor("colour", "Colour", ImVec4(0.35f, 0.75f, 1.f, 1.f));
    }
    void onHud() override {
        if (!gate::allows(scope())) return;
        drawRadar(*this, *m_range, *m_size, true, false, *m_colour, *m_colour);
    }
private:
    float *m_range, *m_size; ImVec4* m_colour;
};

class MobNametags final : public VisionModule {
public:
    MobNametags() : VisionModule("vision.nametags", "Mob Nametags", "Names and distances above nearby mobs, visible through walls. Players are not shown.",
                                 Category::Vision, gate::Scope::OpSelf) {
        m_range = &addFloat("range", "Range", 48.f, 8.f, 128.f, "%.0f blocks");
        m_hostile = &addBool("hostile", "Hostile mobs", true);
        m_animal = &addBool("animal", "Animals", true);
    }
    void onHud() override {
        if (!gate::allows(scope())) return;
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        const float alpha = sdk::world::tickAlpha();
        for (const auto& e : sdk::world::entities()) {
            if (e.distance > *m_range) break;
            if (e.kind == EntityKind::Hostile && !*m_hostile) continue;
            if (e.kind == EntityKind::Animal && !*m_animal) continue;
            if (e.kind != EntityKind::Hostile && e.kind != EntityKind::Animal) continue;
            const sdk::Vec3 at{
                e.prevPos.x + (e.pos.x - e.prevPos.x) * alpha,
                e.prevPos.y + (e.pos.y - e.prevPos.y) * alpha + 0.4f,
                e.prevPos.z + (e.pos.z - e.prevPos.z) * alpha
            };
            ImVec2 s;
            if (!sdk::world::project(at, s)) continue;
            const char* kind = e.kind == EntityKind::Hostile ? "Hostile" : "Animal";
            const std::string t = std::format("{}  {:.0f} m", kind, e.distance);
            const ImVec2 ts = ImGui::CalcTextSize(t.c_str());
            ui::textShadow(dl, ImVec2(s.x - ts.x * 0.5f, s.y - ts.y), IM_COL32(240, 240, 245, 230), t.c_str());
        }
    }
private:
    float* m_range; bool *m_hostile, *m_animal;
};

class BlockSearch final : public Module {
public:
    BlockSearch() : Module("vision.search", "Block Search", "Outlines blocks whose name contains the text you type, through walls.",
                           Category::Vision, gate::Scope::OpSelf) {
        m_q = &addText("block", "Block name contains", "spawner", 64);
        m_radius = &addInt("radius", "Search radius", 16, 6, 32);
        m_max = &addInt("max", "Most outlines shown", 80, 10, 300);
        m_colour = &addColor("colour", "Colour", ImVec4(0.95f, 0.75f, 0.2f, 1.f));
    }
    bool available() const override { return sdk::playerDataValid() && sdk::world::cameraReady(); }
    std::string unavailableReason() const override { return "waiting for your player and the camera (join a world)"; }
    void onDisable() override {
        { std::lock_guard lock(m_mutex); m_found.clear(); }
        m_restart = true;
    }
    void onPlayerTick(sdk::PlayerTick& t) override {
        if (!gate::allows(scope())) return;
        if (m_restart.exchange(false)) { m_cursor = -1; m_scan.clear(); }
        void* bs = sdk::blocks::blockSource(t);
        sdk::StateVector* sv = t.stateVector();
        if (!bs || !sv || m_q->empty()) return;
        const int r = *m_radius;
        if (m_cursor < 0) {
            m_cx = (int)std::floor(sv->pos.x); m_cy = (int)std::floor(sv->pos.y - 1.62f); m_cz = (int)std::floor(sv->pos.z);
            m_r = r; m_cursor = 0; m_scan.clear();
            m_needle = *m_q;
        }
        const int side = 2 * m_r + 1;
        const long total = (long)side * side * side;
        int budget = 5000;
        while (budget-- > 0 && m_cursor < total) {
            const long i = m_cursor++;
            const sdk::blocks::BlockPos p{ m_cx - m_r + (int)(i % side), m_cy - m_r + (int)((i / side) % side), m_cz - m_r + (int)(i / ((long)side * side)) };
            const std::string* n = sdk::blocks::name(sdk::blocks::getBlock(bs, p));
            if (n && logic::containsFold(*n, m_needle)) m_scan.push_back(p);
        }
        if (m_cursor >= total) {
            std::lock_guard lock(m_mutex);
            m_found.swap(m_scan);
            m_cursor = -1;
        }
    }
    void onHud() override {
        if (!gate::allows(scope())) return;
        std::vector<sdk::blocks::BlockPos> found;
        { std::lock_guard lock(m_mutex); found = m_found; }
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        const ImU32 c = ImGui::GetColorU32(*m_colour);
        int shown = 0;
        for (const auto& p : found) {
            if (shown++ >= *m_max) break;
            ImVec2 a, b;
            if (!sdk::world::projectBox({ (float)p.x, (float)p.y, (float)p.z }, { p.x + 1.f, p.y + 1.f, p.z + 1.f }, a, b)) continue;
            dl->AddRect(a, b, c, 0.f, 0, 1.6f);
        }
    }
private:
    std::string* m_q; int *m_radius, *m_max; ImVec4* m_colour;
    std::mutex m_mutex;
    std::vector<sdk::blocks::BlockPos> m_found, m_scan;
    long m_cursor = -1;
    int m_cx = 0, m_cy = 0, m_cz = 0, m_r = 16;
    std::string m_needle;
    std::atomic<bool> m_restart{false};
};

} // namespace

void addMoreVision(std::vector<std::unique_ptr<Module>>& v) {
    v.push_back(std::make_unique<MobRadar>());
    v.push_back(std::make_unique<PlayerRadar>());
    v.push_back(std::make_unique<MobNametags>());
    v.push_back(std::make_unique<BlockSearch>());
}

} // namespace pc::features
