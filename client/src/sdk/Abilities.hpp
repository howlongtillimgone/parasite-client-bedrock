#pragma once
#include <cstdint>
#include <string>

// The player's abilities (AbilitiesComponent, 1464 bytes): layered tables of { type, value, options } entries.
// The table layout is calibrated at runtime from the game's default speeds (fly 0.05 next to walk 0.1), so a
// wrong guess is detected instead of written to.
namespace pc::sdk::abilities {

constexpr int kFlying = 9, kMayFly = 10, kFlySpeed = 13, kWalkSpeed = 14;

struct Layout {
    bool ok = false;
    int base = 0;        // offset of ability 0 in the first (base) layer
    int stride = 0;      // bytes per ability entry
    int valueOff = 0;    // value offset inside an entry
    uint8_t boolType = 0, floatType = 0;
    std::string why;
};

Layout calibrate(const uint8_t* comp, size_t size);
const Layout& layout();             // last successful calibration (ok=false until then)
bool stillValid(const uint8_t* comp, size_t size);   // the known layout still fits this component
int repairOwnDamage(uint8_t* comp, size_t size);     // undoes what an earlier build wrote to wrong places
constexpr float kDefaultFlySpeed = 0.05f, kDefaultWalkSpeed = 0.1f;

// Reads/writes inside a live component (the caller is on the owning thread). False if not calibrated.
bool getBool(uint8_t* comp, int index, bool& out);
bool setBool(uint8_t* comp, int index, bool value);
bool getFloat(uint8_t* comp, int index, float& out);
bool setFloat(uint8_t* comp, int index, float value);

} // namespace pc::sdk::abilities
