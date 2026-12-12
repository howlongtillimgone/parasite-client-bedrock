#include "pch.hpp"
#include "core/Paths.hpp"

namespace fs = std::filesystem;

namespace pc::paths {
namespace {
    fs::path g_dll;
    fs::path g_data;

    fs::path findDataDir(const fs::path& dll) {
        std::error_code ec;
        const fs::path dir = dll.parent_path();
        // Normal case: injected from BedrockClient\data\runtime\.
        if (_wcsicmp(dir.filename().c_str(), L"runtime") == 0)
            return dir.parent_path();
        // Injected straight from the build folder: walk up to the solution root.
        fs::path p = dir;
        for (int i = 0; i < 5 && !p.empty(); ++i) {
            if (fs::exists(p / L"ParasiteClient.slnx", ec))
                return p / L"data";
            if (p == p.parent_path()) break;
            p = p.parent_path();
        }
        // Last resort.
        wchar_t buf[MAX_PATH]{};
        if (GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH))
            return fs::path(buf) / L"ParasiteClient";
        return dir / L"data";
    }
}

void init(HMODULE self) {
    wchar_t buf[MAX_PATH]{};
    GetModuleFileNameW(self, buf, MAX_PATH);
    g_dll = buf;
    g_data = findDataDir(g_dll);
    std::error_code ec;
    fs::create_directories(g_data, ec);
    fs::create_directories(logsDir(), ec);
    fs::create_directories(screenshotsDir(), ec);
}

const fs::path& dllPath() { return g_dll; }
const fs::path& dataDir() { return g_data; }
fs::path logsDir() { return g_data / L"logs"; }
fs::path screenshotsDir() { return g_data / L"screenshots"; }
fs::path configFile() { return g_data / L"config.json"; }

namespace {
    std::mutex g_asideMutex;
    std::vector<std::wstring> g_aside;
}

std::wstring setAside(const fs::path& file) {
    SYSTEMTIME t{};
    GetLocalTime(&t);
    const std::wstring stamp = std::format(L"{:04}{:02}{:02}-{:02}{:02}{:02}", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    std::error_code ec;
    for (int n = 0; n < 10; ++n) {
        const std::wstring name = file.stem().wstring() + L".unreadable-" + stamp + (n ? std::format(L"-{}", n) : L"") + file.extension().wstring();
        const fs::path to = file.parent_path() / name;
        if (fs::exists(to, ec)) continue;
        fs::rename(file, to, ec);
        if (ec) { ec.clear(); fs::copy_file(file, to, ec); }   // e.g. open in an editor: keep a copy instead
        if (ec) return {};
        std::lock_guard lock(g_asideMutex);
        g_aside.push_back(name);
        return name;
    }
    return {};
}

std::vector<std::wstring> takeSetAside() {
    std::lock_guard lock(g_asideMutex);
    return std::exchange(g_aside, {});
}

} // namespace pc::paths
