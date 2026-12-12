#include "pch.hpp"
#include "core/ProfilesLocal.hpp"
#include "core/Config.hpp"
#include "core/Log.hpp"
#include "core/Paths.hpp"
#include "modules/ModuleManager.hpp"

#include <fstream>

namespace pc::profiles {
namespace {
std::filesystem::path dir() { return paths::dataDir() / L"profiles"; }

std::string safeName(const std::string& n) {
    std::string out;
    for (char c : n) if (std::isalnum((unsigned char)c) || c == ' ' || c == '-' || c == '_') out += c;
    while (!out.empty() && out.back() == ' ') out.pop_back();
    while (!out.empty() && out.front() == ' ') out.erase(out.begin());
    return out;
}
}

std::vector<std::string> list() {
    std::vector<std::string> out;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(dir(), ec))
        if (e.path().extension() == L".json") out.push_back(toUtf8(e.path().stem().wstring()));
    std::sort(out.begin(), out.end());
    return out;
}

int apply(const std::string& name) {
    const std::string safe = safeName(name);
    if (safe.empty()) return -1;
    std::ifstream f(dir() / (toWide(safe) + L".json"), std::ios::binary);
    if (!f) return -1;
    const std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    const auto root = json::parse(text);
    const json::Value* mods = root ? root->find("modules") : nullptr;
    if (!mods || !mods->object()) return -1;
    int changes = 0;
    for (const auto& [id, e] : *mods->object()) {
        Module* m = modules::find(id);
        if (!m || !e.isObject()) continue;
        // Settings and HUD position through the module's own loader (no "enabled" / "key" here: those go below).
        json::Object part;
        if (const auto* st = e.find("settings")) part["settings"] = *st;
        if (const auto* h = e.find("hud")) part["hud"] = *h;
        if (!part.empty()) { m->load(json::Value(std::move(part))); ++changes; }
        if (const auto* k = e.find("key"); k && (int)k->asNumber(m->key()) != m->key()) { m->setKey((int)k->asNumber()); ++changes; }
        if (const auto* en = e.find("enabled"); en && !m->alwaysOn()) {
            const bool want = en->asBool(m->enabled());
            if (want != m->enabled()) { m->setEnabled(want); if (m->enabled() == want) ++changes; }   // the gate may refuse
        }
    }
    config::markDirty();
    log::info("Profile applied in the game: {} ({} changes)", safe, changes);
    return changes;
}

bool save(const std::string& name) {
    const std::string safe = safeName(name);
    if (safe.empty()) return false;
    std::error_code ec;
    std::filesystem::create_directories(dir(), ec);
    json::Object mods;
    for (Module* m : modules::all()) mods[m->id()] = m->save();   // enabled, key, settings, hud (and fav, which apply ignores)
    SYSTEMTIME t; GetLocalTime(&t);
    json::Object root;
    root["name"] = safe;
    root["saved"] = std::format("{:04}-{:02}-{:02} {:02}:{:02}", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute);
    root["modules"] = std::move(mods);
    std::ofstream f(dir() / (toWide(safe) + L".json"), std::ios::binary | std::ios::trunc);
    f << json::dump(json::Value(std::move(root)));
    log::info("Profile saved in the game: {}", safe);
    return (bool)f;
}

bool remove(const std::string& name) {
    const std::string safe = safeName(name);
    std::error_code ec;
    return !safe.empty() && std::filesystem::remove(dir() / (toWide(safe) + L".json"), ec);
}

} // namespace pc::profiles
