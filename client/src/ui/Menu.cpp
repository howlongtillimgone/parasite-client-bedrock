// The full in-game menu (Insert; also Right Shift's fallback when the launcher isn't open).
// Command-deck layout: grouped navigation, a compact feature list, and an inspector for the selected
// feature. Same Module objects as the launcher, so the two stay in sync. The mode gate still hides
// overpowered pages and still decides what may run.
#include "pch.hpp"
#include "ui/Ui.hpp"
#include "ui/Art.hpp"
#include "ui/HudEditor.hpp"
#include "ui/HudKit.hpp"
#include "ui/Sound.hpp"
#include "ui/Splash.hpp"
#include "ui/Theme.hpp"
#include "core/Config.hpp"
#include "core/GameInfo.hpp"
#include "core/GameOptions.hpp"
#include "core/Log.hpp"
#include "core/Paths.hpp"
#include "core/ProfilesLocal.hpp"
#include "gate/ModeGate.hpp"
#include "input/Input.hpp"
#include "modules/ModuleManager.hpp"
#include "render/Overlay.hpp"
#include "Version.hpp"

#include <shellapi.h>
#include <cctype>
#include <cstring>

namespace pc::ui {
namespace {

enum class Page { Favourites, Hud, View, Input, Chat, Extras, Movement, Vision, World, Combat, Profiles, Look, Settings, Diagnostics, Search };
struct PageInfo { Page page; const char* label; const char* group; bool op; Category cat; bool features; };
constexpr PageInfo kPages[] = {
    { Page::Favourites, "Favourites", "PLAY", false, Category::Hud, true },
    { Page::Hud, "HUD", "OVERLAY", false, Category::Hud, true },
    { Page::View, "Visuals", "OVERLAY", false, Category::View, true },
    { Page::Input, "Input", "CONTROLS", false, Category::Input, true },
    { Page::Chat, "Chat", "CONTROLS", false, Category::Chat, true },
    { Page::Extras, "Extras", "CLIENT", false, Category::Extras, true },
    { Page::Movement, "Movement", "YOUR WORLDS", true, Category::Movement, true },
    { Page::Vision, "Vision", "YOUR WORLDS", true, Category::Vision, true },
    { Page::World, "World", "YOUR WORLDS", true, Category::World, true },
    { Page::Combat, "Combat", "YOUR WORLDS", true, Category::Combat, true },
    { Page::Profiles, "Profiles", "CLIENT", false, Category::Hud, false },
    { Page::Look, "HUD look", "CLIENT", false, Category::Hud, false },
    { Page::Settings, "Settings", "CLIENT", false, Category::Hud, false },
    { Page::Diagnostics, "Diagnostics", "CLIENT", false, Category::Hud, false },
};

Page g_page = Page::Favourites;
std::string g_capturingFor, g_selected, g_bindMsg, g_bindMsgFor;
uint64_t g_bindMsgAt = 0;
char g_search[64]{};
char g_profileName[48]{};
std::string g_profileMsg;
bool g_confirmUnload = false;
float g_vis = 0.f;
bool g_wasOpen = false;
double g_openedAt = 0;
std::string g_hoverRail;
int g_testPage = -1;
int g_filter = 0;   // 0 all, 1 on, 2 off

constexpr ImVec4 kText{ 0.953f, 0.929f, 0.906f, 1.f }, kDim{ 0.604f, 0.561f, 0.537f, 1.f }, kSoft{ 0.769f, 0.729f, 0.706f, 1.f };
constexpr float kNavW = 214.f, kInspectW = 332.f, kHeaderH = 68.f, kFooterH = 30.f;

bool pageVisible(const PageInfo& p) { return !p.op || gate::allows(gate::Scope::OpSelf); }

void heading(const char* text, float size = 1.7f) {
    ImGui::PushFont(fontDisplay(), ImGui::GetStyle().FontSizeBase * size);
    ImGui::TextUnformatted(text);
    ImGui::PopFont();
}
void eyebrow(const char* text, ImVec4 col = accent()) {
    ImGui::PushFont(fontDisplay(), ImGui::GetStyle().FontSizeBase * 0.78f);
    ImGui::TextColored(col, "%s", text);
    ImGui::PopFont();
}
void dim(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, kDim);
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
}

void star(ImDrawList* dl, ImVec2 c, float r, bool filled, ImU32 col) {
    ImVec2 p[10];
    for (int i = 0; i < 10; ++i) { const float a = -1.5708f + i * 0.6283f; const float rr = i % 2 ? r * 0.42f : r; p[i] = ImVec2(c.x + std::cos(a) * rr, c.y + std::sin(a) * rr); }
    if (filled) dl->AddConcavePolyFilled(p, 10, col);
    else dl->AddPolyline(p, 10, col, ImDrawFlags_Closed, 1.3f);
}

bool starButton(Module* m) {
    const float s = ImGui::GetFrameHeight();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton("##star", ImVec2(s, s));
    const bool hov = ImGui::IsItemHovered();
    if (clicked) { m->setFavourite(!m->favourite()); sound::play(m->favourite() ? sound::Sfx::Chime : sound::Sfx::Tick, 0.5f); }
    star(ImGui::GetWindowDrawList(), ImVec2(p.x + s * 0.5f, p.y + s * 0.5f), s * 0.34f, m->favourite(),
         ImGui::GetColorU32(m->favourite() ? gold() : hov ? kSoft : kDim));
    if (hov) ImGui::SetTooltip(m->favourite() ? "Favourite (on the Quick Wheel). Click to remove." : "Add to favourites (the Quick Wheel shows them).");
    return clicked;
}

void applyBind(Module* m, int k) {
    if (k == -1) { m->setKey(0); g_bindMsg = "key cleared"; }
    else if (k == VK_RSHIFT || k == VK_INSERT) g_bindMsg = k == VK_INSERT ? "Insert opens this menu - pick another key" : "Right Shift brings up the launcher - pick another key";
    else {
        std::vector<std::string> clash;
        for (const auto& a : gameoptions::actionsForKey(k)) clash.push_back("the game's '" + a + "'");
        for (Module* o : modules::all()) if (o != m && o->key() == k) clash.push_back(o->name());
        m->setKey(k);
        g_bindMsg = "now on " + input::keyName(k);
        if (!clash.empty()) { g_bindMsg += " - also used by "; for (size_t i = 0; i < clash.size() && i < 3; ++i) g_bindMsg += (i ? ", " : "") + clash[i]; }
        sound::play(sound::Sfx::Snap, 0.6f);
    }
    g_bindMsgFor = m->id();
    g_bindMsgAt = GetTickCount64();
    g_capturingFor.clear();
}

void keyButton(Module* m, float width = 104.f) {
    const bool capturing = g_capturingFor == m->id();
    if (capturing) {
        const int k = input::pollCapture();
        if (k != 0) applyBind(m, k);
    }
    const std::string label = capturing ? std::string("Press a key...##k") : (m->key() ? input::keyName(m->key()) : std::string("Bind")) + "##k";
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10, 4));
    if (capturing) ImGui::PushStyleColor(ImGuiCol_Button, gold(0.45f));
    if (ImGui::Button(label.c_str(), ImVec2(width, 0)) && !capturing) { g_capturingFor = m->id(); input::beginCapture(); sound::play(sound::Sfx::Tick, 0.5f); }
    if (capturing) ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(capturing ? "Press a key. Esc clears the binding." : "Click to set a key. Keys work while you're playing (not in chat or menus).");
}

void settingsEditor(Module* m) {
    bool changed = false, lookShown = false;
    ImGui::PushItemWidth(-1);
    for (int pass = 0; pass < 2; ++pass)
        for (auto& s : m->settings()) {
            const bool style = s.id.rfind("style.", 0) == 0;
            if (style != (pass == 1)) continue;
            if (style && !lookShown) { lookShown = true; ImGui::Spacing(); eyebrow("LOOK ON THE HUD", gold()); }
            ImGui::PushID(s.id.c_str());
            switch (s.kind) {
            case Setting::Kind::Bool: {
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(s.label.c_str());
                const float sw = ImGui::GetFrameHeight() * 0.82f * 1.85f;
                ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - sw);
                changed |= toggleSwitch("##sw", &s.b);
                break;
            }
            case Setting::Kind::Float: changed |= ImGui::SliderFloat(s.label.c_str(), &s.f, s.fmin, s.fmax, s.format); break;
            case Setting::Kind::Int: changed |= ImGui::SliderInt(s.label.c_str(), &s.i, s.imin, s.imax); break;
            case Setting::Kind::Color: changed |= ImGui::ColorEdit4(s.label.c_str(), &s.color.x, ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_NoInputs); break;
            case Setting::Kind::Text: {
                char buf[512]{};
                strncpy_s(buf, s.text.c_str(), _TRUNCATE);
                if (ImGui::InputText(s.label.c_str(), buf, std::min<size_t>(sizeof(buf), s.maxLen + 1))) { s.text = buf; changed = true; }
                break;
            }
            case Setting::Kind::Choice:
                if (ImGui::BeginCombo(s.label.c_str(), s.choices[(size_t)std::clamp(s.i, 0, (int)s.choices.size() - 1)].c_str())) {
                    for (int k = 0; k < (int)s.choices.size(); ++k)
                        if (ImGui::Selectable(s.choices[(size_t)k].c_str(), k == s.i)) { s.i = k; changed = true; }
                    ImGui::EndCombo();
                }
                break;
            }
            if (!s.help.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", s.help.c_str());
            ImGui::PopID();
        }
    ImGui::PopItemWidth();
    m->onMenuExtra();
    if (changed) config::markDirty();
}

std::string lower(std::string s) { std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); }); return s; }
bool listable(Module* m) { return m->permitted() || !gate::isOverpowered(m->scope()); }

const char* tagOf(Module* m) {
    if (m->paused()) return "PAUSED";
    if (m->scope() == gate::Scope::Restricted) return "SERVER RULES";
    if (m->scope() == gate::Scope::OpSolo) return "SOLO ONLY";
    if (m->scope() != gate::Scope::QoL) return "SELF";
    return nullptr;
}
ImVec4 tagColour(Module* m) {
    if (m->paused()) return ImVec4(0.98f, 0.70f, 0.16f, 1.f);
    if (m->scope() == gate::Scope::Restricted) return ImVec4(0.435f, 0.659f, 1.f, 1.f);
    if (m->scope() == gate::Scope::OpSolo) return gold();
    return ImVec4(0.310f, 0.749f, 0.416f, 1.f);
}

bool passesFilter(Module* m) {
    if (g_filter == 1) return m->enabled();
    if (g_filter == 2) return !m->enabled();
    return true;
}

void featureRow(Module* m) {
    const bool avail = m->available();
    const bool sel = g_selected == m->id();
    const bool paused = m->paused();
    ImGui::PushID(m->id().c_str());
    const ImVec2 q = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x, rh = ImGui::GetFrameHeight() * 1.55f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (sel) {
        dl->AddRectFilled(q, ImVec2(q.x + w, q.y + rh), ImGui::GetColorU32(accent(0.18f)), 4.f);
        dl->AddRectFilledMultiColor(ImVec2(q.x, q.y + 5), ImVec2(q.x + 3.5f, q.y + rh - 5), ImGui::GetColorU32(accent()), ImGui::GetColorU32(accent()), ImGui::GetColorU32(gold()), ImGui::GetColorU32(gold()));
        hudkit::ticks(dl, q, ImVec2(q.x + w, q.y + rh), 0.7f, gold());
    } else if (paused) {
        dl->AddRectFilled(q, ImVec2(q.x + w, q.y + rh), IM_COL32(80, 52, 16, 70), 4.f);
    } else if (m->enabled()) {
        dl->AddRectFilled(q, ImVec2(q.x + w, q.y + rh), ImGui::GetColorU32(accent(0.08f)), 4.f);
    }
    ImGui::SetCursorScreenPos(ImVec2(q.x + 6.f, q.y + (rh - ImGui::GetFrameHeight()) * 0.5f));
    starButton(m);
    ImGui::SameLine(0, 6);
    ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x, q.y));
    const float switchW = ImGui::GetFrameHeight() * 0.82f * 1.85f;
    const float hitW = w - switchW - 18.f;
    if (ImGui::InvisibleButton("##row", ImVec2(hitW - (ImGui::GetCursorScreenPos().x - q.x), rh))) {
        g_selected = m->id();
        sound::play(sound::Sfx::Tick, 0.45f);
    }
    const bool hov = ImGui::IsItemHovered();
    if (hov && !sel) dl->AddRectFilled(q, ImVec2(q.x + w, q.y + rh), IM_COL32(255, 255, 255, 10), 4.f);
    ImFont* fd = fontDisplay();
    const float fs = ImGui::GetFontSize() * 1.02f;
    std::string nm = m->name();
    std::transform(nm.begin(), nm.end(), nm.begin(), [](unsigned char c) { return (char)std::toupper(c); });
    const float nameX = q.x + 10.f + ImGui::GetFrameHeight();
    dl->AddText(fd, fs, ImVec2(nameX, q.y + 5.f), ImGui::GetColorU32(avail ? kText : kDim), nm.c_str());
    std::string sub = avail ? m->description() : ("Unavailable: " + m->unavailableReason());
    if (sub.size() > 64) sub = sub.substr(0, 63) + ".";
    dl->AddText(ImGui::GetFont(), ImGui::GetFontSize() * 0.82f, ImVec2(nameX, q.y + rh - ImGui::GetFontSize() * 0.82f - 5.f), ImGui::GetColorU32(kDim), sub.c_str());
    if (const char* tag = tagOf(m)) {
        const ImVec2 ts = fd->CalcTextSizeA(fs * 0.72f, FLT_MAX, 0.f, tag);
        dl->AddText(fd, fs * 0.72f, ImVec2(q.x + w - switchW - ts.x - 16.f, q.y + 7.f), ImGui::GetColorU32(tagColour(m)), tag);
    }
    if (m->key()) {
        const std::string kn = input::keyName(m->key());
        const ImVec2 ks = ImGui::GetFont()->CalcTextSizeA(ImGui::GetFontSize() * 0.78f, FLT_MAX, 0.f, kn.c_str());
        dl->AddText(ImGui::GetFont(), ImGui::GetFontSize() * 0.78f, ImVec2(q.x + w - switchW - ks.x - 16.f, q.y + rh - ks.y - 6.f), ImGui::GetColorU32(kSoft), kn.c_str());
    }
    ImGui::SetCursorScreenPos(ImVec2(q.x + w - switchW - 8.f, q.y + (rh - ImGui::GetFrameHeight() * 0.82f) * 0.5f));
    if (m->alwaysOn()) { ImGui::AlignTextToFramePadding(); ImGui::TextDisabled(m->isAction() ? "key" : "always"); }
    else {
        bool on = m->enabled();
        if (toggleSwitch("##on", &on, avail)) { m->setEnabled(on); sound::play(m->enabled() ? sound::Sfx::On : sound::Sfx::Off); }
    }
    ImGui::SetCursorScreenPos(ImVec2(q.x, q.y + rh + 3.f));
    ImGui::Dummy(ImVec2(w, 0));
    ImGui::PopID();
}

void featureList(const std::vector<Module*>& list) {
    ImGui::BeginChild("##featlist", ImVec2(0, 0), ImGuiChildFlags_None);
    bool any = false;
    for (Module* m : list) if (passesFilter(m)) { featureRow(m); any = true; }
    if (!any) dim(list.empty() ? "Nothing here." : "Nothing matches this filter.");
    ImGui::EndChild();
}

Module* selectedModule(const std::vector<Module*>& list) {
    if (!g_selected.empty()) {
        for (Module* m : list) if (m->id() == g_selected) return m;
        if (Module* m = modules::find(g_selected); m && listable(m)) return m;
    }
    for (Module* m : list) if (passesFilter(m)) return m;
    return list.empty() ? nullptr : list.front();
}

void inspector(Module* m) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.043f, 0.031f, 0.035f, 0.82f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 14));
    ImGui::BeginChild("##inspect", ImVec2(kInspectW, 0), ImGuiChildFlags_AlwaysUseWindowPadding);
    if (!m) {
        eyebrow("INSPECTOR");
        heading("Pick a feature");
        dim("Click a row on the left to see its settings, key and HUD look.");
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
        return;
    }
    const bool avail = m->available();
    eyebrow(categoryName(m->category()));
    heading(m->name().c_str(), 1.45f);
    if (const char* tag = tagOf(m)) ImGui::TextColored(tagColour(m), "%s", tag);
    ImGui::Spacing();
    dim(avail ? m->description().c_str() : ("Unavailable: " + m->unavailableReason()).c_str());
    ImGui::Spacing();
    starButton(m);
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(m->favourite() ? "Favourite" : "Not a favourite");
    ImGui::Spacing();
    keyButton(m, 140.f);
    ImGui::SameLine();
    if (m->alwaysOn()) { ImGui::AlignTextToFramePadding(); ImGui::TextDisabled(m->isAction() ? "one press" : "always on"); }
    else {
        bool on = m->enabled();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ImGui::GetFrameHeight() * 0.09f);
        if (toggleSwitch("##inson", &on, avail)) { m->setEnabled(on); sound::play(m->enabled() ? sound::Sfx::On : sound::Sfx::Off); }
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(m->enabled() ? "On" : "Off");
    }
    if (g_bindMsgFor == m->id() && GetTickCount64() - g_bindMsgAt < 4000) ImGui::TextColored(gold(), "%s", g_bindMsg.c_str());
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    if (m->settings().empty()) dim("This feature has no settings.");
    else {
        eyebrow("SETTINGS", gold());
        settingsEditor(m);
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

void filterChips() {
    const char* labels[] = { "All", "On", "Off" };
    for (int i = 0; i < 3; ++i) {
        if (i) ImGui::SameLine();
        const bool sel = g_filter == i;
        if (sel) ImGui::PushStyleColor(ImGuiCol_Button, accent(0.75f));
        if (ImGui::Button(labels[i], ImVec2(52, 0))) { g_filter = i; sound::play(sound::Sfx::Tick, 0.4f); }
        if (sel) ImGui::PopStyleColor();
    }
}

void featureDeck(const PageInfo& p, const std::vector<Module*>& list, int hiddenSolo) {
    int onCount = 0, pausedCount = 0;
    for (Module* m : list) { if (m->enabled()) ++onCount; if (m->paused()) ++pausedCount; }
    eyebrow(p.op ? "YOUR WORLDS" : p.page == Page::Favourites ? "QUICK WHEEL" : "FEATURES");
    heading(p.label);
    if (p.page == Page::Favourites) dim("Starred features. They fill the Quick Wheel (hold Left Alt while playing).");
    if (p.op) dim("Overpowered features: they only run in worlds on your PC; the game is checked every time they act.");
    if (!list.empty()) dim(std::format("{} feature{}, {} on{}.", list.size(), list.size() == 1 ? "" : "s", onCount,
                                       pausedCount ? std::format(", {} paused by server rules", pausedCount) : "").c_str());
    ImGui::Spacing();
    filterChips();
    ImGui::Spacing();
    const float listW = ImGui::GetContentRegionAvail().x - kInspectW - 10.f;
    ImGui::BeginChild("##decklist", ImVec2(std::max(220.f, listW), 0), ImGuiChildFlags_None);
    if (list.empty()) dim(p.page == Page::Favourites ? "Nothing starred yet. Click the star on any feature to add it." : "Nothing here.");
    else featureList(list);
    if (hiddenSolo && gate::mode() == gate::Mode::Hosted) dim(std::format("{} more feature(s) are hidden while other players are in your world.", hiddenSolo).c_str());
    ImGui::EndChild();
    ImGui::SameLine(0, 10);
    inspector(selectedModule(list));
}

void featurePage(const PageInfo& p) {
    std::vector<Module*> list;
    int hiddenSolo = 0;
    for (Module* m : modules::all()) {
        if (!listable(m)) { if (m->scope() == gate::Scope::OpSolo && m->category() == p.cat) ++hiddenSolo; continue; }
        if (p.page == Page::Favourites ? m->favourite() : m->category() == p.cat) list.push_back(m);
    }
    featureDeck(p, list, hiddenSolo);
}

void searchPage() {
    const std::string q = lower(g_search);
    std::vector<Module*> list;
    for (Module* m : modules::all())
        if (listable(m) && (lower(m->name()).find(q) != std::string::npos || lower(m->description()).find(q) != std::string::npos)) list.push_back(m);
    PageInfo fake{ Page::Search, "Search", "SEARCH", false, Category::Hud, true };
    eyebrow("SEARCH");
    heading(std::format("\"{}\"", g_search).c_str());
    dim(std::format("{} feature{} found. Overpowered features only show where the mode allows them.", list.size(), list.size() == 1 ? "" : "s").c_str());
    ImGui::Spacing();
    filterChips();
    ImGui::Spacing();
    const float listW = ImGui::GetContentRegionAvail().x - kInspectW - 10.f;
    ImGui::BeginChild("##searchlist", ImVec2(std::max(220.f, listW), 0), ImGuiChildFlags_None);
    if (list.empty()) dim("Nothing matches. Clear the search, or pick a page on the left.");
    else featureList(list);
    ImGui::EndChild();
    ImGui::SameLine(0, 10);
    inspector(selectedModule(list));
    (void)fake;
}

void profilesPage() {
    eyebrow("YOUR SETUPS");
    heading("Profiles");
    dim("A profile is your whole setup: which features are on, their settings, keys and HUD positions. Same files as the launcher's Profiles.");
    ImGui::Spacing();
    const auto names = profiles::list();
    if (names.empty()) dim("No profiles yet.");
    const float tileW = 220.f;
    int col = 0;
    const int cols = std::max(1, (int)(ImGui::GetContentRegionAvail().x / (tileW + 10.f)));
    for (const auto& n : names) {
        ImGui::PushID(n.c_str());
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        ImGui::BeginChild("##ptile", ImVec2(tileW, 108.f), ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_Borders);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 a = ImGui::GetWindowPos(), b(a.x + ImGui::GetWindowWidth(), a.y + ImGui::GetWindowHeight());
        hudkit::ticks(dl, a, b, 0.55f, gold());
        ImGui::PushFont(fontDisplay(), ImGui::GetStyle().FontSizeBase * 1.15f);
        ImGui::TextUnformatted(n.c_str());
        ImGui::PopFont();
        ImGui::Spacing();
        if (ImGui::Button("Apply", ImVec2(90, 0))) {
            const int c = profiles::apply(n);
            g_profileMsg = c < 0 ? n + " couldn't be read" : std::format("{} applied ({} changes)", n, c);
            modules::notify("Profile: " + n, gold());
        }
        ImGui::SameLine();
        if (ImGui::Button("Delete", ImVec2(80, 0))) { profiles::remove(n); g_profileMsg = n + " deleted"; sound::play(sound::Sfx::Off); }
        ImGui::EndChild();
        ImGui::PopID();
        if (++col < cols) ImGui::SameLine(0, 10);
        else col = 0;
        (void)p0;
    }
    if (col) ImGui::NewLine();
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    eyebrow("SAVE WHAT YOU HAVE NOW", gold());
    ImGui::SetNextItemWidth(260);
    ImGui::InputTextWithHint("##pname", "Name, e.g. PvP", g_profileName, sizeof(g_profileName));
    ImGui::SameLine();
    if (ImGui::Button("Save profile") && g_profileName[0]) {
        g_profileMsg = profiles::save(g_profileName) ? std::format("Saved {}", g_profileName) : "Couldn't save that name";
        sound::play(sound::Sfx::Chime, 0.6f);
        g_profileName[0] = 0;
    }
    if (!g_profileMsg.empty()) ImGui::TextColored(gold(), "%s", g_profileMsg.c_str());
}

bool choiceRow(const char* label, int* v, std::initializer_list<const char*> opts) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine(180);
    bool changed = false;
    int i = 0;
    for (const char* o : opts) {
        if (i) ImGui::SameLine();
        const bool sel = *v == i;
        if (sel) ImGui::PushStyleColor(ImGuiCol_Button, accent(0.75f));
        if (ImGui::Button(o)) { *v = i; changed = true; sound::play(sound::Sfx::Tick, 0.5f); }
        if (sel) ImGui::PopStyleColor();
        ++i;
    }
    return changed;
}

bool switchRow(const char* label, bool* v, const char* help = nullptr) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    if (help && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", help);
    ImGui::SameLine(180);
    const bool c = toggleSwitch(label, v);
    if (c) sound::play(*v ? sound::Sfx::On : sound::Sfx::Off, 0.7f);
    return c;
}

void lookPreview() {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x, h = 118.f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    hudkit::panel(dl, p, ImVec2(p.x + w, p.y + h), 1.f, -1, -1.f, 0.f, 7u);
    ImFont* fd = fontDisplay();
    const float base = ImGui::GetFontSize();
    dl->AddText(fd, base * 0.72f, ImVec2(p.x + 16.f, p.y + 16.f), ImGui::GetColorU32(accent()), "FPS");
    dl->AddText(fd, base * 1.7f, ImVec2(p.x + 16.f, p.y + 32.f), ImGui::GetColorU32(kText), "144");
    dl->AddText(fd, base * 0.72f, ImVec2(p.x + 92.f, p.y + 16.f), ImGui::GetColorU32(gold()), "PING");
    dl->AddText(fd, base * 1.7f, ImVec2(p.x + 92.f, p.y + 32.f), ImGui::GetColorU32(kText), "32");
    hudkit::key(dl, ImVec2(p.x + 16.f, p.y + 78.f), ImVec2(p.x + 48.f, p.y + 106.f), 0.85f, 4.f, ink(0.9f), accent(0.9f), 1.f);
    hudkit::key(dl, ImVec2(p.x + 54.f, p.y + 78.f), ImVec2(p.x + 86.f, p.y + 106.f), 0.f, 4.f, ink(0.9f), accent(0.9f), 1.f);
    ImGui::Dummy(ImVec2(w, h + 8.f));
}

void lookPage() {
    Theme& t = theme();
    eyebrow("THE HUD");
    heading("HUD look");
    dim("How every HUD item, toast, the wheel and this menu look. The launcher's Settings > HUD shows the same.");
    ImGui::Spacing();
    const float left = std::max(280.f, ImGui::GetContentRegionAvail().x * 0.42f);
    ImGui::BeginChild("##lookleft", ImVec2(left, 0), ImGuiChildFlags_None);
    eyebrow("PREVIEW", gold());
    lookPreview();
    dim("A live plate in the current style. Frosted blur is DirectX 11; DirectX 12 uses a denser ink wash.");
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Button, accent(0.85f));
    if (ImGui::Button("Edit HUD in the game", ImVec2(-1, 0))) { input::setMenuOpen(false); hudeditor::start(); }
    ImGui::PopStyleColor();
    if (ImGui::Button("Reset HUD positions", ImVec2(-1, 0))) { for (Module* m : modules::all()) m->resetHudPosition(); config::markDirty(); sound::play(sound::Sfx::Off); }
    if (ImGui::Button("Play the splash", ImVec2(-1, 0))) { input::setMenuOpen(false); splash::play(); }
    ImGui::EndChild();
    ImGui::SameLine(0, 16);
    ImGui::BeginChild("##lookright", ImVec2(0, 0), ImGuiChildFlags_None);
    bool changed = false;
    eyebrow("STYLE", gold());
    changed |= choiceRow("Style", &t.hudPreset, { "ParasiteGames", "Minimal", "Classic" });
    changed |= choiceRow("Number style", &t.hudNumbers, { "Big numbers", "Inline" });
    ImGui::Spacing();
    eyebrow("PANEL", gold());
    ImGui::PushItemWidth(220);
    ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted("Panel opacity"); ImGui::SameLine(180);
    changed |= ImGui::SliderFloat("##op", &t.hudBgAlpha, 0.f, 1.f, "%.2f");
    ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted("Corner rounding"); ImGui::SameLine(180);
    changed |= ImGui::SliderFloat("##rd", &t.hudRounding, 0.f, 14.f, "%.0f px");
    ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted("Size"); ImGui::SameLine(180);
    changed |= ImGui::SliderFloat("##sz", &t.uiScale, 0.75f, 1.6f, "%.2fx");
    ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted("Sound effects"); ImGui::SameLine(180);
    float vol = t.soundVolume * 100.f;
    if (ImGui::SliderFloat("##vol", &vol, 0.f, 100.f, vol < 0.5f ? "off" : "%.0f%%")) { t.soundVolume = vol / 100.f; changed = true; }
    if (ImGui::IsItemDeactivatedAfterEdit()) sound::play(sound::Sfx::Chime, 0.6f);
    ImGui::PopItemWidth();
    ImGui::Spacing();
    eyebrow("MOTION AND LIGHT", gold());
    changed |= switchRow("Frosted blur", &t.hudBlur, "The game frosted behind panels. DirectX 11 blurs the frame; DirectX 12 uses a denser ink wash instead.");
    changed |= switchRow("Glow and pulse", &t.hudGlow, "Breathing glows, flares when values change, veins on panel edges.");
    changed |= switchRow("Animations", &t.hudAnim);
    changed |= switchRow("Accent edge", &t.hudAccentEdge, "The red-to-gold edge on HUD panels.");
    changed |= switchRow("Text shadow", &t.hudShadow);
    changed |= switchRow("Splash on load", &t.splash, "The full-screen splash when the client loads.");
    if (changed) { applyStyle(); config::markDirty(); }
    ImGui::EndChild();
}

void openFolder(const std::filesystem::path& p) { ShellExecuteW(nullptr, L"open", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }

void settingsPage() {
    eyebrow("CLIENT");
    heading("Settings");
    Theme& t = theme();
    ImGui::Spacing();
    ImGui::BeginChild("##setlook", ImVec2(0, 92), ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_Borders);
    eyebrow("ACCENT", gold());
    ImGui::PushItemWidth(240);
    if (ImGui::ColorEdit3("Accent colour", &t.accent.x, ImGuiColorEditFlags_NoInputs)) { applyStyle(); config::markDirty(); }
    ImGui::PopItemWidth();
    ImGui::EndChild();
    ImGui::Spacing();
    ImGui::BeginChild("##setkeys", ImVec2(0, 88), ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_Borders);
    eyebrow("KEYS", gold());
    dim("Insert opens this menu. Right Shift brings up the launcher. Left Alt (hold) opens the Quick Wheel - change it on the Quick Wheel feature (Input).");
    ImGui::EndChild();
    ImGui::Spacing();
    ImGui::BeginChild("##setfiles", ImVec2(0, 78), ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_Borders);
    eyebrow("FILES", gold());
    if (ImGui::Button("Open data folder")) openFolder(paths::dataDir());
    ImGui::SameLine();
    if (ImGui::Button("Open screenshots")) openFolder(paths::screenshotsDir());
    ImGui::SameLine();
    if (ImGui::Button("Open logs")) openFolder(paths::logsDir());
    ImGui::EndChild();
    ImGui::Spacing();
    ImGui::BeginChild("##setunload", ImVec2(0, 110), ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_Borders);
    eyebrow("CLIENT", gold());
    dim("Unload removes the client from the game without restarting it. Use the launcher to load it again.");
    if (!g_confirmUnload) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.729f, 0.110f, 0.094f, 1));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.863f, 0.165f, 0.133f, 1));
        if (ImGui::Button("Unload client")) g_confirmUnload = true;
        ImGui::PopStyleColor(2);
    } else {
        ImGui::TextUnformatted("Unload now?");
        ImGui::SameLine();
        if (ImGui::Button("Yes, unload")) { modules::saveAll(); requestUnload(); input::setMenuOpen(false); }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) g_confirmUnload = false;
    }
    ImGui::EndChild();
}

void rail(float h) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.035f, 0.024f, 0.028f, 0.88f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10, 12));
    ImGui::BeginChild("##rail", ImVec2(kNavW, h), ImGuiChildFlags_AlwaysUseWindowPadding);
    std::string hovered;
    const char* lastGroup = "";
    for (const auto& p : kPages) {
        if (!pageVisible(p)) continue;
        if (std::strcmp(p.group, lastGroup) != 0) {
            if (lastGroup[0]) ImGui::Spacing();
            eyebrow(p.group, kDim);
            lastGroup = p.group;
        }
        const bool sel = g_page == p.page && !g_search[0];
        const ImVec2 q = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x, rh = ImGui::GetFrameHeight() * 1.18f;
        if (ImGui::InvisibleButton(p.label, ImVec2(w, rh))) { g_page = p.page; g_selected.clear(); g_search[0] = 0; sound::play(sound::Sfx::Tick, 0.55f); }
        const bool hov = ImGui::IsItemHovered();
        if (hov) hovered = p.label;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        if (sel) {
            hudkit::glow(dl, q, ImVec2(q.x + w, q.y + rh), 4.f, accent(), 0.55f, true);
            dl->AddRectFilled(q, ImVec2(q.x + w, q.y + rh), ImGui::GetColorU32(accent(0.22f)), 4.f);
            dl->AddRectFilledMultiColor(ImVec2(q.x, q.y + 5), ImVec2(q.x + 3.5f, q.y + rh - 5), ImGui::GetColorU32(accent()), ImGui::GetColorU32(accent()), ImGui::GetColorU32(gold()), ImGui::GetColorU32(gold()));
        } else if (hov) dl->AddRectFilled(q, ImVec2(q.x + w, q.y + rh), IM_COL32(255, 255, 255, 12), 4.f);
        std::string label = p.label;
        std::transform(label.begin(), label.end(), label.begin(), [](unsigned char c) { return (char)std::toupper(c); });
        ImFont* f = fontDisplay();
        const float fs = ImGui::GetFontSize() * 0.92f;
        const ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0.f, label.c_str());
        float x = q.x + 12;
        if (p.page == Page::Favourites) { star(dl, ImVec2(x + 6, q.y + rh * 0.5f), 6.f, true, ImGui::GetColorU32(gold())); x += 16; }
        dl->AddText(f, fs, ImVec2(x, q.y + (rh - ts.y) * 0.5f), ImGui::GetColorU32(sel ? kText : kSoft), label.c_str());
        if (p.features) {
            int n = 0;
            for (Module* m : modules::all()) {
                if (!listable(m)) continue;
                if (p.page == Page::Favourites ? m->favourite() : m->category() == p.cat) ++n;
            }
            const std::string count = std::to_string(n);
            const ImVec2 cs = f->CalcTextSizeA(fs * 0.82f, FLT_MAX, 0.f, count.c_str());
            dl->AddText(f, fs * 0.82f, ImVec2(q.x + w - cs.x - 8.f, q.y + (rh - cs.y) * 0.5f), ImGui::GetColorU32(sel ? gold() : kDim), count.c_str());
        }
    }
    if (!hovered.empty() && hovered != g_hoverRail) sound::play(sound::Sfx::Tick, 0.25f);
    g_hoverRail = hovered;
    if (gate::mode() == gate::Mode::Server) {
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Text, modeColor(gate::Mode::Server));
        ImGui::TextWrapped("Server mode: only safe features.");
        ImGui::PopStyleColor();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

} // namespace

void drawMenu() {
    const bool open = input::menuOpen() && !hudeditor::active();
    if (open && !g_wasOpen) { g_openedAt = ImGui::GetTime(); sound::play(sound::Sfx::Open, 0.8f); g_confirmUnload = false; }
    if (!open && g_wasOpen) { sound::play(sound::Sfx::Close, 0.7f); g_capturingFor.clear(); }
    g_wasOpen = open;
    const float target = open ? 1.f : 0.f;
    g_vis = hudkit::animations() ? g_vis + (target - g_vis) * std::min(1.f, ImGui::GetIO().DeltaTime * 10.f) : target;
    if (std::fabs(g_vis - target) < 0.01f) g_vis = target;
    if (g_vis <= 0.f) return;
    const float v = hudkit::ease(g_vis);
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 ds = io.DisplaySize;

    ImDrawList* bg = ImGui::GetBackgroundDrawList();
    const bool frosted = hudkit::frostBackdrop(bg, ImVec2(0, 0), ds, v);
    bg->AddRectFilled(ImVec2(0, 0), ds, ImGui::GetColorU32(ink((frosted ? 0.58f : 0.78f) * v)));
    art::smoke(bg, ImVec2(0, 0), ds, 0.8f * v);
    const float grow = hudkit::ease((float)std::clamp((ImGui::GetTime() - g_openedAt) / 0.9, 0.0, 1.0)) * v;
    art::veins(bg, ImVec2(0, 0), ds, true, grow, 0.75f * v);
    art::veins(bg, ImVec2(0, 0), ds, false, grow, 0.75f * v);

    if (open && ImGui::IsKeyPressed(ImGuiKey_Escape) && g_capturingFor.empty()) { input::setMenuOpen(false); return; }

    const float scale = theme().uiScale;
    const float s = 0.96f + 0.04f * v;
    const ImVec2 size(std::min(1280.f * scale, ds.x * 0.96f) * s, std::min(760.f * scale, ds.y * 0.92f) * s);
    ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    ImGui::SetNextWindowPos(ImVec2(ds.x * 0.5f, ds.y * 0.5f + (1.f - v) * 18.f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, v);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.043f, 0.031f, 0.035f, 0.96f));
    ImGui::PushStyleColor(ImGuiCol_Border, accent(0.5f));
    ImGuiWindowFlags wf = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoMove;
    if (!open) wf |= ImGuiWindowFlags_NoInputs;
    ImGui::Begin("##parasite_menu", nullptr, wf);
    ImGui::PopStyleVar(2);
    const ImVec2 wp = ImGui::GetWindowPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    hudkit::glow(bg, wp, ImVec2(wp.x + size.x, wp.y + size.y), 8.f, accent(), 1.15f * v, true);
    hudkit::ticks(dl, wp, ImVec2(wp.x + size.x, wp.y + size.y), 0.9f * v, gold());

    dl->AddRectFilled(wp, ImVec2(wp.x + size.x, wp.y + kHeaderH), ImGui::GetColorU32(ImVec4(0.055f, 0.038f, 0.042f, 0.98f)), 8.f, ImDrawFlags_RoundCornersTop);
    const ImVec4 modeTint = modeColor(gate::mode());
    dl->AddRectFilledMultiColor(ImVec2(wp.x, wp.y + kHeaderH - 3), ImVec2(wp.x + size.x, wp.y + kHeaderH), ImGui::GetColorU32(accent()), ImGui::GetColorU32(modeTint),
                                ImGui::GetColorU32(modeTint), ImGui::GetColorU32(gold()));
    float hx = 18.f;
    if (art::ready(art::Image::Emblem)) {
        hudkit::glow(dl, ImVec2(wp.x + 20, wp.y + 14), ImVec2(wp.x + 56, wp.y + 50), 18.f, accent(), 0.8f, true);
        art::emblem(dl, ImVec2(wp.x + 16, wp.y + 10), ImVec2(wp.x + 60, wp.y + 54), v);
        hx = 70.f;
    }
    ImGui::SetCursorPos(ImVec2(hx, 12));
    ImGui::PushFont(fontDisplay(), ImGui::GetStyle().FontSizeBase * 1.55f);
    ImGui::TextColored(accent(), "PARASITE");
    ImGui::SameLine(0, 8);
    ImGui::TextUnformatted("CLIENT");
    ImGui::PopFont();
    ImGui::SetCursorPos(ImVec2(hx, 40));
    ImGui::TextDisabled("v%s", PC_VERSION);
    const gate::Mode mode = gate::mode();
    const char* modeText = mode == gate::Mode::SinglePlayer ? "SINGLE-PLAYER" : mode == gate::Mode::Hosted ? "HOSTED - self-only" : "SERVER - safe features only";
    const float searchW = std::min(320.f, size.x * 0.32f);
    ImGui::SetCursorPos(ImVec2(size.x - searchW - 268.f, 20));
    ImGui::SetNextItemWidth(searchW);
    if (open && ImGui::IsKeyPressed(ImGuiKey_F) && io.KeyCtrl) ImGui::SetKeyboardFocusHere();
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12, 8));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, g_search[0] ? 1.f : 0.f);
    if (g_search[0]) ImGui::PushStyleColor(ImGuiCol_Border, gold(0.8f));
    if (ImGui::InputTextWithHint("##search", "Search features (Ctrl+F)", g_search, sizeof(g_search))) g_selected.clear();
    if (g_search[0]) ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    ImGui::SameLine(0, 14);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4);
    pill(modeText, modeColor(mode), ImGui::GetFontSize() * 0.92f);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", gate::snapshot().reason.c_str());

    ImGui::SetCursorPos(ImVec2(0, kHeaderH));
    rail(size.y - kHeaderH - kFooterH);
    ImGui::SetCursorPos(ImVec2(kNavW, kHeaderH));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18, 14));
    ImGui::BeginChild("##page", ImVec2(size.x - kNavW, size.y - kHeaderH - kFooterH), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    if (g_testPage >= 0) { g_page = (Page)g_testPage; g_search[0] = 0; }
    const PageInfo* cur = nullptr;
    for (const auto& p : kPages) if (p.page == g_page && pageVisible(p)) cur = &p;
    if (!cur) { g_page = Page::Favourites; cur = &kPages[0]; }
    if (gate::mode() != gate::Mode::SinglePlayer) {
        ImGui::PushStyleColor(ImGuiCol_Text, modeColor(gate::mode()));
        ImGui::TextWrapped("%s", gate::mode() == gate::Mode::Hosted
            ? "HOSTED: overpowered features stay self-only. Solo-only features are hidden while other players are here."
            : "SERVER: only safe features. Overpowered pages are hidden, and the gate still decides what may run.");
        ImGui::PopStyleColor();
        ImGui::Spacing();
    }
    if (g_search[0]) searchPage();
    else if (cur->features) featurePage(*cur);
    else switch (g_page) {
        case Page::Profiles: profilesPage(); break;
        case Page::Look: lookPage(); break;
        case Page::Settings: settingsPage(); break;
        case Page::Diagnostics: eyebrow("UNDER THE HOOD"); heading("Diagnostics"); drawDiagnostics(); break;
        default: break;
    }
    ImGui::EndChild();

    ImGui::SetCursorPos(ImVec2(kNavW + 16.f, size.y - 22));
    ImGui::TextDisabled("Insert or Esc closes   ·   Right Shift: launcher   ·   hold Left Alt: Quick Wheel   ·   Minecraft %s   ·   %s",
                        game::info().version.c_str(), overlay::status().api.c_str());
    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar();
}

void menuTestPage(int page) { g_testPage = page; }
void menuTestExpand(const char* moduleId) { g_selected = moduleId ? moduleId : ""; }

} // namespace pc::ui
