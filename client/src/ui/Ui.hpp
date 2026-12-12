#pragma once
#include <windows.h>

namespace pc::ui {
    void onSetup(HWND gameWindow);   // overlay setup callback
    void onPreFrame();               // overlay pre-frame callback
    void onFrame();                  // overlay frame callback
    void drawMenu();                 // every frame: the in-game menu (Insert), animating in and out
    void menuTestPage(int page);     // self-test: show this page (-1 = normal)
    void menuTestExpand(const char* moduleId);   // self-test: open this feature's settings
    void drawDiagnostics();
    void requestUnload();            // set by the Unload button
    bool unloadRequested();
    bool backgroundIdle(unsigned ms);   // unload: the Right Shift helper thread has finished (waits up to ms)
}
