// Vision features for your own worlds: ESP boxes and tracers. They only draw; nothing in the game is changed.
// Mob/item ESP and mob tracers are "self" (stay on with friends); anything showing players is "solo".
#include "pch.hpp"
#include "modules/Registry.hpp"
#include "gate/ModeGate.hpp"
#include "sdk/World.hpp"
#include "ui/Theme.hpp"

namespace pc::features {
namespace {

using sdk::world::Entity;
using sdk::world::EntityKind;

sdk::Vec3 lerp(const sdk::Vec3& a, const sdk::Vec3& b, float t) { return { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t }; }

// Box of an entity at its smoothed (in-between ticks) position.
void smoothBox(const Entity& e, float alpha, sdk::Vec3& mn, sdk::Vec3& mx) {
    const sdk::Vec3 at = lerp(e.prevPos, e.pos, alpha);
    const sdk::Vec3 off{ at.x - e.pos.x, at.y - e.pos.y, at.z - e.pos.z };
    mn = { e.boxMin.x + off.x, e.boxMin.y + off.y, e.boxMin.z + off.z };
    mx = { e.boxMax.x + off.x, e.boxMax.y + off.y, e.boxMax.z + off.z };
}

void drawBox(ImDrawList* dl, const Entity& e, float alpha, ImU32 col, bool label, bool filled) {
    sdk::Vec3 mn, mx;
    smoothBox(e, alpha, mn, mx);
    ImVec2 a, b;
    if (!sdk::world::projectBox(mn, mx, a, b)) return;
    if (b.x - a.x < 2.f || b.y - a.y < 2.f) return;
    if (filled) dl->AddRectFilled(a, b, (col & 0x00FFFFFF) | 0x22000000);
    dl->AddRect(ImVec2(a.x - 1, a.y - 1), ImVec2(b.x + 1, b.y + 1), IM_COL32(0, 0, 0, 150), 0.f, 0, 3.f);
    dl->AddRect(a, b, col, 0.f, 0, 1.5f);
    if (label) {
        const std::string t = std::format("{:.0f} m", e.distance);
        const ImVec2 ts = ImGui::CalcTextSize(t.c_str());
        ui::textShadow(dl, ImVec2((a.x + b.x - ts.x) * 0.5f, b.y + 2.f), IM_COL32(240, 240, 245, 230), t.c_str());
    }
}

void drawTracer(ImDrawList* dl, const Entity& e, float alpha, ImU32 col) {
    sdk::Vec3 mn, mx;
    smoothBox(e, alpha, mn, mx);
    const sdk::Vec3 mid{ (mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f, (mn.z + mx.z) * 0.5f };
    ImVec2 s;
    if (!sdk::world::project(mid, s)) return;
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    dl->AddLine(ImVec2(ds.x * 0.5f, ds.y), s, col, 1.5f);
}

class VisionModule : public Module {
public:
    using Module::Module;
    bool available() const override { return sdk::world::cameraReady(); }
    std::string unavailableReason() const override { return "waiting for the camera (join a world)"; }
};

// ------------------------------------------------------------------ mob / item ESP (self)
class Esp final : public VisionModule {
public:
    Esp() : VisionModule("vision.esp", "Mob ESP", "Boxes around mobs and dropped items, visible through walls. Players are under Player ESP.",
                         Category::Vision, gate::Scope::OpSelf) {
        m_hostile = &addBool("hostile", "Hostile mobs", true);
        m_animal = &addBool("animal", "Animals", true);
        m_items = &addBool("items", "Dropped items", false);
        m_other = &addBool("other", "Other entities", false);
        m_range = &addFloat("range", "Range", 64.f, 8.f, 256.f, "%.0f blocks");
        m_labels = &addBool("labels", "Show distance", true);
        m_cHostile = &addColor("c_hostile", "Hostile colour", ImVec4(1.f, 0.30f, 0.30f, 1.f));
        m_cAnimal = &addColor("c_animal", "Animal colour", ImVec4(0.35f, 0.9f, 0.45f, 1.f));
        m_cItem = &addColor("c_item", "Item colour", ImVec4(1.f, 0.85f, 0.25f, 1.f));
        setDefaultKey(0);
    }
    void onHud() override {
        if (!gate::allows(scope())) return;
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        const float alpha = sdk::world::tickAlpha();
        for (const auto& e : sdk::world::entities()) {
            if (e.distance > *m_range) break;
            ImVec4 c;
            switch (e.kind) {
            case EntityKind::Hostile: if (!*m_hostile) continue; c = *m_cHostile; break;
            case EntityKind::Animal: if (!*m_animal) continue; c = *m_cAnimal; break;
            case EntityKind::Item: if (!*m_items) continue; c = *m_cItem; break;
            case EntityKind::Other: if (!*m_other) continue; c = ImVec4(0.7f, 0.7f, 0.75f, 1.f); break;
            default: continue;   // players: never here
            }
            drawBox(dl, e, alpha, ImGui::GetColorU32(c), *m_labels, true);
        }
    }
private:
    bool *m_hostile, *m_animal, *m_items, *m_other, *m_labels;
    float* m_range;
    ImVec4 *m_cHostile, *m_cAnimal, *m_cItem;
};

// ------------------------------------------------------------------ mob tracers (self)
class Tracers final : public VisionModule {
public:
    Tracers() : VisionModule("vision.tracers", "Mob Tracers", "Lines from the bottom of the screen to nearby mobs.", Category::Vision, gate::Scope::OpSelf) {
        m_hostileOnly = &addBool("hostile", "Hostile mobs only", true);
        m_range = &addFloat("range", "Range", 48.f, 8.f, 128.f, "%.0f blocks");
        m_colour = &addColor("colour", "Colour", ImVec4(1.f, 0.4f, 0.4f, 0.8f));
    }
    void onHud() override {
        if (!gate::allows(scope())) return;
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        const float alpha = sdk::world::tickAlpha();
        for (const auto& e : sdk::world::entities()) {
            if (e.distance > *m_range) break;
            if (e.kind == EntityKind::Player || e.kind == EntityKind::Item) continue;
            if (*m_hostileOnly && e.kind != EntityKind::Hostile) continue;
            drawTracer(dl, e, alpha, ImGui::GetColorU32(*m_colour));
        }
    }
private:
    bool* m_hostileOnly; float* m_range; ImVec4* m_colour;
};

// ------------------------------------------------------------------ player ESP (solo)
class PlayerEsp final : public VisionModule {
public:
    PlayerEsp() : VisionModule("vision.playeresp", "Player ESP", "Boxes and optional tracers for other players. Only while you're alone in your world, so it's off as soon as anyone joins.",
                               Category::Vision, gate::Scope::OpSolo) {
        m_tracers = &addBool("tracers", "Tracers", true);
        m_colour = &addColor("colour", "Colour", ImVec4(0.35f, 0.65f, 1.f, 1.f));
    }
    void onHud() override {
        if (!gate::allows(scope())) return;
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        const float alpha = sdk::world::tickAlpha();
        const ImU32 col = ImGui::GetColorU32(*m_colour);
        for (const auto& e : sdk::world::entities()) {
            if (e.kind != EntityKind::Player) continue;
            drawBox(dl, e, alpha, col, true, false);
            if (*m_tracers) drawTracer(dl, e, alpha, col);
        }
    }
private:
    bool* m_tracers; ImVec4* m_colour;
};

} // namespace

std::unique_ptr<Module> makeEsp() { return std::make_unique<Esp>(); }
std::unique_ptr<Module> makeTracers() { return std::make_unique<Tracers>(); }
std::unique_ptr<Module> makePlayerEsp() { return std::make_unique<PlayerEsp>(); }

} // namespace pc::features
