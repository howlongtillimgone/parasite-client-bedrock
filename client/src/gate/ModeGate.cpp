#include "pch.hpp"
#include <winsock2.h>
#include <ws2tcpip.h>

#include "gate/ModeGate.hpp"
#include "core/Hooks.hpp"
#include "core/Log.hpp"
#include "core/Paths.hpp"

#include <fstream>

#pragma comment(lib, "ntdll.lib")

namespace pc::gate {
namespace {

std::mutex g_mutex;
Stabilizer g_stab{1500};
Signals g_signals;
Snapshot g_snap;
Mode g_mode = Mode::Server;             // read by allows() from any thread
std::atomic<int> g_modeAtomic{0};
std::atomic<ULONGLONG> g_lastEval{0};

// ---- signal 1: open world database (handle scan) -------------------------------------------
std::thread g_dbThread;
std::atomic<bool> g_stop{false};
std::string g_worldId;                  // guarded by g_mutex
std::string g_worldName;
ULONGLONG g_worldSince = 0;             // when the current world's db was first seen
Tri g_dbOpen = Tri::Unknown;
bool g_dbWatchOk = false;

// ---- signal 3: server-join watch (fed by net/Net.cpp from the socket hooks) ------------------
bool g_joinWatchOk = false;
std::atomic<ULONGLONG> g_lastJoinAt{0};
std::string g_lastJoinTarget;           // guarded by g_mutex

// ---- signal 2 + in-world: from the game-data layer -----------------------------------------
bool g_hookClient = false, g_hookServer = false;
std::atomic<ULONGLONG> g_lastClientTick{0}, g_lastServerTick{0}, g_lastPlayersAt{0}, g_leftAt{0}, g_gameJoinAt{0};
std::atomic<int> g_lastPlayers{-1};
std::string g_gameJoinHow;   // guarded by g_mutex

// --- handle scan ---
constexpr ULONG SystemExtendedHandleInformation = 64;
struct HandleEntryEx {
    PVOID Object;
    ULONG_PTR UniqueProcessId;
    ULONG_PTR HandleValue;
    ULONG GrantedAccess;
    USHORT CreatorBackTraceIndex;
    USHORT ObjectTypeIndex;
    ULONG HandleAttributes;
    ULONG Reserved;
};
struct HandleInfoEx {
    ULONG_PTR NumberOfHandles;
    ULONG_PTR Reserved;
    HandleEntryEx Handles[1];
};
using NtQuerySystemInformation_t = NTSTATUS(NTAPI*)(ULONG, PVOID, ULONG, PULONG);

struct DbScan { bool ok = false; std::wstring worldDir; std::wstring worldId; };

DbScan scanOpenWorldDb() {
    DbScan r;
    static auto NtQSI = reinterpret_cast<NtQuerySystemInformation_t>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemInformation"));
    if (!NtQSI) return r;

    // Keep a handle to a file of our own open while the snapshot is taken, so the "File" object type can be
    // learned from it. (It must exist in the snapshot: open first, query second.)
    static USHORT fileType = 0;
    HANDLE probe = INVALID_HANDLE_VALUE;
    if (!fileType)
        probe = CreateFileW(paths::dllPath().c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);

    static std::vector<uint8_t> buf(1 << 20);
    ULONG needed = 0;
    NTSTATUS st = 0;
    for (int tries = 0; tries < 6; ++tries) {
        st = NtQSI(SystemExtendedHandleInformation, buf.data(), (ULONG)buf.size(), &needed);
        if (st == (NTSTATUS)0xC0000004L /*STATUS_INFO_LENGTH_MISMATCH*/) { buf.resize(std::max<size_t>(needed + 65536, buf.size() * 2)); continue; }
        break;
    }
    if (st < 0) { if (probe != INVALID_HANDLE_VALUE) CloseHandle(probe); return r; }
    const auto* info = reinterpret_cast<const HandleInfoEx*>(buf.data());
    const ULONG_PTR pid = GetCurrentProcessId();

    if (!fileType && probe != INVALID_HANDLE_VALUE) {
        for (ULONG_PTR i = 0; i < info->NumberOfHandles; ++i) {
            const auto& h = info->Handles[i];
            if (h.UniqueProcessId == pid && h.HandleValue == (ULONG_PTR)probe) { fileType = h.ObjectTypeIndex; break; }
        }
        if (fileType) log::info("Gate: world-file check ready (file type {})", fileType);
    }
    if (probe != INVALID_HANDLE_VALUE) CloseHandle(probe);
    if (!fileType) return r;   // couldn't learn it this time; retry next poll

    r.ok = true;
    wchar_t path[1024];
    for (ULONG_PTR i = 0; i < info->NumberOfHandles; ++i) {
        const auto& h = info->Handles[i];
        if (h.UniqueProcessId != pid || h.ObjectTypeIndex != fileType) continue;
        const HANDLE hv = (HANDLE)h.HandleValue;
        if (GetFileType(hv) != FILE_TYPE_DISK) continue;
        const DWORD n = GetFinalPathNameByHandleW(hv, path, 1024, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
        if (!n || n >= 1024) continue;
        std::wstring p(path, n);
        std::wstring lower = p;
        std::transform(lower.begin(), lower.end(), lower.begin(), ::towlower);
        const size_t k = lower.find(L"\\minecraftworlds\\");
        if (k == std::wstring::npos) continue;
        const size_t idStart = k + 17;
        const size_t idEnd = lower.find(L'\\', idStart);
        if (idEnd == std::wstring::npos) continue;
        if (lower.compare(idEnd, 4, L"\\db\\") != 0) continue;
        r.worldId = p.substr(idStart, idEnd - idStart);
        r.worldDir = p.substr(0, idEnd);
        break;
    }
    return r;
}

std::string readLevelName(const std::wstring& worldDir) {
    std::wstring dir = worldDir;
    if (dir.rfind(L"\\\\?\\", 0) == 0) dir = dir.substr(4);
    std::ifstream f(std::filesystem::path(dir) / L"levelname.txt", std::ios::binary);
    std::string name;
    if (f) std::getline(f, name);
    return name;
}

void dbThreadMain() {
    while (!g_stop) {
        DbScan scan = scanOpenWorldDb();
        {
            std::lock_guard lock(g_mutex);
            if (g_dbWatchOk != scan.ok) log::info("Gate: world-file check {}", scan.ok ? "working" : "unavailable");
            g_dbWatchOk = scan.ok;
            if (!scan.ok) {
                g_dbOpen = Tri::Unknown;
            } else if (scan.worldId.empty()) {
                if (g_dbOpen == Tri::Yes) log::info("Gate: local world closed");
                g_dbOpen = Tri::No;
                g_worldId.clear();
                g_worldName.clear();
            } else {
                const std::string id = toUtf8(scan.worldId);
                if (id != g_worldId) {
                    g_worldId = id;
                    g_worldName = readLevelName(scan.worldDir);
                    g_worldSince = GetTickCount64();
                    log::info("Gate: local world open: {} ({})", g_worldName, g_worldId);
                }
                g_dbOpen = Tri::Yes;
            }
        }
        for (int i = 0; i < 5 && !g_stop; ++i) Sleep(100);
    }
}

} // namespace

void init() {
    g_stop = false;
    g_dbThread = std::thread(dbThreadMain);
}

void shutdown() {
    g_stop = true;
    if (g_dbThread.joinable()) g_dbThread.join();
}

void update() {
    const ULONGLONG now = GetTickCount64();
    if (now - g_lastEval < 250) return;
    g_lastEval = now;

    std::lock_guard lock(g_mutex);
    Signals s;
    s.worldDbOpen = g_dbOpen;
    s.worldKey = g_dbOpen == Tri::Yes ? g_worldId : std::string{};

    // Everything below is tied to the current world session: it only counts if it happened after this world's
    // files were opened and after you last left a world. Pausing (no ticks) keeps what was seen in this session.
    const bool session = g_dbOpen == Tri::Yes;
    const ULONGLONG since = session ? std::max<ULONGLONG>(g_worldSince, g_leftAt.load() + 1) : g_leftAt.load() + 1;
    const ULONGLONG cTick = g_lastClientTick.load(), sTick = g_lastServerTick.load(), pAt = g_lastPlayersAt.load();
    auto seen = [&](ULONGLONG t) { return t != 0 && (session ? t >= since : now - t < 2000 && t >= since); };

    s.inWorld = !g_hookClient ? Tri::Unknown : seen(cTick) ? Tri::Yes : Tri::No;
    s.inProcessServer = !g_hookServer ? Tri::Unknown : seen(sTick) ? Tri::Yes : Tri::No;
    s.otherPlayers = seen(pAt) ? std::max(0, g_lastPlayers.load() - 1) : -1;

    if (!g_joinWatchOk) s.remoteJoinSeen = Tri::Unknown;
    else {
        const ULONGLONG join = std::max(g_lastJoinAt.load(), g_gameJoinAt.load());
        // A join that happened after this world opened means we are a client of some server.
        s.remoteJoinSeen = (join != 0 && join >= (session ? g_worldSince : 0)) ? Tri::Yes : Tri::No;
    }

    {
        static std::string lastSig;
        const std::string sig = std::format("in world {}, world files {}, in-game server {}, joined server {}, others {}",
            triName(s.inWorld), triName(s.worldDbOpen), triName(s.inProcessServer), triName(s.remoteJoinSeen), s.otherPlayers);
        if (sig != lastSig) { log::info("Gate signals: {}", sig); lastSig = sig; }
    }
    const Decision d = evaluate(s);
    const Mode before = g_mode;
    g_mode = g_stab.update(d, s.worldKey, now);
    g_modeAtomic = (int)g_mode;
    if (g_mode != before) log::info("Gate: mode {} -> {} ({})", modeName(before), modeName(g_mode), g_stab.reason());

    g_signals = s;
    g_snap.signals = s;
    g_snap.mode = g_mode;
    g_snap.reason = g_stab.reason();
    g_snap.dbWatchOk = g_dbWatchOk;
    g_snap.joinWatchOk = g_joinWatchOk;
    g_snap.worldId = g_worldId;
    g_snap.worldName = g_worldName;
    g_snap.lastJoinTarget = g_lastJoinTarget;
    const ULONGLONG join = g_lastJoinAt.load();
    g_snap.lastJoinAgoSec = join ? (now - join) / 1000.0 : -1.0;
    auto ago = [&](ULONGLONG t) { return t ? std::format("{:.1f} s ago", (now - t) / 1000.0) : std::string("never"); };
    g_snap.serverDetail = !g_hookServer ? "server tick hook missing for this game version" :
        std::format("last in-game server tick {}; {} player(s) there", ago(sTick), g_lastPlayers.load());
    g_snap.inWorldDetail = !g_hookClient ? "player tick hook missing for this game version" : std::format("last player tick {}", ago(cTick));
    if (g_gameJoinAt.load() && g_snap.lastJoinTarget.empty()) g_snap.lastJoinTarget = g_gameJoinHow;
}

Mode mode() { return (Mode)g_modeAtomic.load(); }

bool allows(Scope scope) { return pc::gate::allows(mode(), scope); }

Snapshot snapshot() {
    std::lock_guard lock(g_mutex);
    return g_snap;
}

void setJoinWatch(bool ok) {
    std::lock_guard lock(g_mutex);
    g_joinWatchOk = ok;
    if (!ok) log::warn("Gate: server-join watch unavailable; mode stays SERVER");
}

void reportRakNetJoin(const std::string& target) {
    g_lastJoinAt = GetTickCount64();
    g_modeAtomic = (int)Mode::Server;
    std::lock_guard lock(g_mutex);
    if (target != g_lastJoinTarget) log::info("Gate: server join seen -> {}", target);
    g_lastJoinTarget = target;
}

void setGameDataHooks(bool clientTick, bool serverTick) {
    std::lock_guard lock(g_mutex);
    g_hookClient = clientTick;
    g_hookServer = serverTick;
}

void reportClientTick() { g_lastClientTick = GetTickCount64(); }
void reportServerLevelTick() { g_lastServerTick = GetTickCount64(); }
void reportServerPlayers(int count) { g_lastPlayers = count; g_lastPlayersAt = GetTickCount64(); }

void reportLeftWorld() {
    g_leftAt = GetTickCount64();
    g_modeAtomic = (int)Mode::Server;     // drop at once; update() confirms on its next pass
    g_lastEval = 0;
}

void reportJoin(const std::string& how) {
    g_gameJoinAt = GetTickCount64();
    g_modeAtomic = (int)Mode::Server;
    g_lastEval = 0;
    std::lock_guard lock(g_mutex);
    g_gameJoinHow = how;
    log::info("Gate: {}", how);
}

} // namespace pc::gate
