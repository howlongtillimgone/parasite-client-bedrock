#pragma once
#include <string>
#include <vector>

// The game's own options.txt (your key bindings, FOV, ...), read-only. The newest file under
// %APPDATA%\Minecraft Bedrock\Users\*\games\com.mojang\minecraftpe\ is used; re-read every 5 seconds.
namespace pc::gameoptions {

std::string value(const char* name);          // raw value, "" if missing
int key(const char* action, int def);         // keyboard_type_0_key.<action>: first key; negative = mouse button
float number(const char* name, float def);
// The game's own actions bound to this key (keyboard), e.g. {"inventory"}: for clash warnings when binding a feature.
std::vector<std::string> actionsForKey(int vk);

} // namespace pc::gameoptions
