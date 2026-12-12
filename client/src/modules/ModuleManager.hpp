#pragma once
#include "modules/Module.hpp"

#include <memory>
#include <vector>

namespace pc::modules {

void init();                       // registers every feature and loads its saved settings
void shutdown();                   // switches everything off and saves
void releaseGameChanges();         // switches off every overpowered feature so its tick hooks restore the game's values
void frame();                      // render thread: gate, enforcement, keybinds, per-frame work
void hud();                        // draws HUD elements
const std::vector<Module*>& all();
Module* find(const std::string& id);
void saveAll();

// Called from the game's own threads by the game-data layer.
void playerTick(sdk::PlayerTick& t);
void hostServerTick(sdk::PlayerTick& t);
void restoreAll(sdk::PlayerTick* client, sdk::PlayerTick* host);   // every feature's "put back" step, now

// Shown as toasts by the UI ("Fly switched off: server mode").
struct Notice { std::string text; ImVec4 color; double age; };
void notify(std::string text, ImVec4 color);
std::vector<Notice> notices();

} // namespace pc::modules
