#include "pch.hpp"
#include "ui/Splash.hpp"
#include "ui/Art.hpp"
#include "ui/HudKit.hpp"
#include "ui/Sound.hpp"
#include "ui/Theme.hpp"
#include "input/Input.hpp"
#include "render/PostFx.hpp"

namespace pc::ui::splash {
namespace {

constexpr double kLength = 2.4, kFade = 0.45;
bool g_active = false, g_autoDone = false, g_hit = false;
double g_start = 0, g_endAt = 0;   // g_endAt: when the fade-out ends (moved earlier by a skip)
uint64_t g_shown = 0;
std::array<bool, 256> g_prev{};

float clamp01(double x) { return (float)std::clamp(x, 0.0, 1.0); }

bool anyKeyPressed() {
    bool any = false;
    for (int vk = 1; vk < 256; ++vk) {
        const bool down = input::keyDown(vk);
        if (down && !g_prev[vk]) any = true;
        g_prev[vk] = down;
    }
    return any;
}

} // namespace

void play() {
    g_active = true;
    g_hit = false;
    g_start = ImGui::GetTime();
    g_endAt = g_start + kLength;
    for (int vk = 1; vk < 256; ++vk) g_prev[vk] = input::keyDown(vk);
    ++g_shown;
    sound::play(sound::Sfx::Open, 0.7f);
}

bool active() { return g_active; }
uint64_t shownCount() { return g_shown; }

void frame() {
    const double now = ImGui::GetTime();
    // Once per load, when the setting is on: as soon as the emblem has loaded (or after 2 s without it).
    if (!g_autoDone) {
        static double firstSeen = -1;
        if (firstSeen < 0) firstSeen = now;
        if (art::ready(art::Image::Emblem) || now - firstSeen > 2.0) {
            g_autoDone = true;
            if (theme().splash) play();
        }
    }
    if (!g_active) return;
    const double t = now - g_start;
    if (anyKeyPressed() && g_endAt - now > kFade) g_endAt = now + 0.25;   // skip: fade out now
    if (now >= g_endAt) { g_active = false; return; }
    if (!g_hit && t > 0.32) { g_hit = true; sound::play(sound::Sfx::Hit, 0.9f); }

    const float out = clamp01((g_endAt - now) / kFade);   // 1 until the fade-out starts
    const float in = clamp01(t / 0.35);
    const float a = in * out;
    const ImVec2 ds = ImGui::GetIO().DisplaySize, c(ds.x * 0.5f, ds.y * 0.46f);
    ImDrawList* dl = ImGui::GetForegroundDrawList();

    // Backdrop: near-black, the game frosted faintly through it, smoke, veins creeping in from both sides.
    const bool frosted = hudkit::frostBackdrop(dl, ImVec2(0, 0), ds, a);
    dl->AddRectFilled(ImVec2(0, 0), ds, ImGui::GetColorU32(ImVec4(0.027f, 0.020f, 0.024f, (frosted ? 0.86f : 0.92f) * a)));
    art::smoke(dl, ImVec2(0, 0), ds, 0.9f * a);
    const float grow = hudkit::ease(clamp01((t - 0.15) / 1.1));
    art::veins(dl, ImVec2(0, 0), ds, true, grow, 0.85f * a);
    art::veins(dl, ImVec2(0, 0), ds, false, grow, 0.85f * a);

    // The emblem scales in, with a red glow that breathes, on a plated square.
    const float e = std::min(ds.x, ds.y) * 0.17f;
    const float es = 0.65f + 0.35f * hudkit::ease(clamp01((t - 0.2) / 0.55));
    const float ea = clamp01((t - 0.2) / 0.35) * out;
    const ImVec2 ea0(c.x - e * es * 0.5f, c.y - e * es * 0.62f), ea1(c.x + e * es * 0.5f, c.y + e * es * 0.38f);
    const ImVec2 plate0(ea0.x - 14.f, ea0.y - 14.f), plate1(ea1.x + 14.f, ea1.y + 14.f);
    hudkit::panel(dl, plate0, plate1, ea, 1, 0.72f, 0.f, 3u);
    hudkit::glow(dl, ImVec2(ea0.x + e * 0.15f, ea0.y + e * 0.15f), ImVec2(ea1.x - e * 0.15f, ea1.y - e * 0.15f), e * 0.4f, accent(), 2.2f * ea, true);
    art::emblem(dl, ea0, ea1, ea);

    // PARASITE CLIENT: the letters close in from wide spacing, one after another.
    ImFont* fd = fontDisplay();
    const float fs = std::min(ds.x, ds.y) * 0.075f;
    const std::string word = "PARASITE CLIENT";
    const float spread = 1.f - hudkit::ease(clamp01((t - 0.45) / 0.7));
    const float gap = fs * 0.06f + spread * fs * 0.5f;
    float total = 0;
    for (char ch : word) total += fd->CalcTextSizeA(fs, FLT_MAX, 0.f, std::string(1, ch).c_str()).x + gap;
    float x = c.x - (total - gap) * 0.5f;
    const float y = ea1.y + fs * 0.25f;
    for (size_t i = 0; i < word.size(); ++i) {
        const std::string ch(1, word[i]);
        const float la = clamp01((t - 0.45 - i * 0.035) / 0.25) * out;
        const ImVec4 col = i < 8 ? accent(la) : ImVec4(0.953f, 0.929f, 0.906f, la);
        dl->AddText(fd, fs, ImVec2(x + 2, y + 3), IM_COL32(0, 0, 0, (int)(170 * la)), ch.c_str());
        dl->AddText(fd, fs, ImVec2(x, y), ImGui::GetColorU32(col), ch.c_str());
        x += fd->CalcTextSizeA(fs, FLT_MAX, 0.f, ch.c_str()).x + gap;
    }
    // The keys, then a thin red-to-gold line.
    ImFont* f = fontSemibold();
    const float hs = fs * 0.27f;
    const char* hint = "Insert: menu    ·    Left Alt: quick wheel    ·    Right Shift: launcher";
    const ImVec2 hsz = f->CalcTextSizeA(hs, FLT_MAX, 0.f, hint);
    const float ha = clamp01((t - 1.05) / 0.4) * out;
    const ImVec2 ha0(c.x - hsz.x * 0.5f - 16.f, y + fs * 1.32f), ha1(c.x + hsz.x * 0.5f + 16.f, y + fs * 1.32f + hsz.y + 12.f);
    hudkit::panel(dl, ha0, ha1, ha, 1, 0.7f);
    dl->AddText(f, hs, ImVec2(c.x - hsz.x * 0.5f + 1.f, y + fs * 1.38f + 1.f), IM_COL32(0, 0, 0, (int)(140 * ha)), hint);
    dl->AddText(fontDisplay(), hs, ImVec2(c.x - hsz.x * 0.5f, y + fs * 1.38f), ImGui::GetColorU32(ImVec4(0.86f, 0.82f, 0.78f, ha)), hint);
    const char* skip = "Any key or click skips";
    const float ss = hs * 0.88f;
    const ImVec2 sk = f->CalcTextSizeA(ss, FLT_MAX, 0.f, skip);
    const float sa = clamp01((t - 1.25) / 0.35) * out;
    dl->AddText(f, ss, ImVec2(c.x - sk.x * 0.5f, y + fs * 1.95f), ImGui::GetColorU32(ImVec4(0.604f, 0.561f, 0.537f, sa)), skip);
    const float lw = (hsz.x + 40.f) * hudkit::ease(clamp01((t - 0.9) / 0.6));
    const float ly = y + fs * 1.22f;
    dl->AddRectFilledMultiColor(ImVec2(c.x - lw * 0.5f, ly), ImVec2(c.x + lw * 0.5f, ly + 2.f), ImGui::GetColorU32(accent(a)), ImGui::GetColorU32(gold(a)),
                                ImGui::GetColorU32(gold(a)), ImGui::GetColorU32(accent(a)));
}

} // namespace pc::ui::splash
