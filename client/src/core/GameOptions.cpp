#include "pch.hpp"
#include "core/GameOptions.hpp"
#include "core/Log.hpp"

#include <fstream>
#include <shlobj.h>

namespace pc::gameoptions {
namespace {
    std::mutex g_mutex;
    std::unordered_map<std::string, std::string> g_values;
    ULONGLONG g_readAt = 0;
    bool g_logged = false;

    std::filesystem::path newestFile() {
        PWSTR appdata = nullptr;
        if (FAILED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appdata))) return {};
        const std::filesystem::path users = std::filesystem::path(appdata) / L"Minecraft Bedrock" / L"Users";
        CoTaskMemFree(appdata);
        std::filesystem::path best;
        std::filesystem::file_time_type bestTime{};
        std::error_code ec;
        for (const auto& u : std::filesystem::directory_iterator(users, ec)) {
            const auto f = u.path() / L"games" / L"com.mojang" / L"minecraftpe" / L"options.txt";
            const auto t = std::filesystem::last_write_time(f, ec);
            if (!ec && (best.empty() || t > bestTime)) { best = f; bestTime = t; }
            ec.clear();
        }
        return best;
    }

    void refreshLocked() {
        const ULONGLONG now = GetTickCount64();
        if (g_readAt && now - g_readAt < 5000) return;
        g_readAt = now;
        const auto path = newestFile();
        std::ifstream f(path);
        if (!f) { if (!g_logged) { log::info("Game options: options.txt not found"); g_logged = true; } return; }
        g_values.clear();
        std::string line;
        while (std::getline(f, line)) {
            const auto c = line.find(':');
            if (c == std::string::npos) continue;
            std::string v = line.substr(c + 1);
            while (!v.empty() && (v.back() == '\r' || v.back() == ' ')) v.pop_back();
            g_values[line.substr(0, c)] = v;
        }
        if (!g_logged) { log::info("Game options: {} values read", g_values.size()); g_logged = true; }
    }
}

std::string value(const char* name) {
    std::lock_guard lock(g_mutex);
    refreshLocked();
    const auto it = g_values.find(name);
    return it == g_values.end() ? std::string() : it->second;
}

int key(const char* action, int def) {
    const std::string v = value(std::format("keyboard_type_0_key.{}", action).c_str());
    if (v.empty()) return def;
    try { return std::stoi(v.substr(0, v.find(','))); } catch (...) { return def; }
}

std::vector<std::string> actionsForKey(int vk) {
    std::vector<std::string> out;
    if (vk <= 0) return out;
    std::lock_guard lock(g_mutex);
    refreshLocked();
    constexpr std::string_view kPrefix = "keyboard_type_0_key.";
    for (const auto& [k, v] : g_values) {
        if (k.rfind(kPrefix, 0) != 0 || v.empty()) continue;
        size_t at = 0;
        while (at < v.size()) {   // "65" or "65,0" style lists
            const size_t end = v.find(',', at);
            int bound = 0;
            try { bound = std::stoi(v.substr(at, end == std::string::npos ? std::string::npos : end - at)); } catch (...) { bound = 0; }
            if (bound == vk) { out.push_back(k.substr(kPrefix.size())); break; }
            if (end == std::string::npos) break;
            at = end + 1;
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

float number(const char* name, float def) {
    const std::string v = value(name);
    if (v.empty()) return def;
    try { return std::stof(v); } catch (...) { return def; }
}

} // namespace pc::gameoptions
