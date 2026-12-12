#pragma once

// Serves the launcher's menu over a local named pipe (see common/Ipc.hpp).
namespace pc::ipc {
    void start();          // pipe thread
    void stop();           // before unloading
    void process();        // render thread, every frame: applies queued commands, refreshes the state
    bool hudEditing();     // the launcher asked for HUD layout editing
    void endHudEdit();
    void beginHudEdit();   // from the game (quick wheel, self-test)
    bool launcherConnected();
}
