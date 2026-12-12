#pragma once
// The live HUD editor, in the game (started from the launcher's "Edit in game" or the quick wheel): drag HUD items
// with snapping and guides, resize from the corner, click for an item's style, add items, undo, and move the game's
// own hotbar / chat / scoreboard / boss bars / titles (through Movable Vanilla HUD).
#include <string>

namespace pc::ui::hudeditor {

bool active();              // editing now (the launcher's hudEdit flag)
void start();               // also releases the cursor, like the menu
void stop();
void frame();               // UI thread, every frame while active (draws over the HUD, handles the mouse)

// Self-test: drag an item by pixels the way the mouse would (snapping included), then undo it.
struct DragResult { bool ok = false; float x = 0, y = 0; std::string snappedTo; };
DragResult testDrag(const std::string& moduleId, float dx, float dy);
bool testUndo();

} // namespace pc::ui::hudeditor
