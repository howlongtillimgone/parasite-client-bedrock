#include "pch.hpp"
#include <winsock2.h>
#include <ws2tcpip.h>

#include "net/Net.hpp"
#include "core/Hooks.hpp"
#include "core/Log.hpp"
#include "gate/ModeGate.hpp"

namespace pc::net {
namespace {

using sendto_t = int(WSAAPI*)(SOCKET, const char*, int, int, const sockaddr*, int);
using WSASendTo_t = int(WSAAPI*)(SOCKET, LPWSABUF, DWORD, LPDWORD, DWORD, const sockaddr*, int, LPWSAOVERLAPPED, LPWSAOVERLAPPED_COMPLETION_ROUTINE);
using recvfrom_t = int(WSAAPI*)(SOCKET, char*, int, int, sockaddr*, int*);
using WSARecvFrom_t = int(WSAAPI*)(SOCKET, LPWSABUF, DWORD, LPDWORD, LPDWORD, sockaddr*, LPINT, LPWSAOVERLAPPED, LPWSAOVERLAPPED_COMPLETION_ROUTINE);
sendto_t o_sendto = nullptr;
WSASendTo_t o_WSASendTo = nullptr;
recvfrom_t o_recvfrom = nullptr;
WSARecvFrom_t o_WSARecvFrom = nullptr;
using getaddrinfo_t = INT(WSAAPI*)(PCSTR, PCSTR, const ADDRINFOA*, PADDRINFOA*);
using GetAddrInfoW_t = INT(WSAAPI*)(PCWSTR, PCWSTR, const ADDRINFOW*, PADDRINFOW*);
getaddrinfo_t o_getaddrinfo = nullptr;
GetAddrInfoW_t o_GetAddrInfoW = nullptr;

constexpr uint8_t kMagic[16] = { 0x00, 0xFF, 0xFF, 0x00, 0xFE, 0xFE, 0xFE, 0xFE, 0xFD, 0xFD, 0xFD, 0xFD, 0x12, 0x34, 0x56, 0x78 };

std::mutex g_mutex;
std::string g_server, g_host, g_name;
int g_port = 0;
std::unordered_map<std::string, std::string> g_names;   // address -> the name the game looked up (under g_mutex)
sockaddr_storage g_serverAddr{};
int g_serverAddrLen = 0;
ULONGLONG g_lastIn = 0, g_lastOut = 0;
int g_ping = -1;
struct PingSent { int64_t stamp; LARGE_INTEGER at; };
std::array<PingSent, 16> g_pings{};
int g_pingNext = 0;
ULONGLONG g_weDisconnectedAt = 0, g_theyDisconnectedAt = 0;
LARGE_INTEGER g_qpf{};
std::atomic<bool> g_seenRecv{false}, g_seenWsaRecv{false}, g_seenOverlapped{false};

std::string addrToString(const sockaddr* a, int len, std::string* host = nullptr, int* port = nullptr) {
    if (!a) return "?";
    char h[INET6_ADDRSTRLEN]{};
    if (a->sa_family == AF_INET && len >= (int)sizeof(sockaddr_in)) {
        auto* in = reinterpret_cast<const sockaddr_in*>(a);
        inet_ntop(AF_INET, &in->sin_addr, h, sizeof(h));
        if (host) *host = h;
        if (port) *port = ntohs(in->sin_port);
        return std::format("{}:{}", h, ntohs(in->sin_port));
    }
    if (a->sa_family == AF_INET6 && len >= (int)sizeof(sockaddr_in6)) {
        auto* in6 = reinterpret_cast<const sockaddr_in6*>(a);
        inet_ntop(AF_INET6, &in6->sin6_addr, h, sizeof(h));
        if (host) *host = h;
        if (port) *port = ntohs(in6->sin6_port);
        return std::format("[{}]:{}", h, ntohs(in6->sin6_port));
    }
    return "?";
}

// Remembers which name each looked-up address belongs to (names that are already addresses are skipped).
template <class AI>
void rememberNames(const std::string& node, const AI* list) {
    if (node.empty() || node.size() > 253) return;
    std::string lower = node;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    std::lock_guard lock(g_mutex);
    if (g_names.size() > 512) g_names.clear();
    for (const AI* ai = list; ai; ai = ai->ai_next) {
        std::string host;
        addrToString(ai->ai_addr, (int)ai->ai_addrlen, &host);
        if (!host.empty() && host != "?" && host != lower) g_names[host] = lower;
    }
}

bool sameAsServer(const sockaddr* a, int len) {
    if (!a || !g_serverAddrLen || len < 2 || a->sa_family != g_serverAddr.ss_family) return false;
    if (a->sa_family == AF_INET) {
        auto* x = reinterpret_cast<const sockaddr_in*>(a); auto* y = reinterpret_cast<const sockaddr_in*>(&g_serverAddr);
        return x->sin_port == y->sin_port && x->sin_addr.s_addr == y->sin_addr.s_addr;
    }
    if (a->sa_family == AF_INET6) {
        auto* x = reinterpret_cast<const sockaddr_in6*>(a); auto* y = reinterpret_cast<const sockaddr_in6*>(&g_serverAddr);
        return x->sin6_port == y->sin6_port && memcmp(&x->sin6_addr, &y->sin6_addr, 16) == 0;
    }
    return false;
}

int64_t be64(const uint8_t* p) { int64_t v = 0; for (int i = 0; i < 8; ++i) v = (v << 8) | p[i]; return v; }

// Walks the frames of a RakNet datagram and calls f(payload, len) for each complete (unsplit) one.
template <class F>
void forEachFrame(const uint8_t* b, size_t n, F&& f) {
    if (n < 4 || !(b[0] & 0x80) || (b[0] & 0x40) || (b[0] & 0x20)) return;   // not a frame set (ACK/NAK)
    size_t i = 4;
    while (i + 3 <= n) {
        const uint8_t flags = b[i];
        const int rel = flags >> 5;
        const bool split = (flags & 0x10) != 0;
        const size_t len = ((size_t(b[i + 1]) << 8 | b[i + 2]) + 7) / 8;
        i += 3;
        if (rel == 2 || rel == 3 || rel == 4 || rel == 6 || rel == 7) i += 3;
        if (rel == 1 || rel == 4) i += 3;
        if (rel == 1 || rel == 3 || rel == 4 || rel == 7) i += 4;
        if (split) i += 10;
        if (i + len > n || len == 0) return;
        if (!split) f(b + i, len);
        i += len;
    }
}

void outgoing(const char* buf, size_t len, const sockaddr* to, int tolen) {
    if (!buf || !len) return;
    const auto* b = reinterpret_cast<const uint8_t*>(buf);
    // Joining a server: RakNet Open Connection Request 1/2.
    if (len >= 17 && (b[0] == 0x05 || b[0] == 0x07) && memcmp(b + 1, kMagic, 16) == 0) {
        std::string host; int port = 0;
        const std::string target = addrToString(to, tolen, &host, &port);
        {
            std::lock_guard lock(g_mutex);
            if (to && tolen > 0 && tolen <= (int)sizeof(g_serverAddr)) { memcpy(&g_serverAddr, to, tolen); g_serverAddrLen = tolen; }
            g_server = target; g_host = host; g_port = port;
            const auto it = g_names.find(host);
            g_name = it != g_names.end() ? it->second : std::string();
            g_ping = -1; g_theyDisconnectedAt = 0; g_weDisconnectedAt = 0;
        }
        gate::reportRakNetJoin(target);
        {
            std::lock_guard lock(g_mutex);
            if (!g_name.empty()) log::info("Net: server {} is {}", target, g_name);
        }
        return;
    }
    std::lock_guard lock(g_mutex);
    if (!sameAsServer(to, tolen)) return;
    g_lastOut = GetTickCount64();
    forEachFrame(b, len, [&](const uint8_t* p, size_t n) {
        if (p[0] == 0x00 && n >= 9) {                         // ConnectedPing: remember when we sent it
            LARGE_INTEGER now; QueryPerformanceCounter(&now);
            g_pings[g_pingNext] = { be64(p + 1), now };
            g_pingNext = (g_pingNext + 1) % (int)g_pings.size();
        } else if (p[0] == 0x15) {                            // we said goodbye (you left)
            g_weDisconnectedAt = GetTickCount64();
        }
    });
}

void incoming(const char* buf, size_t len, const sockaddr* from, int fromlen) {
    if (!buf || !len) return;
    std::lock_guard lock(g_mutex);
    if (!sameAsServer(from, fromlen)) return;
    g_lastIn = GetTickCount64();
    forEachFrame(reinterpret_cast<const uint8_t*>(buf), len, [&](const uint8_t* p, size_t n) {
        if (p[0] == 0x03 && n >= 17) {                        // ConnectedPong echoes our ping time
            const int64_t stamp = be64(p + 1);
            for (auto& s : g_pings) {
                if (s.at.QuadPart && s.stamp == stamp) {
                    LARGE_INTEGER now; QueryPerformanceCounter(&now);
                    g_ping = (int)((now.QuadPart - s.at.QuadPart) * 1000 / g_qpf.QuadPart);
                    s.at.QuadPart = 0;
                    break;
                }
            }
        } else if (p[0] == 0x15) {                            // the server closed the connection
            const ULONGLONG now = GetTickCount64();
            if (now - g_weDisconnectedAt > 3000) { g_theyDisconnectedAt = now; log::info("Net: the server closed the connection"); }
        }
    });
}

int WSAAPI hk_sendto(SOCKET s, const char* buf, int len, int flags, const sockaddr* to, int tolen) {
    if (len > 0) outgoing(buf, (size_t)len, to, tolen);
    return o_sendto(s, buf, len, flags, to, tolen);
}

int WSAAPI hk_WSASendTo(SOCKET s, LPWSABUF bufs, DWORD count, LPDWORD sent, DWORD flags, const sockaddr* to, int tolen,
                        LPWSAOVERLAPPED ov, LPWSAOVERLAPPED_COMPLETION_ROUTINE cr) {
    if (bufs && count > 0) outgoing(bufs[0].buf, bufs[0].len, to, tolen);
    return o_WSASendTo(s, bufs, count, sent, flags, to, tolen, ov, cr);
}

int WSAAPI hk_recvfrom(SOCKET s, char* buf, int len, int flags, sockaddr* from, int* fromlen) {
    const int r = o_recvfrom(s, buf, len, flags, from, fromlen);
    if (!g_seenRecv.exchange(true)) log::info("Net: the game receives with recvfrom");
    if (r > 0 && from && fromlen) incoming(buf, (size_t)r, from, *fromlen);
    return r;
}

int WSAAPI hk_WSARecvFrom(SOCKET s, LPWSABUF bufs, DWORD count, LPDWORD recvd, LPDWORD flags, sockaddr* from, LPINT fromlen,
                          LPWSAOVERLAPPED ov, LPWSAOVERLAPPED_COMPLETION_ROUTINE cr) {
    const int r = o_WSARecvFrom(s, bufs, count, recvd, flags, from, fromlen, ov, cr);
    if (!g_seenWsaRecv.exchange(true)) log::info("Net: the game receives with WSARecvFrom");
    if (r == 0 && recvd && *recvd > 0 && bufs && count > 0 && from && fromlen) incoming(bufs[0].buf, *recvd, from, *fromlen);
    else if (r == SOCKET_ERROR && ov && !g_seenOverlapped.exchange(true)) log::info("Net: receives complete later (overlapped); ping may be unavailable");
    return r;
}

INT WSAAPI hk_getaddrinfo(PCSTR node, PCSTR service, const ADDRINFOA* hints, PADDRINFOA* result) {
    const INT r = o_getaddrinfo(node, service, hints, result);
    if (r == 0 && node && result && *result) rememberNames(std::string(node), *result);
    return r;
}

INT WSAAPI hk_GetAddrInfoW(PCWSTR node, PCWSTR service, const ADDRINFOW* hints, PADDRINFOW* result) {
    const INT r = o_GetAddrInfoW(node, service, hints, result);
    if (r == 0 && node && result && *result) rememberNames(toUtf8(node), *result);
    return r;
}

} // namespace

void init() {
    QueryPerformanceFrequency(&g_qpf);
    HMODULE ws2 = GetModuleHandleW(L"ws2_32.dll");
    if (!ws2) ws2 = LoadLibraryW(L"ws2_32.dll");
    bool ok = ws2 != nullptr;
    auto fn = [ws2](const char* n) { return reinterpret_cast<void*>(GetProcAddress(ws2, n)); };
    if (ok) ok &= hooks::create("ws2_32!sendto", fn("sendto"), &hk_sendto, &o_sendto);
    if (ok) ok &= hooks::create("ws2_32!WSASendTo", fn("WSASendTo"), &hk_WSASendTo, &o_WSASendTo);
    gate::setJoinWatch(ok);   // the join signal only needs the send side
    if (ws2) {
        hooks::create("ws2_32!recvfrom", fn("recvfrom"), &hk_recvfrom, &o_recvfrom);
        hooks::create("ws2_32!WSARecvFrom", fn("WSARecvFrom"), &hk_WSARecvFrom, &o_WSARecvFrom);
        // Server names for the server rules (the game uses getaddrinfo; GetAddrInfoW just in case).
        hooks::create("ws2_32!getaddrinfo", fn("getaddrinfo"), &hk_getaddrinfo, &o_getaddrinfo);
        hooks::create("ws2_32!GetAddrInfoW", fn("GetAddrInfoW"), &hk_GetAddrInfoW, &o_GetAddrInfoW);
    }
}

Info info() {
    std::lock_guard lock(g_mutex);
    Info i;
    const ULONGLONG now = GetTickCount64();
    i.server = g_server;
    i.host = g_host;
    i.name = g_name;
    i.port = g_port;
    i.lastPacketAgoSec = g_lastIn ? (now - g_lastIn) / 1000.0 : -1.0;
    const bool weLeft = g_weDisconnectedAt && g_weDisconnectedAt + 1000 >= g_lastIn;   // our goodbye came after the last packet
    i.connected = g_lastIn && now - g_lastIn < 5000 && !g_theyDisconnectedAt && !weLeft;
    i.pingMs = i.connected ? g_ping : -1;
    // The server closed the connection, or went silent for 10 s without us leaving.
    ULONGLONG lost = g_theyDisconnectedAt;
    if (!lost && !weLeft && g_lastIn && g_lastOut && now - g_lastIn > 10000 && g_lastOut > g_lastIn) lost = g_lastIn + 10000;
    i.serverDisconnectedUs = lost != 0;
    i.disconnectAgoSec = lost ? (now - lost) / 1000.0 : -1.0;
    return i;
}

void clearDisconnect() {
    std::lock_guard lock(g_mutex);
    g_theyDisconnectedAt = 0;
    g_lastIn = 0;   // stops the silence check until traffic flows again
}

} // namespace pc::net
