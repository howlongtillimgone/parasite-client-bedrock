#pragma once
#include <cstdint>
#include <string>
#include <vector>

// Game-data layer: signatures, hooks on the game's own ticks, components, and the state the gate and features read.
namespace pc::sdk {

struct Vec3 { float x, y, z; };
// StateVectorComponent (36 bytes): position, previous position, motion for this tick (velocity).
struct StateVector { Vec3 pos; Vec3 posPrev; Vec3 posDelta; };
// ActorRotationComponent (16 bytes): current and previous rotation (pitch, yaw).
struct Rotation { float pitch, yaw, prevPitch, prevYaw; };

// Passed to features inside the game's own tick for a player (client local player, or your player on the
// in-game server). Pointers are only valid during that call, on that thread.
class PlayerTick {
public:
    PlayerTick(uintptr_t actor, uintptr_t reg, uint32_t entity, bool server) : m_actor(actor), m_reg(reg), m_entity(entity), m_server(server) {}
    bool server() const { return m_server; }
    uintptr_t actor() const { return m_actor; }
    uintptr_t registry() const { return m_reg; }
    uint32_t entity() const { return m_entity; }
    // True when called from another thread (leaving a world / unloading): plain value writes only,
    // never calls into the game.
    bool offThread() const { return m_offThread; }
    void setOffThread() { m_offThread = true; }
    uint8_t* abilities();          // AbilitiesComponent, 1464 bytes
    uint8_t* movementAbilities();  // MovementAbilitiesComponent, 16 bytes
    int gameType();                // 0 survival, 1 creative, 2 adventure, 5 default, 6 spectator, -1 unknown
    StateVector* stateVector();
    Rotation* rotation();
    float* fallDistance();
    float* maxAutoStep();
    bool onGround();
private:
    uintptr_t m_actor, m_reg;
    uint32_t m_entity;
    bool m_server;
    bool m_offThread = false;
};

struct LocalSnapshot {
    bool valid = false;           // recent and passed the sanity checks
    Vec3 pos{}, velocity{};
    float pitch = 0, yaw = 0;
    float fallDistance = 0;
    bool onGround = false;
};

struct Item {
    std::string name;
    bool found = false;
    std::string detail;
};
struct Status {
    std::vector<Item> items;
};

void init();                      // scans signatures and installs the tick hooks
void shutdown();
Status status();
LocalSnapshot localPlayer();      // safe to call from the render thread
bool playerDataValid();           // component layout checks passed: features that write game data may run
uintptr_t localActor();           // your player on the client (0 if none)
uintptr_t hostServerActor();      // your player on the in-game server (0 if none / not a local world)
// Puts back every change features made to your player in your own world (client and in-game server side),
// from any thread. Used when leaving a world and when unloading, when the game may not tick any more.
void restoreLocalChanges(const char* why);

} // namespace pc::sdk
