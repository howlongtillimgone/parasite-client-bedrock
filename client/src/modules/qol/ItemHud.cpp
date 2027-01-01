// Stats and item HUD features (QoL unless marked): armour, item counters, durability warning, health,
// low-health warning, XP, hunger + saturation (server rules: saturation is normally hidden), death logger.
// All read-only, from the snapshot sdk::stats takes inside your player's tick.
#include "pch.hpp"
#include "modules/Registry.hpp"
#include "modules/HudText.hpp"
#include "ui/HudKit.hpp"
#include "modules/ModuleManager.hpp"
#include "core/Log.hpp"
#include "core/Paths.hpp"
#include "sdk/Stats.hpp"
#include "sdk/Chat.hpp"
#include "sdk/World.hpp"

#include <fstream>

namespace pc::features {
namespace {
using hud::labelValue;
using sdk::stats::ItemInfo;

ImVec4 durabilityColour(float d) {
    return d > 0.5f ? ImVec4(0.310f, 0.749f, 0.416f, 1) : d > 0.2f ? ui::gold() : ImVec4(0.863f, 0.165f, 0.133f, 1);
}

class StatsModule : public Module {
public:
    using Module::Module;
    bool available() const override { return sdk::stats::attributesReady(); }
    std::string unavailableReason() const override { return "your health and hunger can't be read on this game version (or you're not in a world yet)"; }
};

class ItemsModule : public Module {
public:
    using Module::Module;
    bool available() const override { return sdk::stats::itemsReady(); }
    std::string unavailableReason() const override { return "your items can't be read on this game version (or you're not in a world yet)"; }
};

// ------------------------------------------------------------------ armour HUD
class ArmourHud final : public ItemsModule {
public:
    ArmourHud() : ItemsModule("hud.armour", "Armour HUD", "Your armour, held item and offhand, with durability left.", Category::Hud, gate::Scope::QoL) {
        addHudStyle();
        m_mode = &addChoice("mode", "Durability as", { "Numbers", "Percent", "Bar" }, 1);
        m_hands = &addBool("hands", "Show held item and offhand", true);
        m_layout = &addChoice("layout", "Layout", { "Vertical", "Horizontal" }, 0);
    }
    void onHud() override {
        const auto s = sdk::stats::get();
        if (!s.items) return;
        bool anyEquipped = false;
        for (const auto& a : s.armour) if (!a.empty()) anyEquipped = true;
        if (*m_hands && (!s.mainHand.empty() || !s.offHand.empty())) anyEquipped = true;
        if (!anyEquipped && hud::hideIdle()) return;
        if (hudBegin(ImVec2(0.86f, 0.54f))) {
            bool any = false;
            auto row = [&](const ItemInfo& i) {
                if (i.empty()) return;
                if (any && *m_layout == 1) ImGui::SameLine(0, 14);
                any = true;
                std::string name = i.shortName();
                if (i.count > 1) name += std::format(" x{}", i.count);
                ImGui::TextUnformatted(name.c_str());
                if (i.maxDamage <= 0) return;
                ImGui::SameLine(0, 8);
                const float d = i.durability();
                const ImVec4 c = durabilityColour(d);
                if (*m_mode == 0) ImGui::TextColored(c, "%d/%d", i.maxDamage - i.damage, i.maxDamage);
                else if (*m_mode == 1) ImGui::TextColored(c, "%.0f%%", d * 100);
                else {
                    const ImVec2 p = ImGui::GetCursorScreenPos();
                    const float w = 50, h = 5, y = p.y + ImGui::GetFontSize() * 0.5f - h * 0.5f;
                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    ui::hudkit::meter(dl, ImVec2(p.x, y), ImVec2(p.x + w, y + h), d, c, ImGui::GetStyle().Alpha);
                    ImGui::Dummy(ImVec2(w, ImGui::GetFontSize()));
                }
            };
            for (const auto& a : s.armour) row(a);
            if (*m_hands) { row(s.mainHand); row(s.offHand); }
            if (!any) ImGui::TextDisabled("No armour");
        }
        hudEnd();
    }
private:
    int* m_mode; bool* m_hands; int* m_layout;
};

// ------------------------------------------------------------------ item counters
class ItemCounter final : public ItemsModule {
public:
    ItemCounter(const char* id, const char* name, const char* desc, const char* label, std::vector<const char*> items, ImVec2 pos)
        : ItemsModule(id, name, desc, Category::Hud, gate::Scope::QoL), m_label(label), m_items(std::move(items)), m_pos(pos) {
        addHudStyle();
        m_hideZero = &addBool("hidezero", "Hide when you have none", true);
    }
    void onHud() override {
        const auto s = sdk::stats::get();
        if (!s.items) return;
        int n = 0;
        for (const char* it : m_items) n += s.countOf(it);
        if (n == 0 && *m_hideZero) return;
        if (hudBegin(m_pos)) labelValue(m_label, std::to_string(n), n == 0 ? ImVec4(0.604f, 0.561f, 0.537f, 1) : ui::accent(), true);
        hudEnd();
    }
private:
    const char* m_label;
    std::vector<const char*> m_items;
    ImVec2 m_pos;
    bool* m_hideZero;
};

class HeldItemCounter final : public ItemsModule {
public:
    HeldItemCounter() : ItemsModule("hud.heldcount", "Item Counter", "How many of the item in your hand you have in total (blocks, food, pearls...).", Category::Hud, gate::Scope::QoL) {
        addHudStyle();}
    void onHud() override {
        const auto s = sdk::stats::get();
        if (!s.items || s.mainHand.empty()) return;
        if (hudBegin(ImVec2(0.78f, 0.70f))) labelValue(s.mainHand.shortName().c_str(), std::to_string(s.countOf(s.mainHand.name.c_str())), ui::accent());
        hudEnd();
    }
};

// ------------------------------------------------------------------ durability warning
class DurabilityWarning final : public ItemsModule {
public:
    DurabilityWarning() : ItemsModule("hud.durability", "Durability Warning", "Warns when your armour or held tool is about to break.", Category::Hud, gate::Scope::QoL) {
        m_at = &addFloat("at", "Warn below", 10, 2, 40, "%.0f%%");
    }
    void onHud() override {
        const auto s = sdk::stats::get();
        if (!s.items) return;
        const ItemInfo* worst = nullptr;
        auto check = [&](const ItemInfo& i) { if (!i.empty() && i.maxDamage > 0 && i.durability() * 100 < *m_at && (!worst || i.durability() < worst->durability())) worst = &i; };
        for (const auto& a : s.armour) check(a);
        check(s.mainHand);
        check(s.offHand);
        if (!worst) return;
        const float pulse = 0.55f + 0.45f * (float)std::abs(std::sin(GetTickCount64() / 250.0));
        const std::string t = std::format("{} is about to break ({} left)", worst->shortName(), worst->maxDamage - worst->damage);
        const ImVec2 ds = ImGui::GetIO().DisplaySize;
        const ImVec2 ts = ImGui::CalcTextSize(t.c_str());
        ui::textShadow(ImGui::GetForegroundDrawList(), ImVec2((ds.x - ts.x) * 0.5f, ds.y * 0.70f), ImGui::GetColorU32(ImVec4(0.863f, 0.165f, 0.133f, pulse)), t.c_str());
    }
private:
    float* m_at;
};

// ------------------------------------------------------------------ health / low health / XP / hunger
class HealthHud final : public StatsModule {
public:
    HealthHud() : StatsModule("hud.health", "Health", "Your health as a number, with absorption.", Category::Hud, gate::Scope::QoL) {
        addHudStyle();}
    void onHud() override {
        const auto s = sdk::stats::get();
        if (!s.attributes) return;
        std::string t = std::format("{:.0f}/{:.0f}", s.health, s.maxHealth);
        if (s.absorption > 0) t += std::format("  +{:.0f}", s.absorption);
        if (hudBegin(ImVec2(0.006f, 0.385f))) labelValue("HP", t, ImVec4(0.863f, 0.165f, 0.133f, 1));
        hudEnd();
    }
};

class LowHealth final : public StatsModule {
public:
    LowHealth() : StatsModule("hud.lowhealth", "Low Health Warning", "The screen edges glow red when your health is low.", Category::Hud, gate::Scope::QoL) {
        m_at = &addFloat("at", "Below", 6, 1, 15, "%.0f HP");
        m_strength = &addFloat("strength", "Strength", 0.6f, 0.1f, 1.f, "%.2f");
    }
    void onHud() override {
        const auto s = sdk::stats::get();
        if (!s.attributes || s.health <= 0 || s.health > *m_at) return;
        const float k = (1.f - s.health / *m_at) * 0.6f + 0.4f;
        const float pulse = 0.7f + 0.3f * (float)std::sin(GetTickCount64() / 180.0);
        const ImU32 edge = ImGui::GetColorU32(ImVec4(0.75f, 0.05f, 0.04f, *m_strength * k * pulse)), clear = IM_COL32(0, 0, 0, 0);
        const ImVec2 ds = ImGui::GetIO().DisplaySize;
        const float w = ds.x * 0.16f, h = ds.y * 0.18f;
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        dl->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(w, ds.y), edge, clear, clear, edge);
        dl->AddRectFilledMultiColor(ImVec2(ds.x - w, 0), ImVec2(ds.x, ds.y), clear, edge, edge, clear);
        dl->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(ds.x, h), edge, edge, clear, clear);
        dl->AddRectFilledMultiColor(ImVec2(0, ds.y - h), ImVec2(ds.x, ds.y), clear, clear, edge, edge);
    }
private:
    float *m_at, *m_strength;
};

class XpInfo final : public StatsModule {
public:
    XpInfo() : StatsModule("hud.xp", "XP Info", "Your level and how far you are to the next one.", Category::Hud, gate::Scope::QoL) {
        addHudStyle();}
    void onHud() override {
        const auto s = sdk::stats::get();
        if (!s.attributes) return;
        if (hudBegin(ImVec2(0.006f, 0.445f))) labelValue("LEVEL", std::format("{:.0f}  ({:.0f}%)", s.level, std::clamp(s.progress, 0.f, 1.f) * 100), ImVec4(0.55f, 0.85f, 0.35f, 1));
        hudEnd();
    }
};

class HungerBar final : public StatsModule {
public:
    HungerBar() : StatsModule("hud.hunger", "Hunger & Saturation", "Your food level and the hidden saturation behind it.", Category::Hud, gate::Scope::Restricted) {
        addHudStyle();}
    void onHud() override {
        const auto s = sdk::stats::get();
        if (!s.attributes) return;
        if (hudBegin(ImVec2(0.006f, 0.415f))) {
            labelValue("FOOD", std::format("{:.0f}", s.hunger), ui::gold());
            ImGui::SameLine(0, 12);
            labelValue("SAT", std::format("{:.1f}", s.saturation), ui::gold());
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float w = 110, h = 4;
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const float a = ImGui::GetStyle().Alpha;
            ui::hudkit::meter(dl, p, ImVec2(p.x + w, p.y + h), s.hunger / 20.f, ui::gold(), a);
            const float sat = std::clamp(s.saturation / 20.f, 0.f, 1.f);
            if (sat > 0.f) dl->AddRectFilled(p, ImVec2(p.x + w * sat, p.y + h * 0.5f), ImGui::GetColorU32(ImVec4(0.953f, 0.929f, 0.906f, 0.85f)), h * 0.25f);
            ImGui::Dummy(ImVec2(w, h + 2));
        }
        hudEnd();
    }
};

// ------------------------------------------------------------------ death logger
class DeathLogger final : public StatsModule {
public:
    DeathLogger() : StatsModule("chat.deathlog", "Death Logger", "Remembers where you died: a message with the spot, a list in data\\deaths.txt, and the last one on the HUD.", Category::Chat, gate::Scope::QoL) {
        addHudStyle();
        m_hud = &addBool("hud", "Show your last death on the HUD", true);
    }
    void onFrame() override {
        const auto d = sdk::stats::deaths();
        if (d.size() <= m_seen) { m_seen = d.size(); return; }
        for (size_t i = m_seen; i < d.size(); ++i) {
            const auto& x = d[i];
            const std::string where = std::format("{:.0f} {:.0f} {:.0f}", x.pos.x, x.pos.y - 1.62f, x.pos.z);
            // The game's own death message, if it arrived around the same time.
            uint64_t msgAt = 0;
            std::string cause = sdk::chat::lastDeathMessage(&msgAt);
            if (msgAt + 5000 < x.atMs || msgAt > x.atMs + 5000) cause.clear();
            modules::notify(std::format("You died at {}", where), ImVec4(0.863f, 0.165f, 0.133f, 1));
            log::info("Death logger: died at {} ({}) {}", where, x.place, cause);
            SYSTEMTIME st; GetLocalTime(&st);
            std::ofstream f(paths::dataDir() / L"deaths.txt", std::ios::app);
            if (f) f << std::format("{:04}-{:02}-{:02} {:02}:{:02}  {}  {}  {}\n", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, where, x.place, cause);
        }
        m_seen = d.size();
    }
    void onHud() override {
        if (!*m_hud) return;
        const auto d = sdk::stats::deaths();
        if (d.empty()) return;
        const auto& x = d.back();
        const double ago = (GetTickCount64() - x.atMs) / 60000.0;
        if (hudBegin(ImVec2(0.006f, 0.475f)))
            labelValue("DIED", std::format("{:.0f} {:.0f} {:.0f}  ({:.0f} min ago)", x.pos.x, x.pos.y - 1.62f, x.pos.z, ago), ImVec4(0.863f, 0.165f, 0.133f, 1));
        hudEnd();
    }
private:
    bool* m_hud;
    size_t m_seen = 0;
};

// ------------------------------------------------------------------ what am I looking at
class LookingAt final : public Module {
public:
    LookingAt() : Module("hud.lookingat", "Looking At", "Names the block or creature under your crosshair (like WAILA / Jade).", Category::Hud, gate::Scope::QoL) {
        addHudStyle();
        m_pos = &addBool("pos", "Show the block's position", false);
    }
    void onHud() override {
        const auto s = sdk::stats::get();
        if (s.lookType < 0 || s.lookType == 3) return;
        std::string t;
        if (s.lookType == 0) {
            if (s.lookBlock.empty()) return;
            ItemInfo i; i.name = s.lookBlock; i.count = 1;
            t = i.shortName();
            if (*m_pos) t += std::format("   {} {} {}", s.lookPos[0], s.lookPos[1], s.lookPos[2]);
        } else {
            const char* what = "Entity";
            for (const auto& e : sdk::world::entities())
                if (e.id == s.lookEntity) {
                    what = e.kind == sdk::world::EntityKind::Player ? "Player" : e.kind == sdk::world::EntityKind::Hostile ? "Hostile mob"
                         : e.kind == sdk::world::EntityKind::Animal ? "Animal" : e.kind == sdk::world::EntityKind::Item ? "Item" : "Entity";
                    t = std::format("{}  {:.1f} m", what, e.distance);
                    break;
                }
            if (t.empty()) t = what;
        }
        if (hudBegin(ImVec2(0.44f, 0.06f))) ImGui::TextUnformatted(t.c_str());
        hudEnd();
    }
private:
    bool* m_pos;
};

} // namespace

void addItemHud(std::vector<std::unique_ptr<Module>>& v) {
    v.push_back(std::make_unique<ArmourHud>());
    v.push_back(std::make_unique<ItemCounter>("hud.arrows", "Arrow Counter", "How many arrows you're carrying.", "ARROWS",
                                               std::vector<const char*>{ "minecraft:arrow" }, ImVec2(0.006f, 0.505f)));
    v.push_back(std::make_unique<ItemCounter>("hud.totems", "Totem Counter", "How many Totems of Undying you're carrying.", "TOTEMS",
                                               std::vector<const char*>{ "minecraft:totem_of_undying" }, ImVec2(0.006f, 0.535f)));
    v.push_back(std::make_unique<ItemCounter>("hud.pots", "Pot Counter", "How many splash potions you're carrying.", "POTS",
                                               std::vector<const char*>{ "minecraft:splash_potion" }, ImVec2(0.006f, 0.565f)));
    v.push_back(std::make_unique<HeldItemCounter>());
    v.push_back(std::make_unique<DurabilityWarning>());
    v.push_back(std::make_unique<HealthHud>());
    v.push_back(std::make_unique<LowHealth>());
    v.push_back(std::make_unique<XpInfo>());
    v.push_back(std::make_unique<HungerBar>());
    v.push_back(std::make_unique<DeathLogger>());
    v.push_back(std::make_unique<LookingAt>());
}

} // namespace pc::features
