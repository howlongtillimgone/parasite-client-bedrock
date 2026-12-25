#pragma once
// Decisions some features make, kept free of game and Windows code so tests\GateTests can check them.
#include <cmath>
#include <cstdint>
#include <string>

namespace pc::logic {

// ---- Session Stats: distance travelled. Jumps too big to be movement (teleports, respawns) aren't counted.
struct Odometer {
    bool has = false;
    float x = 0, y = 0, z = 0;
    double total = 0;
    void lift() { has = false; }                       // the next position starts a new stretch
    void add(float nx, float ny, float nz, double seconds) {
        if (has) {
            const double dx = nx - x, dy = ny - y, dz = nz - z, d = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (d <= 4.0 + 90.0 * (seconds > 1.0 ? 1.0 : seconds)) total += d;
        }
        x = nx; y = ny; z = nz; has = true;
    }
};

// ---- Portal Calculator: one block in the Nether is eight in the Overworld. Dimension: 0 Overworld, 1 Nether, 2 End.
struct PortalSpot { bool ok = false; int x = 0, z = 0; };
inline PortalSpot otherPortal(int dimension, float x, float z) {
    if (dimension == 0) return { true, (int)std::floor(x / 8.f), (int)std::floor(z / 8.f) };
    if (dimension == 1) return { true, (int)std::floor(x) * 8, (int)std::floor(z) * 8 };
    return {};
}

// ---- Low Item Warning: follows the item you're using and says when it gets low, or when you've used the last one.
struct LowStock {
    enum class Event { None, Low, Out };
    std::string item;       // the item being followed
    std::string about;      // the item the last event was about
    int last = -1;
    void forget() { item.clear(); last = -1; }
    // name: the item in use now ("" = none). totalOf(name): how many you carry in total.
    template <class TotalOf>
    Event update(const std::string& name, int at, TotalOf&& totalOf) {
        Event e = Event::None;
        if (name != item) {
            if (!item.empty() && last > 0 && last <= at && totalOf(item) == 0) { e = Event::Out; about = item; }
            item = name;
            last = name.empty() ? -1 : totalOf(name);
            return e;
        }
        if (name.empty()) return e;
        const int now = totalOf(name);
        if (now < last && now <= at) { e = now > 0 ? Event::Low : Event::Out; about = name; }
        last = now;
        return e;
    }
};

// ---- Hotbar Refill
// The stack in your hand was used up (not moved or thrown away as a whole stack): it was nearly empty, it's gone, and
// you own exactly that many fewer.
inline bool usedUp(int countBefore, bool emptyNow, int totalBefore, int totalNow) {
    return countBefore > 0 && countBefore <= 3 && emptyNow && totalNow == totalBefore - countBefore;
}
// The inventory slot (9..35, not the hotbar) with more of the same item, or -1. Items without durability must also be
// the same kind (potions, tipped arrows...); a tool only needs the same name.
template <class Slot>
int refillSource(const Slot* slots, const Slot& want) {
    for (int i = 9; i < 36; ++i)
        if (!slots[i].empty() && slots[i].name == want.name && (want.maxDamage > 0 || slots[i].aux == want.aux)) return i;
    return -1;
}

// ---- Safe Walk
constexpr uint32_t kEdgeOver = 1u << 8, kEdgeAhead = 1u << 9;
inline float dirX(int i) { return std::cos(i * 0.78539816f); }
inline float dirZ(int i) { return std::sin(i * 0.78539816f); }
inline int dirIndex(float dx, float dz) { return (int)std::lround(std::atan2(dz, dx) / 0.78539816f) & 7; }
// open(x, z): there's a drop at that point. Bits 0..7: a drop just ahead in that direction; kEdgeOver: your middle is
// already past the edge; kEdgeAhead: you'll be past it within three ticks at this speed.
template <class Open>
uint32_t edges(Open&& open, float x, float z, float vx, float vz) {
    uint32_t m = 0;
    for (int i = 0; i < 8; ++i)
        for (float r : { 0.2f, 0.45f })
            if (open(x + dirX(i) * r, z + dirZ(i) * r)) { m |= 1u << i; break; }
    if (open(x, z)) m |= kEdgeOver;
    for (int k = 1; k <= 3; ++k)
        if (open(x + vx * k, z + vz * k)) { m |= kEdgeAhead; break; }
    return m;
}
// Hold sneak now? (dx, dz) is the way the movement keys point, 0 0 when none is held.
inline bool holdAtEdge(uint32_t m, float dx, float dz) {
    if (m & (kEdgeOver | kEdgeAhead)) return true;
    return (dx != 0.f || dz != 0.f) && (m & (1u << dirIndex(dx, dz)));
}

} // namespace pc::logic
