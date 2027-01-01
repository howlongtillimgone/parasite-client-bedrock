// Extra everyday features (QoL): cycle / lock perspective, auto walk, toggle jump, chat mentions,
// a filtered chat HUD, AFK reminder, notes, and panic (switch off overpowered features).
#include "pch.hpp"
#include "modules/Registry.hpp"
#include "modules/FeatureLogic.hpp"
#include "modules/HudText.hpp"
#include "modules/ModuleManager.hpp"
#include "core/GameOptions.hpp"
#include "gate/ModeGate.hpp"
#include "input/GameInputBlock.hpp"
#include "input/Input.hpp"
#include "sdk/Camera.hpp"
#include "sdk/Chat.hpp"
#include "sdk/GameData.hpp"
#include "sdk/Gameplay.hpp"
#include "ui/Sound.hpp"
#include "ui/Theme.hpp"

namespace pc::features {
namespace {

int boundKey(const char* action, int def) {
    const int k = gameoptions::key(action, def);
    return k > 0 && k < 256 ? k : def;
}

class CyclePerspective final : public Module {
public:
    CyclePerspective() : Module("view.cycleperspective", "Cycle Perspective", "Press its key to step through first person, behind you, and in front of you. Only your view changes.",
                                Category::View, gate::Scope::QoL) {
        setDefaultKey(VK_F6);
    }
    bool isAction() const override { return true; }
    bool alwaysOn() const override { return true; }
    bool available() const override { return sdk::camera::perspectiveReady(); }
    std::string unavailableReason() const override { return "the perspective hook isn't available on this game version"; }
    void onAction() override {
        // First person, behind, in front, then back to the game's own F5 view.
        if (m_hold < 0) m_hold = 0;
        else if (m_hold >= 2) m_hold = -1;
        else ++m_hold;
        modules::notify(m_hold < 0 ? "Perspective: game" : m_hold == 0 ? "Perspective: first person" : m_hold == 1 ? "Perspective: behind you" : "Perspective: in front of you", ui::accent());
    }
    void onFrame() override {
        if (m_hold >= 0) sdk::camera::frameRequests().perspective = m_hold;
    }
private:
    int m_hold = -1;
};

class LockPerspective final : public Module {
public:
    LockPerspective() : Module("view.lockperspective", "Lock Perspective", "Keeps the camera in first person, behind you, or in front of you, whatever F5 is set to.",
                               Category::View, gate::Scope::QoL) {
        m_view = &addChoice("view", "View", { "First person", "Behind you", "In front of you" }, 0);
    }
    bool available() const override { return sdk::camera::perspectiveReady(); }
    std::string unavailableReason() const override { return "the perspective hook isn't available on this game version"; }
    void onFrame() override { sdk::camera::frameRequests().perspective = *m_view; }
private:
    int* m_view;
};

class AutoWalk final : public Module {
public:
    AutoWalk() : Module("input.autowalk", "Auto Walk", "Walks forward for you, as if holding your forward key.", Category::Input, gate::Scope::QoL) {
        addHudStyle();
        m_hud = &addBool("hud", "Show [Walking]", true);
    }
    void onFrame() override {
        m_active = input::gameplayFocus() && !input::menuOpen();
        if (m_active) input::gameinput::frameTweaks().hold(boundKey("forward", 'W'));
    }
    void onHud() override {
        if (!*m_hud || !m_active) return;
        if (hudBegin(ImVec2(0.006f, 0.88f))) ImGui::TextColored(ui::accent(), "[Walking]");
        hudEnd();
    }
private:
    bool* m_hud; bool m_active = false;
};

class ToggleJump final : public Module {
public:
    ToggleJump() : Module("input.togglejump", "Toggle Jump", "Keeps jumping for you, as if holding your jump key.", Category::Input, gate::Scope::QoL) {
        addHudStyle();
        m_hud = &addBool("hud", "Show [Jumping]", true);
    }
    void onFrame() override {
        m_active = input::gameplayFocus() && !input::menuOpen();
        if (m_active) input::gameinput::frameTweaks().hold(boundKey("jump", VK_SPACE));
    }
    void onHud() override {
        if (!*m_hud || !m_active) return;
        if (hudBegin(ImVec2(0.006f, 0.85f))) ImGui::TextColored(ui::gold(), "[Jumping]");
        hudEnd();
    }
private:
    bool* m_hud; bool m_active = false;
};

class ChatMentions final : public Module {
public:
    ChatMentions() : Module("chat.mentions", "Chat Mentions", "Tells you when a chat line mentions your name.", Category::Chat, gate::Scope::QoL) {
        m_sound = &addBool("sound", "Play a sound", true);
        m_extra = &addText("extra", "Also these names", "", 128, "Separated by commas.");
    }
    bool available() const override { return sdk::chat::readReady(); }
    std::string unavailableReason() const override { return "chat isn't readable on this game version"; }
    void onEnable() override { m_seq = sdk::chat::lastSeq(); }
    void onFrame() override {
        std::string me;
        for (const auto& p : sdk::gameplay::players()) if (p.you) { me = p.name; break; }
        auto extra = logic::splitWords(*m_extra);
        for (const auto& line : sdk::chat::linesSince(m_seq)) {
            m_seq = line.seq;
            const std::string text = line.author.empty() ? line.message : line.author + " " + line.message;
            bool hit = !me.empty() && logic::mentioned(text, me);
            if (!hit) hit = logic::anyWordIn(text, extra);
            if (!hit) continue;
            modules::notify("Mention: " + (line.message.size() > 80 ? line.message.substr(0, 80) : line.message), ui::gold());
            if (*m_sound) ui::sound::play(ui::sound::Sfx::Chime);
        }
    }
private:
    bool* m_sound; std::string* m_extra;
    uint64_t m_seq = 0;
};

class ChatMute final : public Module {
public:
    ChatMute() : Module("chat.mute", "Chat Mute", "A HUD of recent chat with chosen names or words left out. The game's own chat is unchanged.",
                        Category::Chat, gate::Scope::QoL) {
        addHudStyle();
        m_words = &addText("words", "Hide lines with", "", 256, "Names or words, separated by commas.");
        m_max = &addInt("max", "Lines shown", 6, 2, 12);
    }
    bool available() const override { return sdk::chat::readReady(); }
    std::string unavailableReason() const override { return "chat isn't readable on this game version"; }
    void onEnable() override { m_seq = sdk::chat::lastSeq(); m_lines.clear(); }
    void onFrame() override {
        const auto hide = logic::splitWords(*m_words);
        for (const auto& line : sdk::chat::linesSince(m_seq)) {
            m_seq = line.seq;
            const std::string text = line.author.empty() ? line.message : line.author + ": " + line.message;
            if (logic::anyWordIn(text, hide)) continue;
            m_lines.push_back(text);
            while ((int)m_lines.size() > *m_max) m_lines.erase(m_lines.begin());
        }
        while ((int)m_lines.size() > *m_max) m_lines.erase(m_lines.begin());
    }
    void onHud() override {
        if (m_lines.empty()) return;
        if (hudBegin(ImVec2(0.006f, 0.70f))) {
            for (const auto& t : m_lines) ImGui::TextUnformatted(t.c_str());
        }
        hudEnd();
    }
private:
    std::string* m_words; int* m_max;
    uint64_t m_seq = 0;
    std::vector<std::string> m_lines;
};

class AfkReminder final : public Module {
public:
    AfkReminder() : Module("extras.afk", "AFK Reminder", "Tells you when you haven't moved the mouse or pressed a key for a while.", Category::Extras, gate::Scope::QoL) {
        m_mins = &addInt("mins", "After", 5, 1, 30, "Minutes without input.");
    }
    void onEnable() override { m_last = GetTickCount64(); m_said = false; m_mx = ImGui::GetIO().MousePos.x; m_my = ImGui::GetIO().MousePos.y; }
    void onFrame() override {
        const auto& io = ImGui::GetIO();
        bool input = io.MouseDelta.x != 0.f || io.MouseDelta.y != 0.f;
        for (int k = 1; k < 256 && !input; ++k) if (input::keyDown(k)) input = true;
        const uint64_t now = GetTickCount64();
        if (input) { m_last = now; m_said = false; return; }
        if (!m_said && now - m_last >= (uint64_t)*m_mins * 60000ull) {
            m_said = true;
            modules::notify(std::format("You've been AFK for {} minutes", *m_mins), ui::gold());
        }
    }
private:
    int* m_mins;
    uint64_t m_last = 0;
    bool m_said = false;
    float m_mx = 0, m_my = 0;
};

class NotesHud final : public Module {
public:
    NotesHud() : Module("extras.notes", "Notes", "A short note you write, shown on the HUD.", Category::Extras, gate::Scope::QoL) {
        addHudStyle();
        m_text = &addText("text", "Note", "Remember to eat", 200);
    }
    void onHud() override {
        if (m_text->empty()) return;
        if (hudBegin(ImVec2(0.70f, 0.010f))) {
            hud::labelValue("NOTE", *m_text, ui::accent());
        }
        hudEnd();
    }
private:
    std::string* m_text;
};

class Panic final : public Module {
public:
    Panic() : Module("extras.panic", "Panic", "Press its key to switch off every overpowered feature at once.", Category::Extras, gate::Scope::QoL) {
        setDefaultKey(VK_END);
    }
    bool isAction() const override { return true; }
    bool alwaysOn() const override { return true; }
    void onAction() override {
        int n = 0;
        for (Module* m : modules::all()) {
            if (!gate::isOverpowered(m->scope()) || !m->enabled()) continue;
            m->setEnabled(false);
            ++n;
        }
        modules::notify(n ? std::format("Panic: switched off {} overpowered feature{}", n, n == 1 ? "" : "s") : "Panic: nothing overpowered was on", ui::gold());
    }
};

} // namespace

void addMoreEveryday(std::vector<std::unique_ptr<Module>>& v) {
    v.push_back(std::make_unique<CyclePerspective>());
    v.push_back(std::make_unique<LockPerspective>());
    v.push_back(std::make_unique<AutoWalk>());
    v.push_back(std::make_unique<ToggleJump>());
    v.push_back(std::make_unique<ChatMentions>());
    v.push_back(std::make_unique<ChatMute>());
    v.push_back(std::make_unique<AfkReminder>());
    v.push_back(std::make_unique<NotesHud>());
    v.push_back(std::make_unique<Panic>());
}

} // namespace pc::features
