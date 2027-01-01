#include "pch.hpp"
#include "ui/HudEditor.hpp"
#include "ui/HudKit.hpp"
#include "ui/Theme.hpp"
#include "ui/Art.hpp"
#include "ui/Sound.hpp"
#include "core/Config.hpp"
#include "input/Input.hpp"
#include "ipc/IpcServer.hpp"
#include "modules/ModuleManager.hpp"
#include "sdk/GameUi.hpp"

namespace pc::ui::hudeditor {
namespace {

struct Rect {
    ImVec2 a, b;
    float w() const { return b.x - a.x; }
    float h() const { return b.y - a.y; }
    bool contains(ImVec2 p) const { return p.x >= a.x && p.x <= b.x && p.y >= a.y && p.y <= b.y; }
};

// The game's own HUD parts (through Movable Vanilla HUD): element id there, the control's name, a label.
struct VanillaPart { const char* id; const char* control; const char* label; };
constexpr VanillaPart kVanilla[] = {
    { "hotbar", "centered_gui_elements_at_bottom_middle", "Hotbar (game)" },
    { "chat", "chat_panel", "Chat (game)" },
    { "sidebar", "sidebar", "Scoreboard (game)" },
    { "boss", "boss_health_grid", "Boss bars (game)" },
    { "title", "hud_title_text", "Titles (game)" },
};
constexpr const char* kVanillaModule = "input.vanillahud";

struct Item {
    Module* m = nullptr;          // a client HUD item, or
    const VanillaPart* v = nullptr;   // one of the game's own parts
    Rect r;
    std::string key() const { return m ? m->id() : std::string("vanilla:") + v->id; }
    const char* label() const { return m ? m->name().c_str() : v->label; }
};

struct Undo { std::string key; ImVec2 pos; float size; int vx, vy; };
struct Guide { bool vertical; float at; };

std::vector<Undo> g_undo;
std::string g_sel;
bool g_dragging = false, g_resizing = false;
ImVec2 g_grab{}, g_dragStart{};
float g_startSize = 1.f, g_startW = 1.f;
int g_startVx = 0, g_startVy = 0;
bool g_snap = true, g_grid = true, g_addOpen = false;
char g_search[64]{};
std::vector<Guide> g_guides;
bool g_wasActive = false;

ImVec2 display() { return ImGui::GetIO().DisplaySize; }

bool shown(Module* m) { return m->enabled() && m->hudLastDrawn() && GetTickCount64() - m->hudLastDrawn() < 600 && m->hudLastSize().x > 0; }

Rect rectOf(Module* m) {
    const ImVec2 ds = display(), p = m->hudLastPos(), s = m->hudLastSize();
    return { ImVec2(p.x * ds.x, p.y * ds.y), ImVec2((p.x + s.x) * ds.x, (p.y + s.y) * ds.y) };
}

Module* vanillaModule() { return modules::find(kVanillaModule); }

int* vanillaSetting(const VanillaPart* v, char axis) {
    Module* vm = vanillaModule();
    if (!vm) return nullptr;
    Setting* s = vm->findSetting((std::string(v->id) + "." + axis).c_str());
    return s ? &s->i : nullptr;
}

std::vector<Item> items() {
    std::vector<Item> out;
    for (Module* m : modules::all())
        if (shown(m)) out.push_back({ m, nullptr, rectOf(m) });
    if (Module* vm = vanillaModule(); vm && vm->available() && vm->permitted())
        for (const auto& r : sdk::gameui::vanillaRects())
            for (const auto& v : kVanilla)
                if (r.control == v.control && r.w > 4 && r.h > 4) out.push_back({ nullptr, &v, { ImVec2(r.x, r.y), ImVec2(r.x + r.w, r.y + r.h) } });
    return out;
}

// Snap a box of size sz at pos to the screen edges and centre lines and to the other items' edges and centres.
ImVec2 snap(ImVec2 pos, ImVec2 sz, const std::vector<Rect>& others, std::vector<Guide>& guides, std::string* what) {
    const ImVec2 ds = display();
    constexpr float margin = 6.f, reach = 8.f, gap = 4.f;
    struct C { float v, line; const char* name; };
    std::vector<C> xs{ { margin, margin, "the left edge" }, { ds.x - margin - sz.x, ds.x - margin, "the right edge" }, { (ds.x - sz.x) * 0.5f, ds.x * 0.5f, "the centre" } };
    std::vector<C> ys{ { margin, margin, "the top edge" }, { ds.y - margin - sz.y, ds.y - margin, "the bottom edge" }, { (ds.y - sz.y) * 0.5f, ds.y * 0.5f, "the centre" } };
    for (const Rect& o : others) {
        xs.push_back({ o.a.x, o.a.x, "another item" });
        xs.push_back({ o.b.x - sz.x, o.b.x, "another item" });
        xs.push_back({ o.b.x + gap, o.b.x, "another item" });
        xs.push_back({ o.a.x - gap - sz.x, o.a.x, "another item" });
        ys.push_back({ o.a.y, o.a.y, "another item" });
        ys.push_back({ o.b.y - sz.y, o.b.y, "another item" });
        ys.push_back({ o.b.y + gap, o.b.y, "another item" });
        ys.push_back({ o.a.y - gap - sz.y, o.a.y, "another item" });
    }
    auto best = [&](float cur, const std::vector<C>& cs, const C*& out) {
        float d = reach;
        out = nullptr;
        for (const C& c : cs) if (std::fabs(c.v - cur) < d) { d = std::fabs(c.v - cur); out = &c; }
    };
    const C *bx, *by;
    best(pos.x, xs, bx);
    best(pos.y, ys, by);
    if (bx) { pos.x = bx->v; guides.push_back({ true, bx->line }); }
    if (by) { pos.y = by->v; guides.push_back({ false, by->line }); }
    if (what) *what = bx ? bx->name : by ? by->name : "";
    return pos;
}

void pushUndo(const Item& it) {
    Undo u{ it.key(), ImVec2(-1, -1), 1.f, 0, 0 };
    if (it.m) {
        u.pos = it.m->hudPosition(ImVec2(it.r.a.x / display().x, it.r.a.y / display().y));
        if (Setting* s = it.m->findSetting("style.size")) u.size = s->f;
    } else {
        if (int* x = vanillaSetting(it.v, 'x')) u.vx = *x;
        if (int* y = vanillaSetting(it.v, 'y')) u.vy = *y;
    }
    if (g_undo.size() > 64) g_undo.erase(g_undo.begin());
    g_undo.push_back(std::move(u));
}

bool undo() {
    if (g_undo.empty()) return false;
    const Undo u = g_undo.back();
    g_undo.pop_back();
    if (u.key.rfind("vanilla:", 0) == 0) {
        for (const auto& v : kVanilla)
            if (u.key == std::string("vanilla:") + v.id) {
                if (int* x = vanillaSetting(&v, 'x')) *x = u.vx;
                if (int* y = vanillaSetting(&v, 'y')) *y = u.vy;
            }
    } else if (Module* m = modules::find(u.key)) {
        if (u.pos.x >= 0) m->setHudPosition(u.pos);
        if (Setting* s = m->findSetting("style.size")) s->f = u.size;
    }
    config::markDirty();
    return true;
}

void stylePanel(const Item& it) {
    const ImVec2 ds = display();
    const float w = 250.f;
    ImVec2 pos(it.r.b.x + 12.f, it.r.a.y);
    if (pos.x + w > ds.x - 8.f) pos.x = it.r.a.x - w - 12.f;
    pos.x = std::clamp(pos.x, 8.f, ds.x - w - 8.f);
    pos.y = std::clamp(pos.y, 60.f, ds.y - 280.f);
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(w, 0));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.051f, 0.035f, 0.039f, 0.96f));
    ImGui::PushStyleColor(ImGuiCol_Border, accent(0.55f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14, 12));
    ImGui::Begin("##hudstyle", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PushFont(fontDisplay(), ImGui::GetStyle().FontSizeBase * 1.15f);
    ImGui::TextColored(accent(), "%s", it.label());
    ImGui::PopFont();
    ImGui::TextDisabled("Style this item");
    ImGui::Separator();
    if (it.m) {
        Module* m = it.m;
        auto combo = [&](const char* id) {
            Setting* s = m->findSetting(id);
            if (!s || s->choices.empty()) return;
            ImGui::SetNextItemWidth(130.f);
            if (ImGui::BeginCombo(s->label.c_str(), s->choices[(size_t)std::clamp(s->i, 0, (int)s->choices.size() - 1)].c_str())) {
                for (int i = 0; i < (int)s->choices.size(); ++i)
                    if (ImGui::Selectable(s->choices[(size_t)i].c_str(), i == s->i)) { s->i = i; config::markDirty(); }
                ImGui::EndCombo();
            }
        };
        if (Setting* s = m->findSetting("style.size")) {
            ImGui::SetNextItemWidth(130.f);
            if (ImGui::SliderFloat("Size", &s->f, s->fmin, s->fmax, "%.1fx")) config::markDirty();
        }
        combo("style.bg");
        combo("style.accent");
        combo("style.layout");
        combo("style.label");
        if (Setting* l = m->findSetting("style.label"); l && l->i == 3)
            if (Setting* c = m->findSetting("style.labelColour"); c && ImGui::ColorEdit3("Colour", &c->color.x, ImGuiColorEditFlags_NoInputs)) config::markDirty();
        if (ImGui::Button("Reset position")) { pushUndo(it); m->resetHudPosition(); config::markDirty(); }
        ImGui::SameLine();
        if (ImGui::Button("Switch off")) { m->setEnabled(false); g_sel.clear(); }
        ImGui::TextDisabled("More settings in the launcher.");
    } else {
        Module* vm = vanillaModule();
        if (Setting* h = vm ? vm->findSetting((std::string(it.v->id) + ".hide").c_str()) : nullptr) {
            if (ImGui::Checkbox("Hide it", &h->b)) { if (!vm->enabled()) vm->setEnabled(true); config::markDirty(); }
        }
        if (ImGui::Button("Put it back")) {
            pushUndo(it);
            if (int* x = vanillaSetting(it.v, 'x')) *x = 0;
            if (int* y = vanillaSetting(it.v, 'y')) *y = 0;
            config::markDirty();
        }
        ImGui::TextDisabled("Moves the game's own %s.", it.v->label);
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}

void addPanel() {
    const ImVec2 ds = display();
    ImGui::SetNextWindowPos(ImVec2(ds.x * 0.5f - 160.f, 70.f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(320.f, 0));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.051f, 0.035f, 0.039f, 0.96f));
    ImGui::PushStyleColor(ImGuiCol_Border, accent(0.55f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14, 12));
    ImGui::Begin("##hudadd", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PushFont(fontDisplay(), ImGui::GetStyle().FontSizeBase * 1.15f);
    ImGui::TextColored(accent(), "ADD A HUD ITEM");
    ImGui::PopFont();
    ImGui::SetNextItemWidth(-1);
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::InputTextWithHint("##hudsearch", "Search...", g_search, sizeof(g_search));
    std::string q = g_search;
    std::transform(q.begin(), q.end(), q.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    int n = 0;
    ImGui::BeginChild("##hudaddlist", ImVec2(0, 260.f));
    for (Module* m : modules::all()) {
        if (m->category() != Category::Hud || m->enabled() || m->alwaysOn() || !m->available() || !m->permitted()) continue;
        std::string name = m->name();
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return (char)std::tolower(c); });
        if (!q.empty() && name.find(q) == std::string::npos) continue;
        ++n;
        if (ImGui::Selectable(m->name().c_str())) {
            m->setEnabled(true);
            g_sel = m->id();
            g_addOpen = false;
        }
        if (ImGui::IsItemHovered() && !m->description().empty()) ImGui::SetTooltip("%s", m->description().c_str());
    }
    if (!n) ImGui::TextDisabled(q.empty() ? "Every HUD item is already on." : "Nothing matches.");
    ImGui::EndChild();
    if (ImGui::Button("Close")) g_addOpen = false;
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}

void topBar() {
    const ImVec2 ds = display();
    ImGui::SetNextWindowPos(ImVec2(ds.x * 0.5f, 14.f), ImGuiCond_Always, ImVec2(0.5f, 0.f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.051f, 0.035f, 0.039f, 0.96f));
    ImGui::PushStyleColor(ImGuiCol_Border, accent(0.55f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 10));
    ImGui::Begin("##hudtop", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PushFont(fontDisplay(), ImGui::GetStyle().FontSizeBase * 1.2f);
    ImGui::TextColored(accent(), "EDIT HUD");
    ImGui::PopFont();
    ImGui::SameLine();
    ImGui::TextDisabled("drag to move   ·   corner to resize   ·   click for style   ·   Alt: no snapping   ·   Ctrl+Z undo");
    if (ImGui::Button("Add item")) g_addOpen = !g_addOpen;
    ImGui::SameLine();
    ImGui::Checkbox("Snap", &g_snap);
    ImGui::SameLine();
    ImGui::Checkbox("Grid", &g_grid);
    ImGui::SameLine();
    ImGui::BeginDisabled(g_undo.empty());
    if (ImGui::Button("Undo")) undo();
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Reset all")) {
        for (const Item& it : items())
            if (it.m) { pushUndo(it); it.m->resetHudPosition(); }
        config::markDirty();
    }
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, accent(0.85f));
    if (ImGui::Button("Done")) stop();
    ImGui::PopStyleColor();
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}

} // namespace

bool active() { return ipc::hudEditing(); }

void start() {
    if (active()) return;
    ipc::beginHudEdit();
}

void stop() {
    if (!active()) return;
    ipc::endHudEdit();
}

void frame() {
    const bool on = active();
    if (on != g_wasActive) {
        g_wasActive = on;
        sdk::gameui::setProbe(on);
        g_dragging = g_resizing = false;
        g_guides.clear();
        if (!on) { g_sel.clear(); g_addOpen = false; config::markDirty(); }
        else g_undo.clear();
    }
    if (!on) return;

    ImGuiIO& io = ImGui::GetIO();
    const ImVec2 ds = display();
    ImDrawList* bg = ImGui::GetBackgroundDrawList();
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    const bool frosted = hudkit::frostBackdrop(bg, ImVec2(0, 0), ds, 1.f);
    bg->AddRectFilled(ImVec2(0, 0), ds, ImGui::GetColorU32(ink(frosted ? 0.38f : 0.58f)));
    art::smoke(bg, ImVec2(0, 0), ds, 0.35f);
    if (g_grid) {
        for (float x = 32.f; x < ds.x; x += 32.f) bg->AddLine(ImVec2(x, 0), ImVec2(x, ds.y), IM_COL32(255, 255, 255, 12));
        for (float y = 32.f; y < ds.y; y += 32.f) bg->AddLine(ImVec2(0, y), ImVec2(ds.x, y), IM_COL32(255, 255, 255, 12));
    }
    art::veins(bg, ImVec2(0, 0), ds, true, 0.55f, 0.45f);    // a dramatic frame
    art::veins(bg, ImVec2(0, 0), ds, false, 0.55f, 0.45f);
    bg->AddLine(ImVec2(ds.x * 0.5f, 0), ImVec2(ds.x * 0.5f, ds.y), ImGui::GetColorU32(accent(0.16f)));
    bg->AddLine(ImVec2(0, ds.y * 0.5f), ImVec2(ds.x, ds.y * 0.5f), ImGui::GetColorU32(gold(0.12f)));

    std::vector<Item> all = items();
    const bool overTools = ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow) || ImGui::IsAnyItemActive();
    const ImVec2 mouse = io.MousePos;
    const Item* hovered = nullptr;
    for (const Item& it : all) if (it.r.contains(mouse)) { if (!hovered || it.r.w() * it.r.h() < hovered->r.w() * hovered->r.h()) hovered = &it; }
    const Item* selected = nullptr;
    for (const Item& it : all) if (it.key() == g_sel) selected = &it;

    // Start a drag / resize.
    if (!overTools && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        const Item* target = nullptr;
        bool handle = false;
        if (selected && selected->m) {
            const ImVec2 h = selected->r.b;
            if (std::fabs(mouse.x - h.x) < 9.f && std::fabs(mouse.y - h.y) < 9.f) { target = selected; handle = true; }
        }
        if (!target) target = hovered;
        if (target) {
            g_sel = target->key();
            pushUndo(*target);
            g_grab = ImVec2(mouse.x - target->r.a.x, mouse.y - target->r.a.y);
            g_dragStart = mouse;
            if (handle) {
                g_resizing = true;
                Setting* s = target->m->findSetting("style.size");
                g_startSize = s ? s->f : 1.f;
                g_startW = std::max(8.f, target->r.w());
            } else {
                g_dragging = true;
                if (target->v) {
                    g_startVx = vanillaSetting(target->v, 'x') ? *vanillaSetting(target->v, 'x') : 0;
                    g_startVy = vanillaSetting(target->v, 'y') ? *vanillaSetting(target->v, 'y') : 0;
                }
            }
            selected = target;
        } else {
            g_sel.clear();
            selected = nullptr;
        }
    }
    g_guides.clear();
    if ((g_dragging || g_resizing) && !io.MouseDown[ImGuiMouseButton_Left]) { g_dragging = g_resizing = false; config::markDirty(); }
    if (selected && g_dragging) {
        if (selected->m) {
            std::vector<Rect> others;
            for (const Item& it : all) if (it.key() != selected->key()) others.push_back(it.r);
            ImVec2 pos(mouse.x - g_grab.x, mouse.y - g_grab.y);
            if (g_snap && !io.KeyAlt) pos = snap(pos, ImVec2(selected->r.w(), selected->r.h()), others, g_guides, nullptr);
            selected->m->setHudPosition(ImVec2(pos.x / ds.x, pos.y / ds.y));
        } else if (Module* vm = vanillaModule()) {
            const float scale = sdk::gameui::uiScale();
            if (scale > 0.f) {
                if (!vm->enabled()) vm->setEnabled(true);
                if (int* x = vanillaSetting(selected->v, 'x')) *x = std::clamp(g_startVx + (int)std::lround((mouse.x - g_dragStart.x) / scale), -400, 400);
                if (int* y = vanillaSetting(selected->v, 'y')) *y = std::clamp(g_startVy + (int)std::lround((mouse.y - g_dragStart.y) / scale), -300, 300);
            }
        }
    }
    if (selected && g_resizing && selected->m) {
        if (Setting* s = selected->m->findSetting("style.size")) {
            const float w = std::max(8.f, g_startW + (mouse.x - g_dragStart.x));
            s->f = std::clamp(g_startSize * w / g_startW, s->fmin, s->fmax);
        }
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Z) && io.KeyCtrl) undo();
    if (ImGui::IsKeyPressed(ImGuiKey_Escape) && !g_addOpen) { stop(); return; }
    if (ImGui::IsKeyPressed(ImGuiKey_Escape) && g_addOpen) g_addOpen = false;

    // Boxes, names, the resize handle and the snap guides.
    for (const Item& it : all) {
        const bool sel = it.key() == g_sel, hov = hovered == &it;
        const ImU32 line = sel ? ImGui::GetColorU32(accent()) : it.v ? ImGui::GetColorU32(gold(hov ? 0.9f : 0.55f)) : IM_COL32(255, 255, 255, hov ? 150 : 70);
        if (it.v) fg->AddRectFilled(it.r.a, it.r.b, ImGui::GetColorU32(gold(0.06f)), 4.f);
        if (sel) hudkit::glow(fg, it.r.a, it.r.b, 5.f, accent(), 0.9f, false);
        fg->AddRect(ImVec2(it.r.a.x - 2, it.r.a.y - 2), ImVec2(it.r.b.x + 2, it.r.b.y + 2), line, 5.f, 0, sel ? 2.2f : 1.f);
        if (sel) hudkit::ticks(fg, ImVec2(it.r.a.x - 3, it.r.a.y - 3), ImVec2(it.r.b.x + 3, it.r.b.y + 3), 0.95f, gold());
        if (sel || hov) {
            const char* name = it.label();
            ImFont* f = fontSemibold();
            const float fs = ImGui::GetFontSize() * 0.8f;
            const ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0.f, name);
            const ImVec2 la(it.r.a.x - 2, it.r.a.y - ts.y - 8.f);
            fg->AddRectFilled(la, ImVec2(la.x + ts.x + 10.f, la.y + ts.y + 4.f), ImGui::GetColorU32(sel ? accent(0.95f) : ink(0.9f)), 3.f);
            fg->AddText(fontDisplay(), fs, ImVec2(la.x + 5.f, la.y + 2.f), IM_COL32(243, 237, 231, 255), name);
        }
        if (sel && it.m) fg->AddRectFilled(ImVec2(it.r.b.x - 5, it.r.b.y - 5), ImVec2(it.r.b.x + 5, it.r.b.y + 5), ImGui::GetColorU32(gold()), 2.f);
    }
    for (const Guide& g : g_guides) {   // glowing gold guides
        const ImVec2 a = g.vertical ? ImVec2(g.at, 0) : ImVec2(0, g.at), b = g.vertical ? ImVec2(g.at, ds.y) : ImVec2(ds.x, g.at);
        fg->AddLine(a, b, ImGui::GetColorU32(gold(0.18f)), 7.f);
        fg->AddLine(a, b, ImGui::GetColorU32(gold(0.35f)), 3.f);
        fg->AddLine(a, b, ImGui::GetColorU32(gold(0.95f)), 1.f);
    }
    static bool snappedBefore = false;   // a tick when an item snaps
    if (!g_guides.empty() && !snappedBefore && g_dragging) sound::play(sound::Sfx::Snap, 0.6f);
    snappedBefore = !g_guides.empty();

    topBar();
    if (!active()) return;
    if (g_addOpen) addPanel();
    else if (selected && !g_dragging && !g_resizing) stylePanel(*selected);
}

DragResult testDrag(const std::string& moduleId, float dx, float dy) {
    DragResult r;
    Module* m = modules::find(moduleId);
    if (!m || !shown(m)) return r;
    std::vector<Rect> others;
    for (const Item& it : items()) if (it.key() != moduleId) others.push_back(it.r);
    const Rect me = rectOf(m);
    pushUndo({ m, nullptr, me });
    std::vector<Guide> guides;
    std::string what;
    const ImVec2 pos = snap(ImVec2(me.a.x + dx, me.a.y + dy), ImVec2(me.w(), me.h()), others, guides, &what);
    m->setHudPosition(ImVec2(pos.x / display().x, pos.y / display().y));
    r.ok = true;
    r.x = pos.x; r.y = pos.y;
    r.snappedTo = what;
    return r;
}

bool testUndo() { return undo(); }

} // namespace pc::ui::hudeditor
