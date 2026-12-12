#pragma once
#include <cstdint>
#include <string>

// Mob effects (potion effects) on an actor, through the game's own functions, the same way /effect does it:
// Actor::addEffect(MobEffectInstance const&), Actor::removeEffect(int), Actor::getEffect(MobEffect const&).
// Only on the tested game version, after checking the functions' first bytes. Owning thread only.
namespace pc::sdk::effects {

constexpr int kNightVision = 16;

bool ready();
std::string status();
bool add(uintptr_t actor, int id, int durationTicks, int amplifier, bool showParticles);
bool remove(uintptr_t actor, int id);
int remaining(uintptr_t actor, int id);   // ticks left, -1 if not active or unknown
// Ticks left and level (amplifier, 0 = level I). False if not active or unknown.
bool info(uintptr_t actor, int id, int& ticks, int& amplifier);
constexpr int kMaxId = 38;
const char* name(int id);                 // "Speed", "Regeneration", ... ("" for unknown ids)

} // namespace pc::sdk::effects
