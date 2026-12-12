// Chat features (QoL): Auto GG, message logger, compact chat, chat hotkeys, and a client-side nick.
// Sending goes through sdk/Chat exactly as if you typed it (one line a second at most).
#include "pch.hpp"
#include "modules/Registry.hpp"
#include "modules/HudText.hpp"
#include "modules/ModuleManager.hpp"
#include "core/Log.hpp"
#include "core/Paths.hpp"
#include "sdk/Chat.hpp"

#include <fstream>

namespace pc::features {
namespace {

std::string lower(std::string s) { for (char& c : s) c = (char)std::tolower((unsigned char)c); return s; }

// Strips Minecraft's § colour codes.
std::string plain(const std::string& s) {
    std::string o;
    o.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if ((unsigned char)s[i] == 0xC2 && i + 2 < s.size() && (unsigned char)s[i + 1] == 0xA7) { i += 2; continue; }   // "§x" in UTF-8
        o += s[i];
    }
    return o;
}

std::vector<std::string> splitList(const std::string& s) {
    std::vector<std::string> v;
    std::string cur;
    for (char c : s) {
        if (c == '|' || c == ',') { if (!cur.empty()) v.push_back(lower(cur)); cur.clear(); }
        else cur += c;
    }
    if (!cur.empty()) v.push_back(lower(cur));
    for (auto& x : v) { while (!x.empty() && x.front() == ' ') x.erase(0, 1); while (!x.empty() && x.back() == ' ') x.pop_back(); }
    std::erase_if(v, [](const std::string& x) { return x.empty(); });
    return v;
}

// Tells you (once a session) when a chat line couldn't be sent because signed chat is on.
void signedChatNotice() {
    if (sdk::chat::takeSignedNotice())
        modules::notify("Signed chat is on here: chat lines can't be sent by the client (commands still work)", ui::gold());
}

class ReadModule : public Module {
public:
    using Module::Module;
    bool available() const override { return sdk::chat::readReady(); }
    std::string unavailableReason() const override { return "chat can't be read on this game version"; }
};

// ------------------------------------------------------------------ Auto GG
class AutoGG final : public Module {
public:
    AutoGG() : Module("chat.autogg", "Auto GG", "Says gg for you when a game ends (it watches for end-of-game messages).", Category::Chat, gate::Scope::QoL) {
        m_message = &addText("message", "Message", "gg", 100);
        m_triggers = &addText("triggers", "End-of-game words", "won the game|victory|you won|has won|game over|winner", 300,
                              "Separate with |. A server message containing any of these counts as the end of a game.");
        m_players = &addBool("players", "Also react to other players' chat", false);
    }
    bool available() const override { return sdk::chat::readReady() && sdk::chat::sendReady(); }
    std::string unavailableReason() const override { return "chat can't be read or sent on this game version"; }
    void onEnable() override { m_seen = sdk::chat::lastSeq(); }
    void onFrame() override {
        signedChatNotice();
        const auto lines = sdk::chat::linesSince(m_seen);
        if (lines.empty()) return;
        m_seen = lines.back().seq;
        const auto triggers = splitList(*m_triggers);
        for (const auto& l : lines) {
            if (l.type == 1 && !*m_players) continue;
            const std::string text = lower(plain(l.message));
            for (const auto& t : triggers) {
                if (text.find(t) == std::string::npos) continue;
                if (GetTickCount64() - m_lastAt < 15000) return;   // once per game
                m_lastAt = GetTickCount64();
                if (sdk::chat::send(*m_message)) log::info("Auto GG: sent after \"{}\"", t);
                return;
            }
        }
    }
private:
    std::string *m_message, *m_triggers;
    bool* m_players;
    uint64_t m_seen = 0, m_lastAt = 0;
};

// ------------------------------------------------------------------ message logger
class MessageLogger final : public ReadModule {
public:
    MessageLogger() : ReadModule("chat.logger", "Message Logger", "Saves your chat to data\\chat, one file per day, with times.", Category::Chat, gate::Scope::QoL) {
        m_onlyChat = &addBool("onlychat", "Only players' chat", false);
    }
    void onEnable() override { m_seen = sdk::chat::lastSeq(); }
    void onFrame() override {
        const auto lines = sdk::chat::linesSince(m_seen);
        if (lines.empty()) return;
        m_seen = lines.back().seq;
        SYSTEMTIME st; GetLocalTime(&st);
        const auto dir = paths::dataDir() / L"chat";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        std::ofstream f(dir / std::format(L"{:04}-{:02}-{:02}.txt", st.wYear, st.wMonth, st.wDay), std::ios::app | std::ios::binary);
        if (!f) return;
        for (const auto& l : lines) {
            if (*m_onlyChat && l.type != 1 && l.type != 5) continue;
            const std::string who = l.author.empty() ? "" : "<" + plain(l.author) + "> ";
            f << std::format("{:02}:{:02}:{:02}  {}{}\n", st.wHour, st.wMinute, st.wSecond, who, plain(l.message));
        }
    }
private:
    bool* m_onlyChat;
    uint64_t m_seen = 0;
};

// ------------------------------------------------------------------ compact chat
class CompactChat final : public ReadModule {
public:
    CompactChat() : ReadModule("chat.compact", "Compact Chat", "Hides a message that repeats the one just shown (spam, repeated server notices).", Category::Chat, gate::Scope::QoL) {
        m_window = &addFloat("window", "Treat as a repeat within", 30, 3, 300, "%.0f s");
    }
    void onFrame() override { sdk::chat::setCompact(true, *m_window); }
    void onDisable() override { sdk::chat::setCompact(false, 0); }
private:
    float* m_window;
};

// ------------------------------------------------------------------ chat hotkeys
class ChatHotkey final : public Module {
public:
    ChatHotkey(int n)
        : Module(std::format("chat.hotkey{}", n), std::format("Chat Hotkey {}", n),
                 "Press its key to send a line: start it with / to run a command (e.g. /spawn), or write a chat message.", Category::Chat, gate::Scope::QoL) {
        m_text = &addText("text", "Send", n == 1 ? "gg" : "", 200);
    }
    bool isAction() const override { return true; }
    bool alwaysOn() const override { return true; }
    bool available() const override { return sdk::chat::sendReady(); }
    std::string unavailableReason() const override { return "chat can't be sent on this game version"; }
    void onFrame() override { signedChatNotice(); }
    void onAction() override {
        if (m_text->empty()) { modules::notify(std::format("{}: nothing to send yet (set it in the launcher)", name()), ui::gold()); return; }
        if (!sdk::chat::send(*m_text)) modules::notify("Chat hotkey: too many lines waiting", ui::gold());
    }
private:
    std::string* m_text;
};

// ------------------------------------------------------------------ nick
class Nick final : public ReadModule {
public:
    Nick() : ReadModule("extras.nick", "Nick", "Shows a different name for you in your own chat. Only you see it: nothing is sent and the server still knows your real name.", Category::Extras, gate::Scope::QoL) {
        m_nick = &addText("nick", "Name to show", "Parasite", 32, "Must be no longer than your real name to replace it everywhere.");
    }
    void onFrame() override { sdk::chat::setNick(*m_nick); }
    void onDisable() override { sdk::chat::setNick(""); }
private:
    std::string* m_nick;
};

} // namespace

void addChat(std::vector<std::unique_ptr<Module>>& v) {
    v.push_back(std::make_unique<AutoGG>());
    v.push_back(std::make_unique<MessageLogger>());
    v.push_back(std::make_unique<CompactChat>());
    for (int n = 1; n <= 3; ++n) v.push_back(std::make_unique<ChatHotkey>(n));
    v.push_back(std::make_unique<Nick>());
}

} // namespace pc::features
