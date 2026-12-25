#pragma once
#include <bitset>
#include <cstdint>
#include <string>
#include <windows.h>

// Keyboard/mouse plumbing: game window subclass (menu input + blocking), cursor release, key polling, CPS.
namespace pc::input {

void attach(HWND swapchainWindow);   // render thread, once the overlay knows the game window
void detach();
HWND window();

void setMenuOpen(bool open);
bool menuOpen();

void preFrame();                      // render thread, before ImGui::NewFrame(): feeds queued events + mouse

bool gameForeground();
bool gameplayFocus();                 // game in front and cursor hidden: playing, no screen/chat open
bool keyDown(int vk);
float cps(int button);                // clicks in the last second, 0 = left, 1 = right
void recordClick(int button);         // for synthetic clicks (not counted from game input)

// Keys the game should see held down, and keys it should see released, whatever you're really pressing (plain VK_SHIFT,
// VK_CONTROL and VK_MENU, not the left/right ones). Render thread, once per frame.
struct KeyWish { std::bitset<256> held, hidden; bool operator==(const KeyWish&) const = default; };
void wishKeys(const KeyWish& w);
uint64_t heldKeyPresses();            // key presses given to the game for held keys (self-test)

// Movement keys for game-thread features, refreshed every frame. Zero unless you're playing (no menu/chat open).
namespace keys { enum : uint32_t { W = 1, A = 2, S = 4, D = 8, Jump = 16, Sneak = 32, Sprint = 64, Playing = 128 }; }
uint32_t moveKeys();
// Self-test: keys our features see as held (the game itself never sees them), until GetTickCount64() >= untilMs.
void setTestKeys(uint32_t keys, uint64_t untilMs);

void beginCapture();                  // keybind editor
int pollCapture();                    // 0 = still waiting, -1 = cancelled (Esc), else virtual key
std::string keyName(int vk);

} // namespace pc::input
