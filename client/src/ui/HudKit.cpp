#include "pch.hpp"
#include "ui/HudKit.hpp"
#include "ui/Theme.hpp"
#include "ui/HudEditor.hpp"
#include "modules/ModuleManager.hpp"
#include "render/PostFx.hpp"
#include "ui/Art.hpp"
#include "ui/Sound.hpp"

namespace pc::ui::hudkit {
using sound::Sfx;
namespace {
    int g_blurFrame = -1;
    struct Glide { double v; int seen; };
    std::unordered_map<ImGuiID, Glide> g_glides;
    struct Change { std::string last; float t; int seen; };
    std::unordered_map<ImGuiID, Change> g_changes;
    struct ToastPos { float y; int seen; };
    std::unordered_map<uint64_t, ToastPos> g_toastY;

    ImU32 colRaw(ImVec4 c, float a) { c.w = std::clamp(c.w * a, 0.f, 1.f); return ImGui::ColorConvertFloat4ToU32(c); }
    ImVec4 mix(ImVec4 x, ImVec4 y, float t) { return ImVec4(x.x + (y.x - x.x) * t, x.y + (y.y - x.y) * t, x.z + (y.z - x.z) * t, x.w + (y.w - x.w) * t); }
    const ImVec4 kPanel{ 0.071f, 0.047f, 0.047f, 1.f };   // #120C0C
    const ImVec4 kText{ 0.953f, 0.929f, 0.906f, 1.f };   // #F3EDE7

    // Forget animation state for ids not seen for a few seconds (items switched off, screens left).
    template <class M> void prune(M& m) {
        const int now = ImGui::GetFrameCount();
        if (now % 300) return;
        for (auto it = m.begin(); it != m.end();) it = now - it->second.seen > 600 ? m.erase(it) : std::next(it);
    }
}

int preset() { return std::clamp(theme().hudPreset, 0, 2); }
bool animations() { return theme().hudAnim; }
float ease(float t) { t = std::clamp(t, 0.f, 1.f); return 1.f - (1.f - t) * (1.f - t) * (1.f - t); }

bool glowOn() { return theme().hudGlow && preset() == Parasite; }

void ticks(ImDrawList* dl, ImVec2 a, ImVec2 b, float vis, ImVec4 colour) {
    if (vis <= 0.01f) return;
    const float len = std::min(9.f, std::min(b.x - a.x, b.y - a.y) * 0.28f);
    if (len < 3.f) return;
    const ImU32 c = colRaw(colour, vis);
    const float t = 1.4f;
    dl->AddLine(ImVec2(a.x, a.y), ImVec2(a.x + len, a.y), c, t);
    dl->AddLine(ImVec2(a.x, a.y), ImVec2(a.x, a.y + len), c, t);
    dl->AddLine(ImVec2(b.x, a.y), ImVec2(b.x - len, a.y), c, t);
    dl->AddLine(ImVec2(b.x, a.y), ImVec2(b.x, a.y + len), c, t);
    dl->AddLine(ImVec2(a.x, b.y), ImVec2(a.x + len, b.y), c, t);
    dl->AddLine(ImVec2(a.x, b.y), ImVec2(a.x, b.y - len), c, t);
    dl->AddLine(ImVec2(b.x, b.y), ImVec2(b.x - len, b.y), c, t);
    dl->AddLine(ImVec2(b.x, b.y), ImVec2(b.x, b.y - len), c, t);
}

void glow(ImDrawList* dl, ImVec2 a, ImVec2 b, float rounding, ImVec4 colour, float strength, bool breathe) {
    if (strength <= 0.005f) return;
    if (breathe && animations()) strength *= 0.65f + 0.35f * (0.5f + 0.5f * std::sin((float)ImGui::GetTime() * 2.1f));
    for (int i = 4; i >= 1; --i) {
        const float e = 2.2f * i;
        dl->AddRectFilled(ImVec2(a.x - e, a.y - e), ImVec2(b.x + e, b.y + e), colRaw(colour, strength * 0.16f / i), rounding + e);
    }
}

void panel(ImDrawList* dl, ImVec2 a, ImVec2 b, float vis, int accent, float bgAlpha, float flare, uint32_t seed) {
    if (vis <= 0.004f) return;
    const auto& th = theme();
    const float r = th.hudRounding;
    const float alpha = std::clamp(bgAlpha >= 0.f ? bgAlpha : th.hudBgAlpha, 0.f, 1.f);
    const int p = preset();
    if (p == Classic) {   // today's look: a plain box
        dl->AddRectFilled(a, b, colRaw(th.hudBgColour, alpha * vis), r);
        return;
    }
    if (p == Parasite) {   // soft shadow
        for (int i = 3; i >= 1; --i) {
            const float e = 1.5f * i;
            dl->AddRectFilled(ImVec2(a.x - e, a.y - e + 1.5f), ImVec2(b.x + e, b.y + e + 1.5f), IM_COL32(0, 0, 0, (int)(26 * vis / i)), r + e);
        }
        if (glowOn()) {   // a red glow that breathes, and a gold flare when something changes
            glow(dl, a, b, r, ui::accent(), 0.55f * vis, true);
            if (flare > 0.01f) glow(dl, a, b, r, gold(), 1.6f * flare * vis, false);
        }
    }
    bool blurred = false;
    if (th.hudBlur && alpha > 0.02f) {
        if (void* t = postfx::blurTexture()) {
            const ImVec2 ds = ImGui::GetIO().DisplaySize;
            if (ds.x > 0 && ds.y > 0) {
                dl->AddImageRounded(ImTextureRef((ImTextureID)(uintptr_t)t), a, b, ImVec2(a.x / ds.x, a.y / ds.y), ImVec2(b.x / ds.x, b.y / ds.y),
                                    IM_COL32(255, 255, 255, (int)(255 * vis * std::min(1.f, alpha * 2.2f))), r);
                blurred = true;
                g_blurFrame = ImGui::GetFrameCount();
            }
        }
    }
    // DirectX 12 (and the first frame on DirectX 11) has no blur texture. A denser ink wash plus a faint top
    // highlight keeps panels readable without inventing a second GPU blur path.
    const bool frostFallback = th.hudBlur && !blurred && alpha > 0.02f;
    const float tint = p == Minimal ? (frostFallback ? std::min(1.f, alpha * 0.85f + 0.18f) : alpha * 0.85f)
                                    : std::min(1.f, alpha + (blurred ? 0.08f : frostFallback ? 0.28f : 0.12f));
    dl->AddRectFilled(a, b, colRaw(kPanel, tint * vis), r);
    if (frostFallback && p != Classic) {
        const float mid = a.y + (b.y - a.y) * 0.42f;
        dl->AddRectFilledMultiColor(a, ImVec2(b.x, mid), IM_COL32(255, 236, 220, (int)(18 * vis)), IM_COL32(255, 236, 220, (int)(18 * vis)),
                                    IM_COL32(255, 236, 220, 0), IM_COL32(255, 236, 220, 0));
    }
    if (p == Parasite) {
        dl->AddLine(ImVec2(a.x + r, a.y + 0.5f), ImVec2(b.x - r, a.y + 0.5f), IM_COL32(255, 255, 255, (int)((frostFallback ? 26 : 16) * vis)));   // top gloss
        dl->AddRect(a, b, colRaw(inkLine(), (frostFallback ? 0.82f : 0.62f) * vis), r);
        dl->AddRect(ImVec2(a.x + 1.5f, a.y + 1.5f), ImVec2(b.x - 1.5f, b.y - 1.5f), IM_COL32(255, 236, 210, (int)(18 * vis)), std::max(0.f, r - 1.5f));
        dl->AddRectFilledMultiColor(ImVec2(a.x + r, a.y + 1.f), ImVec2(b.x - r, a.y + 2.4f),
                                    ImGui::GetColorU32(ui::accent(0.55f * vis)), ImGui::GetColorU32(gold(0.55f * vis)),
                                    ImGui::GetColorU32(gold(0.15f * vis)), ImGui::GetColorU32(ui::accent(0.15f * vis)));
        ticks(dl, ImVec2(a.x + 1.f, a.y + 1.f), ImVec2(b.x - 1.f, b.y - 1.f), 0.85f * vis, gold());
    }
    const bool edge = accent == 1 || (accent == -1 && th.hudAccentEdge && p == Parasite);
    if (edge && b.y - a.y > 6.f) {
        const float inset = std::min(r * 0.7f, (b.y - a.y) * 0.3f);
        const ImVec2 ea(a.x + 1.f, a.y + inset), eb(a.x + 4.5f, b.y - inset);
        const ImVec4 top = ui::accent(vis), bot = gold(vis);
        dl->AddRectFilledMultiColor(ea, eb, ImGui::ColorConvertFloat4ToU32(top), ImGui::ColorConvertFloat4ToU32(top),
                                    ImGui::ColorConvertFloat4ToU32(bot), ImGui::ColorConvertFloat4ToU32(bot));
        if (animations()) {   // a faint "vein" of light running down the edge
            const float h = eb.y - ea.y;
            const float phase = (float)std::fmod(ImGui::GetTime() * 0.35 + (a.x * 0.013 + a.y * 0.007), 1.6);
            const float y = ea.y + (phase - 0.3f) * h;
            const float len = std::min(12.f, h * 0.4f);
            const float y0 = std::max(ea.y, y), y1 = std::min(eb.y, y + len);
            if (y1 > y0) dl->AddRectFilled(ImVec2(ea.x, y0), ImVec2(eb.x, y1), IM_COL32(255, 236, 190, (int)(120 * vis)));
        }
        if (glowOn() && seed && b.y - a.y > 14.f) art::edgeVeins(dl, a, b, seed, 0.9f * vis);   // capillaries from the edge
    }
}

void key(ImDrawList* dl, ImVec2 a, ImVec2 b, float glow, float rounding, ImVec4 idle, ImVec4 pressed, float vis) {
    const ImVec4 c = mix(idle, pressed, glow);
    if (preset() == Classic) {
        dl->AddRectFilled(a, b, colRaw(c, vis), rounding);
        dl->AddRect(a, b, IM_COL32(255, 255, 255, (int)((35 + 55 * glow) * vis)), rounding);
        return;
    }
    if (glow > 0.01f && preset() == Parasite)   // glow around a pressed key
        for (int i = 2; i >= 1; --i) {
            const float e = 2.f * i;
            dl->AddRectFilled(ImVec2(a.x - e, a.y - e), ImVec2(b.x + e, b.y + e), colRaw(pressed, 0.10f * glow * vis / i), rounding + e);
        }
    dl->AddRectFilled(a, b, colRaw(c, vis), rounding);
    dl->AddRect(a, b, colRaw(mix(inkLine(), gold(), glow * 0.6f), (0.7f + 0.3f * glow) * vis), rounding);
    if (preset() == Parasite) {
        dl->AddLine(ImVec2(a.x + rounding, a.y + 1.f), ImVec2(b.x - rounding, a.y + 1.f), IM_COL32(255, 255, 255, (int)((10 + 30 * glow) * vis)));
        if (glow > 0.2f) ticks(dl, a, b, glow * vis, gold());
    }
}

void meter(ImDrawList* dl, ImVec2 a, ImVec2 b, float frac, ImVec4 colour, float vis) {
    const float r = (b.y - a.y) * 0.5f;
    dl->AddRectFilled(a, b, colRaw(kPanel, 0.75f * vis), r);
    frac = std::clamp(frac, 0.f, 1.f);
    if (frac <= 0.f) return;
    const ImVec2 fb(a.x + (b.x - a.x) * frac, b.y);
    const ImVec4 hi = mix(colour, ImVec4(1, 1, 1, colour.w), 0.25f);
    dl->AddRectFilled(a, fb, colRaw(colour, vis), r);
    dl->AddRectFilled(a, ImVec2(fb.x, a.y + (b.y - a.y) * 0.45f), colRaw(hi, 0.35f * vis), r, ImDrawFlags_RoundCornersTop);
}

double glide(ImGuiID id, double target, float speed) {
    prune(g_glides);
    auto [it, fresh] = g_glides.try_emplace(id, Glide{ target, 0 });
    Glide& g = it->second;
    g.seen = ImGui::GetFrameCount();
    if (fresh || !animations() || !std::isfinite(g.v)) { g.v = target; return target; }
    const double k = std::min(1.0, (double)ImGui::GetIO().DeltaTime * speed);
    g.v += (target - g.v) * k;
    if (std::fabs(target - g.v) < std::max(0.005, std::fabs(target) * 0.0005)) g.v = target;
    return g.v;
}

float changed(ImGuiID id, const std::string& value) {
    prune(g_changes);
    auto [it, fresh] = g_changes.try_emplace(id, Change{ value, 0.f, 0 });
    Change& c = it->second;
    c.seen = ImGui::GetFrameCount();
    if (!fresh && c.last != value) { c.last = value; c.t = 1.f; }
    else c.t = std::max(0.f, c.t - ImGui::GetIO().DeltaTime * 2.f);
    return animations() ? c.t : 0.f;
}

namespace {
enum class Kind { On, Off, Profile, Mode, Warning, Info };
Kind kindOf(const std::string& t) {
    auto ends = [&](const char* e) { const size_t n = strlen(e); return t.size() >= n && t.compare(t.size() - n, n, e) == 0; };
    if (t.find("paused") != std::string::npos || t.find("couldn't") != std::string::npos || t.find(" off:") != std::string::npos ||
        t.find("isn't") != std::string::npos || t.find("faulted") != std::string::npos) return Kind::Warning;
    if (ends(" on")) return Kind::On;
    if (ends(" off")) return Kind::Off;
    if (t.rfind("Profile", 0) == 0) return Kind::Profile;
    if (t.rfind("Mode:", 0) == 0) return Kind::Mode;
    return Kind::Info;
}

// The little symbol at the left of a toast, drawn (no icon font needed).
void symbol(ImDrawList* dl, ImVec2 c, float r, Kind k, ImVec4 col, float vis) {
    dl->AddCircleFilled(c, r, colRaw(col, 0.18f * vis), 24);
    dl->AddCircle(c, r, colRaw(col, 0.55f * vis), 24, 1.2f);
    const ImU32 s = colRaw(col, vis);
    const float q = r * 0.45f;
    switch (k) {
    case Kind::On: { ImVec2 p[3] = { ImVec2(c.x - q, c.y), ImVec2(c.x - q * 0.25f, c.y + q * 0.75f), ImVec2(c.x + q, c.y - q * 0.7f) }; dl->AddPolyline(p, 3, s, 0, 2.f); break; }
    case Kind::Off: dl->AddLine(ImVec2(c.x - q, c.y), ImVec2(c.x + q, c.y), s, 2.f); break;
    case Kind::Mode: dl->AddCircleFilled(c, q * 0.7f, s, 16); break;
    case Kind::Warning: dl->AddLine(ImVec2(c.x, c.y - q), ImVec2(c.x, c.y + q * 0.25f), s, 2.f); dl->AddCircleFilled(ImVec2(c.x, c.y + q * 0.75f), 1.4f, s); break;
    case Kind::Profile: {
        ImVec2 p[10];
        for (int i = 0; i < 10; ++i) { const float a = -1.5708f + i * 0.6283f; const float rr = i % 2 ? q * 0.45f : q * 1.05f; p[i] = ImVec2(c.x + std::cos(a) * rr, c.y + std::sin(a) * rr); }
        dl->AddConcavePolyFilled(p, 10, s);
        break;
    }
    default: { ImVec2 p[4] = { ImVec2(c.x, c.y - q), ImVec2(c.x + q, c.y), ImVec2(c.x, c.y + q), ImVec2(c.x - q, c.y) }; dl->AddConvexPolyFilled(p, 4, s); break; }
    }
}
} // namespace

void toasts() {
    const auto ns = modules::notices();
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const float dt = ImGui::GetIO().DeltaTime;
    const int frame = ImGui::GetFrameCount();
    const bool anim = animations();
    const bool big = preset() == Parasite;
    ImFont* font = big ? fontDisplay() : fontSemibold();
    const float fs = ImGui::GetFontSize() * (big ? 1.02f : 1.f);
    // Sit above the vanilla hotbar and hearts, not on top of them.
    float y = ds.y - std::max(78.f, ds.y * 0.12f);
    for (auto it = ns.rbegin(); it != ns.rend(); ++it) {
        constexpr double kLife = 4.0;
        const double age = it->age;
        const uint64_t key = std::hash<std::string>{}(it->text) ^ (uint64_t)((GetTickCount64() - (uint64_t)(age * 1000.0)) / 25);
        const Kind kind = kindOf(it->text);
        const ImVec2 ts = font->CalcTextSizeA(fs, FLT_MAX, 0.f, it->text.c_str());
        const float sym = big ? 30.f : 0.f;
        const float w = std::max(big ? 210.f : 0.f, ts.x + 32.f + sym), h = ts.y + (big ? 22.f : 14.f);
        const float in = anim ? ease((float)(age / 0.22)) : 1.f;
        const float out = age > kLife - 0.35 ? (float)((age - (kLife - 0.35)) / 0.35) : 0.f;
        const float vis = std::clamp(in * (1.f - out), 0.f, 1.f);
        const float targetY = y - h;
        auto [pit, fresh] = g_toastY.try_emplace(key, ToastPos{ targetY, 0 });
        ToastPos& tp = pit->second;
        tp.seen = frame;
        if (fresh) {
            if (kind != Kind::On && kind != Kind::Off) sound::play(kind == Kind::Warning ? Sfx::Off : Sfx::Chime, kind == Kind::Warning ? 0.8f : 0.45f);
        }
        if (fresh || !anim) tp.y = targetY;
        else tp.y += (targetY - tp.y) * std::min(1.f, dt * 12.f);
        const float slide = anim ? (1.f - in) * (w + 30.f) + out * 40.f : 0.f;
        const ImVec2 a(ds.x - 18.f - w + slide, tp.y), b(ds.x - 18.f + slide, tp.y + h);
        const ImVec4 c = kind == Kind::On ? gold() : kind == Kind::Off ? ImVec4(0.604f, 0.561f, 0.537f, 1.f) : it->color;
        // Arrives with a flare in its colour.
        if (glowOn() && age < 0.7) glow(dl, a, b, theme().hudRounding, c, (float)(1.0 - age / 0.7) * 1.2f * vis, false);
        panel(dl, a, b, vis, 1, std::max(theme().hudBgAlpha, 0.70f), age < 0.45 ? (float)(1.0 - age / 0.45) : 0.f, big ? (uint32_t)key | 1u : 0u);
        dl->AddRectFilled(ImVec2(a.x + 1.f, a.y + 5.f), ImVec2(a.x + 5.f, b.y - 5.f), colRaw(c, vis), 2.f);
        if (big) ticks(dl, a, b, 0.7f * vis, c);
        const float left = (float)std::clamp(1.0 - age / kLife, 0.0, 1.0);
        dl->AddRectFilled(ImVec2(a.x + 10.f, b.y - 3.f), ImVec2(a.x + 10.f + (w - 20.f) * left, b.y - 1.2f), colRaw(c, 0.7f * vis));
        if (big) symbol(dl, ImVec2(a.x + 14.f + sym * 0.5f, (a.y + b.y) * 0.5f - 1.f), 10.f, kind, c, vis);
        dl->AddText(font, fs, ImVec2(a.x + 16.f + sym, (a.y + b.y - ts.y) * 0.5f - 1.f), colRaw(kText, vis), it->text.c_str());
        y = targetY - 6.f;
    }
    if (frame % 300 == 0)
        for (auto it = g_toastY.begin(); it != g_toastY.end();) it = frame - it->second.seen > 60 ? g_toastY.erase(it) : std::next(it);
}

bool blurDrawn() { return g_blurFrame >= 0 && ImGui::GetFrameCount() - g_blurFrame <= 1; }

bool frostBackdrop(ImDrawList* dl, ImVec2 a, ImVec2 b, float vis) {
    if (vis <= 0.004f || !theme().hudBlur) return false;
    if (void* t = postfx::blurTexture()) {
        dl->AddImage(ImTextureRef((ImTextureID)(uintptr_t)t), a, b, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, (int)(255 * vis)));
        g_blurFrame = ImGui::GetFrameCount();
        return true;
    }
    // DirectX 12: no GPU blur. A second ink wash darkens the game enough that menu text stays readable.
    dl->AddRectFilled(a, b, colRaw(ink(), 0.22f * vis));
    return false;
}

bool idleHidden() { return !hudeditor::active(); }

} // namespace pc::ui::hudkit
