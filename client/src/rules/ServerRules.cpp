#include "pch.hpp"
#include "rules/ServerRules.hpp"
#include "core/Log.hpp"
#include "core/Paths.hpp"
#include "gate/ModeGate.hpp"
#include "net/Net.hpp"
#include "Json.hpp"

#include <fstream>
#include <sstream>

namespace pc::rules {
namespace {
    std::mutex g_mutex;
    std::vector<gate::ServerRuleEntry> g_rules;
    gate::ServerIdentity g_id;
    std::string g_idText;
    std::unordered_map<std::string, gate::RuleVerdict> g_cache;   // per feature, until the server or the list changes

    std::filesystem::path file() { return paths::dataDir() / L"server-rules.json"; }
    bool g_noSave = false;   // an unreadable server-rules.json that couldn't be set aside: never save over it

    void saveLocked() {
        g_cache.clear();
        if (g_noSave) { log::warn("Server rules: not saved (server-rules.json couldn't be read or set aside); the change lasts until the game restarts"); return; }
        json::Array arr;
        for (const auto& r : g_rules) {
            json::Object o;
            o["match"] = r.match;
            o["name"] = r.name;
            json::Array fs;
            for (const auto& f : r.features) fs.emplace_back(f);
            o["features"] = std::move(fs);
            arr.emplace_back(std::move(o));
        }
        json::Object root;
        root["version"] = 1.0;
        root["about"] = std::string("Borderline features (server rules) are switched off on these servers. "
                                    "match = IP address, or part of the server's name. features = feature ids, or * for all of them.");
        root["rules"] = std::move(arr);
        const auto path = file();
        const auto tmp = std::filesystem::path(path).concat(L".tmp");
        {
            std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
            if (!f) { log::warn("Server rules: can't write {}", toUtf8(path.wstring())); return; }
            f << json::dump(root);
        }
        std::error_code ec;
        std::filesystem::rename(tmp, path, ec);
        if (ec) log::warn("Server rules: can't save ({})", ec.message());
    }
}

void init() {
    std::lock_guard lock(g_mutex);
    std::string text;
    bool exists = false;
    {
        std::ifstream f(file(), std::ios::binary);
        if (f) { exists = true; std::stringstream ss; ss << f.rdbuf(); text = ss.str(); }
    }
    if (exists) {
        std::string err;
        if (auto v = json::parse(text, &err)) {
            if (const auto* rs = v->find("rules"); rs && rs->array()) {
                for (const auto& r : *rs->array()) {
                    gate::ServerRuleEntry e;
                    if (const auto* m = r.find("match")) e.match = m->asString();
                    if (const auto* n = r.find("name")) e.name = n->asString();
                    if (const auto* fs = r.find("features"); fs && fs->array())
                        for (const auto& x : *fs->array()) if (x.isString()) e.features.push_back(x.asString());
                    if (!gate::trimAscii(e.match).empty() && !e.features.empty()) g_rules.push_back(std::move(e));
                }
                log::info("Server rules: {} rule(s) loaded", g_rules.size());
                return;
            }
            err = "no \"rules\" list";
        }
        // Keep the broken file (it may hold rules someone added by hand) before the starting list is written.
        const std::wstring kept = paths::setAside(file());
        if (!kept.empty()) log::warn("Server rules: server-rules.json unreadable ({}) - using the starting list; the old file is kept as {}", err, toUtf8(kept));
        else {
            g_noSave = true;
            log::warn("Server rules: server-rules.json unreadable ({}) and couldn't be set aside - using the starting list without saving it", err);
        }
    }
    g_rules = gate::defaultServerRules();
    if (g_noSave) return;
    saveLocked();
    log::info("Server rules: starting list written ({} rules)", g_rules.size());
}

void update() {
    const net::Info n = net::info();
    gate::ServerIdentity id;
    // Only while actually talking to a RakNet server: a stale address from an earlier server must never count.
    id.known = n.connected && !n.host.empty();
    if (id.known) { id.ip = n.host; id.hostName = n.name; }
    std::lock_guard lock(g_mutex);
    if (id.known != g_id.known || id.ip != g_id.ip || id.hostName != g_id.hostName) {
        g_idText = !id.known ? std::string() : id.hostName.empty() ? id.ip : std::format("{} ({})", id.hostName, id.ip);
        if (id.known) log::info("Server rules: on {}", g_idText);
        g_id = id;
        g_cache.clear();
    }
}

gate::RuleVerdict verdict(const std::string& featureId) {
    std::lock_guard lock(g_mutex);
    const auto it = g_cache.find(featureId);
    if (it != g_cache.end()) return it->second;
    return g_cache[featureId] = gate::judge(g_rules, g_id, featureId);
}

bool permits(const std::string& featureId) {
    return gate::allows(gate::mode(), gate::Scope::Restricted, verdict(featureId).rule);
}

gate::ServerIdentity identity() { std::lock_guard lock(g_mutex); return g_id; }
std::string identityText() { std::lock_guard lock(g_mutex); return g_idText; }
std::vector<gate::ServerRuleEntry> list() { std::lock_guard lock(g_mutex); return g_rules; }

void add(gate::ServerRuleEntry rule) {
    rule.match = gate::trimAscii(rule.match);
    rule.name = gate::trimAscii(rule.name);
    if (rule.match.empty()) return;
    if (rule.features.empty()) rule.features = { "*" };
    std::lock_guard lock(g_mutex);
    log::info("Server rules: added {} ({})", rule.match, rule.name);
    g_rules.push_back(std::move(rule));
    saveLocked();
}

void remove(size_t index) {
    std::lock_guard lock(g_mutex);
    if (index >= g_rules.size()) return;
    log::info("Server rules: removed {}", g_rules[index].match);
    g_rules.erase(g_rules.begin() + (ptrdiff_t)index);
    saveLocked();
}

void reset() {
    std::lock_guard lock(g_mutex);
    g_rules = gate::defaultServerRules();
    saveLocked();
    log::info("Server rules: back to the starting list");
}

} // namespace pc::rules
