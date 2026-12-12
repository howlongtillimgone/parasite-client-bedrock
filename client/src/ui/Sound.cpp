#include "pch.hpp"
#include "ui/Sound.hpp"
#include "ui/Theme.hpp"
#include "core/Log.hpp"
#include "input/Input.hpp"

#include <xaudio2.h>

namespace pc::ui::sound {
namespace {

constexpr int kRate = 44100;
constexpr int kVoices = 10;
constexpr float kPi = 3.14159265f;

std::array<std::vector<float>, (size_t)Sfx::Count> g_clips;
std::mutex g_mutex;
HMODULE g_dll = nullptr;
IXAudio2* g_engine = nullptr;
IXAudio2MasteringVoice* g_master = nullptr;
std::array<IXAudio2SourceVoice*, kVoices> g_voices{};
int g_next = 0;
std::atomic<bool> g_ready{false};
std::atomic<uint64_t> g_played{0};
std::thread g_thread;

// ---- the sounds, made in code ----
float noise(uint32_t& s) { s = s * 1664525u + 1013904223u; return ((s >> 8) & 0xFFFF) / 32768.f - 1.f; }

std::vector<float> make(float seconds, const std::function<float(float t, float T, uint32_t& seed)>& f) {
    std::vector<float> v((size_t)(seconds * kRate));
    uint32_t seed = 12345;
    float peak = 0.001f;
    for (size_t i = 0; i < v.size(); ++i) { v[i] = f(i / (float)kRate, seconds, seed); peak = std::max(peak, std::fabs(v[i])); }
    for (float& x : v) x *= 0.8f / peak;
    const size_t fade = std::min<size_t>(v.size(), 64);
    for (size_t i = 0; i < fade; ++i) v[v.size() - 1 - i] *= i / (float)fade;   // no click at the end
    return v;
}

// A whoosh: noise through a sweeping one-pole low-pass, swelling and fading.
std::vector<float> whoosh(float from, float to, float T) {
    float lp = 0.f, lp2 = 0.f;
    return make(T, [=](float t, float tt, uint32_t& s) mutable {
        const float k = t / tt;
        const float cut = from + (to - from) * k;
        const float a = 1.f - std::exp(-2.f * kPi * cut / kRate);
        lp += a * (noise(s) - lp);
        lp2 += a * (lp - lp2);
        const float env = std::pow(std::sin(kPi * k), 1.6f);
        return lp2 * env;
    });
}

void build() {
    using S = Sfx;
    auto& c = g_clips;
    c[(size_t)S::On] = make(0.045f, [](float t, float, uint32_t& s) { return noise(s) * 0.35f * std::exp(-t * 240.f) + std::sin(2 * kPi * 1900.f * t) * std::exp(-t * 120.f); });
    c[(size_t)S::Off] = make(0.045f, [](float t, float, uint32_t& s) { return noise(s) * 0.30f * std::exp(-t * 260.f) + std::sin(2 * kPi * 1150.f * t) * std::exp(-t * 130.f); });
    c[(size_t)S::Tick] = make(0.02f, [](float t, float, uint32_t&) { return std::sin(2 * kPi * 3000.f * t) * std::exp(-t * 380.f); });
    c[(size_t)S::Snap] = make(0.025f, [](float t, float, uint32_t&) { return std::sin(2 * kPi * 2200.f * t) * std::exp(-t * 300.f) + 0.4f * std::sin(2 * kPi * 4400.f * t) * std::exp(-t * 500.f); });
    c[(size_t)S::Open] = whoosh(350.f, 3600.f, 0.32f);
    c[(size_t)S::Close] = whoosh(3200.f, 300.f, 0.28f);
    c[(size_t)S::Hit] = make(1.3f, [](float t, float, uint32_t& s) {
        const float f = 40.f + 32.f * std::exp(-t * 5.f);   // a low boom that drops
        static float ph = 0.f;
        ph += 2 * kPi * f / kRate;
        return std::sin(ph) * std::exp(-t * 2.6f) + noise(s) * 0.5f * std::exp(-t * 28.f) + 0.35f * std::sin(2 * kPi * 110.f * t) * std::exp(-t * 6.f);
    });
    c[(size_t)S::Chime] = make(0.5f, [](float t, float, uint32_t&) {
        const float att = std::min(1.f, t / 0.006f);
        return att * std::exp(-t * 7.f) * (std::sin(2 * kPi * 880.f * t) + 0.6f * std::sin(2 * kPi * 1320.f * t) + 0.25f * std::sin(2 * kPi * 1760.f * t));
    });
}

void start() {
    build();
    g_dll = LoadLibraryW(L"xaudio2_9.dll");
    using Create_t = HRESULT(WINAPI*)(IXAudio2**, UINT32, UINT32);
    auto create = g_dll ? reinterpret_cast<Create_t>(GetProcAddress(g_dll, "XAudio2Create")) : nullptr;
    std::lock_guard lock(g_mutex);
    if (!create || FAILED(create(&g_engine, 0, 1 /* default processor */)) || !g_engine) { log::warn("Sound: XAudio2 isn't available; no sound effects"); return; }
    if (FAILED(g_engine->CreateMasteringVoice(&g_master))) { log::warn("Sound: no audio device; no sound effects"); g_engine->Release(); g_engine = nullptr; return; }
    WAVEFORMATEX wf{};
    wf.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    wf.nChannels = 1;
    wf.nSamplesPerSec = kRate;
    wf.wBitsPerSample = 32;
    wf.nBlockAlign = 4;
    wf.nAvgBytesPerSec = kRate * 4;
    for (auto& v : g_voices) if (FAILED(g_engine->CreateSourceVoice(&v, &wf))) v = nullptr;
    g_ready = true;
    log::info("Sound: ready ({} effects)", (int)Sfx::Count);
}

} // namespace

void init() {
    if (g_thread.joinable() || g_ready) return;
    g_thread = std::thread(start);
}

bool ready() { return g_ready; }
uint64_t played() { return g_played; }

void play(Sfx s, float gain) {
    if (!g_ready) return;
    const float vol = std::clamp(theme().soundVolume, 0.f, 1.f) * gain;
    if (vol <= 0.001f || !input::gameForeground()) return;
    std::lock_guard lock(g_mutex);
    if (!g_engine) return;
    const auto& clip = g_clips[(size_t)s];
    if (clip.empty()) return;
    // A free voice, or the oldest one (cut short).
    IXAudio2SourceVoice* v = nullptr;
    for (int i = 0; i < kVoices && !v; ++i) {
        IXAudio2SourceVoice* c = g_voices[(size_t)((g_next + i) % kVoices)];
        XAUDIO2_VOICE_STATE st{};
        if (c) { c->GetState(&st, XAUDIO2_VOICE_NOSAMPLESPLAYED); if (st.BuffersQueued == 0) v = c; }
    }
    if (!v) { v = g_voices[(size_t)g_next]; if (v) { v->Stop(); v->FlushSourceBuffers(); } }
    g_next = (g_next + 1) % kVoices;
    if (!v) return;
    XAUDIO2_BUFFER b{};
    b.AudioBytes = (UINT32)(clip.size() * sizeof(float));
    b.pAudioData = reinterpret_cast<const BYTE*>(clip.data());
    b.Flags = XAUDIO2_END_OF_STREAM;
    v->SetVolume(vol * 0.7f);
    if (SUCCEEDED(v->SubmitSourceBuffer(&b))) { v->Start(0); ++g_played; }
}

void shutdown() {
    if (g_thread.joinable()) g_thread.join();
    std::lock_guard lock(g_mutex);
    g_ready = false;
    for (auto& v : g_voices) if (v) { v->Stop(); v->DestroyVoice(); v = nullptr; }
    if (g_master) { g_master->DestroyVoice(); g_master = nullptr; }
    if (g_engine) { g_engine->StopEngine(); g_engine->Release(); g_engine = nullptr; }
    if (g_dll) { FreeLibrary(g_dll); g_dll = nullptr; }
}

} // namespace pc::ui::sound
