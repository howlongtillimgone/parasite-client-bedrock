#include "pch.hpp"
#include "sdk/Chat.hpp"
#include "sdk/Entt.hpp"
#include "sdk/Signatures.hpp"
#include "core/GameInfo.hpp"
#include "core/Hooks.hpp"
#include "core/Log.hpp"
#include "Version.hpp"

namespace pc::sdk::chat {
namespace {
constexpr uintptr_t kLocalPlayerVtblRva = 0x10450F70;
constexpr uintptr_t kClientInstanceVtblRva = 0x105DB3E0;
constexpr size_t kPlayerNameOff = 0xC00, kClientInstanceOff = 0xDB0, kDeathMessageOff = 0x1178, kPacketSenderOff = 0x200;
constexpr size_t kMsgAuthor = 0x08, kMsgText = 0x28;

using DisplayMessage_t = void (*)(void* gui, void* msg, int r8);
using DeathInfo_t = void (*)(void* handler, void* netId, void* packet);
using CreateChat_t = void* (*)(void* out, const std::string* author, const std::string* msg, const std::optional<std::string>* filtered,
                               const std::string* xuid, const std::string* platformId);
using RunCommand_t = bool (*)(const std::string* line, void* nonOwnerTmp);
using Send_t = void (*)(void* sender, void* packet);
using Dtor_t = void (*)(void* packet, int flags);
using LocalMessage_t = void (*)(void* localPlayer, const std::string* msg, const std::optional<std::string>* filtered);
using GameUpdate_t = void (*)(void* game);
GameUpdate_t o_gameUpdate = nullptr;
std::atomic<uintptr_t> g_game{0};
// MinecraftGame owns the managed (signed) chat client: +0x9F0 the client, +0x9E8 a holder of its liveness handle
// ({vtable, control block, ref count}). Found from MinecraftGame's chat-client setup (0x1207AB0) - see FINDINGS-3-chat.md.
constexpr size_t kGameChatHolder = 0x9E8, kGameChatClient = 0x9F0, kChatClientEnabled = 0x200;
std::string g_sendPath = "not used yet";
std::deque<std::string> g_localOut;
std::atomic<uint64_t> c_sent{0}, c_cmds{0}, c_local{0};

DisplayMessage_t o_display = nullptr;
DeathInfo_t o_deathInfo = nullptr;
std::atomic<bool> g_readOk{false}, g_sendOk{false}, g_sendBroken{false};
std::string g_sendStatus = "not checked";

std::mutex g_mutex;
std::deque<Line> g_lines;
uint64_t g_seq = 0;
std::deque<std::string> g_outbox;
std::string g_lastShown;
uint64_t g_lastShownAt = 0;
std::atomic<bool> g_compact{false};
std::atomic<double> g_compactWindow{30.0};
std::atomic<int> g_dropped{0};
std::string g_nick, g_realName;
std::string g_deathMessage;
uint64_t g_deathAt = 0;
uint64_t g_lastSendAt = 0;
uint8_t g_alive = 1;                 // "control block" for the fake NonOwnerPointer: always alive

bool tested() { return game::info().version == PC_TESTED_GAME_VERSION; }

// MSVC std::string fields: { buffer or pointer, size at +0x10, capacity at +0x18 }.
bool readStr(uintptr_t p, std::string& out, size_t maxLen = 4096) {
    uint64_t size = 0, cap = 0;
    if (!entt::read(p + 0x10, size) || !entt::read(p + 0x18, cap) || size > maxLen || cap < size || cap < 15) return false;
    if (size == 0) { out.clear(); return true; }
    std::string buf(size, '\0');
    if (cap < 16) { if (!entt::safeRead(reinterpret_cast<void*>(p), buf.data(), size)) return false; }
    else { uintptr_t d = 0; if (!entt::read(p, d) || !d || !entt::safeRead(reinterpret_cast<void*>(d), buf.data(), size)) return false; }
    out = std::move(buf);
    return true;
}

bool sehWriteString(uintptr_t p, char* data, const char* src, size_t n) {
    __try {
        memcpy(data, src, n);
        data[n] = '\0';
        *reinterpret_cast<uint64_t*>(p + 0x10) = n;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// Replaces `from` with `to` inside a game std::string without reallocating (only when it fits in the capacity).
bool replaceInPlace(uintptr_t p, const std::string& from, const std::string& to) {
    std::string cur;
    if (from.empty() || !readStr(p, cur)) return false;
    std::string next = cur;
    size_t pos = 0;
    bool changed = false;
    while ((pos = next.find(from, pos)) != std::string::npos) { next.replace(pos, from.size(), to); pos += to.size(); changed = true; }
    if (!changed) return false;
    uint64_t cap = 0;
    entt::read(p + 0x18, cap);
    if (next.size() > cap) return false;            // would need the game's allocator: leave it
    char* data = cap < 16 ? reinterpret_cast<char*>(p) : nullptr;
    if (!data) { uintptr_t d = 0; if (!entt::read(p, d) || !d) return false; data = reinterpret_cast<char*>(d); }
    return sehWriteString(p, data, next.data(), next.size());
}

void hk_display(void* gui, void* msg, int r8) {
    // Read before the original: it moves the text out.
    const auto m = reinterpret_cast<uintptr_t>(msg);
    uint32_t type = 0;
    std::string author, text;
    const bool ok = msg && entt::read(m, type) && type <= 16 && readStr(m + kMsgAuthor, author, 256) && readStr(m + kMsgText, text);
    if (ok) {
        std::lock_guard lock(g_mutex);
        // Nick: only what you see (the line is already on its way to your screen; nothing is sent).
        if (!g_nick.empty() && !g_realName.empty()) {
            replaceInPlace(m + kMsgAuthor, g_realName, g_nick);
            replaceInPlace(m + kMsgText, g_realName, g_nick);
        }
        const uint64_t now = GetTickCount64();
        const std::string key = author + "\x1f" + text;
        const bool repeat = g_compact && key == g_lastShown && (now - g_lastShownAt) / 1000.0 < g_compactWindow.load();
        if (!repeat) { g_lastShown = key; g_lastShownAt = now; }
        g_lines.push_back({ ++g_seq, now, (int)type, std::move(author), std::move(text) });
        while (g_lines.size() > 200) g_lines.pop_front();
        if (repeat) { ++g_dropped; return; }          // compact chat: the repeat isn't shown
    }
    o_display(gui, msg, r8);
}

void hk_gameUpdate(void* game) {
    g_game = reinterpret_cast<uintptr_t>(game);
    o_gameUpdate(game);
}

void hk_deathInfo(void* handler, void* netId, void* packet) {
    o_deathInfo(handler, netId, packet);
    const uintptr_t lp = localActor();
    std::string msg;
    if (lp && readStr(lp + kDeathMessageOff, msg, 512) && !msg.empty()) {
        std::lock_guard lock(g_mutex);
        g_deathMessage = msg;
        g_deathAt = GetTickCount64();
    }
}

bool isFunctionStart(uintptr_t a) {
    DWORD64 imageBase = 0;
    const auto* rf = RtlLookupFunctionEntry(a, &imageBase, nullptr);
    return rf && imageBase + rf->BeginAddress == a;
}

const std::optional<std::string> g_none;
const std::string g_empty;
int sehCreate(CreateChat_t fn, void* out, const std::string* author, const std::string* msg) {
    __try { fn(out, author, msg, &g_none, &g_empty, &g_empty); return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
int sehSendDestroy(uintptr_t sender, void* pkt) {
    __try {
        reinterpret_cast<Send_t>((*reinterpret_cast<void***>(sender))[2])(reinterpret_cast<void*>(sender), pkt);
        reinterpret_cast<Dtor_t>((*reinterpret_cast<void***>(pkt))[0])(pkt, 0);
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
int sehLocal(LocalMessage_t fn, void* lp, const std::string* msg) {
    __try { fn(lp, msg, &g_none); return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

// True when this session uses Mojang's signed ("managed") chat: the game then drops old-style chat packets, and the
// signed path is built inside the chat box itself (ScreenModel::sendChatMessage), which the client can't drive yet.
bool signedChatOn() {
    const uintptr_t game = g_game;
    uintptr_t holder = 0, cb = 0, client = 0;
    if (!game || !entt::read(game + kGameChatHolder, holder) || !holder || !entt::read(game + kGameChatClient, client) || !client) return false;
    if (!entt::read(holder + 8, cb) || !cb) return false;
    uint8_t alive = 0, enabled = 0;
    return entt::read(cb, alive) && alive == 1 && entt::read(client + kChatClientEnabled, enabled) && enabled == 1;
}
bool g_toldSigned = false;

// ---- the chat box's own send (ScreenModel::sendChatMessage), on a live screen model ----
// Screen models of this class carry two vtables (0x10339F20 at +0, 0x1033A000 at +8, set by their constructor
// 0x1605B60). The HUD's model lives as long as you're in a world. They're found by a background memory search and
// checked again on the game's own thread right before each use: same vtables, +0x58 = your client instance with a
// live handle at +0x48, and +0x198/+0x1A8 = a live handle to the chat client. See FINDINGS-3-chat.md section 7.
constexpr uintptr_t kModelVtblRva = 0x10339F20, kModelVtbl2Rva = 0x1033A000;
using ScreenSend_t = bool (*)(void* model, const std::string* msg);
std::mutex g_modelMutex;
std::vector<uintptr_t> g_models;
std::atomic<int> g_modelScan{0};          // 0 idle, 1 searching, 2 done
std::thread g_modelThread;
uint64_t g_modelScanAt = 0;

void searchModels() {
    const uintptr_t v1 = game::info().base + kModelVtblRva, v2 = game::info().base + kModelVtbl2Rva;
    std::vector<uintptr_t> found;
    MEMORY_BASIC_INFORMATION mbi{};
    uintptr_t addr = 0x10000;
    std::vector<uintptr_t> chunk(8192);
    while (VirtualQuery(reinterpret_cast<void*>(addr), &mbi, sizeof(mbi)) == sizeof(mbi)) {
        const uintptr_t base = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
        const size_t size = mbi.RegionSize;
        if (mbi.State == MEM_COMMIT && mbi.Type == MEM_PRIVATE && (mbi.Protect & PAGE_READWRITE) && !(mbi.Protect & PAGE_GUARD) && size < (1024ull << 20)) {
            for (size_t off = 0; off + 16 <= size; off += (chunk.size() - 1) * 8) {
                const size_t n = std::min(chunk.size(), (size - off) / 8);
                if (n < 2 || !entt::safeRead(reinterpret_cast<void*>(base + off), chunk.data(), n * 8)) break;
                for (size_t i = 0; i + 1 < n; ++i)
                    if (chunk[i] == v1 && chunk[i + 1] == v2 && found.size() < 64) found.push_back(base + off + i * 8);
            }
        }
        addr = base + size;
        if (addr < base) break;
    }
    std::sort(found.begin(), found.end());
    found.erase(std::unique(found.begin(), found.end()), found.end());
    {
        std::lock_guard lock(g_modelMutex);
        g_models = std::move(found);
    }
    g_modelScan = 2;
}

void startModelSearch() {
    if (g_modelScan == 1) return;
    if (g_modelThread.joinable()) g_modelThread.join();
    g_modelScan = 1;
    g_modelScanAt = GetTickCount64();
    g_modelThread = std::thread(searchModels);
}

// A screen model that is alive right now and belongs to this client instance, or 0.
uintptr_t liveModel(uintptr_t ci) {
    const uintptr_t v1 = game::info().base + kModelVtblRva, v2 = game::info().base + kModelVtbl2Rva;
    std::lock_guard lock(g_modelMutex);
    for (uintptr_t m : g_models) {
        uintptr_t a = 0, b = 0, client = 0, cb = 0, chatCb = 0, chat = 0;
        uint8_t alive = 0, chatAlive = 0;
        if (!entt::read(m, a) || a != v1 || !entt::read(m + 8, b) || b != v2) continue;
        if (!entt::read(m + 0x58, client) || client != ci) continue;
        if (!entt::read(m + 0x48, cb) || !cb || !entt::read(cb, alive) || alive != 1) continue;
        // The chat-client handle may be empty on screens that don't need it; prefer ones that have it.
        if (entt::read(m + 0x198, chatCb) && chatCb && entt::read(chatCb, chatAlive) && chatAlive == 1 && entt::read(m + 0x1A8, chat) && chat) return m;
    }
    return 0;
}

int sehScreenSend(ScreenSend_t fn, uintptr_t model, const std::string* msg) {
    __try { return fn(reinterpret_cast<void*>(model), msg) ? 1 : 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
std::atomic<bool> g_signedNotice{false};

int sehCommand(RunCommand_t fn, const std::string* line, uintptr_t ci) {
    struct { void* cb; void* ctrl; void* ptr; } tmp{ &g_alive, nullptr, reinterpret_cast<void*>(ci) };
    __try { return fn(line, &tmp) ? 1 : 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

void breakSend(const std::string& why) {
    g_sendBroken = true;
    g_sendOk = false;
    g_sendStatus = why;
    log::warn("Chat: sending turned off for this session - {}", why);
}

} // namespace

void installHooks() {
    if (!tested()) return;
    if (auto a = sigs::get(sigs::Id::ChatDisplayMessage))
        g_readOk = hooks::create("GuiData::_displayMessage", reinterpret_cast<void*>(a), &hk_display, &o_display);
    if (auto a = sigs::get(sigs::Id::MinecraftGameUpdate))
        hooks::create("MinecraftGame::update", reinterpret_cast<void*>(a), &hk_gameUpdate, &o_gameUpdate);
    if (auto a = sigs::get(sigs::Id::ChatDeathInfo))
        hooks::create("ClientNetworkHandler::handle(DeathInfoPacket)", reinterpret_cast<void*>(a), &hk_deathInfo, &o_deathInfo);
    const uintptr_t cc = sigs::get(sigs::Id::ChatCreateChat), rc = sigs::get(sigs::Id::ChatRunCommand);
    if (!cc || !rc) g_sendStatus = "send functions not found";
    else if (!isFunctionStart(cc)) g_sendStatus = "createChat isn't where expected";
    else { g_sendOk = true; g_sendStatus = "ready"; }
}

bool readReady() { return g_readOk; }
void shutdown() { if (g_modelThread.joinable()) g_modelThread.join(); }
bool signedChat() { return signedChatOn(); }
bool takeSignedNotice() { return g_signedNotice.exchange(false); }
bool sendReady() { return g_sendOk; }

std::vector<Line> linesSince(uint64_t seq) {
    std::lock_guard lock(g_mutex);
    std::vector<Line> v;
    for (const auto& l : g_lines) if (l.seq > seq) v.push_back(l);
    return v;
}
uint64_t lastSeq() { std::lock_guard lock(g_mutex); return g_seq; }

bool showLocal(const std::string& text) {
    if (text.empty() || text.size() > 500 || !sigs::get(sigs::Id::ChatLocalMessage)) return false;
    std::lock_guard lock(g_mutex);
    if (g_localOut.size() >= 5) return false;
    g_localOut.push_back(text);
    return true;
}

Counters counters() { std::lock_guard lock(g_mutex); return { g_seq, c_sent.load(), c_cmds.load(), c_local.load() }; }

bool send(const std::string& text) {
    if (text.empty() || text.size() > 500 || !g_sendOk) return false;
    std::lock_guard lock(g_mutex);
    if (g_outbox.size() >= 5) return false;
    g_outbox.push_back(text);
    return true;
}

void tick(PlayerTick& t) {
    if (t.server() || t.offThread() || !tested()) return;
    const uintptr_t lp = t.actor();
    uintptr_t vt = 0, ci = 0, civt = 0;
    if (!entt::read(lp, vt) || vt != game::info().base + kLocalPlayerVtblRva) return;
    std::string name;
    if (readStr(lp + kPlayerNameOff, name, 64)) { std::lock_guard lock(g_mutex); g_realName = name; }

    // Lines for your own chat only.
    std::string local;
    { std::lock_guard lock(g_mutex); if (!g_localOut.empty()) { local = g_localOut.front(); g_localOut.pop_front(); } }
    if (!local.empty()) {
        if (const uintptr_t fn = sigs::get(sigs::Id::ChatLocalMessage); fn && sehLocal(reinterpret_cast<LocalMessage_t>(fn), reinterpret_cast<void*>(lp), &local) > 0) ++c_local;
        else log::warn("Chat: couldn't show a local line");
    }

    std::string next;
    {
        std::lock_guard lock(g_mutex);
        if (g_outbox.empty() || GetTickCount64() - g_lastSendAt < 1000) return;
        next = g_outbox.front();
    }
    if (!g_sendOk) return;
    if (!entt::read(lp + kClientInstanceOff, ci) || !ci || !entt::read(ci, civt) || civt != game::info().base + kClientInstanceVtblRva) {
        log::warn("Chat: client instance not found; line not sent");
        std::lock_guard lock(g_mutex);
        if (!g_outbox.empty()) g_outbox.pop_front();
        return;
    }
    // Chat lines (not commands) go the way the chat box sends them, so signed chat works too.
    if (next[0] != '/' && sigs::get(sigs::Id::ChatScreenSend)) {
        uintptr_t model = liveModel(ci);
        if (!model && g_modelScan != 1 && (g_modelScan == 0 || GetTickCount64() - g_modelScanAt > 3000)) { startModelSearch(); return; }
        if (!model && g_modelScan == 1) return;            // keep the line until the search is done
        if (model) {
            { std::lock_guard lock(g_mutex); if (!g_outbox.empty()) g_outbox.pop_front(); g_lastSendAt = GetTickCount64(); }
            const int r = sehScreenSend(reinterpret_cast<ScreenSend_t>(sigs::get(sigs::Id::ChatScreenSend)), model, &next);
            if (r < 0) { breakSend("the chat box's send failed"); return; }
            ++c_sent;
            g_sendPath = "the chat box's own send";
            log::info("Chat: sent a chat line the way the chat box does ({} chars, returned {})", next.size(), r);
            return;
        }
        log::info("Chat: no live chat-box model found{}", signedChatOn() ? "" : "; using an old-style chat packet");
    }
    {
        std::lock_guard lock(g_mutex);
        if (!g_outbox.empty()) g_outbox.pop_front();
        g_lastSendAt = GetTickCount64();
    }
    if (next[0] == '/') {
        const int r = sehCommand(reinterpret_cast<RunCommand_t>(sigs::get(sigs::Id::ChatRunCommand)), &next, ci);
        if (r < 0) breakSend("the command call failed");
        else { ++c_cmds; log::info("Chat: ran a command ({} chars)", next.size()); }
        return;
    }
    // Signed chat: an old-style chat packet would be dropped, so don't pretend - say so (once) instead.
    if (signedChatOn()) {
        g_sendPath = "not sent: signed chat";
        log::info("Chat: this session uses signed chat; chat line not sent ({} chars)", next.size());
        if (!g_toldSigned) { g_toldSigned = true; g_signedNotice = true; }
        return;
    }
    uintptr_t sender = 0;
    if (!entt::read(ci + kPacketSenderOff, sender) || !sender) { log::warn("Chat: packet sender not found; line not sent"); return; }
    alignas(16) uint8_t pkt[0x100]{};
    const auto* author = reinterpret_cast<const std::string*>(lp + kPlayerNameOff);
    if (sehCreate(reinterpret_cast<CreateChat_t>(sigs::get(sigs::Id::ChatCreateChat)), pkt, author, &next) < 0) { breakSend("building the chat packet failed"); return; }
    uintptr_t pktVt = 0;
    if (!entt::read(reinterpret_cast<uintptr_t>(pkt), pktVt) || pktVt < game::info().rdataBegin || pktVt >= game::info().rdataEnd) { breakSend("the chat packet doesn't look right"); return; }
    if (sehSendDestroy(sender, pkt) < 0) { breakSend("sending the chat packet failed"); return; }
    ++c_sent;
    g_sendPath = "old-style chat packet";
    log::info("Chat: sent a chat line ({} chars)", next.size());
}

void setCompact(bool on, double windowSec) { g_compact = on; g_compactWindow = windowSec; }
int compactDropped() { return g_dropped; }
void setNick(const std::string& nick) {
    std::lock_guard lock(g_mutex);
    if (nick == g_nick) return;
    g_nick = nick;
}

std::string lastDeathMessage(uint64_t* atMs) {
    std::lock_guard lock(g_mutex);
    if (atMs) *atMs = g_deathAt;
    return g_deathMessage;
}

std::vector<pc::sdk::Item> status() {
    return { { "Chat: reading lines", g_readOk.load(), g_readOk ? "hooked" : "not found" },
             { "Chat: sending chat and commands", g_sendOk.load(), g_sendStatus + (g_sendOk ? " (last line: " + g_sendPath + ")" : "") } };
}

} // namespace pc::sdk::chat
