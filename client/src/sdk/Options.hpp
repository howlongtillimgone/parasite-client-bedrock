#pragma once
#include <string>

// The game's video options used by Zoom (field of view) and Fullbright (brightness).
// Options are FloatOption objects found in memory by their class (tools/re/FINDINGS-2.md section 6);
// values are only written while a feature uses them and are put back afterwards.
namespace pc::sdk::options {

void startSearch();            // background search, once; safe to call repeatedly
void shutdown();               // waits for the search to finish (before unloading)
bool ready();                  // both options found and checked
std::string status();

bool getFov(float& v);
bool setFov(float v);          // pass the saved value back to restore
bool getGamma(float& v);
bool setGamma(float v);

} // namespace pc::sdk::options
