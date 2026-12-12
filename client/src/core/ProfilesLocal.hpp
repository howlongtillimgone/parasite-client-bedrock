#pragma once
// The launcher's profiles (data\profiles\*.json: which features are on, their settings, keys and HUD positions),
// applied from inside the game (quick wheel). Same files and meaning as the launcher's Core/Profiles.cs: switching a
// feature on still goes through the mode gate, so overpowered ones only switch on where they're allowed.
#include <string>
#include <vector>

namespace pc::profiles {

std::vector<std::string> list();             // names, sorted
int apply(const std::string& name);          // how many things changed; -1 if the file couldn't be read
bool save(const std::string& name);          // the current setup, in the launcher's format; false if the name is empty
bool remove(const std::string& name);

} // namespace pc::profiles
