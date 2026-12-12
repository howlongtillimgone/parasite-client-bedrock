#pragma once
#include <filesystem>
#include <windows.h>

// Where the client keeps its data (config, logs, screenshots).
// The launcher copies the DLL to BedrockClient\data\runtime\, so data = that folder's parent.
namespace pc::paths {
    void init(HMODULE self);
    const std::filesystem::path& dllPath();
    const std::filesystem::path& dataDir();
    std::filesystem::path logsDir();
    std::filesystem::path screenshotsDir();
    std::filesystem::path configFile();
}
