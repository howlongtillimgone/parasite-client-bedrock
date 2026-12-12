// The game's own HUD and inventory screens (sdk/GameUi, tools/re/FINDINGS-4-ui.md): movable vanilla HUD, clear scoreboard,
// Java-style inventory hotkeys and an inventory lock. Faster Inventory is listed but can't be built: the game has no
// client-side wait to remove.
#include "pch.hpp"
#include "modules/Registry.hpp"
#include "sdk/GameUi.hpp"

namespace pc::features {
namespace {
namespace ui_ = sdk::gameui;

// ------------------------------------------------------------------ Movable Vanilla HUD
class VanillaHud final : public Module {
public:
    VanillaHud() : Module("input.vanillahud", "Movable Vanilla HUD", "Moves or hides the game's own hotbar, chat, scoreboard, boss bars and titles. "
                          "Offsets are in the game's interface units.", Category::Input, gate::Scope::QoL) {
        for (const auto& e : kElements) {
            Part p;
            p.dx = &addInt((std::string(e.id) + ".x").c_str(), (std::string(e.label) + ": left / right").c_str(), 0, -400, 400);
            p.dy = &addInt((std::string(e.id) + ".y").c_str(), (std::string(e.label) + ": up / down").c_str(), 0, -300, 300);
            p.hide = &addBool((std::string(e.id) + ".hide").c_str(), (std::string("Hide the ") + e.lower).c_str(), false);
            m_parts.push_back(p);
        }
    }
    bool available() const override { return ui_::hudControlsReady(); }
    std::string unavailableReason() const override { return "the game's HUD controls can't be reached on this game version"; }
    void onFrame() override {
        std::vector<ui_::ControlTweak> t;
        for (size_t i = 0; i < m_parts.size(); ++i) {
            const Part& p = m_parts[i];
            if (*p.dx || *p.dy || *p.hide) t.push_back({ kElements[i].control, (float)*p.dx, (float)*p.dy, *p.hide });
        }
        ui_::setControlTweaks(t);
    }
    void onDisable() override { ui_::setControlTweaks({}); }
    void onPause() override { ui_::setControlTweaks({}); }
private:
    struct Element { const char* id; const char* label; const char* lower; const char* control; };
    static constexpr Element kElements[] = {
        { "hotbar", "Hotbar", "hotbar", "centered_gui_elements_at_bottom_middle" },
        { "chat", "Chat", "chat", "chat_panel" },
        { "sidebar", "Scoreboard", "scoreboard", "sidebar" },
        { "boss", "Boss bars", "boss bars", "boss_health_grid" },
        { "title", "Titles", "titles", "hud_title_text" },
    };
    struct Part { int* dx; int* dy; bool* hide; };
    std::vector<Part> m_parts;
};

// ------------------------------------------------------------------ Clear Scoreboard
class ClearScoreboard final : public Module {
public:
    ClearScoreboard() : Module("input.clearscoreboard", "Clear Scoreboard", "Hides the scoreboard on the side of the screen.", Category::Input, gate::Scope::QoL) {}
    bool available() const override { return ui_::sidebarReady(); }
    std::string unavailableReason() const override { return "the scoreboard hook isn't available on this game version"; }
    void onFrame() override { ui_::setHideSidebar(true); }
    void onDisable() override { ui_::setHideSidebar(false); }
    void onPause() override { ui_::setHideSidebar(false); }
};

// ------------------------------------------------------------------ Java Inventory Hotkeys
class InventoryHotkeys final : public Module {
public:
    InventoryHotkeys() : Module("input.invhotkeys", "Java Inventory Hotkeys", "In any inventory screen, point at an item and press 1-9 to swap it with that hotbar slot.",
                                Category::Input, gate::Scope::QoL) {}
    bool available() const override { return ui_::containerReady(); }
    std::string unavailableReason() const override { return "the inventory screen hooks aren't available on this game version"; }
    void onFrame() override { ui_::setInventoryHotkeys(true); }
    void onDisable() override { ui_::setInventoryHotkeys(false); }
    void onPause() override { ui_::setInventoryHotkeys(false); }
};

// ------------------------------------------------------------------ Inventory Lock
class InventoryLock final : public Module {
public:
    InventoryLock() : Module("input.invlock", "Inventory Lock", "Clicks in inventory screens can't move items in the hotbar slots you list, "
                             "so you don't lose your sword or blocks by accident. Shift-click and dropping aren't covered.", Category::Input, gate::Scope::QoL) {
        m_slots = &addText("slots", "Locked hotbar slots", "1", 40, "Slot numbers 1-9, separated by commas (e.g. 1, 2, 9).");
    }
    bool available() const override { return ui_::containerReady(); }
    std::string unavailableReason() const override { return "the inventory screen hooks aren't available on this game version"; }
    void onFrame() override {
        uint16_t mask = 0;
        for (char c : *m_slots) if (c >= '1' && c <= '9') mask |= (uint16_t)(1u << (c - '1'));
        ui_::setLockedHotbar(mask);
    }
    void onDisable() override { ui_::setLockedHotbar(0); }
    void onPause() override { ui_::setLockedHotbar(0); }
private:
    std::string* m_slots;
};

// ------------------------------------------------------------------ Faster Inventory (not possible here)
class FasterInventory final : public Module {
public:
    FasterInventory() : Module("input.fasterinv", "Faster Inventory", "Moves items in inventory screens without waiting for the server.", Category::Input, gate::Scope::Restricted) {}
    bool available() const override { return false; }
    std::string unavailableReason() const override { return "not possible on this game version: the game has no wait of its own to remove (the delay is the server's reply)"; }
};

} // namespace

void addVanillaUi(std::vector<std::unique_ptr<Module>>& v) {
    v.push_back(std::make_unique<VanillaHud>());
    v.push_back(std::make_unique<ClearScoreboard>());
    v.push_back(std::make_unique<InventoryHotkeys>());
    v.push_back(std::make_unique<InventoryLock>());
    v.push_back(std::make_unique<FasterInventory>());
}

} // namespace pc::features
