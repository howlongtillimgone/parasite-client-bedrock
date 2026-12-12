#include "pch.hpp"
#include "ipc/IpcServer.hpp"
#include "Ipc.hpp"
#include "Json.hpp"
#include "core/Config.hpp"
#include "core/GameInfo.hpp"
#include "core/Log.hpp"
#include "core/Paths.hpp"
#include "gate/ModeGate.hpp"
#include "input/GameInputBlock.hpp"
#include "input/Input.hpp"
#include "modules/ModuleManager.hpp"
#include "net/Net.hpp"
#include "render/Overlay.hpp"
#include "rules/ServerRules.hpp"
#include "modules/Registry.hpp"
#include "sdk/GameData.hpp"
#include "ui/Theme.hpp"
#include "Version.hpp"

namespace pc::ipc {
namespace {

std::thread g_thread;
HANDLE g_stopEvent = nullptr;
std::mutex g_mutex;
std::string g_state = "{}";
std::deque<json::Value> g_commands;
std::atomic<bool> g_hudEdit{false};
std::atomic<ULONGLONG> g_lastRequest{0};
ULONGLONG g_lastBuild = 0;

// ---------------------------------------------------------------- state (render thread)
json::Value color(const ImVec4& c) { return json::Array{ json::Value((double)c.x), json::Value((double)c.y), json::Value((double)c.z), json::Value((double)c.w) }; }

const char* kindName(Setting::Kind k) {
    switch (k) {
    case Setting::Kind::Bool: return "bool";
    case Setting::Kind::Float: return "float";
    case Setting::Kind::Int: return "int";
    case Setting::Kind::Color: return "color";
    case Setting::Kind::Choice: return "choice";
    case Setting::Kind::Text: return "text";
    }
    return "?";
}

const char* triText(gate::Tri t) { return gate::triName(t); }

std::string buildState() {
    json::Object st;
    st["client"] = PC_VERSION;
    st["game"] = game::info().version;
    st["testedGame"] = PC_TESTED_GAME_VERSION;
    const auto snap = gate::snapshot();
    st["mode"] = gate::modeName(snap.mode);
    st["modeReason"] = snap.reason;
    st["hudEdit"] = g_hudEdit.load();

    // Waypoints of the world or server you're in.
    {
        const std::string key = features::waypoints::currentKey();
        json::Object wo;
        wo["key"] = key;
        json::Array list;
        if (!key.empty())
            for (const auto& w : features::waypoints::list(key)) {
                json::Object e;
                e["name"] = w.name;
                e["pos"] = json::Array{ json::Value((double)w.x), json::Value((double)w.y), json::Value((double)w.z) };
                e["colour"] = json::Array{ json::Value((double)w.colour.x), json::Value((double)w.colour.y), json::Value((double)w.colour.z) };
                list.emplace_back(std::move(e));
            }
        wo["list"] = std::move(list);
        st["waypoints"] = std::move(wo);
    }
    {
        const ImVec2 ds = ImGui::GetIO().DisplaySize;
        st["screen"] = json::Array{ json::Value((double)ds.x), json::Value((double)ds.y) };
    }

    // Server rules: which server this is, and the list.
    st["server"] = rules::identityText();
    json::Array ruleList;
    for (const auto& r : rules::list()) {
        json::Object o;
        o["match"] = r.match;
        o["name"] = r.name;
        json::Array fs;
        for (const auto& f : r.features) fs.emplace_back(f);
        o["features"] = std::move(fs);
        ruleList.emplace_back(std::move(o));
    }
    st["rules"] = std::move(ruleList);

    const auto& th = ui::theme();
    json::Object theme;
    theme["accent"] = json::Array{ json::Value((double)th.accent.x), json::Value((double)th.accent.y), json::Value((double)th.accent.z) };
    theme["hudBg"] = (double)th.hudBgAlpha;
    theme["scale"] = (double)th.uiScale;
    theme["hudRounding"] = (double)th.hudRounding;
    theme["hudShadow"] = th.hudShadow;
    theme["hudBgColour"] = json::Array{ json::Value((double)th.hudBgColour.x), json::Value((double)th.hudBgColour.y), json::Value((double)th.hudBgColour.z) };
    theme["hudPreset"] = (double)th.hudPreset;
    theme["hudBlur"] = th.hudBlur;
    theme["hudAnim"] = th.hudAnim;
    theme["hudAccentEdge"] = th.hudAccentEdge;
    theme["hudNumbers"] = (double)th.hudNumbers;
    theme["hudGlow"] = th.hudGlow;
    theme["soundVolume"] = (double)th.soundVolume;
    theme["splash"] = th.splash;
    st["theme"] = std::move(theme);

    json::Array mods;
    for (Module* m : modules::all()) {
        json::Object o;
        o["id"] = m->id();
        o["name"] = m->name();
        o["desc"] = m->description();
        o["cat"] = categoryName(m->category());
        o["scope"] = gate::scopeName(m->scope());
        o["solo"] = m->scope() == gate::Scope::OpSolo;
        o["op"] = gate::isOverpowered(m->scope());
        o["restricted"] = m->scope() == gate::Scope::Restricted;
        if (m->scope() == gate::Scope::Restricted) {
            const auto v = rules::verdict(m->id());
            o["paused"] = m->paused();
            o["bannedBy"] = v.rule == gate::ServerRule::Banned ? v.bannedBy : std::string();
            o["pauseWhy"] = m->permitted() ? std::string() : v.rule == gate::ServerRule::Banned ? "banned on " + v.bannedBy : std::string("this server isn't identified");
        }
        o["enabled"] = m->enabled();
        o["permitted"] = m->permitted();
        o["available"] = m->available();
        o["why"] = m->available() ? std::string() : m->unavailableReason();
        o["key"] = m->key();
        o["fav"] = m->favourite();
        // HUD layout editor: where the item is and how big it was last drawn (fractions of the screen).
        if (m->hudLastDrawn() && GetTickCount64() - m->hudLastDrawn() < 3000) {
            const ImVec2 p = m->hudLastPos(), sz = m->hudLastSize();
            o["hud"] = json::Array{ json::Value((double)p.x), json::Value((double)p.y), json::Value((double)sz.x), json::Value((double)sz.y) };
        }
        o["alwaysOn"] = m->alwaysOn();
        o["action"] = m->isAction();
        o["hold"] = m->holdKey();
        json::Array sets;
        for (const auto& s : m->settings()) {
            json::Object so;
            so["id"] = s.id;
            so["label"] = s.label;
            so["help"] = s.help;
            so["kind"] = kindName(s.kind);
            switch (s.kind) {
            case Setting::Kind::Bool: so["value"] = s.b; break;
            case Setting::Kind::Float: so["value"] = (double)s.f; so["min"] = (double)s.fmin; so["max"] = (double)s.fmax; so["format"] = s.format; break;
            case Setting::Kind::Int: so["value"] = s.i; so["min"] = s.imin; so["max"] = s.imax; break;
            case Setting::Kind::Color: so["value"] = color(s.color); break;
            case Setting::Kind::Text: so["value"] = s.text; so["max"] = (double)s.maxLen; break;
            case Setting::Kind::Choice: {
                so["value"] = s.i;
                json::Array ch;
                for (const auto& c : s.choices) ch.push_back(c);
                so["choices"] = std::move(ch);
                break;
            }
            }
            sets.push_back(std::move(so));
        }
        o["settings"] = std::move(sets);
        mods.push_back(std::move(o));
    }
    st["modules"] = std::move(mods);

    // Diagnostics
    json::Array gateRows;
    auto row = [](const std::string& n, const std::string& v, const std::string& d) {
        json::Object r; r["name"] = n; r["value"] = v; r["detail"] = d; return json::Value(std::move(r));
    };
    const auto& s = snap.signals;
    gateRows.push_back(row("In a world", triText(s.inWorld), snap.inWorldDetail));
    gateRows.push_back(row("1. Your world's files open", triText(s.worldDbOpen),
        !snap.dbWatchOk ? "check unavailable" : snap.worldName.empty() ? (snap.worldId.empty() ? "no world open" : snap.worldId) : snap.worldName));
    gateRows.push_back(row("2. In-game server running", triText(s.inProcessServer), snap.serverDetail));
    gateRows.push_back(row("3. Joined a server", triText(s.remoteJoinSeen),
        !snap.joinWatchOk ? "join watch unavailable" : snap.lastJoinAgoSec < 0 ? "no joins this session" : std::format("{} ({:.0f} s ago)", snap.lastJoinTarget, snap.lastJoinAgoSec)));
    gateRows.push_back(row("Other players", s.otherPlayers < 0 ? "unknown" : std::to_string(s.otherPlayers), ""));
    st["gate"] = std::move(gateRows);

    json::Array data;
    for (const auto& it : sdk::status().items) data.push_back(row(it.name, it.found ? "yes" : "no", it.detail));
    const auto ov = overlay::status();
    data.push_back(row("Renderer", ov.api, std::format("{}x{}, {} buffers, {}, {:.0f} fps", ov.width, ov.height, ov.buffers, ov.format, ov.fps)));
    data.push_back(row("In-game input block", "", input::gameinput::status()));
    const auto n = net::info();
    data.push_back(row("Server connection", n.connected ? "yes" : "no", n.server.empty() ? "none this session" : n.server + (n.pingMs >= 0 ? std::format(" ({} ms)", n.pingMs) : "")));
    st["data"] = std::move(data);

    json::Array logLines;
    for (const auto& l : log::recent(80)) logLines.push_back(l);
    st["log"] = std::move(logLines);
    st["dataDir"] = toUtf8(paths::dataDir().wstring());
    return json::dump(json::Value(std::move(st)), 0);
}

// ---------------------------------------------------------------- commands (render thread)
void apply(const json::Value& c) {
    const std::string cmd = c.find("cmd") ? c.find("cmd")->asString() : "";
    const std::string id = c.find("id") ? c.find("id")->asString() : "";
    Module* m = id.empty() ? nullptr : modules::find(id);
    if (cmd == "toggle" && m) {
        const bool on = c.find("on") && c.find("on")->asBool();
        if (m->alwaysOn()) return;
        if (on && !m->permitted() && m->scope() != gate::Scope::Restricted) { log::info("Launcher asked to turn on {} - refused ({} mode)", m->name(), gate::modeName(gate::mode())); return; }
        m->setEnabled(on);
        modules::notify(std::format("{} {}", m->name(), m->enabled() ? "on" : "off"), m->enabled() ? ui::accent() : ImVec4(0.604f, 0.561f, 0.537f, 1.f));
    } else if (cmd == "setting" && m) {
        const std::string key = c.find("key") ? c.find("key")->asString() : "";
        const json::Value* v = c.find("value");
        if (!v) return;
        for (auto& s : m->settings()) {
            if (s.id != key) continue;
            switch (s.kind) {
            case Setting::Kind::Bool: s.b = v->asBool(s.b); break;
            case Setting::Kind::Float: s.f = std::clamp((float)v->asNumber(s.f), s.fmin, s.fmax); break;
            case Setting::Kind::Int:
            case Setting::Kind::Choice: s.i = std::clamp((int)v->asNumber(s.i), s.imin, s.imax); break;
            case Setting::Kind::Color:
                if (const auto* a = v->array(); a && a->size() == 4)
                    s.color = ImVec4((float)(*a)[0].asNumber(), (float)(*a)[1].asNumber(), (float)(*a)[2].asNumber(), (float)(*a)[3].asNumber());
                break;
            case Setting::Kind::Text:
                if (v->isString()) s.text = v->asString().substr(0, s.maxLen);
                break;
            }
            config::markDirty();
        }
    } else if (cmd == "bind" && m) {
        const int vk = (int)(c.find("vk") ? c.find("vk")->asNumber() : 0);
        if (vk >= 0 && vk < 256 && vk != VK_RSHIFT && vk != VK_INSERT) m->setKey(vk);   // Right Shift: launcher, Insert: in-game menu
    } else if (cmd == "theme") {
        auto& th = ui::theme();
        if (const auto* a = c.find("accent"); a && a->array() && a->array()->size() == 3)
            th.accent = ImVec4((float)(*a->array())[0].asNumber(), (float)(*a->array())[1].asNumber(), (float)(*a->array())[2].asNumber(), 1.f);
        if (const auto* v = c.find("hudBg")) th.hudBgAlpha = std::clamp((float)v->asNumber(), 0.f, 1.f);
        if (const auto* v = c.find("scale")) th.uiScale = std::clamp((float)v->asNumber(), 0.75f, 1.6f);
        if (const auto* v = c.find("hudRounding")) th.hudRounding = std::clamp((float)v->asNumber(), 0.f, 14.f);
        if (const auto* v = c.find("hudShadow")) th.hudShadow = v->asBool(th.hudShadow);
        if (const auto* a = c.find("hudBgColour"); a && a->array() && a->array()->size() >= 3)
            th.hudBgColour = ImVec4((float)(*a->array())[0].asNumber(), (float)(*a->array())[1].asNumber(), (float)(*a->array())[2].asNumber(), 1.f);
        if (const auto* v = c.find("hudPreset")) th.hudPreset = std::clamp((int)v->asNumber(th.hudPreset), 0, 2);
        if (const auto* v = c.find("hudBlur")) th.hudBlur = v->asBool(th.hudBlur);
        if (const auto* v = c.find("hudAnim")) th.hudAnim = v->asBool(th.hudAnim);
        if (const auto* v = c.find("hudAccentEdge")) th.hudAccentEdge = v->asBool(th.hudAccentEdge);
        if (const auto* v = c.find("hudNumbers")) th.hudNumbers = std::clamp((int)v->asNumber(th.hudNumbers), 0, 1);
        if (const auto* v = c.find("hudGlow")) th.hudGlow = v->asBool(th.hudGlow);
        if (const auto* v = c.find("soundVolume")) th.soundVolume = std::clamp((float)v->asNumber(th.soundVolume), 0.f, 1.f);
        if (const auto* v = c.find("splash")) th.splash = v->asBool(th.splash);
        ui::applyStyle();
        config::markDirty();
    } else if (cmd == "favourite" && m) {
        m->setFavourite(c.find("on") && c.find("on")->asBool());
    } else if (cmd == "hudEdit") {
        const bool on = c.find("on") && c.find("on")->asBool();
        g_hudEdit = on;
        input::setMenuOpen(on);
    } else if (cmd == "rules.add") {
        gate::ServerRuleEntry r;
        if (const auto* x = c.find("match")) r.match = x->asString();
        if (const auto* x = c.find("name")) r.name = x->asString();
        if (const auto* fs = c.find("features"); fs && fs->array())
            for (const auto& f : *fs->array()) if (f.isString()) r.features.push_back(f.asString());
        rules::add(std::move(r));
    } else if (cmd == "rules.remove") {
        if (const auto* x = c.find("index")) rules::remove((size_t)std::max(0.0, x->asNumber(-1)));
    } else if (cmd == "rules.reset") {
        rules::reset();
    } else if (cmd == "action" && m) {
        if (m->isAction() && m->permitted() && m->available()) m->onAction();
    } else if (cmd == "hud.set" && m) {
        const auto* x = c.find("x"); const auto* y = c.find("y");
        if (x && y) m->setHudPosition(ImVec2((float)x->asNumber(), (float)y->asNumber()));
    } else if (cmd == "hud.reset" && m) {
        m->resetHudPosition();
        config::markDirty();
    } else if (cmd == "waypoints.set") {
        // The whole list for the world or server you're in (the launcher edits a copy and sends it back).
        // "key" says which world or server the copy was made for: if you've moved on since, it's dropped.
        const std::string key = features::waypoints::currentKey();
        const auto* l = c.find("list");
        const auto* forKey = c.find("key");
        if (forKey && forKey->asString() != key) log::info("Waypoints: launcher edits for another world or server ignored");
        else if (!key.empty() && l && l->array()) {
            std::vector<features::waypoints::Entry> v;
            for (const auto& e : *l->array()) {
                const auto* p = e.find("pos"); const auto* col = e.find("colour");
                if (!p || !p->array() || p->array()->size() != 3) continue;
                features::waypoints::Entry w;
                w.name = e.find("name") ? e.find("name")->asString("Waypoint").substr(0, 40) : "Waypoint";
                w.x = (float)(*p->array())[0].asNumber(); w.y = (float)(*p->array())[1].asNumber(); w.z = (float)(*p->array())[2].asNumber();
                w.colour = col && col->array() && col->array()->size() >= 3 ? ImVec4((float)(*col->array())[0].asNumber(), (float)(*col->array())[1].asNumber(), (float)(*col->array())[2].asNumber(), 1)
                                                                            : ImVec4(0.863f, 0.165f, 0.133f, 1);
                if (std::isfinite(w.x) && std::isfinite(w.y) && std::isfinite(w.z)) v.push_back(w);
            }
            features::waypoints::replace(key, v);
        }
    } else if (cmd == "resetHud") {
        for (Module* mm : modules::all()) mm->resetHudPosition();
        config::markDirty();
    }
}

// ---------------------------------------------------------------- pipe thread
bool waitIo(HANDLE pipe, OVERLAPPED& ov, DWORD& bytes) {
    HANDLE hs[2] = { ov.hEvent, g_stopEvent };
    const DWORD w = WaitForMultipleObjects(2, hs, FALSE, INFINITE);
    if (w != WAIT_OBJECT_0) { CancelIoEx(pipe, &ov); GetOverlappedResult(pipe, &ov, &bytes, TRUE); return false; }
    return GetOverlappedResult(pipe, &ov, &bytes, FALSE) != FALSE || GetLastError() == ERROR_MORE_DATA;
}

std::string handle(const std::string& req) {
    g_lastRequest = GetTickCount64();
    std::string err;
    auto v = json::parse(req, &err);
    if (!v || !v->isObject()) return R"({"ok":false,"error":"bad request"})";
    const std::string cmd = v->find("cmd") ? v->find("cmd")->asString() : "";
    if (cmd == "state") {
        std::lock_guard lock(g_mutex);
        return g_state;
    }
    std::lock_guard lock(g_mutex);
    if (g_commands.size() < 256) g_commands.push_back(std::move(*v));
    return R"({"ok":true})";
}

void threadMain() {
    const std::wstring name = pipeName(GetCurrentProcessId());
    std::vector<char> buf(64 * 1024);
    while (WaitForSingleObject(g_stopEvent, 0) != WAIT_OBJECT_0) {
        HANDLE pipe = CreateNamedPipeW(name.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
                                       PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
                                       1, kMaxMessage, 64 * 1024, 0, nullptr);
        if (pipe == INVALID_HANDLE_VALUE) { log::warn("Launcher link: pipe failed ({})", GetLastError()); Sleep(1000); continue; }
        OVERLAPPED ov{};
        ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        DWORD bytes = 0;
        bool connected = ConnectNamedPipe(pipe, &ov) != FALSE;
        if (!connected) {
            const DWORD e = GetLastError();
            if (e == ERROR_PIPE_CONNECTED) connected = true;
            else if (e == ERROR_IO_PENDING) connected = waitIo(pipe, ov, bytes);
        }
        while (connected) {
            std::string req;
            for (;;) {
                ResetEvent(ov.hEvent);
                const BOOL ok = ReadFile(pipe, buf.data(), (DWORD)buf.size(), nullptr, &ov);
                DWORD got = 0;
                if (!ok && GetLastError() != ERROR_IO_PENDING && GetLastError() != ERROR_MORE_DATA) { connected = false; break; }
                if (!waitIo(pipe, ov, got)) { connected = false; break; }
                req.append(buf.data(), got);
                if (GetOverlappedResult(pipe, &ov, &got, FALSE)) break;   // whole message read
                if (GetLastError() != ERROR_MORE_DATA || req.size() > kMaxMessage) { connected = false; break; }
            }
            if (!connected) break;
            const std::string resp = handle(req);
            ResetEvent(ov.hEvent);
            const BOOL ok = WriteFile(pipe, resp.data(), (DWORD)resp.size(), nullptr, &ov);
            if (!ok && GetLastError() != ERROR_IO_PENDING) break;
            if (!waitIo(pipe, ov, bytes)) break;
        }
        DisconnectNamedPipe(pipe);
        CloseHandle(ov.hEvent);
        CloseHandle(pipe);
    }
}

} // namespace

void start() {
    g_stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_thread = std::thread(threadMain);
}

void stop() {
    if (g_stopEvent) SetEvent(g_stopEvent);
    if (g_thread.joinable()) g_thread.join();
    if (g_stopEvent) { CloseHandle(g_stopEvent); g_stopEvent = nullptr; }
}

void process() {
    std::deque<json::Value> cmds;
    {
        std::lock_guard lock(g_mutex);
        cmds.swap(g_commands);
    }
    for (const auto& c : cmds) apply(c);
    const ULONGLONG now = GetTickCount64();
    if (now - g_lastBuild >= 150 || !cmds.empty()) {
        g_lastBuild = now;
        std::string s = buildState();
        std::lock_guard lock(g_mutex);
        g_state = std::move(s);
    }
}

bool hudEditing() { return g_hudEdit; }
void endHudEdit() { g_hudEdit = false; input::setMenuOpen(false); }
void beginHudEdit() { g_hudEdit = true; input::setMenuOpen(true); }
bool launcherConnected() { return GetTickCount64() - g_lastRequest.load() < 2000; }

} // namespace pc::ipc
