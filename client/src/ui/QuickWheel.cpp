#include "pch.hpp"
#include "ui/QuickWheel.hpp"
#include "ui/HudEditor.hpp"
#include "ui/HudKit.hpp"
#include "ui/Theme.hpp"
#include "core/GameOptions.hpp"
#include "core/Log.hpp"
#include "core/ProfilesLocal.hpp"
#include "input/GameInputBlock.hpp"
#include "input/Input.hpp"
#include "modules/ModuleManager.hpp"
#include "render/PostFx.hpp"
#include "ui/Sound.hpp"
#include "ui/Art.hpp"

namespace pc::ui::wheel {
namespace {

constexpr float kInner = 82.f, kOuter = 196.f, kProfIn = 204.f, kProfOut = 244.f, kDead = 36.f, kMaxV = 240.f;
constexpr size_t kMaxSlots = 8;

bool g_open = false, g_test = false;
uint64_t g_heldSince = 0, g_openedAt = 0;
ImVec2 g_v{};
std::string g_search;
std::array<bool, 256> g_prev{};
Module* g_bind = nullptr;
std::string g_message;
uint64_t g_messageAt = 0;
std::vector<std::string> g_profiles;
Options g_opts;
int g_sel = -1;           // slot index, or 100 + profile index, or -1
bool g_centre = false;
std::string g_closeWhy;
Module* g_flare = nullptr;
uint64_t g_flareAt = 0;
int g_lastSel = -1;

bool wheelable(Module* m) {
    if (m->alwaysOn() || !m->available()) return false;
    return m->permitted() || m->scope() == gate::Scope::Restricted;   // overpowered ones only where the gate allows them
}

std::string lower(std::string s) { std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); }); return s; }

std::vector<Module*> slots() {
    std::vector<Module*> out;
    if (!g_search.empty()) {
        const std::string q = lower(g_search);
        for (Module* m : modules::all())
            if (wheelable(m) && lower(m->name()).find(q) != std::string::npos) { out.push_back(m); if (out.size() == kMaxSlots) break; }
        return out;
    }
    for (Module* m : modules::all())
        if (m->favourite() && wheelable(m)) { out.push_back(m); if (out.size() == kMaxSlots) break; }
    return out;
}

void say(std::string s) { g_message = std::move(s); g_messageAt = GetTickCount64(); }

bool act(Module* m) {
    if (!m || !wheelable(m)) return false;
    if (m->isAction()) { m->onAction(); modules::notify(m->name(), accent()); return true; }
    m->toggle();
    sound::play(m->enabled() ? sound::Sfx::On : sound::Sfx::Off);
    g_flare = m;
    g_flareAt = GetTickCount64();
    modules::notify(std::format("{} {}", m->name(), m->enabled() ? "on" : "off"), m->enabled() ? accent() : ImVec4(0.604f, 0.561f, 0.537f, 1.f));
    return true;
}

void applyProfile(const std::string& name) {
    const int n = profiles::apply(name);
    if (n < 0) modules::notify(std::format("Profile {} couldn't be read", name), ImVec4(0.98f, 0.70f, 0.16f, 1.f));
    else modules::notify(std::format("Profile: {}", name), gold());
}

void openNow() {
    g_open = true;
    g_openedAt = GetTickCount64();
    g_v = {};
    g_search.clear();
    g_bind = nullptr;
    g_sel = -1;
    g_profiles = g_opts.profiles ? profiles::list() : std::vector<std::string>{};
    if (g_profiles.size() > 8) g_profiles.resize(8);
    float dx, dy;
    input::gameinput::takeMouseMotion(dx, dy);   // drop what built up before
    input::gameinput::setWheelBlocked(true);
    for (int vk = 1; vk < 256; ++vk) g_prev[vk] = input::keyDown(vk);
    g_lastSel = -1;
    sound::play(sound::Sfx::Open, 0.55f);
}

void typed(int holdKey) {
    // Letters, digits and space search; Backspace deletes; bind mode takes the next key.
    for (int vk = 1; vk < 256; ++vk) {
        const bool down = input::keyDown(vk);
        const bool pressed = down && !g_prev[vk];
        g_prev[vk] = down;
        if (!pressed || vk == holdKey || vk == VK_MENU || vk == VK_LMENU || vk == VK_RMENU) continue;
        if (vk == VK_LBUTTON || vk == VK_RBUTTON || vk == VK_MBUTTON) continue;
        if (g_bind) {
            if (vk == VK_ESCAPE) { g_bind->setKey(0); say(std::format("{}: key cleared", g_bind->name())); g_bind = nullptr; continue; }
            if (vk == VK_RSHIFT || vk == VK_INSERT) { say(vk == VK_INSERT ? "Insert opens the in-game menu - pick another key" : "Right Shift brings up the launcher - pick another key"); continue; }
            std::vector<std::string> clash;
            for (const auto& a : gameoptions::actionsForKey(vk)) clash.push_back("the game's '" + a + "'");
            for (Module* m : modules::all()) if (m != g_bind && m->key() == vk) clash.push_back(m->name());
            g_bind->setKey(vk);
            std::string msg = std::format("{} is now on {}", g_bind->name(), input::keyName(vk));
            if (!clash.empty()) {
                msg += "  -  also used by ";
                for (size_t i = 0; i < clash.size() && i < 3; ++i) msg += (i ? ", " : "") + clash[i];
            }
            say(msg);
            g_bind = nullptr;
            continue;
        }
        if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) { if (g_search.size() < 24) g_search += (char)std::tolower(vk); }
        else if (vk == VK_SPACE && !g_search.empty()) g_search += ' ';
        else if (vk == VK_BACK && !g_search.empty()) g_search.pop_back();
        else if (vk == VK_ESCAPE) { if (!g_search.empty()) g_search.clear(); else close("Esc"); }
    }
}

int selection(size_t nSlots) {
    const float len = std::sqrt(g_v.x * g_v.x + g_v.y * g_v.y);
    g_centre = len < kDead;
    if (g_centre) return -1;
    const float ang = std::atan2(g_v.y, g_v.x) + 3.14159265f * 0.5f;   // 0 = straight up, clockwise
    const float a = ang < 0 ? ang + 6.2831853f : ang;
    if (len > kProfIn - 10.f && !g_profiles.empty() && g_search.empty())
        return 100 + std::min((int)g_profiles.size() - 1, (int)(a / (6.2831853f / g_profiles.size())));
    if (!nSlots) return -1;
    return std::min((int)nSlots - 1, (int)((a + 3.14159265f / nSlots) / (6.2831853f / nSlots)) % (int)nSlots);
}

void segment(ImDrawList* dl, ImVec2 c, float r0, float r1, float a0, float a1, ImU32 fill, ImU32 line) {
    const int n = std::max(6, (int)((a1 - a0) * 18.f));
    dl->PathArcTo(c, r1, a0, a1, n);
    dl->PathArcTo(c, r0, a1, a0, n);
    dl->PathFillConcave(fill);
    dl->PathArcTo(c, r1, a0, a1, n);
    dl->PathArcTo(c, r0, a1, a0, n);
    dl->PathStroke(line, ImDrawFlags_Closed, 1.f);
}

void centred(ImDrawList* dl, ImFont* f, float size, ImVec2 at, ImU32 col, const std::string& s) {
    const ImVec2 ts = f->CalcTextSizeA(size, FLT_MAX, 0.f, s.c_str());
    dl->AddText(f, size, ImVec2(at.x - ts.x * 0.5f, at.y - ts.y * 0.5f), col, s.c_str());
}

} // namespace

bool isOpen() { return g_open; }

std::string lastCloseReason() { return g_closeWhy; }

void close(const char* why) {
    if (!g_open) return;
    g_open = false;
    g_closeWhy = why;
    log::info("Quick wheel: closed ({})", why);
    sound::play(sound::Sfx::Close, 0.5f);
    g_bind = nullptr;
    input::gameinput::setWheelBlocked(false);
    float dx, dy;
    input::gameinput::takeMouseMotion(dx, dy);
}

void frame(int holdKey, const Options& o) {
    g_opts = o;
    const bool can = input::gameForeground() && !input::menuOpen() && !hudeditor::active();
    const bool held = g_test || (holdKey > 0 && holdKey < 256 && input::keyDown(holdKey));
    const uint64_t now = GetTickCount64();
    if (!g_open) {
        if (held && can && (g_test || input::gameplayFocus())) {
            if (!g_heldSince) g_heldSince = now;
            if (g_test || now - g_heldSince > 120) openNow();
        } else g_heldSince = 0;
        return;
    }
    if (!can) { close(!input::gameForeground() ? "the game isn't in front" : input::menuOpen() ? "a menu opened" : "the HUD editor opened"); return; }
    float dx = 0, dy = 0;
    input::gameinput::takeMouseMotion(dx, dy);
    g_v.x += dx * 0.6f * o.sensitivity;
    g_v.y += dy * 0.6f * o.sensitivity;
    const float len = std::sqrt(g_v.x * g_v.x + g_v.y * g_v.y);
    if (len > kMaxV) { g_v.x *= kMaxV / len; g_v.y *= kMaxV / len; }
    typed(holdKey);
    if (!g_open) return;
    const auto ss = slots();
    g_sel = selection(ss.size());
    if (g_sel != g_lastSel && g_sel != -1) sound::play(sound::Sfx::Tick, 0.4f);
    g_lastSel = g_sel;
    const bool lmb = input::keyDown(VK_LBUTTON), rmb = input::keyDown(VK_RBUTTON);
    static bool prevL = false, prevR = false;
    if (lmb && !prevL) {
        if (g_centre) { close("clicked the middle: HUD editor"); hudeditor::start(); prevL = lmb; prevR = rmb; return; }
        if (g_sel >= 100) applyProfile(g_profiles[(size_t)(g_sel - 100)]);
        else if (g_sel >= 0) act(ss[(size_t)g_sel]);
    }
    if (rmb && !prevR && g_sel >= 0 && g_sel < 100) { g_bind = ss[(size_t)g_sel]; say(""); }
    prevL = lmb; prevR = rmb;
    if (!held) {   // released: switch what's under the cursor and close
        if (!g_bind) {
            if (g_sel >= 100) applyProfile(g_profiles[(size_t)(g_sel - 100)]);
            else if (g_sel >= 0) act(ss[(size_t)g_sel]);
        }
        close("key released");
        g_heldSince = 0;
    }
}

void draw() {
    if (!g_open) return;
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    const ImVec2 c(ds.x * 0.5f, ds.y * 0.5f);
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const float t = hudkit::animations() ? hudkit::ease((GetTickCount64() - g_openedAt) / 160.f) : 1.f;
    const float scale = 0.85f + 0.15f * t;
    const auto ss = slots();
    const bool profs = !g_profiles.empty() && g_search.empty();
    const float R = (profs ? kProfOut : kOuter) * scale + 10.f;

    const bool frosted = hudkit::frostBackdrop(dl, ImVec2(0, 0), ds, t);
    dl->AddRectFilled(ImVec2(0, 0), ds, ImGui::GetColorU32(ink((frosted ? 0.34f : 0.56f) * t)));
    art::smoke(dl, ImVec2(0, 0), ds, 0.5f * t);   // smoke drifting behind, veins creeping in from the sides
    const float grow = hudkit::ease((GetTickCount64() - g_openedAt) / 700.f);
    art::veins(dl, ImVec2(0, 0), ds, true, grow * 0.6f, 0.55f * t);
    art::veins(dl, ImVec2(0, 0), ds, false, grow * 0.6f, 0.55f * t);
    if (hudkit::glowOn()) hudkit::glow(dl, ImVec2(c.x - R * 0.72f, c.y - R * 0.72f), ImVec2(c.x + R * 0.72f, c.y + R * 0.72f), R * 0.72f, accent(), 1.4f * t, true);
    if (theme().hudBlur)
        if (void* tex = postfx::blurTexture())
            dl->AddImageRounded(ImTextureRef((ImTextureID)(uintptr_t)tex), ImVec2(c.x - R, c.y - R), ImVec2(c.x + R, c.y + R),
                                ImVec2((c.x - R) / ds.x, (c.y - R) / ds.y), ImVec2((c.x + R) / ds.x, (c.y + R) / ds.y), IM_COL32(255, 255, 255, (int)(255 * t)), R);
    dl->AddCircleFilled(c, R, ImGui::GetColorU32(ink((frosted ? 0.58f : 0.82f) * t)), 96);
    dl->AddCircle(c, R, ImGui::GetColorU32(gold(0.45f * t)), 96, 1.6f);
    dl->AddCircle(c, R - 4.f, ImGui::GetColorU32(accent(0.35f * t)), 96, 1.1f);

    ImFont* fs = fontDisplay();
    const float base = ImGui::GetFontSize();
    const float r0 = kInner * scale, r1 = kOuter * scale;
    const size_t n = ss.size();
    if (n) {
        const float step = 6.2831853f / n;
        for (size_t i = 0; i < n; ++i) {
            Module* m = ss[i];
            const float mid = -1.5707963f + step * i;
            const float a0 = mid - step * 0.5f + 0.02f, a1 = mid + step * 0.5f - 0.02f;
            const bool sel = g_sel == (int)i, on = m->enabled(), paused = m->paused();
            // Toggled a moment ago: flares gold.
            const float fl = g_flare == m ? std::max(0.f, 1.f - (GetTickCount64() - g_flareAt) / 450.f) : 0.f;
            ImVec4 fill = sel ? accent(0.92f * t) : paused ? ImVec4(0.28f, 0.20f, 0.08f, 0.88f * t) : on ? ImVec4(0.34f, 0.24f, 0.08f, 0.88f * t) : ink(0.86f * t);
            if (fl > 0.f) { const ImVec4 g = gold(0.95f * t); fill = ImVec4(fill.x + (g.x - fill.x) * fl, fill.y + (g.y - fill.y) * fl, fill.z + (g.z - fill.z) * fl, fill.w); }
            const float grow1 = sel ? 10.f * scale : 0.f;   // the slot under the cursor grows a little and glows
            if (sel && hudkit::glowOn()) segment(dl, c, r0 - 4.f, r1 + grow1 + 7.f, a0 - 0.015f, a1 + 0.015f, ImGui::GetColorU32(gold(0.28f * t)), 0);
            segment(dl, c, r0, r1 + grow1, a0, a1, ImGui::GetColorU32(fill), ImGui::GetColorU32(sel ? gold(t) : on ? gold(0.55f * t) : inkLine(0.9f * t)));
            const ImVec2 lp(c.x + std::cos(mid) * (r0 + r1) * 0.5f, c.y + std::sin(mid) * (r0 + r1) * 0.5f);
            std::string name = m->name();
            if (name.size() > 18) name = name.substr(0, 17) + ".";
            centred(dl, fs, base * (sel ? 1.08f : 1.0f), ImVec2(lp.x, lp.y - 8.f), IM_COL32(243, 237, 231, (int)(255 * t)), name);
            const char* state = m->isAction() ? "RUN" : paused ? "PAUSED" : on ? "ON" : "OFF";
            const ImVec4 stateCol = paused ? ImVec4(0.98f, 0.70f, 0.16f, t) : on ? gold(t) : ImVec4(0.72f, 0.68f, 0.64f, t);
            std::string sub = state;
            if (m->key() > 0) sub += "  [" + input::keyName(m->key()) + "]";
            centred(dl, fs, base * 0.82f, ImVec2(lp.x, lp.y + base * 0.72f), ImGui::GetColorU32(stateCol), sub);
        }
    }
    if (profs) {
        const float step = 6.2831853f / g_profiles.size();
        for (size_t i = 0; i < g_profiles.size(); ++i) {
            const float a0 = step * i - 1.5707963f + 0.03f, a1 = step * (i + 1) - 1.5707963f - 0.03f, mid = (a0 + a1) * 0.5f;
            const bool sel = g_sel == 100 + (int)i;
            segment(dl, c, kProfIn * scale, kProfOut * scale, a0, a1, ImGui::GetColorU32(sel ? gold(0.85f * t) : ink(0.70f * t)), ImGui::GetColorU32(inkLine(0.8f * t)));
            const float rm = (kProfIn + kProfOut) * 0.5f * scale;
            centred(dl, fs, base * 0.75f, ImVec2(c.x + std::cos(mid) * rm, c.y + std::sin(mid) * rm), sel ? IM_COL32(20, 14, 12, (int)(255 * t)) : IM_COL32(243, 237, 231, (int)(220 * t)), g_profiles[i]);
        }
    }

    // The centre: what's under the cursor, the search, a key being bound, or the hints.
    const float rc = (kInner - 8.f) * scale;
    dl->AddCircleFilled(c, rc, ImGui::GetColorU32(g_centre ? accent(0.35f * t) : ink(0.85f * t)), 64);
    ImFont* fd = fontDisplay();
    std::string l1, l2, l3;
    if (g_bind) { l1 = "PRESS A KEY"; l2 = g_bind->name(); l3 = "Esc clears it"; }
    else if (!g_message.empty() && GetTickCount64() - g_messageAt < 3500) { l1 = "KEY"; l2 = g_message; }
    else if (g_sel >= 100) { l1 = "PROFILE"; l2 = g_profiles[(size_t)(g_sel - 100)]; l3 = "release to apply"; }
    else if (g_sel >= 0 && g_sel < (int)n) { Module* m = ss[(size_t)g_sel]; l1 = m->paused() ? "PAUSED" : m->enabled() ? "ON" : "OFF"; l2 = m->name(); l3 = "right-click: key"; }
    else if (!g_search.empty()) { l1 = "SEARCH"; l2 = g_search + "_"; l3 = n ? std::format("{} found", n) : "nothing found"; }
    else if (g_centre) { l1 = "QUICK WHEEL"; l2 = n ? "click: edit HUD" : "star features in the launcher"; l3 = "or type to search"; }
    // Idle middle: the emblem instead of the title, once its picture has loaded.
    if (l1 == "QUICK WHEEL" && art::ready(art::Image::Emblem)) {
        const float e = rc * 0.62f;
        art::emblem(dl, ImVec2(c.x - e * 0.5f, c.y - base * 0.55f - e), ImVec2(c.x + e * 0.5f, c.y - base * 0.55f), t);
    } else centred(dl, fd, base * 1.18f, ImVec2(c.x, c.y - base * 1.05f), ImGui::GetColorU32((l1 == "ON" ? gold(t) : l1 == "PAUSED" ? ImVec4(0.98f, 0.70f, 0.16f, t) : accent(t))), l1);
    if (l2.size() > 26) l2 = l2.substr(0, 25) + ".";
    centred(dl, fs, base * 0.98f, ImVec2(c.x, c.y), IM_COL32(243, 237, 231, (int)(255 * t)), l2);
    centred(dl, fs, base * 0.76f, ImVec2(c.x, c.y + base * 0.95f), ImGui::GetColorU32(ImVec4(0.72f, 0.68f, 0.64f, t)), l3);
    if (!g_message.empty() && GetTickCount64() - g_messageAt < 3500 && !g_bind) {   // long messages (clashes) under the wheel
        const ImVec2 ts = fs->CalcTextSizeA(base * 0.85f, FLT_MAX, 0.f, g_message.c_str());
        const ImVec2 a(c.x - ts.x * 0.5f - 12.f, c.y + R + 12.f), b(c.x + ts.x * 0.5f + 12.f, c.y + R + 18.f + ts.y);
        hudkit::panel(dl, a, b, t, 1, 0.75f);
        dl->AddText(fs, base * 0.85f, ImVec2(a.x + 12.f, a.y + 3.f), IM_COL32(243, 237, 231, (int)(255 * t)), g_message.c_str());
    }
    dl->AddCircleFilled(ImVec2(c.x + g_v.x * 0.55f * scale, c.y + g_v.y * 0.55f * scale), 5.5f, ImGui::GetColorU32(gold(t)));
    dl->AddCircle(ImVec2(c.x + g_v.x * 0.55f * scale, c.y + g_v.y * 0.55f * scale), 8.f, ImGui::GetColorU32(gold(0.55f * t)), 16, 1.4f);
}

void testOpen(bool open) {
    g_test = open;
    if (open && !g_open) openNow();
    if (!open) { close("self-test"); g_heldSince = 0; }
}

std::vector<std::string> slotIds() {
    std::vector<std::string> out;
    for (Module* m : slots()) out.push_back(m->id());
    return out;
}

bool testToggle(const std::string& id) { return act(modules::find(id)); }

} // namespace pc::ui::wheel
