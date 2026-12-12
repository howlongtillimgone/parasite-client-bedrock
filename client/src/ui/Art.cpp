#include "pch.hpp"
#include "ui/Art.hpp"
#include "ui/Theme.hpp"
#include "core/Log.hpp"

#include "imgui_internal.h"
#include <wincodec.h>

namespace pc::ui::art {
namespace {

constexpr const wchar_t* kNames[] = { L"EMBLEM", L"SMOKE_BACK", L"SMOKE_FRONT", L"VEINS_LEFT", L"VEINS_RIGHT" };
constexpr int kCount = (int)Image::Count;

struct Decoded { std::vector<uint8_t> rgba; int w = 0, h = 0; };
std::mutex g_mutex;
std::array<Decoded, kCount> g_decoded;          // filled by the loader thread
std::array<ImTextureData*, kCount> g_tex{};     // render thread
std::atomic<bool> g_started{false};
std::atomic<int> g_loaded{0};
std::thread g_loader;

HMODULE self() {
    HMODULE h = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&self), &h);
    return h;
}

bool decode(IWICImagingFactory* f, const void* data, DWORD size, Decoded& out) {
    IWICStream* st = nullptr;
    IWICBitmapDecoder* dec = nullptr;
    IWICBitmapFrameDecode* fr = nullptr;
    IWICFormatConverter* conv = nullptr;
    bool ok = SUCCEEDED(f->CreateStream(&st)) && SUCCEEDED(st->InitializeFromMemory((BYTE*)data, size)) &&
              SUCCEEDED(f->CreateDecoderFromStream(st, nullptr, WICDecodeMetadataCacheOnLoad, &dec)) && SUCCEEDED(dec->GetFrame(0, &fr)) &&
              SUCCEEDED(f->CreateFormatConverter(&conv)) &&
              SUCCEEDED(conv->Initialize(fr, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom));
    UINT w = 0, h = 0;
    if (ok) ok = SUCCEEDED(conv->GetSize(&w, &h)) && w > 0 && h > 0 && w <= 4096 && h <= 4096;
    if (ok) {
        out.rgba.resize((size_t)w * h * 4);
        ok = SUCCEEDED(conv->CopyPixels(nullptr, w * 4, (UINT)out.rgba.size(), out.rgba.data()));
        out.w = (int)w; out.h = (int)h;
    }
    if (conv) conv->Release();
    if (fr) fr->Release();
    if (dec) dec->Release();
    if (st) st->Release();
    return ok;
}

void loader() {
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IWICImagingFactory* f = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) {
        const HMODULE mod = self();
        for (int i = 0; i < kCount; ++i) {
            HRSRC r = FindResourceW(mod, kNames[i], RT_RCDATA);
            HGLOBAL g = r ? LoadResource(mod, r) : nullptr;
            const void* data = g ? LockResource(g) : nullptr;
            Decoded d;
            if (!data || !decode(f, data, SizeofResource(mod, r), d)) { log::warn("Overlay art: couldn't load {}", toUtf8(kNames[i])); continue; }
            std::lock_guard lock(g_mutex);
            g_decoded[(size_t)i] = std::move(d);
        }
        f->Release();
    } else log::warn("Overlay art: the Windows image decoder isn't available; drawing without pictures");
    if (SUCCEEDED(co)) CoUninitialize();
}

uint32_t hash(uint32_t x) { x ^= x >> 16; x *= 0x7feb352d; x ^= x >> 15; x *= 0x846ca68b; x ^= x >> 16; return x; }
float rnd(uint32_t& s) { s = hash(s + 0x9E3779B9u); return (s & 0xFFFFFF) / float(0x1000000); }

// One procedural capillary network per seed: a few short branching paths, in unit space (x 0..1 into the panel,
// y 0..1 along its edge).
struct Branch { std::vector<ImVec2> pts; };
const std::vector<Branch>& network(uint32_t seed) {
    static std::unordered_map<uint32_t, std::vector<Branch>> cache;
    auto it = cache.find(seed);
    if (it != cache.end()) return it->second;
    std::vector<Branch> out;
    uint32_t s = seed * 2654435761u + 1;
    const int roots = 2 + (int)(rnd(s) * 2.f);
    for (int r = 0; r < roots; ++r) {
        Branch b;
        ImVec2 p(0.f, 0.15f + 0.7f * rnd(s));
        float ang = (rnd(s) - 0.5f) * 0.9f;
        b.pts.push_back(p);
        const int n = 5 + (int)(rnd(s) * 4.f);
        for (int k = 0; k < n; ++k) {
            ang += (rnd(s) - 0.5f) * 0.9f;
            ang = std::clamp(ang, -1.2f, 1.2f);
            p.x += std::cos(ang) * 0.045f;
            p.y += std::sin(ang) * 0.09f;
            b.pts.push_back(p);
            if (rnd(s) < 0.28f && k > 1) {   // a twig off this point
                Branch t;
                ImVec2 q = p;
                float a2 = ang + (rnd(s) < 0.5f ? 0.9f : -0.9f);
                t.pts.push_back(q);
                for (int j = 0; j < 3; ++j) { q.x += std::cos(a2) * 0.035f; q.y += std::sin(a2) * 0.07f; t.pts.push_back(q); a2 += (rnd(s) - 0.5f) * 0.6f; }
                out.push_back(std::move(t));
            }
        }
        out.push_back(std::move(b));
    }
    return cache.emplace(seed, std::move(out)).first->second;
}

} // namespace

void init() {
    if (g_started.exchange(true)) return;
    g_loader = std::thread(loader);
}

void frame() {
    for (int i = 0; i < kCount; ++i) {
        if (g_tex[(size_t)i]) continue;
        Decoded d;
        {
            std::lock_guard lock(g_mutex);
            if (g_decoded[(size_t)i].rgba.empty()) continue;
            d = std::move(g_decoded[(size_t)i]);
        }
        auto* t = IM_NEW(ImTextureData)();
        t->Create(ImTextureFormat_RGBA32, d.w, d.h);
        memcpy(t->Pixels, d.rgba.data(), d.rgba.size());
        t->UseColors = true;
        ImGui::RegisterUserTexture(t);
        g_tex[(size_t)i] = t;
        if (++g_loaded == kCount) log::info("Overlay art: {} pictures loaded", kCount);
    }
}

void release() {
    if (g_loader.joinable()) g_loader.join();   // never unload while it's still decoding
    for (auto*& t : g_tex)
        if (t) { IM_DELETE(t); t = nullptr; }
}

bool ready(Image i) { const auto* t = g_tex[(size_t)i]; return t && t->Status == ImTextureStatus_OK; }
int loadedCount() { return g_loaded; }

void smoke(ImDrawList* dl, ImVec2 a, ImVec2 b, float alpha) {
    if (alpha <= 0.01f) return;
    const float w = b.x - a.x, h = b.y - a.y;
    const double t = ImGui::GetTime();
    dl->PushClipRect(a, b, true);
    for (int layer = 0; layer < 2; ++layer) {
        ImTextureData* tex = g_tex[(size_t)(layer == 0 ? Image::SmokeBack : Image::SmokeFront)];
        if (!tex || tex->Status != ImTextureStatus_OK) continue;
        // One copy wider than the rectangle, drifting slowly back and forth inside the extra width (the pictures don't
        // repeat seamlessly, so they're never tiled), the two layers in opposite directions.
        const float iw = std::max(w * 1.4f, h * 1.25f * tex->Width / (float)tex->Height), ih = iw * tex->Height / (float)tex->Width;
        const float spare = (iw - w) * 0.5f;
        const float drift = spare * 0.9f * std::sin((float)t * (layer == 0 ? 0.035f : -0.05f) + layer * 1.7f);
        const float x = a.x - spare + drift;
        const float y = a.y + (h - ih) * (layer == 0 ? 0.35f : 0.75f) + std::sin((float)t * (layer ? 0.21f : 0.17f)) * 6.f;
        const ImU32 col = IM_COL32(255, 255, 255, (int)(255 * alpha * (layer == 0 ? 0.55f : 0.40f)));
        dl->AddImage(tex->GetTexRef(), ImVec2(x, y), ImVec2(x + iw, y + ih), ImVec2(0, 0), ImVec2(1, 1), col);
    }
    dl->PopClipRect();
}

void veins(ImDrawList* dl, ImVec2 a, ImVec2 b, bool left, float growth, float alpha) {
    ImTextureData* tex = g_tex[(size_t)(left ? Image::VeinsLeft : Image::VeinsRight)];
    if (!tex || tex->Status != ImTextureStatus_OK || alpha <= 0.01f || growth <= 0.01f) return;
    const float h = (b.y - a.y) * 1.05f, w = h * tex->Width / (float)tex->Height;
    const float y = a.y + (b.y - a.y - h) * 0.5f;
    const float shown = w * std::clamp(growth, 0.f, 1.f);
    const float pulse = 0.85f + 0.15f * std::sin((float)ImGui::GetTime() * 1.3f + (left ? 0.f : 2.f));
    const ImU32 col = IM_COL32(255, 255, 255, (int)(255 * alpha * pulse));
    if (left) {
        dl->PushClipRect(a, ImVec2(a.x + shown, b.y), true);
        dl->AddImage(tex->GetTexRef(), ImVec2(a.x - w + shown, y), ImVec2(a.x + shown, y + h), ImVec2(0, 0), ImVec2(1, 1), col);
    } else {
        dl->PushClipRect(ImVec2(b.x - shown, a.y), b, true);
        dl->AddImage(tex->GetTexRef(), ImVec2(b.x - shown, y), ImVec2(b.x - shown + w, y + h), ImVec2(0, 0), ImVec2(1, 1), col);
    }
    dl->PopClipRect();
}

void edgeVeins(ImDrawList* dl, ImVec2 a, ImVec2 b, uint32_t seed, float alpha) {
    if (alpha <= 0.01f) return;
    // Every few seconds (offset per item) the capillaries grow out, glow for a moment and fade back.
    const float cycle = 7.f + (hash(seed) % 300) / 100.f;
    const float ph = (float)std::fmod(ImGui::GetTime() + (hash(seed * 7) % 1000) / 100.0, (double)cycle);
    float grow, fade;
    if (ph < 1.2f) { grow = ph / 1.2f; fade = 1.f; }
    else if (ph < 3.2f) { grow = 1.f; fade = 1.f; }
    else if (ph < 4.2f) { grow = 1.f; fade = 1.f - (ph - 3.2f); }
    else return;
    const float W = std::min(28.f, (b.x - a.x) * 0.35f), H = b.y - a.y;
    const float aa = alpha * fade;
    for (const Branch& br : network(seed)) {
        const int n = (int)br.pts.size();
        const int shown = std::max(2, (int)std::ceil(n * grow));
        ImVec2 pts[16];
        int m = 0;
        for (int k = 0; k < shown && k < 16 && k < n; ++k) pts[m++] = ImVec2(a.x + 2.f + br.pts[(size_t)k].x * W * 4.f, a.y + br.pts[(size_t)k].y * H);
        if (m < 2) continue;
        dl->AddPolyline(pts, m, IM_COL32(220, 30, 24, (int)(40 * aa)), 0, 3.f);   // glow
        dl->AddPolyline(pts, m, IM_COL32(150, 14, 12, (int)(190 * aa)), 0, 1.1f);
    }
}

bool emblem(ImDrawList* dl, ImVec2 a, ImVec2 b, float alpha) {
    ImTextureData* tex = g_tex[(size_t)Image::Emblem];
    if (!tex || tex->Status != ImTextureStatus_OK) return false;
    dl->AddImage(tex->GetTexRef(), a, b, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, (int)(255 * alpha)));
    return true;
}

} // namespace pc::ui::art
