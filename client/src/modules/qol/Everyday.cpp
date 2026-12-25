// Everyday helpers (QoL, fair anywhere): Session Stats, Hit Marker, Low Item Warning, Background FPS Saver.
// They only read what the client already knows about you, or slow down drawing; nothing in the game is changed.
#include "pch.hpp"
#include "modules/Registry.hpp"
#include "modules/FeatureLogic.hpp"
#include "modules/HudText.hpp"
#include "gate/ModeGate.hpp"
#include "input/Input.hpp"
#include "render/Overlay.hpp"
#include "sdk/Camera.hpp"
#include "sdk/Combat.hpp"
#include "sdk/GameData.hpp"
#include "sdk/Gameplay.hpp"
#include "sdk/Stats.hpp"
#include "ui/Sound.hpp"

namespace pc::features {
namespace {
using hud::labelValue;

// ------------------------------------------------------------------ Session Stats
class SessionStats final : public Module {
public:
    SessionStats() : Module("hud.session", "Session Stats", "How long you've played, how far you've travelled, your hits and your deaths. Counts while it's switched on.",
                            Category::Hud, gate::Scope::QoL) {
        addHudStyle();
        m_time = &addBool("time", "Play time", true);
        m_distance = &addBool("distance", "Blocks travelled", true);
        m_hits = &addBool("hits", "Hits", true);
        m_deaths = &addBool("deaths", "Deaths", true);
        m_from = &addChoice("from", "Start again when", { "Minecraft restarts", "You join a world or server" }, 0);
        m_layout = &addChoice("arrange", "Arrange", { "In a row", "Stacked" }, 0);
    }
    void onFrame() override {
        const uint64_t now = GetTickCount64();
        const bool inWorld = gate::snapshot().signals.inWorld == gate::Tri::Yes;
        const uint64_t since = m_last ? now - m_last : 0;
        m_last = now;
        const auto hits = sdk::combat::recentHits(5000);
        const auto deaths = sdk::stats::deaths();
        // First frame, or a break (it was switched off): what happened before doesn't count.
        if (!m_seenHits || since > 2000) {
            m_seenHits = true;
            m_hitSeq = hits.empty() ? m_hitSeq : hits.back().seq;
            m_deathAt = deaths.empty() ? m_deathAt : deaths.back().atMs;
            m_road.lift();
        }
        if (inWorld && !m_inWorld && *m_from == 1) { m_playedMs = 0; m_road = {}; m_hitCount = m_deathCount = 0; }
        m_inWorld = inWorld;
        if (inWorld && since <= 2000) m_playedMs += since;
        for (const auto& h : hits) if (h.seq > m_hitSeq) { m_hitSeq = h.seq; ++m_hitCount; }
        for (const auto& d : deaths) if (d.atMs > m_deathAt) { m_deathAt = d.atMs; ++m_deathCount; m_road.lift(); }
        const auto me = sdk::localPlayer();
        if (!me.valid || !inWorld) { m_road.lift(); m_movedAt = 0; return; }
        m_road.add(me.pos.x, me.pos.y, me.pos.z, m_movedAt ? (now - m_movedAt) / 1000.0 : 0.0);
        m_movedAt = now;
    }
    void onHud() override {
        if (!*m_time && !*m_distance && !*m_hits && !*m_deaths) return;
        if (hudBegin(ImVec2(0.62f, 0.010f))) {
            bool first = true;
            auto item = [&](const char* label, const std::string& value) {
                if (!first && *m_layout == 0) ImGui::SameLine(0, 14);
                first = false;
                labelValue(label, value, ui::accent());
            };
            const uint64_t s = m_playedMs / 1000;
            if (*m_time) item("PLAYED", s >= 3600 ? std::format("{}:{:02}:{:02}", s / 3600, s / 60 % 60, s % 60) : hud::mmss((double)s));
            if (*m_distance) item("TRAVELLED", m_road.total >= 10000 ? std::format("{:.1f} km", m_road.total / 1000) : std::format("{:.0f} m", m_road.total));
            if (*m_hits) item("HITS", sdk::combat::ready() ? std::to_string(m_hitCount) : "-");
            if (*m_deaths) item("DEATHS", sdk::stats::attributesReady() || m_deathCount ? std::to_string(m_deathCount) : "-");
        }
        hudEnd();
    }
private:
    bool *m_time, *m_distance, *m_hits, *m_deaths;
    int *m_from, *m_layout;
    uint64_t m_last = 0, m_playedMs = 0, m_hitSeq = 0, m_deathAt = 0, m_movedAt = 0;
    int m_hitCount = 0, m_deathCount = 0;
    bool m_seenHits = false, m_inWorld = false;
    logic::Odometer m_road;
};

// ------------------------------------------------------------------ Hit Marker
class HitMarker final : public Module {
public:
    HitMarker() : Module("view.hitmarker", "Hit Marker", "A small mark flashes at your crosshair when your hit lands on a mob or player.", Category::View, gate::Scope::QoL) {
        m_when = &addChoice("when", "Flash", { "When it lands (they flash red)", "As soon as you hit" }, 0);
        m_size = &addFloat("size", "Size", 8.f, 3.f, 24.f, "%.0f px");
        m_gap = &addFloat("gap", "Gap", 5.f, 0.f, 20.f, "%.0f px");
        m_thick = &addFloat("thickness", "Thickness", 2.f, 1.f, 6.f, "%.0f px");
        m_time = &addFloat("time", "Show for", 0.3f, 0.1f, 1.f, "%.2f s");
        m_colour = &addColor("colour", "Colour", ImVec4(1, 1, 1, 0.95f));
        m_sound = &addBool("sound", "Play a sound", false);
        m_volume = &addFloat("volume", "Sound volume", 0.6f, 0.1f, 1.f, "%.1f");
        m_third = &addBool("third", "Hide in third person", true);
    }
    bool available() const override { return sdk::combat::ready(); }
    std::string unavailableReason() const override { return "attack watch not available on this game version"; }
    void onFrame() override {
        const uint64_t now = GetTickCount64();
        for (const auto& h : sdk::combat::recentHits(1000)) {
            if (h.seq <= m_seen) continue;
            m_seen = h.seq;
            if (*m_when == 1) { flash(now); continue; }
            if (h.actor) m_wait = { h.actor, h.atMs, std::max(0, sdk::gameplay::hurtTime(h.actor)), true };
        }
        if (!m_wait.active) return;
        const int hurt = sdk::gameplay::hurtTime(m_wait.actor);
        if (hurt < 0 || now - m_wait.atMs > 1000) { m_wait.active = false; return; }   // gone, or the hit didn't count
        if (hurt > m_wait.last) { m_wait.active = false; flash(now); }
        else m_wait.last = hurt;
    }
    void onHud() override {
        const float t = (GetTickCount64() - m_at) / 1000.f / *m_time;
        if (!m_at || t >= 1.f) return;
        if (*m_third && sdk::camera::perspectiveReady() && sdk::camera::counters().perspLast > 0) return;
        ImDrawList* dl = ImGui::GetForegroundDrawList();
        const ImVec2 ds = ImGui::GetIO().DisplaySize, c(std::floor(ds.x * 0.5f), std::floor(ds.y * 0.5f));
        const float a = 1.f - t * t, near_ = *m_gap * 0.7071f, far_ = (*m_gap + *m_size) * 0.7071f;
        for (const auto& s : { ImVec2(1, 1), ImVec2(-1, 1), ImVec2(1, -1), ImVec2(-1, -1) }) {
            const ImVec2 p0(c.x + s.x * near_, c.y + s.y * near_), p1(c.x + s.x * far_, c.y + s.y * far_);
            dl->AddLine(p0, p1, IM_COL32(0, 0, 0, (int)(170 * a * m_colour->w)), *m_thick + 2.f);
            dl->AddLine(p0, p1, hud::col(*m_colour, a), *m_thick);
        }
    }
private:
    void flash(uint64_t now) {
        m_at = now;
        if (*m_sound) ui::sound::play(ui::sound::Sfx::Tick, *m_volume);
    }
    struct Wait { uintptr_t actor = 0; uint64_t atMs = 0; int last = 0; bool active = false; } m_wait;
    int* m_when; float *m_size, *m_gap, *m_thick, *m_time, *m_volume; ImVec4* m_colour; bool *m_sound, *m_third;
    uint64_t m_seen = 0, m_at = 0;
};

// ------------------------------------------------------------------ Low Item Warning
class LowItemWarning final : public Module {
public:
    LowItemWarning() : Module("hud.lowitem", "Low Item Warning", "Warns you when the blocks, food or arrows you're using are about to run out.", Category::Hud, gate::Scope::QoL) {
        m_at = &addInt("at", "Warn at", 8, 1, 64, "How many you have left in total, hotbar and inventory together.");
        m_arrows = &addBool("arrows", "Arrows while holding a bow or crossbow", true);
        m_sound = &addBool("sound", "Play a sound", false);
    }
    bool available() const override { return sdk::stats::itemsReady(); }
    std::string unavailableReason() const override { return "your items can't be read on this game version (or you're not in a world yet)"; }
    void onFrame() override {
        const auto s = sdk::stats::get();
        // In an inventory screen items move around: start again afterwards.
        if (!s.items || !input::gameplayFocus()) { m_held.forget(); m_quiver.forget(); return; }
        const auto totalOf = [&](const std::string& n) { return s.countOf(n.c_str()); };
        const auto& h = s.mainHand;
        say(m_held, m_held.update(!h.empty() && h.maxDamage == 0 ? h.name : std::string(), *m_at, totalOf), totalOf);
        const auto bow = [](const sdk::stats::ItemInfo& i) { return i.name == "minecraft:bow" || i.name == "minecraft:crossbow"; };
        say(m_quiver, m_quiver.update(*m_arrows && (bow(h) || bow(s.offHand)) ? "minecraft:arrow" : "", *m_at, totalOf), totalOf);
    }
    void onHud() override {
        const float t = (GetTickCount64() - m_saidAt) / 1000.f;
        if (!m_saidAt || t > 3.f) return;
        const float a = std::min(1.f, (3.f - t) * 2.f) * (0.75f + 0.25f * (float)std::abs(std::sin(t * 5.f)));
        const ImVec4 red(0.863f, 0.165f, 0.133f, a), gold(ui::gold().x, ui::gold().y, ui::gold().z, a);
        const ImVec2 ds = ImGui::GetIO().DisplaySize, ts = ImGui::CalcTextSize(m_text.c_str());
        ui::textShadow(ImGui::GetForegroundDrawList(), ImVec2((ds.x - ts.x) * 0.5f, ds.y * 0.665f), ImGui::GetColorU32(m_out ? red : gold), m_text.c_str());
    }
private:
    template <class TotalOf>
    void say(const logic::LowStock& w, logic::LowStock::Event e, TotalOf&& totalOf) {
        if (e == logic::LowStock::Event::None) return;
        sdk::stats::ItemInfo i;
        i.name = w.about;
        m_out = e == logic::LowStock::Event::Out;
        m_text = m_out ? std::format("That was your last {}", i.shortName()) : std::format("{}: {} left", i.shortName(), totalOf(w.about));
        const uint64_t now = GetTickCount64();
        if (*m_sound && now - m_soundAt > 3000) { m_soundAt = now; ui::sound::play(ui::sound::Sfx::Chime, 0.6f); }
        m_saidAt = now;
    }
    int* m_at; bool *m_arrows, *m_sound;
    logic::LowStock m_held, m_quiver;
    std::string m_text;
    bool m_out = false;
    uint64_t m_saidAt = 0, m_soundAt = 0;
};

// ------------------------------------------------------------------ Background FPS Saver
class FpsSaver final : public Module {
public:
    FpsSaver() : Module("extras.fpssaver", "Background FPS Saver", "Lowers the game's frame rate while you're in another window, so your PC stays cooler and faster.", Category::Extras, gate::Scope::QoL) {
        m_fps = &addInt("fps", "Frames per second in the background", 30, 10, 60);
        m_wait = &addFloat("wait", "Start after", 2.f, 0.f, 30.f, "%.0f s", "Full speed comes back as soon as you return to the game.");
    }
    void onFrame() override {
        const uint64_t now = GetTickCount64();
        if (input::gameForeground()) { m_awaySince = 0; return; }
        if (!m_awaySince) m_awaySince = now;
        if (now - m_awaySince >= (uint64_t)(*m_wait * 1000)) overlay::requestFpsLimit((float)*m_fps);
    }
private:
    int* m_fps; float* m_wait;
    uint64_t m_awaySince = 0;
};

} // namespace

void addEverydayHud(std::vector<std::unique_ptr<Module>>& v) {
    v.push_back(std::make_unique<SessionStats>());
    v.push_back(std::make_unique<LowItemWarning>());
}
void addHitMarker(std::vector<std::unique_ptr<Module>>& v) { v.push_back(std::make_unique<HitMarker>()); }
void addFpsSaver(std::vector<std::unique_ptr<Module>>& v) { v.push_back(std::make_unique<FpsSaver>()); }

} // namespace pc::features
