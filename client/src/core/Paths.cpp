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

} // namespace pc::paths
