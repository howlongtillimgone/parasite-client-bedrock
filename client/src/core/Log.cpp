#include "pch.hpp"
#include "core/Log.hpp"
#include "core/Paths.hpp"

#include <cstdio>

std::string toUtf8(std::wstring_view w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string out(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring toWide(std::string_view s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring out(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), n);
    return out;
}

namespace pc::log {
namespace {
    std::mutex g_mutex;
    FILE* g_file = nullptr;
    std::deque<std::string> g_recent;
}

void init() {
    std::lock_guard lock(g_mutex);
    if (g_file) return;
    const auto dir = paths::logsDir();
    const auto cur = dir / L"client.log";
    const auto prev = dir / L"client.prev.log";
    std::error_code ec;
    if (std::filesystem::exists(cur, ec)) {
        std::filesystem::remove(prev, ec);
        std::filesystem::rename(cur, prev, ec);
    }
    g_file = _wfsopen(cur.c_str(), L"w", _SH_DENYWR);
}

void shutdown() {
    std::lock_guard lock(g_mutex);
    if (g_file) { fclose(g_file); g_file = nullptr; }
}

void write(Level level, std::string_view msg) {
    SYSTEMTIME t; GetLocalTime(&t);
    const char* tag = level == Level::Info ? "INFO" : level == Level::Warn ? "WARN" : "ERROR";
    std::string line = std::format("{:02}:{:02}:{:02}.{:03} [{}] {}", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, tag, msg);
    std::lock_guard lock(g_mutex);
    if (g_file) {
        fputs(line.c_str(), g_file);
        fputc('\n', g_file);
        fflush(g_file);
    }
    g_recent.push_back(std::move(line));
    while (g_recent.size() > 400) g_recent.pop_front();
}

std::vector<std::string> recent(size_t maxLines) {
    std::lock_guard lock(g_mutex);
    const size_t n = std::min(maxLines, g_recent.size());
    return { g_recent.end() - (ptrdiff_t)n, g_recent.end() };
}

} // namespace pc::log
