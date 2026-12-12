#pragma once
#include <filesystem>
#include <string>
#include <vector>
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

    // A data file that exists but can't be read: moved to "<name>.unreadable-<date>-<time><ext>" in the same folder, so
    // the next save can't overwrite what was in it. Returns the new file name, or "" if it couldn't be moved or copied
    // (then the caller must not save over it).
    std::wstring setAside(const std::filesystem::path& file);
    // The file names setAside kept since the last call (for a toast once you're in a world).
    std::vector<std::wstring> takeSetAside();
}
