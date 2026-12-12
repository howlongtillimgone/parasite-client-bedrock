#pragma once
#include "sdk/GameData.hpp"
#include <string>
#include <vector>

// Chat (tools/re/FINDINGS-3-chat.md): every line that reaches your chat, sending chat lines and commands as if you
// typed them, the death message, and a client-side nick. Lines are read in GuiData::_displayMessage; sending runs
// inside your player's tick (the game's own thread), at most one line a second.
namespace pc::sdk::chat {

struct Line {
    uint64_t seq = 0;          // increasing
    uint64_t atMs = 0;
    int type = 0;              // 1 chat, 2 raw, 3 translated, 4 system, 5 whisper, 6/7 JSON text, 8 announcement
    std::string author, message;
};

void installHooks();
void shutdown();               // waits for the background search, if any (unloading)
bool readReady();              // incoming lines
bool sendReady();              // sending chat / commands
// Mojang's signed chat is on in this session: chat lines can't be sent by the client (commands still can).
bool signedChat();
bool takeSignedNotice();       // true once, after a chat line was held back because of signed chat
std::vector<Line> linesSince(uint64_t seq);   // newest last (keeps the last 200)
uint64_t lastSeq();

// Queues a line: "/..." runs as a command, anything else is sent as chat. Returns false if the queue is full.
bool send(const std::string& text);
// Shows a line in your own chat only (nothing is sent).
bool showLocal(const std::string& text);
struct Counters { uint64_t linesSeen, chatSent, commandsRun, localShown; };
Counters counters();
void tick(PlayerTick& t);      // client thread, your player only

void setCompact(bool on, double windowSec);   // drop repeats of the line just shown
int compactDropped();
void setNick(const std::string& nick);        // "" = off; only what you see changes
std::string lastDeathMessage(uint64_t* atMs = nullptr);
std::vector<pc::sdk::Item> status();

} // namespace pc::sdk::chat
