#pragma once
// Pure logic for the server-rules scope (gate::Scope::Restricted), free of game and Windows code so
// tests\GateTests can check it. A rule bans some borderline features on one server:
//   match    - an IP address (exact) or part of a host name (any case), like Flarial's own list ("hive")
//   name     - shown to you, e.g. "The Hive"
//   features - feature ids, or "*" for every server-rules feature
// On a server a feature is allowed only when we know which server it is and no rule for it matches.

#include "gate/GateLogic.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace pc::gate {

struct ServerRuleEntry {
    std::string match;
    std::string name;
    std::vector<std::string> features;
};

struct ServerIdentity {
    bool known = false;        // connected to a server we can name (by IP at least)
    std::string hostName;      // e.g. "geo.hivebedrock.network", empty when joined by address
    std::string ip;            // e.g. "1.2.3.4"
};

struct RuleVerdict {
    ServerRule rule = ServerRule::Unknown;
    std::string bannedBy;      // the rule's name (or match) when banned
};

inline std::string lowerAscii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return s;
}

inline std::string trimAscii(std::string s) {
    while (!s.empty() && std::isspace((unsigned char)s.back())) s.pop_back();
    size_t i = 0;
    while (i < s.size() && std::isspace((unsigned char)s[i])) ++i;
    return s.substr(i);
}

inline bool ruleMatches(const ServerRuleEntry& r, const ServerIdentity& id) {
    const std::string m = lowerAscii(trimAscii(r.match));
    if (m.empty()) return false;
    if (!id.ip.empty() && lowerAscii(id.ip) == m) return true;
    if (!id.hostName.empty() && lowerAscii(id.hostName).find(m) != std::string::npos) return true;
    return false;
}

inline bool ruleCovers(const ServerRuleEntry& r, const std::string& feature) {
    for (const auto& f : r.features)
        if (f == "*" || f == feature) return true;
    return false;
}

inline RuleVerdict judge(const std::vector<ServerRuleEntry>& rules, const ServerIdentity& id, const std::string& feature) {
    if (!id.known || (id.ip.empty() && id.hostName.empty())) return { ServerRule::Unknown, {} };
    for (const auto& r : rules)
        if (ruleCovers(r, feature) && ruleMatches(r, id))
            return { ServerRule::Banned, r.name.empty() ? r.match : r.name };
    return { ServerRule::Allowed, {} };
}

// The starting list: the servers Flarial itself turns Freelook off on (because their rules ban it).
inline std::vector<ServerRuleEntry> defaultServerRules() {
    const std::vector<std::string> look = { "view.freelook", "view.snaplook" };
    return {
        { "hive", "The Hive", look },
        { "galaxite", "Galaxite", look },
        { "venity", "Venity", look },
        { "139.99.38.170", "139.99.38.170", look },
    };
}

} // namespace pc::gate
