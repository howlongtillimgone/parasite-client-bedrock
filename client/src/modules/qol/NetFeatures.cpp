// Server-safe network features: ping, server address, auto-reconnect. They only read the game's own traffic.
#include "pch.hpp"
#include "modules/Registry.hpp"
#include "modules/ModuleManager.hpp"
#include "gate/ModeGate.hpp"
#include "net/Net.hpp"
#include "ui/Theme.hpp"

#include <shellapi.h>

namespace pc::features {
namespace {

class Ping final : public Module {
public:
    Ping() : Module("hud.ping", "Ping", "Round-trip time to the server you're on (RakNet servers; Realms and friends' worlds show n/a).",
                    Category::Hud, gate::Scope::QoL) {
        addHudStyle();
        setDefaultEnabled(true);
        m_colour = &addBool("colour", "Colour by quality", true);
    }
    void onHud() override {
        const auto n = net::info();
        std::string text;
        ImVec4 col(0.93f, 0.94f, 0.96f, 1.f);
        if (n.connected) {
            if (n.pingMs < 0) text = "...";
            else {
                text = std::format("{} ms", n.pingMs);
                if (*m_colour) col = n.pingMs < 60 ? ImVec4(0.35f, 0.85f, 0.45f, 1) : n.pingMs < 150 ? ImVec4(0.98f, 0.78f, 0.25f, 1) : ImVec4(0.95f, 0.40f, 0.35f, 1);
            }
        } else if (gate::mode() != gate::Mode::Server) {
            text = "local";
        } else {
            return;
        }
        if (hudBegin(ImVec2(0.006f, 0.225f))) {
            ImGui::PushFont(ui::fontSemibold(), 0.f);
            ImGui::TextColored(ui::accent(), "PING");
            ImGui::PopFont();
            ImGui::SameLine(0, 5);
            ImGui::TextColored(col, "%s", text.c_str());
        }
        hudEnd();
    }
private:
    bool* m_colour;
};

class ServerAddress final : public Module {
public:
    ServerAddress() : Module("misc.server", "Server Address", "Shows the address of the server you're on, with a copy button here in the menu.",
                             Category::Chat, gate::Scope::QoL) {
        addHudStyle();}
    void onHud() override {
        const auto n = net::info();
        if (!n.connected) return;
        if (hudBegin(ImVec2(0.006f, 0.260f))) {
            ImGui::PushFont(ui::fontSemibold(), 0.f);
            ImGui::TextColored(ui::accent(), "IP");
            ImGui::PopFont();
            ImGui::SameLine(0, 5);
            ImGui::TextUnformatted(n.server.c_str());
        }
        hudEnd();
    }
    void onMenuExtra() override {
        const auto n = net::info();
        if (n.server.empty()) { ImGui::TextDisabled("Not connected to a server this session."); return; }
        ImGui::Text("%s %s", n.connected ? "Connected to" : "Last server:", n.server.c_str());
        if (n.connected && n.pingMs >= 0) { ImGui::SameLine(); ImGui::TextDisabled("(%d ms)", n.pingMs); }
        ImGui::SameLine();
        if (ImGui::SmallButton("Copy")) ImGui::SetClipboardText(n.server.c_str());
    }
};

class AutoReconnect final : public Module {
public:
    AutoReconnect() : Module("misc.reconnect", "Auto-Reconnect", "If a server drops you (not when you leave yourself), rejoin it automatically after a short wait.",
                             Category::Chat, gate::Scope::QoL) {
        m_delay = &addFloat("delay", "Wait before rejoining", 5.f, 2.f, 30.f, "%.0f s");
        m_tries = &addInt("tries", "Attempts", 3, 1, 10);
    }
    void onFrame() override {
        const auto n = net::info();
        if (n.connected) { m_attempts = 0; m_announced = false; return; }
        if (!n.serverDisconnectedUs || n.host.empty()) return;
        if (m_attempts >= *m_tries) return;
        if (!m_announced) {
            m_announced = true;
            modules::notify(std::format("Disconnected - rejoining {} in {:.0f} s", n.server, *m_delay), ui::accent());
        }
        if (n.disconnectAgoSec < *m_delay) return;
        ++m_attempts;
        m_announced = false;
        net::clearDisconnect();
        const std::wstring uri = std::format(L"minecraft://connect/?serverUrl={}&serverPort={}", std::wstring(n.host.begin(), n.host.end()), n.port);
        ShellExecuteW(nullptr, L"open", uri.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        modules::notify(std::format("Rejoining {} (attempt {} of {})", n.server, m_attempts, *m_tries), ui::accent());
    }
private:
    float* m_delay; int* m_tries;
    int m_attempts = 0;
    bool m_announced = false;
};

} // namespace

std::unique_ptr<Module> makePing() { return std::make_unique<Ping>(); }
std::unique_ptr<Module> makeServerAddress() { return std::make_unique<ServerAddress>(); }
std::unique_ptr<Module> makeAutoReconnect() { return std::make_unique<AutoReconnect>(); }

} // namespace pc::features
