#pragma once
#include <cstdint>
#include <string>

// Facts about the running game image.
namespace pc::game {
    struct Info {
        std::wstring exePath;
        std::string version;        // e.g. "1.26.71.1"
        uintptr_t base = 0;
        size_t imageSize = 0;
        uintptr_t textBegin = 0, textEnd = 0;
        uintptr_t rdataBegin = 0, rdataEnd = 0;
        uintptr_t dataBegin = 0, dataEnd = 0;
    };
    void init();
    const Info& info();
}
