// HUD info features (QoL, safe everywhere): direction, speed, entity count, memory, stopwatch,
// block-break progress, mouse strokes, potion effects.
#include "pch.hpp"
#include <psapi.h>
#include "modules/Registry.hpp"
#include "modules/HudText.hpp"
#include "ui/HudKit.hpp"
#include "input/GameInputBlock.hpp"
#include "input/Input.hpp"
#include "sdk/Blocks.hpp"
#include "sdk/Combat.hpp"
#include "sdk/Effects.hpp"
#include "sdk/Entt.hpp"
#include "sdk/World.hpp"

namespace pc::features {
namespace {
using hud::labelValue;

// ------------------------------------------------------------------ direction
class DirectionHud final : public Module {
public:
    DirectionHud() : Module("hud.direction", "Direction", "A compass strip showing which way you face, with the exact heading.", Category::Hud, gate::Scope::QoL) {
        addHudStyle();
        m_style = &addChoice("look", "Style", { "Compass strip", "Heading only" }, 0);
        m_width = &addFloat("width", "Width", 240, 140, 480, "%.0f px");
        m_pitch = &addBool("pitch", "Show pitch (up/down angle)", false);
        m_degrees = &addBool("degrees", "Show degrees", true);
    }
    void onHud() override {
        const auto me = sdk::localPlayer();
        if (!me.valid) return;
        if (*m_style == 1) {
            const float heading = std::fmod(me.yaw + 180.f + 3600.f, 360.f);
            static constexpr const char* kNames[] = { "N", "NE", "E", "SE", "S", "SW", "W", "NW" };
            if (hudBegin(ImVec2(0.42f, 0.010f)))
                labelValue(kNames[(int)std::floor((heading + 22.5f) / 45.f) % 8], *m_pitch ? std::format("{:.0f}°  pitch {:.0f}°", heading, me.pitch) : std::format("{:.0f}°", heading), ui::accent());
            hudEnd();
            return;
        }
        if (hudBegin(ImVec2(0.42f, 0.010f))) {
            const float heading = std::fmod(me.yaw + 180.f + 3600.f, 360.f);   // 0 = north, 90 = east
            const float w = *m_width, h = ImGui::GetFontSize() * 1.6f;
            const ImVec2 p = ImGui::GetCursorScreenPos();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const float span = 120.f;   // degrees shown across the strip
            dl->PushClipRect(p, ImVec2(p.x + w, p.y + h), true);
            static constexpr const char* kNames[] = { "N", "NE", "E", "SE", "S", "SW", "W", "NW" };
            for (int d = 0; d < 360; d += 15) {
                float diff = (float)d - heading;
                while (diff > 180) diff -= 360;
                while (diff < -180) diff += 360;
                if (std::abs(diff) > span * 0.5f + 10) continue;
                const float x = p.x + w * 0.5f + diff / span * w;
                const bool major = d % 45 == 0;
                if (major) {
                    const char* n = kNames[d / 45];
                    const ImVec2 ts = ImGui::CalcTextSize(n);
                    dl->AddText(ImVec2(x - ts.x * 0.5f, p.y), d % 90 == 0 ? ImGui::GetColorU32(d == 0 ? ui::accent() : ImVec4(0.953f, 0.929f, 0.906f, 1)) : ImGui::GetColorU32(ImGuiCol_TextDisabled), n);
                } else {
                    dl->AddLine(ImVec2(x, p.y + h * 0.35f), ImVec2(x, p.y + h * 0.6f), ImGui::GetColorU32(ImGuiCol_TextDisabled), 1.f);
                }
            }
            dl->PopClipRect();
            dl->AddTriangleFilled(ImVec2(p.x + w * 0.5f - 5, p.y + h), ImVec2(p.x + w * 0.5f + 5, p.y + h), ImVec2(p.x + w * 0.5f, p.y + h - 7), ImGui::GetColorU32(ui::accent()));
            ImGui::Dummy(ImVec2(w, h));
            if (*m_degrees || *m_pitch) {
                std::string t = *m_degrees ? std::format("{:.0f}°", heading) : std::string();
                if (*m_pitch) t += std::format("{}pitch {:.0f}°", t.empty() ? "" : "   ", me.pitch);
                const float tw = ImGui::CalcTextSize(t.c_str()).x;
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (w - tw) * 0.5f);
                ImGui::TextUnformatted(t.c_str());
            }
        }
        hudEnd();
    }
private:
    float* m_width; bool* m_pitch; bool* m_degrees; int* m_style;
};

// ------------------------------------------------------------------ speed
class SpeedDisplay final : public Module {
public:
    SpeedDisplay() : Module("hud.speed", "Speed Display", "How fast you're moving, in blocks per second.", Category::Hud, gate::Scope::QoL) {
        addHudStyle();
        m_vertical = &addBool("vertical", "Include up/down movement", false);
    }
    void onHud() override {
        const auto me = sdk::localPlayer();
        const float v = !me.valid ? 0.f : 20.f * std::sqrt(me.velocity.x * me.velocity.x + me.velocity.z * me.velocity.z + (*m_vertical ? me.velocity.y * me.velocity.y : 0.f));
        m_smooth += (v - m_smooth) * 0.2f;
        if (hudBegin(ImVec2(0.006f, 0.205f))) labelValue("SPEED", std::format("{:.2f} b/s", m_smooth), ui::accent());
        hudEnd();
    }
private:
    bool* m_vertical; float m_smooth = 0;
};

// ------------------------------------------------------------------ entities
class EntityCounter final : public Module {
public:
    EntityCounter() : Module("hud.entities", "Entity Counter", "How many mobs, players and items are loaded near you.", Category::Hud, gate::Scope::QoL) {
        addHudStyle();
        m_split = &addBool("split", "Split by kind", false);
    }
    void onHud() override {
        int all = 0, players = 0, mobs = 0, items = 0;
        for (const auto& e : sdk::world::entities()) {
            ++all;
            if (e.kind == sdk::world::EntityKind::Player) ++players;
            else if (e.kind == sdk::world::EntityKind::Item) ++items;
            else ++mobs;
        }
        if (hudBegin(ImVec2(0.006f, 0.235f)))
            labelValue("ENTITIES", *m_split ? std::format("{}  ({} players, {} mobs, {} items)", all, players, mobs, items) : std::format("{:.0f}", hud::glide("entities", all)), ui::accent());
        hudEnd();
    }
private:
    bool* m_split;
};

// ------------------------------------------------------------------ memory
class MemoryHud final : public Module {
public:
    MemoryHud() : Module("hud.memory", "Memory", "Memory used by the game, and by the whole PC.", Category::Hud, gate::Scope::QoL) {
        addHudStyle();}
    void onHud() override {
        const ULONGLONG now = GetTickCount64();
        if (now - m_at > 1000) {
            m_at = now;
            PROCESS_MEMORY_COUNTERS_EX pmc{};
            pmc.cb = sizeof(pmc);
            if (K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc))) m_game = pmc.PrivateUsage / 1048576.0;
            MEMORYSTATUSEX ms{ sizeof(ms) };
            if (GlobalMemoryStatusEx(&ms)) m_load = (int)ms.dwMemoryLoad;
        }
        if (hudBegin(ImVec2(0.006f, 0.265f))) labelValue("MEM", std::format("{:.0f} MB  ·  PC {}%", hud::glide("mem", m_game), m_load), ui::accent());
        hudEnd();
    }
private:
    ULONGLONG m_at = 0; double m_game = 0; int m_load = 0;
};

// ------------------------------------------------------------------ stopwatch
class Stopwatch final : public Module {
public:
    Stopwatch() : Module("hud.stopwatch", "Stopwatch", "Tap its key to start or stop; hold it for a second to reset.", Category::Hud, gate::Scope::QoL) {
        addHudStyle();}
    bool holdKey() const override { return true; }
    void onFrame() override {
        const int vk = key();
        const bool down = vk > 0 && input::gameplayFocus() && input::keyDown(vk);
        const ULONGLONG now = GetTickCount64();
        if (down && !m_down) { m_downAt = now; m_resetDone = false; }
        if (down && !m_resetDone && now - m_downAt > 1000) { m_running = false; m_total = 0; m_resetDone = true; }
        if (!down && m_down && !m_resetDone) {
            if (m_running) { m_total += (now - m_startAt) / 1000.0; m_running = false; }
            else { m_startAt = now; m_running = true; }
        }
        m_down = down;
    }
    void onHud() override {
        const double t = m_total + (m_running ? (GetTickCount64() - m_startAt) / 1000.0 : 0.0);
        if (hudBegin(ImVec2(0.006f, 0.295f))) labelValue(m_running ? "TIMER" : "TIMER ||", hud::mmss(t, true), m_running ? ui::accent() : ui::gold());
        hudEnd();
    }
private:
    bool m_down = false, m_running = false, m_resetDone = false;
    ULONGLONG m_downAt = 0, m_startAt = 0;
    double m_total = 0;
};

// ------------------------------------------------------------------ block-break progress
class BreakProgress final : public Module {
public:
    BreakProgress() : Module("hud.breakprogress", "Break Progress", "Shows how far along breaking the block you're mining is.", Category::Hud, gate::Scope::QoL) {
        m_bar = &addBool("bar", "Show a bar", true);
    }
    void onHud() override {
        void* gm = sdk::blocks::gameMode(sdk::localActor());
        float p = 0;
        if (!gm || !sdk::entt::safeRead(static_cast<uint8_t*>(gm) + 0x24, &p, 4) || !(p > 0.f && p < 1.f)) return;
        const ImVec2 ds = ImGui::GetIO().DisplaySize;
        ImDrawList* dl = ImGui::GetForegroundDrawList();
        const std::string t = std::format("{:.0f}%", p * 100);
        const ImVec2 ts = ImGui::CalcTextSize(t.c_str());
        const ImVec2 c(ds.x * 0.5f, ds.y * 0.5f + 22.f);
        ui::textShadow(dl, ImVec2(c.x - ts.x * 0.5f, c.y), ImGui::GetColorU32(ImVec4(0.953f, 0.929f, 0.906f, 1)), t.c_str());
        if (*m_bar) {
            const float w = 60.f, y = c.y + ts.y + 4.f;
            ui::hudkit::meter(dl, ImVec2(c.x - w * 0.5f, y), ImVec2(c.x + w * 0.5f, y + 4.f), p, ui::accent());
        }
    }
private:
    bool* m_bar;
};

// ------------------------------------------------------------------ mouse strokes
class MouseStrokes final : public Module {
public:
    MouseStrokes() : Module("hud.mousestrokes", "Mouse Strokes", "A pad that shows your mouse movement, with a short trail.", Category::Hud, gate::Scope::QoL) {
        addHudStyle();
        m_size = &addFloat("size", "Size", 90, 50, 180, "%.0f px");
        m_gain = &addFloat("gain", "Sensitivity", 1.0f, 0.2f, 4.f, "%.1fx");
    }
    void onHud() override {
        float dx = 0, dy = 0;
        input::gameinput::takeMouseMotion(dx, dy);
        const float s = *m_size;
        const float dt = std::max(ImGui::GetIO().DeltaTime, 0.001f);
        m_x = (m_x + dx * 0.5f * *m_gain) * std::pow(0.02f, dt);   // springs back to the middle
        m_y = (m_y + dy * 0.5f * *m_gain) * std::pow(0.02f, dt);
        const float lim = s * 0.45f;
        m_x = std::clamp(m_x, -lim, lim);
        m_y = std::clamp(m_y, -lim, lim);
        m_trail.push_front(ImVec2(m_x, m_y));
        while (m_trail.size() > 18) m_trail.pop_back();
        if (hudBegin(ImVec2(0.006f, 0.62f))) {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const ImVec2 c(p.x + s * 0.5f, p.y + s * 0.5f);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRect(p, ImVec2(p.x + s, p.y + s), ImGui::GetColorU32(ui::inkLine()), 6.f);
            dl->AddLine(ImVec2(c.x, p.y + 4), ImVec2(c.x, p.y + s - 4), ImGui::GetColorU32(ui::inkLine()));
            dl->AddLine(ImVec2(p.x + 4, c.y), ImVec2(p.x + s - 4, c.y), ImGui::GetColorU32(ui::inkLine()));
            for (size_t i = 1; i < m_trail.size(); ++i) {
                const float a = 1.f - (float)i / m_trail.size();
                dl->AddLine(ImVec2(c.x + m_trail[i - 1].x, c.y + m_trail[i - 1].y), ImVec2(c.x + m_trail[i].x, c.y + m_trail[i].y), hud::col(ui::accent(), a * 0.8f), 2.f);
            }
            dl->AddCircleFilled(ImVec2(c.x + m_x, c.y + m_y), 4.5f, ImGui::GetColorU32(ui::accent()));
            ImGui::Dummy(ImVec2(s, s));
        }
        hudEnd();
    }
private:
    float* m_size; float* m_gain;
    float m_x = 0, m_y = 0;
    std::deque<ImVec2> m_trail;
};

// ------------------------------------------------------------------ potion effects
class PotionHud final : public Module {
public:
    PotionHud() : Module("hud.potions", "Potion HUD", "Your active effects with their level and time left.", Category::Hud, gate::Scope::QoL) {
        addHudStyle();
        m_flash = &addBool("flash", "Flash when about to run out", true);
        m_compact = &addBool("compact", "Compact (short names, one line)", false);
    }
    bool available() const override { return sdk::effects::ready(); }
    std::string unavailableReason() const override { return sdk::effects::status(); }
    void onPlayerTick(sdk::PlayerTick& t) override {
        if (t.server() || t.offThread() || ++m_tick % 5) return;
        std::vector<Active> now;
        for (int id = 1; id <= sdk::effects::kMaxId; ++id) {
            int ticks = 0, amp = 0;
            if (sdk::effects::info(t.actor(), id, ticks, amp)) now.push_back({ id, ticks, amp });
        }
        std::lock_guard lock(m_mutex);
        m_active = std::move(now);
        m_readAt = GetTickCount64();
    }
    void onHud() override {
        std::vector<Active> list;
        ULONGLONG readAt;
        { std::lock_guard lock(m_mutex); list = m_active; readAt = m_readAt; }
        if (list.empty()) return;
        const double since = (GetTickCount64() - readAt) / 1000.0;
        if (hudBegin(ImVec2(0.006f, 0.40f))) {
            static constexpr const char* kLevels[] = { "", " II", " III", " IV", " V", " VI", " VII", " VIII", " IX", " X" };
            for (const auto& a : list) {
                const double left = a.ticks / 20.0 - since;
                const bool infinite = a.ticks > 20 * 60 * 60 * 24;
                const bool low = !infinite && left < 10.0;
                const float alpha = low && *m_flash ? 0.55f + 0.45f * (float)std::abs(std::sin(GetTickCount64() / 200.0)) : 1.f;
                const ImVec4 c = isBad(a.id) ? ImVec4(0.863f, 0.165f, 0.133f, alpha) : ImVec4(0.310f, 0.749f, 0.416f, alpha);
                std::string nm = sdk::effects::name(a.id);
                if (*m_compact) {
                    std::string shortNm;
                    for (size_t i = 0; i < nm.size(); ++i) if (i == 0 || nm[i - 1] == ' ') shortNm += nm[i];
                    nm = shortNm.size() > 1 ? shortNm : nm.substr(0, 3);
                    labelValue(std::format("{}{}", nm, a.amp < 10 ? kLevels[a.amp] : "+").c_str(), infinite ? "**" : hud::mmss(left), c);
                    ImGui::SameLine(0, 10);
                    continue;
                }
                labelValue(std::format("{}{}", nm, a.amp < 10 ? kLevels[a.amp] : "+").c_str(), infinite ? "**:**" : hud::mmss(left), c);
            }
            if (*m_compact) ImGui::NewLine();
        }
        hudEnd();
    }
private:
    struct Active { int id, ticks, amp; };
    static bool isBad(int id) { return id == 2 || id == 4 || id == 7 || id == 9 || id == 15 || id == 17 || id == 18 || id == 19 || id == 20 || id == 25 || id == 28 || id == 30 || id == 31 || id == 35 || id == 36; }
    bool* m_flash; bool* m_compact;
    std::mutex m_mutex;
    std::vector<Active> m_active;
    ULONGLONG m_readAt = 0;
    int m_tick = 0;
};

// ------------------------------------------------------------------ combo / reach counters
class ComboCounter final : public Module {
public:
    ComboCounter() : Module("hud.combo", "Combo Counter", "How many hits in a row you've landed (resets after 2.5 seconds without a hit).", Category::Hud, gate::Scope::QoL) {
        addHudStyle();}
    bool available() const override { return sdk::combat::ready(); }
    std::string unavailableReason() const override { return "attack watch not available on this game version"; }
    void onHud() override {
        const auto hits = sdk::combat::recentHits(60000);
        int combo = 0;
        uint64_t prev = GetTickCount64();
        for (auto it = hits.rbegin(); it != hits.rend(); ++it) {
            if (prev - it->atMs > 2500) break;
            ++combo;
            prev = it->atMs;
        }
        if (combo == 0 && hud::hideIdle()) return;
        if (hudBegin(ImVec2(0.006f, 0.325f))) labelValue("COMBO", std::to_string(combo), ui::accent(), true);
        hudEnd();
    }
};

class ReachCounter final : public Module {
public:
    ReachCounter() : Module("hud.reach", "Reach Display", "How far away your last hit landed, in blocks.", Category::Hud, gate::Scope::QoL) {
        addHudStyle();
        m_keep = &addFloat("keep", "Keep showing for", 3, 1, 15, "%.0f s");
    }
    bool available() const override { return sdk::combat::ready(); }
    std::string unavailableReason() const override { return "attack watch not available on this game version"; }
    void onHud() override {
        const auto hits = sdk::combat::recentHits((uint64_t)(*m_keep * 1000));
        std::string t = "-";
        for (auto it = hits.rbegin(); it != hits.rend(); ++it)
            if (it->reach >= 0) { t = std::format("{:.2f} blocks", it->reach); break; }
        if (t == "-" && hud::hideIdle()) return;
        if (hudBegin(ImVec2(0.006f, 0.355f))) labelValue("REACH", t, ui::accent(), true);
        hudEnd();
    }
private:
    float* m_keep;
};

} // namespace

void addHudInfo(std::vector<std::unique_ptr<Module>>& v) {
    v.push_back(std::make_unique<DirectionHud>());
    v.push_back(std::make_unique<SpeedDisplay>());
    v.push_back(std::make_unique<EntityCounter>());
    v.push_back(std::make_unique<MemoryHud>());
    v.push_back(std::make_unique<Stopwatch>());
    v.push_back(std::make_unique<BreakProgress>());
    v.push_back(std::make_unique<MouseStrokes>());
    v.push_back(std::make_unique<PotionHud>());
    v.push_back(std::make_unique<ComboCounter>());
    v.push_back(std::make_unique<ReachCounter>());
}

} // namespace pc::features
