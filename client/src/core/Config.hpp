#pragma once
#include "Json.hpp"

// data\config.json — module states, keybinds, settings and HUD positions.
namespace pc::config {
    void load();
    void save();
    void markDirty();       // saves about a second later (from tick)
    void tick();
    json::Value& root();
    json::Value& section(const std::string& name);   // root[name], created as an object if missing
    void setBeforeSave(void (*fn)());                // lets the features write their state into root()
}
