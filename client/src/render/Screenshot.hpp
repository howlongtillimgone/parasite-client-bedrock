#pragma once
#include <cstdint>
#include <dxgiformat.h>
#include <string>

// Converts a mapped backbuffer copy to BGRA and writes a PNG on a worker thread.
namespace pc::screenshot {
    void saveAsync(const uint8_t* pixels, uint32_t width, uint32_t height, uint32_t rowPitch, DXGI_FORMAT format);
    // Same, to a given file (self-test pictures); quiet (no toast).
    void saveAsyncTo(const uint8_t* pixels, uint32_t width, uint32_t height, uint32_t rowPitch, DXGI_FORMAT format, std::wstring file);
    std::string lastSaved();   // file name of the most recent screenshot, for the toast
    double lastSavedAgo();     // seconds since it was saved (-1 if none)
}
