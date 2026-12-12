#include "pch.hpp"
#include "core/Config.hpp"
#include "core/Log.hpp"
#include "core/Paths.hpp"

#include <fstream>
#include <sstream>

namespace pc::config {
namespace {
    json::Value g_root = json::Object{};
    bool g_dirty = false;
    ULONGLONG g_dirtyAt = 0;
    void (*g_beforeSave)() = nullptr;
}

void setBeforeSave(void (*fn)()) { g_beforeSave = fn; }

void load() {
    std::ifstream f(paths::configFile(), std::ios::binary);
    if (!f) { log::info("No config.json yet, using defaults"); g_root = json::Object{}; return; }
    std::stringstream ss; ss << f.rdbuf();
    std::string err;
    auto v = json::parse(ss.str(), &err);
    if (!v || !v->isObject()) {
        log::warn("config.json unreadable ({}), using defaults", err);
        g_root = json::Object{};
        return;
    }
    g_root = std::move(*v);
    log::info("Loaded config.json");
}

void save() {
    if (g_beforeSave) g_beforeSave();
    const auto path = paths::configFile();
    const auto tmp = std::filesystem::path(path).concat(L".tmp");
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) { log::warn("Could not write config.json"); return; }
        f << json::dump(g_root, 2);
    }
    std::error_code ec;
    std::filesystem::rename(tmp, path, ec);
    if (ec) log::warn("Could not replace config.json: {}", ec.message());
    g_dirty = false;
}

void markDirty() {
    g_dirty = true;
    g_dirtyAt = GetTickCount64();
}

void tick() {
    if (g_dirty && GetTickCount64() - g_dirtyAt > 1000) save();
}

json::Value& root() { return g_root; }

json::Value& section(const std::string& name) {
    auto& v = g_root.objectMut()[name];
    if (!v.isObject()) v = json::Object{};
    return v;
}

} // namespace pc::config
