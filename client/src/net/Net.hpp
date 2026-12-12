#pragma once
#include <string>

// Watches the game's UDP traffic (Windows socket functions, so it doesn't depend on the game version):
//  - RakNet "open connection" requests -> the gate's server-join signal
//  - RakNet connected ping/pong -> ping to the server
//  - server-side disconnects -> auto-reconnect
//  - name lookups (getaddrinfo) -> the server's name, e.g. "geo.hivebedrock.network", for the server rules
// Nothing is changed or sent; packets are only read.
namespace pc::net {

void init();

struct Info {
    bool connected = false;         // talking to a RakNet server right now
    std::string server;             // "1.2.3.4:19132"
    std::string host;               // address part
    std::string name;               // the name the game looked up for that address, "" when joined by address
    int port = 0;
    int pingMs = -1;                // -1 = not measured yet
    double lastPacketAgoSec = -1;
    bool serverDisconnectedUs = false;
    double disconnectAgoSec = -1;
};
Info info();
void clearDisconnect();             // after a reconnect attempt

} // namespace pc::net
