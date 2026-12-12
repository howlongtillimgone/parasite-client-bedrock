#include "pch.hpp"
#include "modules/ModuleManager.hpp"
#include "modules/Registry.hpp"
#include "core/Config.hpp"
#include "core/Log.hpp"
#include "core/Paths.hpp"
#include "gate/ModeGate.hpp"
#include "rules/ServerRules.hpp"
#include "input/Input.hpp"
#include "ui/Theme.hpp"
#include "ui/Sound.hpp"

namespace pc::modules {
namespace {
    std::vector<std::unique_ptr<Module>> g_owned;
    std::vector<Module*> g_all;
    std::array<bool, 256> g_keyWasDown{};
    gate::Mode g_lastMode = gate::Mode::Server;
    std::unordered_map<Module*, bool> g_wasActive;   // server-rules features: running last frame
    std::unordered_map<Module*, std::string> g_pauseSaid;   // server-rules features: the server and reason last told in a toast
    ULONGLONG g_inWorldSince = 0;                    // when you last came into a world (0 = not in one)

    // "Freelook", "Freelook and Hitboxes", "Freelook, Hitboxes and Waypoints"
    std::string joinNames(const std::vector<std::string>& names) {
        std::string s;
        for (size_t i = 0; i < names.size(); ++i) s += (i == 0 ? "" : i + 1 == names.size() ? " and " : ", ") + names[i];
        return s;
    }

    struct NoticeEntry { std::string text; ImVec4 color; ULONGLONG at; };
    std::mutex g_noticeMutex;
    std::deque<NoticeEntry> g_notices;
}

void writeAll();

void init() {
    g_owned = registry::createAll();
    for (auto& m : g_owned) g_all.push_back(m.get());
    auto& sec = config::section("modules");
    for (Module* m : g_all) {
        if (const auto* v = sec.find(m->id())) m->load(*v);
        if (m->alwaysOn() && !m->enabled()) m->setEnabled(true);
    }
    config::setBeforeSave(&writeAll);
    log::info("Features registered: {}", g_all.size());
}

void shutdown() {
    for (Module* m : g_all) if (m->enabled() && !m->alwaysOn()) {
        // Keep QoL choices for next time, but run their cleanup.
        m->onDisable();
    }
    saveAll();
}

void releaseGameChanges() {
    for (Module* m : g_all)
        if (m->scope() != gate::Scope::QoL && m->enabled()) m->setEnabled(false);
}

void writeAll() {
    auto& sec = config::section("modules").objectMut();
    for (Module* m : g_all) sec[m->id()] = m->save();
    ui::saveSettings();
}

void saveAll() { config::save(); }

const std::vector<Module*>& all() { return g_all; }

Module* find(const std::string& id) {
    for (Module* m : g_all) if (m->id() == id) return m;
    return nullptr;
}

void notify(std::string text, ImVec4 color) {
    std::lock_guard lock(g_noticeMutex);
    g_notices.push_back({ std::move(text), color, GetTickCount64() });
    while (g_notices.size() > 5) g_notices.pop_front();
}

std::vector<Notice> notices() {
    std::lock_guard lock(g_noticeMutex);
    const ULONGLONG now = GetTickCount64();
    while (!g_notices.empty() && now - g_notices.front().at > 4000) g_notices.pop_front();
    std::vector<Notice> out;
    for (auto& n : g_notices) out.push_back({ n.text, n.color, (now - n.at) / 1000.0 });
    return out;
}

void frame() {
    gate::update();
    rules::update();
    const gate::Mode mode = gate::mode();
    if (mode != g_lastMode) {
        notify(std::format("Mode: {}", gate::modeName(mode)), ui::modeColor(mode));
        g_lastMode = mode;
    }

    const bool inWorld = gate::snapshot().signals.inWorld == gate::Tri::Yes;
    const ULONGLONG now = GetTickCount64();
    if (!inWorld) g_inWorldSince = 0;
    else if (!g_inWorldSince) g_inWorldSince = now;
    // A moment after you come into a world the server is known, so a pause toast names the right reason.
    const bool settled = inWorld && now - g_inWorldSince > 1500;

    // Files that couldn't be read and were kept aside at start-up: say so once you can see the HUD.
    if (inWorld)
        for (const auto& name : paths::takeSetAside())
            notify(std::format("A settings file couldn't be read: kept as {}", toUtf8(name)), ui::gold());

    // 1. Enforce the gate: anything not allowed in this mode is switched off now.
    //    Server-rules features pause instead (still on, not run) and say so when a server's rules stop them:
    //    when they get paused while you play, and when you join a server where they're paused already.
    std::vector<std::pair<std::string, std::vector<std::string>>> pausedNow;   // reason -> feature names, for one toast each
    for (Module* m : g_all) {
        if (m->scope() == gate::Scope::Restricted && m->available()) {
            const bool active = m->enabled() && m->permitted();
            bool& was = g_wasActive[m];
            if (was && !active) m->onPause();
            was = active;
            std::string& said = g_pauseSaid[m];
            if (active || !m->enabled() || !inWorld) { said.clear(); continue; }
            if (!settled) continue;
            const auto v = rules::verdict(m->id());
            const std::string why = v.rule == gate::ServerRule::Banned ? std::format("banned on {}", v.bannedBy) : "this server isn't identified";
            const std::string tag = rules::identityText() + "|" + why;
            if (said == tag) continue;
            said = tag;
            log::info("{} paused: {}", m->name(), why);
            auto it = std::find_if(pausedNow.begin(), pausedNow.end(), [&](const auto& p) { return p.first == why; });
            if (it == pausedNow.end()) pausedNow.push_back({ why, { m->name() } });
            else it->second.push_back(m->name());
            continue;
        }
        if (m->enabled() && (!m->permitted() || !m->available()) && !m->alwaysOn()) {
            m->setEnabled(false);
            if (!m->enabled()) {
                const char* why = !m->available() ? "game data missing" : mode == gate::Mode::Server ? "server mode" : "others are in your world";
                log::info("{} switched off: {}", m->name(), why);
                notify(std::format("{} off: {}", m->name(), why), ui::modeColor(mode));
            }
        }
    }
    for (const auto& [why, names] : pausedNow)
        notify(std::format("{} paused: {}", joinNames(names), why), ui::modeColor(mode));

    // 2. Keybinds: only while playing (no chat/inventory/menu open), never for features the gate forbids.
    const bool canBind = input::gameplayFocus() && !input::menuOpen();
    for (Module* m : g_all) {
        const int vk = m->key();
        if (vk <= 0 || vk >= 256 || m->holdKey()) continue;
        const bool down = input::keyDown(vk);
        const bool pressed = down && !g_keyWasDown[vk];
        if (!pressed || !canBind) continue;
        if (!m->permitted() || !m->available()) continue;   // silently ignored, e.g. OP keys on a server
        if (m->isAction()) m->onAction();
        else if (!m->alwaysOn()) {
            m->toggle();
            ui::sound::play(m->enabled() ? ui::sound::Sfx::On : ui::sound::Sfx::Off);
            notify(std::format("{} {}", m->name(), m->enabled() ? "on" : "off"), m->enabled() ? ui::accent() : ImVec4(0.604f, 0.561f, 0.537f, 1.f));
        }
    }
    for (int vk = 1; vk < 256; ++vk) g_keyWasDown[vk] = input::keyDown(vk);

    // 3. Per-frame work.
    for (Module* m : g_all)
        if (m->enabled() && m->permitted()) m->onFrame();
}

void playerTick(sdk::PlayerTick& t) {
    // "Put back" steps only run in your own world: on a server the client never touches your player.
    const bool local = gate::mode() != gate::Mode::Server;
    for (Module* m : g_all) {
        if (m->enabled() && m->permitted() && m->available()) m->onPlayerTick(t);
        else if (local) m->onPlayerTickInactive(t);
    }
}

void hostServerTick(sdk::PlayerTick& t) {
    // Only ever reached in a local world (the in-game server runs in this process). The gate is checked again.
    for (Module* m : g_all) {
        if (m->enabled() && m->permitted() && m->available()) m->onHostServerTick(t);
        else m->onPlayerTickInactive(t);
    }
}

void restoreAll(sdk::PlayerTick* client, sdk::PlayerTick* host) {
    for (Module* m : g_all) {
        if (m->scope() == gate::Scope::QoL) continue;
        if (client) m->onPlayerTickInactive(*client);
        if (host) m->onPlayerTickInactive(*host);
    }
}

void hud() {
    for (Module* m : g_all) {
        if (m->enabled() && m->permitted() && m->available()) m->onHud();
        else if (m->hudFading() && m->available()) m->onHud();   // a HUD item switched off a moment ago fades out
    }
}

} // namespace pc::modules
