#pragma once
#include "gate/ServerRulesLogic.hpp"

#include <string>
#include <vector>

// The server-rules list (data\server-rules.json) and which server you're on right now.
// Borderline features (gate::Scope::Restricted) ask permits() instead of the plain gate.
namespace pc::rules {

void init();                     // loads the list, or writes the starting list
void update();                   // render thread, every frame: refreshes the server identity

bool permits(const std::string& featureId);              // the gate + the rules, right now
gate::RuleVerdict verdict(const std::string& featureId); // what the rules say on this server
gate::ServerIdentity identity();
std::string identityText();      // "geo.hivebedrock.network (1.2.3.4)", or "" when not on a server

std::vector<gate::ServerRuleEntry> list();
void add(gate::ServerRuleEntry rule);
void remove(size_t index);
void reset();                    // back to the starting list

} // namespace pc::rules
