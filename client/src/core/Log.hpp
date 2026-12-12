#pragma once
#include <format>
#include <string>
#include <string_view>
#include <vector>

// Thread-safe file log: data\logs\client.log (the previous run is kept as client.prev.log).
namespace pc::log {
    enum class Level { Info, Warn, Error };

    void init();
    void shutdown();
    void write(Level level, std::string_view msg);
    std::vector<std::string> recent(size_t maxLines = 200);

    template <class... A> void info(std::format_string<A...> f, A&&... a) { write(Level::Info, std::format(f, std::forward<A>(a)...)); }
    template <class... A> void warn(std::format_string<A...> f, A&&... a) { write(Level::Warn, std::format(f, std::forward<A>(a)...)); }
    template <class... A> void error(std::format_string<A...> f, A&&... a) { write(Level::Error, std::format(f, std::forward<A>(a)...)); }
}

// UTF-16 -> UTF-8 helper used across the client.
std::string toUtf8(std::wstring_view w);
std::wstring toWide(std::string_view s);
