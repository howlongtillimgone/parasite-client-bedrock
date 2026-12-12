#include "pch.hpp"
#include "render/Screenshot.hpp"
#include "core/Log.hpp"
#include "core/Paths.hpp"

#include <wincodec.h>
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

namespace pc::screenshot {
namespace {
    std::mutex g_mutex;
    std::string g_last;
    ULONGLONG g_lastAt = 0;

    float halfToFloat(uint16_t h) {
        const uint32_t s = (h >> 15) & 1, e = (h >> 10) & 0x1F, m = h & 0x3FF;
        float v;
        if (e == 0) v = std::ldexp((float)m, -24);
        else if (e == 31) v = m ? 0.f : 65504.f;
        else v = std::ldexp((float)(m | 0x400), (int)e - 25);
        return s ? -v : v;
    }
    uint8_t toByte(float f) { return (uint8_t)std::clamp(f * 255.f + 0.5f, 0.f, 255.f); }

    bool convert(const uint8_t* src, uint32_t w, uint32_t h, uint32_t pitch, DXGI_FORMAT fmt, std::vector<uint8_t>& out) {
        out.resize((size_t)w * h * 4);
        for (uint32_t y = 0; y < h; ++y) {
            const uint8_t* row = src + (size_t)y * pitch;
            uint8_t* o = out.data() + (size_t)y * w * 4;
            for (uint32_t x = 0; x < w; ++x, o += 4) {
                switch (fmt) {
                case DXGI_FORMAT_R8G8B8A8_UNORM:
                case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: {
                    const uint8_t* p = row + x * 4; o[0] = p[2]; o[1] = p[1]; o[2] = p[0]; o[3] = 255; break;
                }
                case DXGI_FORMAT_B8G8R8A8_UNORM:
                case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: {
                    const uint8_t* p = row + x * 4; o[0] = p[0]; o[1] = p[1]; o[2] = p[2]; o[3] = 255; break;
                }
                case DXGI_FORMAT_R10G10B10A2_UNORM: {
                    uint32_t v; memcpy(&v, row + x * 4, 4);
                    o[2] = (uint8_t)(((v >> 0) & 0x3FF) >> 2);
                    o[1] = (uint8_t)(((v >> 10) & 0x3FF) >> 2);
                    o[0] = (uint8_t)(((v >> 20) & 0x3FF) >> 2);
                    o[3] = 255; break;
                }
                case DXGI_FORMAT_R16G16B16A16_FLOAT: {
                    uint16_t p[4]; memcpy(p, row + x * 8, 8);
                    o[2] = toByte(halfToFloat(p[0])); o[1] = toByte(halfToFloat(p[1])); o[0] = toByte(halfToFloat(p[2])); o[3] = 255; break;
                }
                default:
                    return false;
                }
            }
        }
        return true;
    }

    bool writePng(const std::filesystem::path& file, const std::vector<uint8_t>& bgra, uint32_t w, uint32_t h) {
        const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        bool ok = false;
        IWICImagingFactory* f = nullptr;
        IWICStream* stream = nullptr;
        IWICBitmapEncoder* enc = nullptr;
        IWICBitmapFrameEncode* frame = nullptr;
        do {
            if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) break;
            if (FAILED(f->CreateStream(&stream))) break;
            if (FAILED(stream->InitializeFromFilename(file.c_str(), GENERIC_WRITE))) break;
            if (FAILED(f->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc))) break;
            if (FAILED(enc->Initialize(stream, WICBitmapEncoderNoCache))) break;
            if (FAILED(enc->CreateNewFrame(&frame, nullptr))) break;
            if (FAILED(frame->Initialize(nullptr))) break;
            if (FAILED(frame->SetSize(w, h))) break;
            WICPixelFormatGUID pf = GUID_WICPixelFormat32bppBGRA;
            if (FAILED(frame->SetPixelFormat(&pf))) break;
            if (FAILED(frame->WritePixels(h, w * 4, (UINT)bgra.size(), const_cast<BYTE*>(bgra.data())))) break;
            if (FAILED(frame->Commit())) break;
            if (FAILED(enc->Commit())) break;
            ok = true;
        } while (false);
        if (frame) frame->Release();
        if (enc) enc->Release();
        if (stream) stream->Release();
        if (f) f->Release();
        if (SUCCEEDED(co)) CoUninitialize();
        return ok;
    }
}

void saveAsyncTo(const uint8_t* pixels, uint32_t width, uint32_t height, uint32_t rowPitch, DXGI_FORMAT format, std::wstring file) {
    auto bgra = std::make_shared<std::vector<uint8_t>>();
    if (!convert(pixels, width, height, rowPitch, format, *bgra)) return;
    std::thread([bgra, file, width, height] { writePng(file, *bgra, width, height); }).detach();
}

void saveAsync(const uint8_t* pixels, uint32_t width, uint32_t height, uint32_t rowPitch, DXGI_FORMAT format) {
    auto bgra = std::make_shared<std::vector<uint8_t>>();
    if (!convert(pixels, width, height, rowPitch, format, *bgra)) {
        log::warn("Screenshot: backbuffer format {} not supported", (int)format);
        return;
    }
    SYSTEMTIME t; GetLocalTime(&t);
    const std::wstring name = std::format(L"Parasite {:04}-{:02}-{:02} {:02}.{:02}.{:02}.{:03}.png", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    const auto file = paths::screenshotsDir() / name;
    std::thread([bgra, file, width, height, name] {
        if (writePng(file, *bgra, width, height)) {
            log::info("Screenshot saved: {}", toUtf8(name));
            std::lock_guard lock(g_mutex);
            g_last = toUtf8(name);
            g_lastAt = GetTickCount64();
        } else {
            log::warn("Screenshot: PNG write failed");
        }
    }).detach();
}

std::string lastSaved() { std::lock_guard lock(g_mutex); return g_last; }
double lastSavedAgo() { std::lock_guard lock(g_mutex); return g_lastAt ? (GetTickCount64() - g_lastAt) / 1000.0 : -1.0; }

} // namespace pc::screenshot
