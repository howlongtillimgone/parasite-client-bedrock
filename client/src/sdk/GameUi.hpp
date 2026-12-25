#pragma once
#include "sdk/GameData.hpp"

#include <cstdint>
#include <string>
#include <vector>

// The game's own UI (tools/re/FINDINGS-4-ui.md, 1.26.70.3 and 1.26.71.1), client side only, nothing is sent:
//  - chat history: a time prefix on new lines, clearing the chat;
//  - the scoreboard sidebar: hidden;
//  - vanilla HUD controls (hotbar, chat, sidebar, boss bars, title): moved or hidden by name;
//  - container screens: number keys swap the hovered slot with the hotbar (Java style), locked hotbar slots.
// All work happens inside the game's own UI calls, on its UI thread.
namespace pc::sdk::gameui {

void installHooks();
std::vector<pc::sdk::Item> status();

// ---- Chat ----
void setTimestamps(int format);       // -1 off; 0 [14:05], 1 [14:05:09], 2 [2:05 pm]
bool timestampsReady();
void requestClearChat();              // done on the next HUD tick
bool clearChatReady();

// ---- Scoreboard ----
void setHideSidebar(bool hide);
bool sidebarReady();

// ---- Vanilla HUD controls ----
struct ControlTweak { std::string name; float dx = 0, dy = 0; bool hide = false; };
void setControlTweaks(const std::vector<ControlTweak>& tweaks);   // any thread; [] puts everything back
bool hudControlsReady();
struct ControlSeen { std::string name; float x = 0, y = 0, w = 0, h = 0; bool moved = false; };
std::vector<ControlSeen> controlsSeen();   // the HUD controls named in the tweaks, as last seen
std::vector<std::string> rootsSeen();      // names of the screens drawn recently (diagnostic)
// HUD editor: where the game's own HUD parts are on screen (pixels), read while the probe is on (read-only).
struct VanillaRect { std::string control; float x = 0, y = 0, w = 0, h = 0; };
void setProbe(bool on);
std::vector<VanillaRect> vanillaRects();
float uiScale();                           // screen pixels per game interface unit (0 = not known yet)

// ---- Container screens ----
void setInventoryHotkeys(bool on);
void setLockedHotbar(uint16_t mask);      // bit i = hotbar slot i (0..8) is locked
bool containerReady();

struct Counters {
    uint64_t linesStamped, chatClears, sidebarHidden, setupCalls, controlsMoved, hovered, swaps, blockedClicks;
};
Counters counters();

} // namespace pc::sdk::gameui
