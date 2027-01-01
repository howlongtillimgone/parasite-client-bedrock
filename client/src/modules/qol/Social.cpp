// Players and chat (QoL): tab list, player notifier, hit ping, opponent reach, chat timestamps and clear chat.
// Read from the game's own player list, hurt times and chat history (tools/re/FINDINGS-4-gameplay.md and -ui.md).
#include "pch.hpp"
#include "modules/Registry.hpp"
#include "modules/HudText.hpp"
#include "modules/ModuleManager.hpp"
#include "input/Input.hpp"
#include "sdk/Combat.hpp"
#include "sdk/GameUi.hpp"
#include "sdk/Gameplay.hpp"
#include "sdk/World.hpp"
#include "ui/Theme.hpp"

#include <set>

namespace pc::features {
namespace {
namespace gp = sdk::gameplay;

std::string lower(std::string s) { for (char& c : s) c = (char)std::tolower((unsigned char)c); return s; }

// ------------------------------------------------------------------ Tab List
class TabList final : public Module {
public:
    TabList() : Module("hud.tablist", "Tab List", "Hold the key to see everyone in the world or on the server.", Category::Hud, gate::Scope::QoL) {
        m_always = &addBool("always", "Always show", false);
        setDefaultKey(VK_TAB);
        setDefaultEnabled(true);
    }
    bool holdKey() const override { return true; }
    bool available() const override { return gp::playerListUsable(); }
    std::string unavailableReason() const override { return "the player list isn't readable on this game version"; }
    void onHud() override {
        const bool show = *m_always || input::menuOpen() || (key() > 0 && input::gameplayFocus() && input::keyDown(key()));
        if (!show) return;
        auto list = gp::players();
        std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return lower(a.name) < lower(b.name); });
        const ImVec2 ds = ImGui::GetIO().DisplaySize;
        const int cols = list.size() > 40 ? 4 : list.size() > 20 ? 3 : list.size() > 10 ? 2 : 1;
        ImGui::SetNextWindowPos(ImVec2(ds.x * 0.5f, ds.y * 0.08f), ImGuiCond_Always, ImVec2(0.5f, 0.f));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ui::ink(0.82f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, ui::theme().hudRounding);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14, 10));
        if (ImGui::Begin("##tablist", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs |
                                                   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav)) {
            ImGui::PushFont(ui::fontSemibold(), 0.f);
            hud::text(std::format("PLAYERS  {}", list.size()).c_str(), ui::accent());
            ImGui::PopFont();
            ImGui::Spacing();
            if (ImGui::BeginTable("##tl", cols, ImGuiTableFlags_SizingFixedFit)) {
                for (const auto& p : list) {
                    ImGui::TableNextColumn();
                    hud::text(p.name.c_str(), p.you ? ui::gold() : ImGui::GetStyleColorVec4(ImGuiCol_Text));
                    ImGui::SameLine(0, 0);
                    ImGui::Dummy(ImVec2(18, 0));
                }
                ImGui::EndTable();
            }
        }
        ImGui::End();
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor();
    }
private:
    bool* m_always;
};

// ------------------------------------------------------------------ Player Notifier
class PlayerNotifier final : public Module {
public:
    PlayerNotifier() : Module("hud.playernotifier", "Player Notifier", "Tells you when players join or leave the world or server you're in.", Category::Hud, gate::Scope::QoL) {
        m_names = &addText("names", "Only these names", "", 400, "Separate names with commas. Empty = everyone.");
        m_joins = &addBool("joins", "Joins", true);
        m_leaves = &addBool("leaves", "Leaves", true);
    }
    bool available() const override { return gp::playerListUsable(); }
    std::string unavailableReason() const override { return "the player list isn't readable on this game version"; }
    void onEnable() override { m_known.clear(); m_primed = false; }
    void onFrame() override {
        const uint64_t now = GetTickCount64();
        if (now - m_last < 1000) return;
        m_last = now;
        std::set<std::string> cur;
        for (const auto& p : gp::players()) if (!p.you) cur.insert(p.name);
        const std::string world = waypoints::currentKey();
        if (world != m_world) { m_world = world; m_known = cur; m_primed = !world.empty(); return; }   // new world: no flood of "joined"
        if (!m_primed) { m_known = cur; m_primed = true; return; }
        std::set<std::string> watch;
        for (size_t s = 0; s <= m_names->size();) {
            size_t e = m_names->find(',', s);
            if (e == std::string::npos) e = m_names->size();
            std::string n = m_names->substr(s, e - s);
            while (!n.empty() && n.front() == ' ') n.erase(n.begin());
            while (!n.empty() && n.back() == ' ') n.pop_back();
            if (!n.empty()) watch.insert(lower(n));
            s = e + 1;
        }
        auto wanted = [&](const std::string& n) { return watch.empty() || watch.count(lower(n)); };
        if (*m_joins) for (const auto& n : cur) if (!m_known.count(n) && wanted(n)) modules::notify(n + " joined", ui::gold());
        if (*m_leaves) for (const auto& n : m_known) if (!cur.count(n) && wanted(n)) modules::notify(n + " left", ui::inkLine(1.f));
        m_known = std::move(cur);
    }
private:
    std::string* m_names; bool *m_joins, *m_leaves;
    std::set<std::string> m_known;
    std::string m_world;
    bool m_primed = false;
    uint64_t m_last = 0;
};

// ------------------------------------------------------------------ Hit Ping
class HitPing final : public Module {
public:
    HitPing() : Module("hud.hitping", "Hit Ping", "How long the server takes to show your hit: from your click to the red flash.", Category::Hud, gate::Scope::QoL) {
        addHudStyle();
    }
    bool available() const override { return sdk::combat::ready(); }
    std::string unavailableReason() const override { return "attack watch not available on this game version"; }
    void onFrame() override {
        const uint64_t now = GetTickCount64();
        for (const auto& h : sdk::combat::recentHits(1000)) {
            if (h.seq <= m_seen || !h.actor) continue;
            m_seen = h.seq;
            m_pending = { h.actor, h.atMs, gp::hurtTime(h.actor), true };
        }
        if (!m_pending.active) return;
        if (now - m_pending.atMs > 1000) { m_pending.active = false; return; }
        const int ht = gp::hurtTime(m_pending.actor);
        if (ht < 0) { m_pending.active = false; return; }
        if (ht > m_pending.last || (m_pending.last == 0 && ht > 0)) {   // the flash started (or started again)
            m_values.push_back((int)(now - m_pending.atMs));
            if (m_values.size() > 5) m_values.erase(m_values.begin());
            m_pending.active = false;
        } else m_pending.last = ht;
    }
    void onHud() override {
        std::string t = "-";
        if (!m_values.empty()) { int s = 0; for (int v : m_values) s += v; t = std::format("{} ms", s / (int)m_values.size()); }
        if (t == "-" && hud::hideIdle()) return;
        if (hudBegin(ImVec2(0.006f, 0.39f))) hud::labelValue("HIT PING", t, ui::accent(), true);
        hudEnd();
    }
private:
    struct Pending { uintptr_t actor = 0; uint64_t atMs = 0; int last = 0; bool active = false; } m_pending;
    uint64_t m_seen = 0;
    std::vector<int> m_values;
};

// ------------------------------------------------------------------ Opponent Reach
class OpponentReach final : public Module {
public:
    OpponentReach() : Module("hud.oppreach", "Opponent Reach", "How far away the player who last hit you was, in blocks.", Category::Hud, gate::Scope::QoL) {
        addHudStyle();
        m_keep = &addFloat("keep", "Keep showing for", 5, 1, 15, "%.0f s");
    }
    bool available() const override { return gp::statusFlagsReady(); }
    std::string unavailableReason() const override { return "your hurt time isn't readable on this game version"; }
    void onFrame() override {
        const auto f = gp::localFlags();
        const int ht = f.hurtTime;
        if (ht >= 9 && m_lastHurt >= 0 && ht > m_lastHurt) measure();
        m_lastHurt = ht;
    }
    void onHud() override {
        const bool fresh = m_at && GetTickCount64() - m_at < (uint64_t)(*m_keep * 1000);
        if (!fresh && hud::hideIdle()) return;
        if (hudBegin(ImVec2(0.006f, 0.425f))) hud::labelValue("OPP REACH", fresh ? std::format("{:.2f} blocks", m_value) : std::string("-"), ui::accent(), true);
        hudEnd();
    }
private:
    void measure() {
        const auto me = sdk::localPlayer();
        if (!me.valid) return;
        // Your hitbox: 0.6 wide, 1.8 tall, from your feet (eyes are 1.62 above them).
        const float mn[3] = { me.pos.x - 0.3f, me.pos.y - 1.62f, me.pos.z - 0.3f }, mx[3] = { me.pos.x + 0.3f, me.pos.y + 0.18f, me.pos.z + 0.3f };
        float best = 1e9f;
        for (const auto& e : sdk::world::entities()) {
            if (e.kind != sdk::world::EntityKind::Player) continue;
            const float p[3] = { e.pos.x, e.pos.y, e.pos.z };
            float d2 = 0;
            for (int i = 0; i < 3; ++i) { const float c = std::clamp(p[i], mn[i], mx[i]); d2 += (p[i] - c) * (p[i] - c); }
            if (d2 > 0.0001f) best = std::min(best, std::sqrt(d2));
        }
        if (best < 8.f) { m_value = best; m_at = GetTickCount64(); }
    }
    float* m_keep;
    int m_lastHurt = -1;
    float m_value = 0;
    uint64_t m_at = 0;
};

// ------------------------------------------------------------------ Chat Timestamps
class ChatTimestamps final : public Module {
public:
    ChatTimestamps() : Module("chat.timestamps", "Chat Timestamps", "Puts the time in front of each new chat line. Only your chat changes.", Category::Chat, gate::Scope::QoL) {
        m_format = &addChoice("format", "Format", { "14:05", "14:05:09", "2:05 pm" }, 0);
    }
    bool available() const override { return sdk::gameui::timestampsReady(); }
    std::string unavailableReason() const override { return "the chat history hook isn't available on this game version"; }
    void onFrame() override { sdk::gameui::setTimestamps(*m_format); }
    void onDisable() override { sdk::gameui::setTimestamps(-1); }
private:
    int* m_format;
};

// ------------------------------------------------------------------ Clear Chat
class ClearChat final : public Module {
public:
    ClearChat() : Module("chat.clear", "Clear Chat", "Press its key to empty your chat. Only your chat changes.", Category::Chat, gate::Scope::QoL) {}
    bool isAction() const override { return true; }
    bool alwaysOn() const override { return true; }
    bool available() const override { return sdk::gameui::clearChatReady(); }
    std::string unavailableReason() const override { return "the chat history hook isn't available on this game version"; }
    void onAction() override { sdk::gameui::requestClearChat(); }
};

} // namespace

void addSocial(std::vector<std::unique_ptr<Module>>& v) {
    v.push_back(std::make_unique<TabList>());
    v.push_back(std::make_unique<PlayerNotifier>());
    v.push_back(std::make_unique<HitPing>());
    v.push_back(std::make_unique<OpponentReach>());
    v.push_back(std::make_unique<ChatTimestamps>());
    v.push_back(std::make_unique<ClearChat>());
}

} // namespace pc::features
