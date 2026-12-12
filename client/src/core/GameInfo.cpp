#include "pch.hpp"
#include "core/GameInfo.hpp"
#include "core/Log.hpp"

#pragma comment(lib, "version.lib")

namespace pc::game {
namespace {
    Info g_info;

    std::string fileVersion(const std::wstring& path) {
        DWORD dummy = 0;
        const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &dummy);
        if (!size) return "unknown";
        std::vector<uint8_t> buf(size);
        if (!GetFileVersionInfoW(path.c_str(), 0, size, buf.data())) return "unknown";
        VS_FIXEDFILEINFO* fi = nullptr; UINT len = 0;
        if (!VerQueryValueW(buf.data(), L"\\", reinterpret_cast<void**>(&fi), &len) || !fi) return "unknown";
        return std::format("{}.{}.{}.{}", HIWORD(fi->dwFileVersionMS), LOWORD(fi->dwFileVersionMS),
                           HIWORD(fi->dwFileVersionLS), LOWORD(fi->dwFileVersionLS));
    }
}

void init() {
    HMODULE exe = GetModuleHandleW(nullptr);
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(exe, path, MAX_PATH);
    g_info.exePath = path;
    g_info.version = fileVersion(path);
    g_info.base = reinterpret_cast<uintptr_t>(exe);

    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(exe);
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(g_info.base + dos->e_lfanew);
    g_info.imageSize = nt->OptionalHeader.SizeOfImage;
    auto* sec = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec) {
        char name[9]{};
        memcpy(name, sec->Name, 8);
        const uintptr_t b = g_info.base + sec->VirtualAddress;
        const uintptr_t e = b + sec->Misc.VirtualSize;
        if (!strcmp(name, ".text")) { g_info.textBegin = b; g_info.textEnd = e; }
        else if (!strcmp(name, ".rdata")) { g_info.rdataBegin = b; g_info.rdataEnd = e; }
        else if (!strcmp(name, ".data")) { g_info.dataBegin = b; g_info.dataEnd = e; }
    }
    log::info("Game: {} version {} base 0x{:X} size 0x{:X}", toUtf8(g_info.exePath), g_info.version, g_info.base, g_info.imageSize);
}

const Info& info() { return g_info; }

} // namespace pc::game
