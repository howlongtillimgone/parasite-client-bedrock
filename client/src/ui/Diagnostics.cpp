#include "pch.hpp"
#include "ui/Ui.hpp"
#include "ui/Theme.hpp"
#include "core/GameInfo.hpp"
#include "core/Log.hpp"
#include "core/Paths.hpp"
#include "gate/ModeGate.hpp"
#include "input/Input.hpp"
#include "input/GameInputBlock.hpp"
#include "render/Overlay.hpp"
#include "sdk/GameData.hpp"
#include "Version.hpp"

namespace pc::ui {
namespace {

ImVec4 triColor(gate::Tri t, bool goodIsYes = true) {
    if (t == gate::Tri::Unknown) return ImVec4(0.6f, 0.62f, 0.68f, 1);
    const bool good = (t == gate::Tri::Yes) == goodIsYes;
    return good ? ImVec4(0.30f, 0.82f, 0.45f, 1) : ImVec4(0.95f, 0.45f, 0.35f, 1);
}

void row(const char* name, const std::string& value, ImVec4 color = ImVec4(0.93f, 0.94f, 0.96f, 1), const std::string& detail = {}) {
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::TextUnformatted(name);
    ImGui::TableSetColumnIndex(1);
    ImGui::TextColored(color, "%s", value.c_str());
    ImGui::TableSetColumnIndex(2);
    if (!detail.empty()) ImGui::TextDisabled("%s", detail.c_str());
}

void title(const char* t) {
    ImGui::Spacing();
    ImGui::PushFont(fontDisplay(), ImGui::GetStyle().FontSizeBase * 1.15f);
    ImGui::TextColored(accent(), "%s", t);
    ImGui::PopFont();
}

bool beginTable(const char* id) {
    return ImGui::BeginTable(id, 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp);
}


} // namespace

void drawDiagnostics() {
    const auto snap = gate::snapshot();
    const auto& s = snap.signals;

    title("Mode gate");
    ImGui::TextWrapped("Overpowered features only run when every check below says this is your own world. Anything unknown means SERVER mode.");
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.043f, 0.031f, 0.035f, 0.72f));
    ImGui::BeginChild("##gateplate", ImVec2(0, 0), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders);
    if (beginTable("gate")) {
        ImGui::TableSetupColumn("Check", ImGuiTableColumnFlags_WidthStretch, 1.3f);
        ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch, 0.8f);
        ImGui::TableSetupColumn("Detail", ImGuiTableColumnFlags_WidthStretch, 2.0f);
        row("Mode", gate::modeName(snap.mode), modeColor(snap.mode), snap.reason);
        row("In a world", gate::triName(s.inWorld), triColor(s.inWorld), snap.inWorldDetail);
        row("1. Your world's files open", gate::triName(s.worldDbOpen), triColor(s.worldDbOpen),
            !snap.dbWatchOk ? "handle check unavailable" : snap.worldName.empty() ? (snap.worldId.empty() ? "no world open" : snap.worldId) : snap.worldName + " (" + snap.worldId + ")");
        row("2. In-game server running", gate::triName(s.inProcessServer), triColor(s.inProcessServer), snap.serverDetail);
        row("3. Joined a server", gate::triName(s.remoteJoinSeen), triColor(s.remoteJoinSeen, false),
            !snap.joinWatchOk ? "join watch unavailable" : snap.lastJoinAgoSec < 0 ? "no joins this session" :
            std::format("last join {} ({:.0f} s ago)", snap.lastJoinTarget, snap.lastJoinAgoSec));
        row("Other players", s.otherPlayers < 0 ? std::string("unknown") : std::to_string(s.otherPlayers));
        ImGui::EndTable();
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    title("Game data");
    const auto gd = sdk::status();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.043f, 0.031f, 0.035f, 0.72f));
    ImGui::BeginChild("##sigplate", ImVec2(0, 0), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders);
    if (beginTable("sigs")) {
        ImGui::TableSetupColumn("Item", ImGuiTableColumnFlags_WidthStretch, 1.3f);
        ImGui::TableSetupColumn("Found", ImGuiTableColumnFlags_WidthStretch, 0.8f);
        ImGui::TableSetupColumn("Detail", ImGuiTableColumnFlags_WidthStretch, 2.0f);
        if (gd.items.empty()) row("Signatures", "none yet", ImVec4(0.6f, 0.62f, 0.68f, 1), "arrive with the game-data update");
        for (const auto& it : gd.items) row(it.name.c_str(), it.found ? "yes" : "no", it.found ? ImVec4(0.30f, 0.82f, 0.45f, 1) : ImVec4(0.95f, 0.45f, 0.35f, 1), it.detail);
        ImGui::EndTable();
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    title("Client");
    const auto st = overlay::status();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.043f, 0.031f, 0.035f, 0.72f));
    ImGui::BeginChild("##clientplate", ImVec2(0, 0), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders);
    if (beginTable("client")) {
        ImGui::TableSetupColumn("Item", ImGuiTableColumnFlags_WidthStretch, 1.3f);
        ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch, 0.8f);
        ImGui::TableSetupColumn("Detail", ImGuiTableColumnFlags_WidthStretch, 2.0f);
        row("Client version", PC_VERSION);
        const bool tested = game::info().version == PC_TESTED_GAME_VERSION;
        row("Minecraft", game::info().version, tested ? ImVec4(0.30f, 0.82f, 0.45f, 1) : ImVec4(0.98f, 0.70f, 0.16f, 1),
            tested ? "tested version" : std::format("not tested (tested: {})", PC_TESTED_GAME_VERSION));
        row("Renderer", st.api, ImVec4(0.93f, 0.94f, 0.96f, 1), std::format("{}x{}, {} buffers, {}", st.width, st.height, st.buffers, st.format));
        row("Frames drawn", std::to_string(st.frames), ImVec4(0.93f, 0.94f, 0.96f, 1), std::format("{:.0f} fps", st.fps));
        row("Menu input block", "", ImVec4(1, 1, 1, 1), input::gameinput::status());
        row("Data folder", "", ImVec4(1, 1, 1, 1), toUtf8(paths::dataDir().wstring()));
        ImGui::EndTable();
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    title("Log");
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.035f, 0.024f, 0.028f, 0.95f));
    ImGui::BeginChild("##log", ImVec2(0, 220), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
    for (const auto& line : log::recent(120)) {
        const bool err = line.find("[ERROR]") != std::string::npos, warn = line.find("[WARN]") != std::string::npos;
        if (err) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.45f, 0.35f, 1));
        else if (warn) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.98f, 0.75f, 0.30f, 1));
        ImGui::TextUnformatted(line.c_str());
        if (err || warn) ImGui::PopStyleColor();
    }
    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 5) ImGui::SetScrollHereY(1.0f);
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

} // namespace pc::ui
