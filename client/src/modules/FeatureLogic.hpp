#pragma once
// Decisions some features make, kept free of game and Windows code so tests\GateTests can check them.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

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

// ---- Chunk from a world position. Block coords use floor, so negatives stay on the right chunk.
struct ChunkAt { int cx = 0, cz = 0, lx = 0, lz = 0; };
inline ChunkAt chunkOf(float x, float z) {
    const int bx = (int)std::floor(x), bz = (int)std::floor(z);
    ChunkAt c;
    c.cx = (int)std::floor(bx / 16.0);
    c.cz = (int)std::floor(bz / 16.0);
    c.lx = bx - c.cx * 16;
    c.lz = bz - c.cz * 16;
    return c;
}

inline const char* dimensionName(int dim) {
    if (dim == 0) return "Overworld";
    if (dim == 1) return "Nether";
    if (dim == 2) return "The End";
    return "Unknown";
}

// Hit face: 0 down, 1 up, 2 north, 3 south, 4 west, 5 east.
inline const char* faceName(int face) {
    static constexpr const char* k[] = { "Bottom", "Top", "North", "South", "West", "East" };
    return face >= 0 && face < 6 ? k[face] : "?";
}

inline std::string lowerCopy(std::string s) {
    for (char& c : s) c = (char)((c >= 'A' && c <= 'Z') ? c + 32 : c);
    return s;
}

inline bool containsFold(const std::string& hay, const std::string& needle) {
    if (needle.empty()) return false;
    return lowerCopy(hay).find(lowerCopy(needle)) != std::string::npos;
}

// Split "a, b | c" into trimmed lower-case words.
inline std::vector<std::string> splitWords(const std::string& s) {
    std::vector<std::string> v;
    std::string cur;
    for (char c : s) {
        if (c == '|' || c == ',') {
            while (!cur.empty() && cur.front() == ' ') cur.erase(0, 1);
            while (!cur.empty() && cur.back() == ' ') cur.pop_back();
            if (!cur.empty()) v.push_back(lowerCopy(cur));
            cur.clear();
        } else cur += c;
    }
    while (!cur.empty() && cur.front() == ' ') cur.erase(0, 1);
    while (!cur.empty() && cur.back() == ' ') cur.pop_back();
    if (!cur.empty()) v.push_back(lowerCopy(cur));
    return v;
}

inline bool anyWordIn(const std::string& text, const std::vector<std::string>& words) {
    const std::string t = lowerCopy(text);
    for (const auto& w : words) if (!w.empty() && t.find(w) != std::string::npos) return true;
    return false;
}

inline bool mentioned(const std::string& message, const std::string& name) {
    if (name.size() < 2) return false;
    return containsFold(message, name);
}

// How many of 36 inventory slots hold something.
template <class Slot>
int filledSlots(const Slot* slots, int n = 36) {
    int u = 0;
    for (int i = 0; i < n; ++i) if (!slots[i].empty()) ++u;
    return u;
}

template <class Slot>
int countMatching(const Slot* slots, int n, const std::string& needle) {
    if (needle.empty()) return 0;
    int c = 0;
    for (int i = 0; i < n; ++i)
        if (!slots[i].empty() && containsFold(slots[i].name, needle)) c += slots[i].count;
    return c;
}

// Ring of recent samples for a HUD graph.
struct SampleRing {
    static constexpr int kMax = 64;
    float v[kMax]{};
    int n = 0, i = 0;
    void push(float x) { v[i] = x; i = (i + 1) % kMax; if (n < kMax) ++n; }
    float at(int k) const { return n ? v[(i - n + k + kMax * 2) % kMax] : 0.f; }
    float peak() const {
        float p = 0;
        for (int k = 0; k < n; ++k) p = std::max(p, at(k));
        return p;
    }
};

inline int nextPerspective(int cur) { return ((cur < 0 ? 0 : cur) + 1) % 3; }

inline bool shouldBunnyHop(bool onGround, bool moving, bool sneak) { return onGround && moving && !sneak; }

inline float fastFall(float vy, float down) {
    const float want = -std::fabs(down);
    return vy > want ? want : vy;
}

inline bool finitePos(float x, float y, float z) {
    return std::isfinite(x) && std::isfinite(y) && std::isfinite(z) && y > -128.f && y < 512.f;
}

inline bool triggerInRange(float dist, float range) { return dist >= 0.f && dist <= range; }

// Radar: world offset to a pad, forward (look) is up. yawDeg is Minecraft yaw (0 = +Z / south).
inline void radarDot(float dx, float dz, float yawDeg, float range, float& rx, float& ry) {
    const float yaw = yawDeg * 0.017453292f;
    const float fx = -std::sin(yaw), fz = std::cos(yaw);
    const float rxw = -std::cos(yaw), rzw = -std::sin(yaw);
    const float f = dx * fx + dz * fz, r = dx * rxw + dz * rzw;
    const float s = range > 0.1f ? 1.f / range : 1.f;
    rx = std::clamp(r * s, -1.f, 1.f);
    ry = std::clamp(-f * s, -1.f, 1.f);
}

inline bool oreBlock(const std::string& n) {
    return n.size() >= 4 && (n.find("_ore") != std::string::npos || n == "minecraft:ancient_debris");
}

inline bool sameVein(const std::string& a, const std::string& b) { return !a.empty() && a == b && oreBlock(a); }

// Facing from yaw: 0 south (+Z), 1 west (-X), 2 north (-Z), 3 east (+X).
inline int facing4(float yawDeg) {
    float yaw = std::fmod(yawDeg, 360.f);
    if (yaw < 0) yaw += 360.f;
    return (int)std::floor((yaw + 45.f) / 90.f) % 4;
}

inline void facingStep(int face, int& dx, int& dz) {
    static constexpr int k[4][2] = { { 0, 1 }, { -1, 0 }, { 0, -1 }, { 1, 0 } };
    dx = k[face & 3][0];
    dz = k[face & 3][1];
}

inline bool drinkablePotion(const std::string& n) {
    return n == "minecraft:potion" || n.find("healing") != std::string::npos || n.find("regeneration") != std::string::npos;
}

} // namespace pc::logic
