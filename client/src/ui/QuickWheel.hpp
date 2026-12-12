#pragma once
// The quick-toggle wheel (the "Quick Wheel" feature): hold its key for a ring of your favourite features (starred in
// the launcher), flick the mouse towards one and release to switch it. Type to search every feature, right-click a
// slot to bind a key, the outer ring applies a profile, the centre opens the HUD editor. While it's open the game sees
// no mouse or keys. Features switch the normal way, so the mode gate still decides what may run.
#include <string>
#include <vector>

namespace pc::ui::wheel {

struct Options { bool profiles = true; float sensitivity = 1.f; };
void frame(int holdKey, const Options& o);   // every frame while the feature is on (opens, reads the mouse, acts)
void draw();                                  // HUD pass
void close(const char* why = "closed");
bool isOpen();
std::string lastCloseReason();   // self-test / log

// Self-test
void testOpen(bool open);
std::vector<std::string> slotIds();
bool testToggle(const std::string& id);

} // namespace pc::ui::wheel
