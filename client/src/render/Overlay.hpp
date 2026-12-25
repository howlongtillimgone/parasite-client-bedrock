#pragma once
#include <cstdint>
#include <string>
#include <windows.h>

// DXGI Present hook + Dear ImGui on the game's own swapchain (D3D12, with D3D11 as fallback).
namespace pc::overlay {

struct Callbacks {
    void (*setup)(HWND gameWindow) = nullptr;   // once, after the ImGui context exists (render thread)
    void (*preFrame)() = nullptr;               // before ImGui::NewFrame() (feed input)
    void (*frame)() = nullptr;                  // between ImGui::NewFrame() and ImGui::Render()
};

bool install(const Callbacks& callbacks);
void requestShutdown();               // render thread releases everything on its next Present
bool waitShutdown(DWORD timeoutMs);
void removeHooks();

struct Status {
    std::string api = "waiting for first frame";
    uint32_t width = 0, height = 0;
    uint32_t buffers = 0;
    std::string format;
    bool ready = false;
    uint64_t frames = 0;
    float fps = 0;
    std::string note;
};
Status status();
HWND window();                        // the swapchain's window (the game window)

void requestScreenshot();             // PNG of the next frame without the overlay
void requestCapture(std::wstring file);   // PNG of the next frame WITH the overlay (self-test; DirectX 11)
void setHidden(bool hidden);          // hide everything we draw
bool hidden();
// Slow the game's drawing to this many frames per second, for this frame only (ask again every frame). Render thread.
void requestFpsLimit(float fps);

} // namespace pc::overlay
