#pragma once
// Overlay sound effects, made in code at start-up (no sound files) and played through XAudio2 (built into Windows),
// in its own engine instance and voice pool, apart from the game's audio. Volume: ui::Theme::soundVolume (0 = off);
// quiet while the game isn't the window in front.
#include <cstdint>

namespace pc::ui::sound {

enum class Sfx { On, Off, Tick, Open, Close, Hit, Chime, Snap, Count };

void init();                         // starts a background thread that builds the sounds and the engine
void play(Sfx s, float gain = 1.f);  // any thread; does nothing until ready, when muted or the game isn't in front
bool ready();
uint64_t played();                   // self-test
void shutdown();                     // unload: stops and releases everything

} // namespace pc::ui::sound
