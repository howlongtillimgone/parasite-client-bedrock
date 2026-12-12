#pragma once
// Pure mode-gate logic, kept free of game and Windows code so tests\GateTests can check it.
//
// SAFETY RULE: overpowered features only ever run in the user's own world.
// Anything unknown, missing or contradictory resolves to Mode::Server (QoL only).
// There is deliberately no override of any kind.

#include <cstdint>
#include <string>

namespace pc::gate {

enum class Mode : uint8_t { Server = 0, Hosted = 1, SinglePlayer = 2 };
// QoL: everywhere. OpSelf: your worlds (also with friends in). OpSolo: your world, alone.
// Restricted ("server rules", borderline features like Freelook): your worlds, and servers whose rules don't ban
// the feature - only when we know which server it is (see gate/ServerRulesLogic.hpp).
enum class Scope : uint8_t { QoL, OpSelf, OpSolo, Restricted };
enum class Tri : uint8_t { Unknown, No, Yes };
// What a server's rules say about one Restricted feature. Unknown = we don't know which server this is.
enum class ServerRule : uint8_t { Unknown, Allowed, Banned };

struct Signals {
    Tri inWorld = Tri::Unknown;          // the client is inside a world (has a local player)
    Tri worldDbOpen = Tri::Unknown;      // 1: this process holds one of the user's minecraftWorlds\<id>\db open
    Tri inProcessServer = Tri::Unknown;  // 2: an in-game server runs in this process and includes the local player
    Tri remoteJoinSeen = Tri::Unknown;   // 3: a server join (RakNet open-connection) was sent since this world opened
    int otherPlayers = -1;               // players in the world other than the user; -1 = unknown
    std::string worldKey;                // identifies the open world, empty when none
};

struct Decision {
    Mode mode = Mode::Server;
    const char* reason = "starting up";
};

inline Decision evaluate(const Signals& s) {
    if (s.inWorld != Tri::Yes) return { Mode::Server, "not in a world" };
    if (s.remoteJoinSeen == Tri::Unknown) return { Mode::Server, "server-join watch unavailable" };
    if (s.remoteJoinSeen == Tri::Yes) return { Mode::Server, "joined a server this session" };
    if (s.worldDbOpen == Tri::Unknown) return { Mode::Server, "world files unknown" };
    if (s.worldDbOpen == Tri::No) return { Mode::Server, "no local world open" };
    if (s.inProcessServer == Tri::Unknown) return { Mode::Server, "in-game server unknown" };
    if (s.inProcessServer == Tri::No) return { Mode::Server, "no in-game server" };
    if (s.worldKey.empty()) return { Mode::Server, "world identity unknown" };
    if (s.otherPlayers < 0) return { Mode::Hosted, "your world, player count unknown" };
    if (s.otherPlayers > 0) return { Mode::Hosted, "your world, others present" };
    return { Mode::SinglePlayer, "your world, alone" };
}

constexpr bool allows(Mode m, Scope sc, ServerRule rule = ServerRule::Unknown) {
    switch (sc) {
    case Scope::QoL: return true;
    case Scope::OpSelf: return m == Mode::Hosted || m == Mode::SinglePlayer;
    case Scope::OpSolo: return m == Mode::SinglePlayer;
    case Scope::Restricted: return m != Mode::Server || rule == ServerRule::Allowed;
    }
    return false;
}

// Overpowered = only ever in your own worlds (the server-rules scope is not overpowered).
constexpr bool isOverpowered(Scope sc) { return sc == Scope::OpSelf || sc == Scope::OpSolo; }

constexpr const char* modeName(Mode m) {
    switch (m) {
    case Mode::SinglePlayer: return "SINGLE-PLAYER";
    case Mode::Hosted: return "HOSTED";
    default: return "SERVER";
    }
}

constexpr const char* scopeName(Scope s) {
    switch (s) {
    case Scope::QoL: return "QoL";
    case Scope::OpSelf: return "OP (self)";
    case Scope::OpSolo: return "OP (solo)";
    case Scope::Restricted: return "server rules";
    }
    return "?";
}

constexpr const char* triName(Tri t) {
    return t == Tri::Yes ? "yes" : t == Tri::No ? "no" : "unknown";
}

// Downgrades apply at once. Upgrades must hold steadily for `holdMs` first.
// A different world (or leaving one) always restarts from Server.
class Stabilizer {
public:
    explicit Stabilizer(uint64_t holdMs = 1500) : m_holdMs(holdMs) {}

    Mode update(const Decision& d, const std::string& worldKey, uint64_t nowMs) {
        if (worldKey != m_worldKey) {
            m_worldKey = worldKey;
            m_mode = Mode::Server;
            m_reason = "world changed";
            m_pending = false;
        }
        const int want = (int)d.mode, have = (int)m_mode;
        if (want < have) {
            m_mode = d.mode;
            m_reason = d.reason;
            m_pending = false;
        } else if (want > have) {
            if (!m_pending || m_pendingMode != d.mode) {
                m_pending = true;
                m_pendingMode = d.mode;
                m_pendingSince = nowMs;
            }
            if (nowMs - m_pendingSince >= m_holdMs) {
                m_mode = d.mode;
                m_reason = d.reason;
                m_pending = false;
            } else {
                m_reason = "checking...";
            }
        } else {
            m_pending = false;
            m_reason = d.reason;
        }
        return m_mode;
    }

    Mode mode() const { return m_mode; }
    const char* reason() const { return m_reason; }
    void reset() { m_mode = Mode::Server; m_pending = false; m_worldKey.clear(); m_reason = "reset"; }

private:
    uint64_t m_holdMs;
    Mode m_mode = Mode::Server;
    const char* m_reason = "starting up";
    bool m_pending = false;
    Mode m_pendingMode = Mode::Server;
    uint64_t m_pendingSince = 0;
    std::string m_worldKey;
};

} // namespace pc::gate
