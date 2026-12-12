#pragma once
// The full-screen splash when the client loads (about 2.4 s): smoke and veins, the emblem, PARASITE CLIENT, the keys.
// Any key or click skips it; it never blocks the game. ui::Theme::splash turns it off.
#include <cstdint>

namespace pc::ui::splash {

void play();               // start (again): the menu's "Play the splash" and the self-test
bool active();
void frame();              // UI thread, every frame (plays once on load when the setting is on)
uint64_t shownCount();     // self-test

} // namespace pc::ui::splash
