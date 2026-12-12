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
    bool g_noSave = false;   // an unreadable config.json that couldn't be set aside: never save over it
}

void setBeforeSave(void (*fn)()) { g_beforeSave = fn; }

void load() {
    g_root = json::Object{};
    std::string text;
    {
        std::ifstream f(paths::configFile(), std::ios::binary);
        if (!f) { log::info("No config.json yet, using defaults"); return; }
        std::stringstream ss; ss << f.rdbuf();
        text = ss.str();
    }
    std::string err;
    auto v = json::parse(text, &err);
    if (!v || !v->isObject()) {
        if (err.empty()) err = "not a JSON object";
        // Keep the broken file: someone may want what's in it, and the next save would replace it.
        const std::wstring kept = paths::setAside(paths::configFile());
        if (!kept.empty()) log::warn("config.json unreadable ({}), using defaults; the old file is kept as {}", err, toUtf8(kept));
        else {
            g_noSave = true;
            log::warn("config.json unreadable ({}), using defaults; it couldn't be set aside, so changes won't be saved until the game restarts", err);
        }
        return;
    }
    g_root = std::move(*v);
    log::info("Loaded config.json");
}

void save() {
    if (g_noSave) { g_dirty = false; return; }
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
