#pragma once
#include "Json.hpp"
#include "gate/GateLogic.hpp"

#include <deque>
#include <string>
#include <vector>

#include "imgui.h"

namespace pc::sdk { class PlayerTick; }

namespace pc {

enum class Category { Hud, View, Input, Chat, Extras, Movement, Vision, World, Combat };   // View is shown as "Visuals"

struct Setting {
    enum class Kind { Bool, Float, Int, Color, Choice, Text };
    Kind kind = Kind::Bool;
    std::string id, label, help;
    bool b = false;
    float f = 0, fmin = 0, fmax = 1;
    int i = 0, imin = 0, imax = 1;
    ImVec4 color{ 1, 1, 1, 1 };
    std::vector<std::string> choices;
    std::string text;                 // Kind::Text
    size_t maxLen = 256;
    const char* format = "%.1f";
};

// A feature. Scope decides where it may run (see gate/GateLogic.hpp); the manager enforces it every frame
// and each OP feature checks it again before acting.
class Module {
public:
    Module(std::string id, std::string name, std::string description, Category category, gate::Scope scope);
    virtual ~Module() = default;

    const std::string& id() const { return m_id; }
    const std::string& name() const { return m_name; }
    const std::string& description() const { return m_description; }
    Category category() const { return m_category; }
    gate::Scope scope() const { return m_scope; }

    bool enabled() const { return m_enabled; }
    void setEnabled(bool on);
    void toggle() { setEnabled(!m_enabled); }
    int key() const { return m_key; }
    void setKey(int vk);
    // Starred in the launcher: shown on the quick wheel.
    bool favourite() const { return m_favourite; }
    void setFavourite(bool on);

    // Allowed right now by the mode gate.
    bool permitted() const;
    // Game data this feature needs was found (greyed out otherwise).
    virtual bool available() const { return true; }
    virtual std::string unavailableReason() const { return "not available on this game version"; }

    // Action features run once per key press instead of toggling (e.g. "take screenshot").
    virtual bool isAction() const { return false; }
    virtual void onAction() {}
    // Always-on features have no on/off switch (e.g. the mode badge).
    virtual bool alwaysOn() const { return false; }
    // Hold-key features (e.g. zoom) read their key themselves instead of being toggled by it.
    virtual bool holdKey() const { return false; }
    // Whether a QoL feature being on is remembered for next time.
    virtual bool rememberEnabled() const { return true; }

    virtual void onEnable() {}
    virtual void onDisable() {}
    // Server-rules features (gate::Scope::Restricted) pause instead of switching off: still on, but not run while
    // a server's rules forbid them (or the server isn't known). Undo anything they changed here.
    virtual void onPause() {}
    bool paused() const { return m_enabled && !permitted(); }
    virtual void onFrame() {}        // render thread, every frame while enabled
    virtual void onHud() {}          // draw HUD (render thread, while enabled and the overlay is visible)
    virtual void onMenuExtra() {}    // extra controls under the settings in the menu
    // Game-thread work inside the game's own player tick (only while enabled and permitted by the gate):
    virtual void onPlayerTick(sdk::PlayerTick&) {}      // your player on the client, before its movement step
    virtual void onHostServerTick(sdk::PlayerTick&) {}  // your player on the in-game server (local worlds only)
    virtual void onPlayerTickInactive(sdk::PlayerTick&) {} // every player tick while off or not allowed: undo changes here

    std::deque<Setting>& settings() { return m_settings; }
    void load(const json::Value& v);
    json::Value save() const;

    // HUD window helpers: draggable while the menu is open, position saved as a fraction of the screen.
    bool hudBegin(ImVec2 defaultFrac, bool background = true);
    void hudEnd();
    void resetHudPosition() { m_hudPos = ImVec2(-1, -1); }
    // HUD layout editor (launcher): where this item is, as fractions of the screen (size known once drawn).
    ImVec2 hudPosition(ImVec2 fallback) const { return m_hudPos.x >= 0 ? m_hudPos : fallback; }
    ImVec2 hudLastPos() const { return m_hudLastPos; }
    ImVec2 hudLastSize() const { return m_hudLastSize; }
    uint64_t hudLastDrawn() const { return m_hudDrawnAt; }
    void setHudPosition(ImVec2 frac);
    bool hasHudStyle() const { return m_styleSize != nullptr; }
    // Switched off a moment ago and still fading out (HUD items only; drawn for a short while after switching off).
    bool hudFading() const;
    // The item's own setting by id (HUD editor: "style.size" and the other style settings), nullptr if missing.
    Setting* findSetting(const char* id);

protected:
    bool& addBool(const char* id, const char* label, bool def, const char* help = "");
    float& addFloat(const char* id, const char* label, float def, float min, float max, const char* format = "%.1f", const char* help = "");
    int& addInt(const char* id, const char* label, int def, int min, int max, const char* help = "");
    ImVec4& addColor(const char* id, const char* label, ImVec4 def, const char* help = "");
    std::string& addText(const char* id, const char* label, std::string def, size_t maxLen = 256, const char* help = "");
    int& addChoice(const char* id, const char* label, std::vector<std::string> choices, int def, const char* help = "");
    // Per-item HUD style (size, background, label colour): call in the constructor of features that draw HUD items.
    void addHudStyle();
    void setDefaultKey(int vk) { m_key = vk; }
    void setDefaultEnabled(bool on) { m_enabled = on; }

private:
    std::string m_id, m_name, m_description;
    Category m_category;
    gate::Scope m_scope;
    bool m_enabled = false;
    bool m_favourite = false;
    int m_key = 0;
    uint64_t m_disabledAt = 0;
    float m_hudVis = 0.f;             // 0..1: how far faded / slid in
    float m_hudSlide = 0.f;           // px, the slide-in offset this frame
    bool m_hudSplit = false;          // draw-list channels split for the panel (hudBegin..hudEnd)
    bool m_hudBackground = false;
    bool m_hudFlows = false;          // at its default spot: pushed down past items above it (ModuleManager order)
    std::deque<Setting> m_settings;
    ImVec2 m_hudPos{ -1, -1 };
    bool m_hudOpen = false;
    ImVec2 m_hudLastPos{ -1, -1 }, m_hudLastSize{ 0, 0 };
    uint64_t m_hudDrawnAt = 0;
    int m_hudPushedColours = 0, m_hudPushedVars = 0;
    float* m_styleSize = nullptr;
    int* m_styleBg = nullptr;
    int* m_styleLabel = nullptr;
    ImVec4* m_styleLabelColour = nullptr;
    int* m_styleAccent = nullptr;
    int* m_styleLayout = nullptr;
};

const char* categoryName(Category c);

} // namespace pc
