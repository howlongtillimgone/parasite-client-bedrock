#pragma once
#include "gate/GateLogic.hpp"

#include <string>

// Runtime side of the mode gate: collects the three signals and keeps the current mode.
namespace pc::gate {

struct Snapshot {
    Signals signals;
    Mode mode = Mode::Server;
    std::string reason;
    // details for the Diagnostics tab
    bool dbWatchOk = false;
    bool joinWatchOk = false;
    std::string worldId;
    std::string worldName;
    std::string lastJoinTarget;
    double lastJoinAgoSec = -1;
    std::string serverDetail;
    std::string inWorldDetail;
};

void init();
void shutdown();
void update();          // render thread, every frame (re-evaluates every 250 ms)

Mode mode();
bool allows(Scope scope);
Snapshot snapshot();

// Fed by the game-data layer from the game's own ticks. Without the hooks the signals stay Unknown (SERVER).
void setGameDataHooks(bool clientTick, bool serverTick);
void reportClientTick();                 // your player ticked on the client
void reportServerLevelTick();            // an in-game server level ticked in this process
void reportServerPlayers(int count);     // players on the in-game server, you included
void reportLeftWorld();                  // you're leaving the world
void reportJoin(const std::string& how); // the game joined a server
void setJoinWatch(bool ok);              // the socket hooks are in place
void reportRakNetJoin(const std::string& target); // a RakNet open-connection request was sent

} // namespace pc::gate
