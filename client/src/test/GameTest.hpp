#pragma once
// In-game self-test, started by the launcher (ParasiteLauncher.exe --gametest) through data\selftest\run.flag.
// It drives every hook and switches each feature on and off from inside the game, takes pictures (HUD included) and
// writes data\selftest\report.txt. Overpowered features are switched on only where the mode gate allows them (your
// own worlds); chat is only sent in single-player.
namespace pc::gametest {
    void frame();      // render thread, after modules::frame() and before the frame's requests are published
    bool running();
}
