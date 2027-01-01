#include "pch.hpp"
#include "modules/Module.hpp"
#include "core/Config.hpp"
#include "core/Log.hpp"
#include "gate/ModeGate.hpp"
#include "rules/ServerRules.hpp"
#include "input/Input.hpp"
#include "ui/Theme.hpp"
#include "modules/HudText.hpp"
#include "ui/HudKit.hpp"
#include "ui/HudEditor.hpp"

namespace pc {
namespace {
// HUD items still at their default spots, as drawn this frame: a later one is pushed down below any it would overlap
// (big numbers made items taller than the default spots were spaced for). Items you placed yourself never move.
struct FlowRect { ImVec2 a, b; };
std::vector<FlowRect> g_flow;
int g_flowFrame = -1;

// Stronger default HUD zones. Items the player has moved keep their saved spot.
ImVec2 defaultHudFrac(const std::string& id, ImVec2 fallback) {
    static const std::unordered_map<std::string, ImVec2> k{
        { "hud.badge", { 0.012f, 0.012f } },
        { "hud.fps", { 0.012f, 0.078f } },
        { "hud.frametime", { 0.012f, 0.118f } },
        { "hud.fpsgraph", { 0.012f, 0.150f } },
        { "hud.cps", { 0.012f, 0.198f } },
        { "hud.clock", { 0.012f, 0.238f } },
        { "hud.ping", { 0.012f, 0.278f } },
        { "hud.pinggraph", { 0.012f, 0.318f } },
        { "hud.coords", { 0.012f, 0.358f } },
        { "hud.chunk", { 0.012f, 0.402f } },
        { "hud.speed", { 0.012f, 0.442f } },
        { "hud.velocity", { 0.012f, 0.478f } },
        { "hud.health", { 0.012f, 0.518f } },
        { "hud.hunger", { 0.012f, 0.558f } },
        { "hud.xp", { 0.012f, 0.598f } },
        { "hud.combo", { 0.118f, 0.078f } },
        { "hud.reach", { 0.118f, 0.118f } },
        { "hud.hitping", { 0.118f, 0.158f } },
        { "hud.oppreach", { 0.118f, 0.198f } },
        { "hud.direction", { 0.36f, 0.012f } },
        { "hud.lookingat", { 0.40f, 0.058f } },
        { "hud.blockface", { 0.42f, 0.092f } },
        { "hud.dimension", { 0.42f, 0.124f } },
        { "hud.breakprogress", { 0.40f, 0.158f } },
        { "hud.session", { 0.58f, 0.012f } },
        { "extras.notes", { 0.70f, 0.012f } },
        { "hud.arraylist", { 0.86f, 0.012f } },
        { "hud.keybinds", { 0.86f, 0.30f } },
        { "vision.radar", { 0.86f, 0.42f } },
        { "vision.playerradar", { 0.86f, 0.42f } },
        { "hud.potions", { 0.86f, 0.42f } },
        { "hud.armour", { 0.86f, 0.54f } },
        { "hud.inventory", { 0.86f, 0.62f } },
        { "hud.itemfinder", { 0.86f, 0.48f } },
        { "hud.heldcount", { 0.78f, 0.70f } },
        { "hud.arrows", { 0.78f, 0.62f } },
        { "hud.totems", { 0.78f, 0.66f } },
        { "hud.pots", { 0.78f, 0.70f } },
        { "hud.keystrokes", { 0.012f, 0.70f } },
        { "hud.mousestrokes", { 0.145f, 0.70f } },
        { "hud.hotbar", { 0.32f, 0.72f } },
        { "input.togglesprint", { 0.012f, 0.86f } },
        { "input.togglesneak", { 0.012f, 0.83f } },
        { "input.autowalk", { 0.012f, 0.88f } },
        { "input.togglejump", { 0.012f, 0.85f } },
        { "chat.mute", { 0.012f, 0.64f } },
        { "hud.memory", { 0.118f, 0.238f } },
        { "hud.players", { 0.118f, 0.278f } },
        { "hud.entities", { 0.118f, 0.318f } },
        { "hud.status", { 0.118f, 0.358f } },
        { "hud.fall", { 0.118f, 0.398f } },
        { "hud.stopwatch", { 0.118f, 0.438f } },
        { "hud.uptime", { 0.118f, 0.478f } },
        { "misc.server", { 0.118f, 0.518f } },
        { "chat.deathlog", { 0.40f, 0.20f } },
        { "world.portalcalc", { 0.36f, 0.20f } },
    };
    const auto it = k.find(id);
    return it == k.end() ? fallback : it->second;
}
}

const char* categoryName(Category c) {
    switch (c) {
    case Category::Hud: return "HUD";
    case Category::View: return "Visuals";
    case Category::Input: return "Input";
    case Category::Chat: return "Chat";
    case Category::Extras: return "Extras";
    case Category::Movement: return "Movement";
    case Category::Vision: return "Vision";
    case Category::World: return "World";
    case Category::Combat: return "Combat";
    }
    return "?";
}

Module::Module(std::string id, std::string name, std::string description, Category category, gate::Scope scope)
    : m_id(std::move(id)), m_name(std::move(name)), m_description(std::move(description)), m_category(category), m_scope(scope) {}

bool Module::permitted() const {
    if (m_scope == gate::Scope::Restricted) return rules::permits(m_id);
    return gate::allows(m_scope);
}

void Module::setEnabled(bool on) {
    if (alwaysOn()) on = true;
    if (on == m_enabled) return;
    // Refused: no game data, or not allowed in this mode. Server-rules features may be switched on anywhere:
    // they only run while permitted (see onPause).
    if (on && (!available() || (!permitted() && m_scope != gate::Scope::Restricted))) return;
    m_enabled = on;
    if (!on) m_disabledAt = GetTickCount64();
    if (on) onEnable(); else onDisable();
    config::markDirty();
}

void Module::setFavourite(bool on) {
    if (m_favourite == on) return;
    m_favourite = on;
    config::markDirty();
}

bool Module::hudFading() const {
    return !m_enabled && m_category == Category::Hud && !holdKey() && m_disabledAt && m_hudDrawnAt &&
           GetTickCount64() - m_disabledAt < 260 && m_hudDrawnAt + 400 > m_disabledAt;
}

Setting* Module::findSetting(const char* id) {
    for (auto& s : m_settings) if (s.id == id) return &s;
    return nullptr;
}

void Module::setKey(int vk) {
    m_key = vk;
    config::markDirty();
}

std::string& Module::addText(const char* id, const char* label, std::string def, size_t maxLen, const char* help) {
    Setting& s = m_settings.emplace_back();
    s.kind = Setting::Kind::Text; s.id = id; s.label = label; s.help = help; s.text = std::move(def); s.maxLen = maxLen;
    return s.text;
}

bool& Module::addBool(const char* id, const char* label, bool def, const char* help) {
    Setting& s = m_settings.emplace_back();
    s.kind = Setting::Kind::Bool; s.id = id; s.label = label; s.help = help; s.b = def;
    return s.b;
}

float& Module::addFloat(const char* id, const char* label, float def, float min, float max, const char* format, const char* help) {
    Setting& s = m_settings.emplace_back();
    s.kind = Setting::Kind::Float; s.id = id; s.label = label; s.help = help; s.f = def; s.fmin = min; s.fmax = max; s.format = format;
    return s.f;
}

int& Module::addInt(const char* id, const char* label, int def, int min, int max, const char* help) {
    Setting& s = m_settings.emplace_back();
    s.kind = Setting::Kind::Int; s.id = id; s.label = label; s.help = help; s.i = def; s.imin = min; s.imax = max;
    return s.i;
}

ImVec4& Module::addColor(const char* id, const char* label, ImVec4 def, const char* help) {
    Setting& s = m_settings.emplace_back();
    s.kind = Setting::Kind::Color; s.id = id; s.label = label; s.help = help; s.color = def;
    return s.color;
}

int& Module::addChoice(const char* id, const char* label, std::vector<std::string> choices, int def, const char* help) {
    Setting& s = m_settings.emplace_back();
    s.kind = Setting::Kind::Choice; s.id = id; s.label = label; s.help = help; s.i = def; s.choices = std::move(choices);
    s.imin = 0; s.imax = (int)s.choices.size() - 1;
    return s.i;
}

void Module::load(const json::Value& v) {
    if (!v.isObject()) return;
    // Only QoL and server-rules features remember being on; overpowered ones always start off.
    if (const auto* e = v.find("enabled"); e && !gate::isOverpowered(m_scope) && !alwaysOn() && rememberEnabled()) {
        const bool on = e->asBool(m_enabled);
        if (on != m_enabled) { m_enabled = on; if (on) onEnable(); }
    }
    if (const auto* k = v.find("key")) m_key = (int)k->asNumber(m_key);
    if (const auto* f = v.find("fav")) m_favourite = f->asBool(false);
    if (const auto* h = v.find("hud"); h && h->array() && h->array()->size() == 2)
        m_hudPos = ImVec2((float)(*h->array())[0].asNumber(-1), (float)(*h->array())[1].asNumber(-1));
    const auto* st = v.find("settings");
    if (!st) return;
    for (auto& s : m_settings) {
        const auto* sv = st->find(s.id);
        if (!sv) continue;
        switch (s.kind) {
        case Setting::Kind::Bool: s.b = sv->asBool(s.b); break;
        case Setting::Kind::Float: s.f = std::clamp((float)sv->asNumber(s.f), s.fmin, s.fmax); break;
        case Setting::Kind::Int:
        case Setting::Kind::Choice: s.i = std::clamp((int)sv->asNumber(s.i), s.imin, s.imax); break;
        case Setting::Kind::Color:
            if (const auto* a = sv->array(); a && a->size() == 4)
                s.color = ImVec4((float)(*a)[0].asNumber(), (float)(*a)[1].asNumber(), (float)(*a)[2].asNumber(), (float)(*a)[3].asNumber());
            break;
        case Setting::Kind::Text:
            if (sv->isString()) s.text = sv->asString().substr(0, s.maxLen);
            break;
        }
    }
}

json::Value Module::save() const {
    json::Object o;
    o["enabled"] = m_enabled;
    o["key"] = m_key;
    if (m_favourite) o["fav"] = true;
    if (m_hudPos.x >= 0) o["hud"] = json::Array{ json::Value((double)m_hudPos.x), json::Value((double)m_hudPos.y) };
    json::Object st;
    for (const auto& s : m_settings) {
        switch (s.kind) {
        case Setting::Kind::Bool: st[s.id] = s.b; break;
        case Setting::Kind::Float: st[s.id] = (double)s.f; break;
        case Setting::Kind::Int:
        case Setting::Kind::Choice: st[s.id] = s.i; break;
        case Setting::Kind::Color:
            st[s.id] = json::Array{ json::Value((double)s.color.x), json::Value((double)s.color.y), json::Value((double)s.color.z), json::Value((double)s.color.w) };
            break;
        case Setting::Kind::Text: st[s.id] = s.text; break;
        }
    }
    o["settings"] = std::move(st);
    return o;
}

void Module::addHudStyle() {
    if (m_styleSize) return;
    m_styleSize = &addFloat("style.size", "Size", 1.f, 0.6f, 2.5f, "%.1fx", "How big this HUD item is.");
    m_styleBg = &addChoice("style.bg", "Background", { "Like the theme", "Always", "None" }, 0);
    m_styleLabel = &addChoice("style.label", "Label colour", { "Accent", "Gold", "White", "Custom" }, 0);
    m_styleLabelColour = &addColor("style.labelColour", "Custom label colour", ImVec4(0.435f, 0.659f, 1.f, 1.f));
    m_styleAccent = &addChoice("style.accent", "Accent edge", { "Like the theme", "On", "Off" }, 0, "The red-to-gold edge on the left of the panel.");
    m_styleLayout = &addChoice("style.layout", "Layout", { "Like the theme", "Big number", "Inline" }, 0, "Big number: a small label above a large value.");
}

void Module::setHudPosition(ImVec2 frac) {
    m_hudPos = ImVec2(std::clamp(frac.x, 0.f, 0.98f), std::clamp(frac.y, 0.f, 0.98f));
    config::markDirty();
}

bool Module::hudBegin(ImVec2 defaultFrac, bool background) {
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    // Dragging with ImGui itself only in the fallback in-game menu; the HUD editor moves items on its own.
    const bool imguiDrag = false;   // HUD items are moved in the HUD editor (ui/HudEditor), never inside the menu
    const auto& th = ui::theme();
    // Fade and slide in when switched on, out when switched off (ModuleManager keeps drawing while fading).
    const float target = m_enabled ? 1.f : 0.f;
    if (!ui::hudkit::animations()) m_hudVis = target;
    else {
        m_hudVis += (target - m_hudVis) * std::min(1.f, ImGui::GetIO().DeltaTime * 11.f);
        if (std::fabs(target - m_hudVis) < 0.01f) m_hudVis = target;
    }
    const float vis = ui::hudkit::ease(m_hudVis);
    const ImVec2 frac = m_hudPos.x >= 0 ? m_hudPos : defaultHudFrac(m_id, defaultFrac);
    m_hudSlide = (1.f - vis) * 14.f * (frac.x < 0.5f ? -1.f : 1.f);
    ImVec2 pos(frac.x * ds.x, frac.y * ds.y);
    m_hudFlows = m_hudPos.x < 0;
    if (m_hudFlows) {
        if (g_flowFrame != ImGui::GetFrameCount()) { g_flowFrame = ImGui::GetFrameCount(); g_flow.clear(); }
        const ImVec2 sz(m_hudLastSize.x * ds.x, m_hudLastSize.y * ds.y);
        if (sz.x > 0 && sz.y > 0) {
            const float startY = pos.y;
            // Vanilla hotbar, hearts, hunger and XP sit in the bottom centre. Unplaced items stay out of that band.
            const ImVec2 hotA(ds.x * 0.26f, ds.y * 0.78f), hotB(ds.x * 0.74f, ds.y);
            auto hitsHotbar = [&](ImVec2 p) {
                return p.x < hotB.x && p.x + sz.x > hotA.x && p.y < hotB.y && p.y + sz.y > hotA.y;
            };
            if (hitsHotbar(pos)) pos.y = std::max(4.f, hotA.y - sz.y - 6.f);
            for (int pass = 0; pass < 24; ++pass) {
                bool moved = false;
                for (const auto& r : g_flow) {
                    if (!(pos.x < r.b.x && pos.x + sz.x > r.a.x && pos.y < r.b.y && pos.y + sz.y > r.a.y)) continue;
                    if (r.b.y + 3.f + sz.y <= ds.y - 4.f && !hitsHotbar(ImVec2(pos.x, r.b.y + 3.f))) pos.y = r.b.y + 3.f;      // below it
                    else { pos.x = r.b.x + 5.f; pos.y = startY; }                     // no room below: a new column to the right
                    moved = true;
                }
                if (hitsHotbar(pos)) { pos.y = std::max(4.f, hotA.y - sz.y - 6.f); moved = true; }
                if (!moved) break;
            }
        }
    }
    ImGui::SetNextWindowPos(ImVec2(pos.x + m_hudSlide, pos.y), imguiDrag ? ImGuiCond_Appearing : ImGuiCond_Always);
    ImGuiWindowFlags f = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBringToFrontOnFocus;
    if (!imguiDrag) f |= ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoMove;
    if (m_styleBg && *m_styleBg == 1) background = true;
    if (m_styleBg && *m_styleBg == 2) background = false;
    m_hudBackground = background;
    ImGui::SetNextWindowBgAlpha(0.f);   // the panel is drawn by ui::hudkit in hudEnd
    const bool edge = ui::hudkit::preset() != ui::hudkit::Classic && (m_styleAccent && *m_styleAccent == 1 || ((!m_styleAccent || *m_styleAccent == 0) && th.hudAccentEdge && ui::hudkit::preset() == ui::hudkit::Parasite));
    features::hud::layoutOverride() = m_styleLayout ? *m_styleLayout : 0;
    features::hud::itemFlare() = 0.f;
    const bool big = features::hud::bigNumbers();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, background ? ImVec2(edge ? (big ? 15.f : 12.f) : (big ? 12.f : 9.f), big ? 8.f : 6.f) : ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, imguiDrag ? 1.f : 0.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, th.hudRounding);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, std::max(0.001f, ImGui::GetStyle().Alpha * vis));
    m_hudPushedVars = 4;
    ImGui::PushStyleColor(ImGuiCol_Border, ui::accent(imguiDrag ? 0.8f : 0.f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, th.hudBgColour);
    m_hudPushedColours = 2;
    // Label colour for hud::labelValue inside this item.
    ImVec4 label{ 0, 0, 0, 0 };
    if (m_styleLabel) {
        switch (*m_styleLabel) {
        case 1: label = ui::gold(); break;
        case 2: label = ImVec4(0.953f, 0.929f, 0.906f, 1.f); break;
        case 3: label = *m_styleLabelColour; label.w = 1.f; break;
        default: break;
        }
    }
    features::hud::labelOverride() = label;
    const std::string wid = "##hud_" + m_id;
    m_hudOpen = ImGui::Begin(wid.c_str(), nullptr, f);
    if (m_hudOpen && m_styleSize && std::fabs(*m_styleSize - 1.f) > 0.01f) ImGui::SetWindowFontScale(*m_styleSize);
    if (m_hudOpen) {   // content on channel 1, the panel goes under it on channel 0 once the size is known
        ImGui::GetWindowDrawList()->ChannelsSplit(2);
        ImGui::GetWindowDrawList()->ChannelsSetCurrent(1);
        m_hudSplit = true;
    }
    return m_hudOpen;
}

void Module::hudEnd() {
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    const ImVec2 p = ImGui::GetWindowPos(), s = ImGui::GetWindowSize();
    if (m_hudSplit) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->ChannelsSetCurrent(0);
        if (m_hudBackground) {
            const int accent = !m_styleAccent || *m_styleAccent == 0 ? -1 : *m_styleAccent == 1 ? 1 : 0;
            const float bg = m_styleBg && *m_styleBg == 1 ? std::max(ui::theme().hudBgAlpha, 0.35f) : -1.f;
            // Flare when a value changed, and while switching on; the edge veins are seeded by the item's id.
            const float flare = std::max(features::hud::itemFlare(), m_enabled && m_hudVis < 1.f ? (1.f - m_hudVis) * 0.8f : 0.f);
            ui::hudkit::panel(dl, p, ImVec2(p.x + s.x, p.y + s.y), ui::hudkit::ease(m_hudVis), accent, bg, flare, (uint32_t)std::hash<std::string>{}(m_id) | 1u);
        }
        dl->ChannelsMerge();
        m_hudSplit = false;
    }
    if (m_hudFlows) g_flow.push_back({ ImVec2(p.x - m_hudSlide, p.y), ImVec2(p.x - m_hudSlide + s.x, p.y + s.y) });
    if (ds.x > 0 && ds.y > 0 && m_enabled) {   // where it is, without the slide-in offset (HUD editor, launcher layout page)
        m_hudLastPos = ImVec2((p.x - m_hudSlide) / ds.x, p.y / ds.y);
        m_hudLastSize = ImVec2(s.x / ds.x, s.y / ds.y);
        m_hudDrawnAt = GetTickCount64();
    }
    ImGui::End();
    ImGui::PopStyleColor(m_hudPushedColours);
    ImGui::PopStyleVar(m_hudPushedVars);
    features::hud::labelOverride() = ImVec4(0, 0, 0, 0);
    features::hud::layoutOverride() = 0;
}

} // namespace pc
