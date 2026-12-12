// Extras (QoL): Discord status, 20-20-20 eye-break reminder, MumbleLink positional audio, DVD screen.
#include "pch.hpp"
#include "ui/HudKit.hpp"
#include "modules/Registry.hpp"
#include "modules/HudText.hpp"
#include "modules/ModuleManager.hpp"
#include "core/Log.hpp"
#include "gate/ModeGate.hpp"
#include "rules/ServerRules.hpp"
#include "sdk/GameData.hpp"
#include "Json.hpp"
#include "Version.hpp"

namespace pc::features {
namespace {

// ------------------------------------------------------------------ Discord status
// Discord's local Rich Presence pipe (no tokens, nothing online from us): handshake, then SET_ACTIVITY.
class DiscordStatus final : public Module {
public:
    static constexpr const char* kAppId = "1557149536147869696";   // the ParasiteGames Discord app (public application id)

    DiscordStatus() : Module("extras.discord", "Discord Status", "Shows what you're doing in Minecraft on your Discord profile.", Category::Extras, gate::Scope::QoL) {
        m_server = &addBool("server", "Show the server's name", false, "Off by default: your Discord friends would see which server you're on.");
        m_mode = &addBool("mode", "Show single-player / hosted", true);
    }
    ~DiscordStatus() override { stop(); }
    void onEnable() override { start(); }
    void onDisable() override { stop(); }
    void onFrame() override {
        // What to show, worked out on the render thread; the worker sends it when it changes.
        std::string details, state;
        const auto snap = gate::snapshot();
        if (snap.signals.inWorld != gate::Tri::Yes) details = "In the menus";
        else if (snap.mode == gate::Mode::Server) {
            details = "On a server";
            if (*m_server) state = rules::identity().hostName.empty() ? std::string() : rules::identity().hostName;
        } else {
            details = "In their own world";
            if (*m_mode) state = snap.mode == gate::Mode::Hosted ? "Hosting friends" : "Single-player";
        }
        std::lock_guard lock(m_mutex);
        if (details != m_details) m_since = (int64_t)time(nullptr);
        m_details = details;
        m_state = state;
    }
private:
    void start() {
        stop();
        m_stop = false;
        m_since = (int64_t)time(nullptr);
        m_thread = std::thread([this] { run(); });
    }
    void stop() {
        m_stop = true;
        if (m_thread.joinable()) m_thread.join();
    }
    static bool writeFrame(HANDLE p, int op, const std::string& body) {
        std::string buf(8 + body.size(), '\0');
        const int32_t h[2] = { op, (int32_t)body.size() };
        memcpy(buf.data(), h, 8);
        memcpy(buf.data() + 8, body.data(), body.size());
        DWORD w = 0;
        return WriteFile(p, buf.data(), (DWORD)buf.size(), &w, nullptr) && w == buf.size();
    }
    static void drain(HANDLE p) {
        DWORD avail = 0;
        while (PeekNamedPipe(p, nullptr, 0, nullptr, &avail, nullptr) && avail) {
            char tmp[4096]; DWORD r = 0;
            if (!ReadFile(p, tmp, std::min<DWORD>(avail, sizeof(tmp)), &r, nullptr) || !r) break;
        }
    }
    std::string activity(int nonce) {
        std::string details, state; int64_t since;
        { std::lock_guard lock(m_mutex); details = m_details; state = m_state; since = m_since; }
        json::Object act;
        act["details"] = details.empty() ? "Minecraft Bedrock" : details;
        if (!state.empty()) act["state"] = state;
        act["timestamps"] = json::Object{ { "start", json::Value((double)since) } };
        json::Object args;
        args["pid"] = (double)GetCurrentProcessId();
        args["activity"] = std::move(act);
        json::Object o;
        o["cmd"] = "SET_ACTIVITY";
        o["args"] = std::move(args);
        o["nonce"] = std::to_string(nonce);
        return json::dump(json::Value(std::move(o)), 0);
    }
    void run() {
        HANDLE pipe = INVALID_HANDLE_VALUE;
        std::string sent;
        int nonce = 1;
        ULONGLONG nextTry = 0;
        while (!m_stop) {
            const ULONGLONG now = GetTickCount64();
            if (pipe == INVALID_HANDLE_VALUE && now >= nextTry) {
                for (int i = 0; i < 10 && pipe == INVALID_HANDLE_VALUE; ++i)
                    pipe = CreateFileW(std::format(L"\\\\.\\pipe\\discord-ipc-{}", i).c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
                if (pipe == INVALID_HANDLE_VALUE) { nextTry = now + 30000; }
                else if (!writeFrame(pipe, 0, std::format(R"({{"v":1,"client_id":"{}"}})", kAppId))) { CloseHandle(pipe); pipe = INVALID_HANDLE_VALUE; nextTry = now + 30000; }
                else { log::info("Discord status: connected"); sent.clear(); }
            }
            if (pipe != INVALID_HANDLE_VALUE) {
                drain(pipe);
                std::string key;
                { std::lock_guard lock(m_mutex); key = m_details + "|" + m_state + "|" + std::to_string(m_since); }
                if (key != sent) {
                    if (writeFrame(pipe, 1, activity(nonce++))) sent = key;
                    else { log::info("Discord status: Discord closed the connection"); CloseHandle(pipe); pipe = INVALID_HANDLE_VALUE; nextTry = now + 15000; }
                }
            }
            for (int i = 0; i < 10 && !m_stop; ++i) Sleep(100);
        }
        if (pipe != INVALID_HANDLE_VALUE) {
            writeFrame(pipe, 1, std::format(R"({{"cmd":"SET_ACTIVITY","args":{{"pid":{}}},"nonce":"{}"}})", GetCurrentProcessId(), nonce));
            Sleep(100);
            drain(pipe);
            CloseHandle(pipe);
        }
    }
    bool *m_server, *m_mode;
    std::thread m_thread;
    std::atomic<bool> m_stop{true};
    std::mutex m_mutex;
    std::string m_details, m_state;
    int64_t m_since = 0;
};

// ------------------------------------------------------------------ 20-20-20 eye break
class EyeBreak final : public Module {
public:
    EyeBreak() : Module("extras.eyebreak", "20-20-20 Reminder", "Every 20 minutes, reminds you to look at something 20 feet away for 20 seconds.", Category::Extras, gate::Scope::QoL) {
        m_every = &addFloat("every", "Every", 20, 5, 60, "%.0f min");
    }
    void onEnable() override { m_from = GetTickCount64(); }
    void onHud() override {
        const double since = (GetTickCount64() - m_from) / 1000.0, every = *m_every * 60.0;
        if (since < every) return;
        const double left = 20.0 - (since - every);
        if (left <= 0) { m_from = GetTickCount64(); return; }
        const ImVec2 ds = ImGui::GetIO().DisplaySize;
        ImDrawList* dl = ImGui::GetForegroundDrawList();
        const std::string t = std::format("Eye break: look at something far away  ·  {:.0f} s", std::ceil(left));
        const ImVec2 ts = ImGui::CalcTextSize(t.c_str());
        const ImVec2 a((ds.x - ts.x) * 0.5f - 16, ds.y * 0.18f), b((ds.x + ts.x) * 0.5f + 16, ds.y * 0.18f + ts.y + 16);
        ui::hudkit::panel(dl, a, b, 1.f, 1, 0.7f);
        dl->AddText(ImVec2(a.x + 16, a.y + 8), IM_COL32(243, 237, 231, 255), t.c_str());
    }
private:
    float* m_every;
    ULONGLONG m_from = 0;
};

// ------------------------------------------------------------------ MumbleLink
// Mumble's positional-audio link (shared memory "MumbleLink"), only when Mumble is running.
struct LinkedMem {
    uint32_t uiVersion; DWORD uiTick;
    float fAvatarPosition[3], fAvatarFront[3], fAvatarTop[3];
    wchar_t name[256];
    float fCameraPosition[3], fCameraFront[3], fCameraTop[3];
    wchar_t identity[256];
    uint32_t context_len;
    unsigned char context[256];
    wchar_t description[2048];
};

class MumbleLink final : public Module {
public:
    MumbleLink() : Module("extras.mumble", "MumbleLink", "Positional voice chat in Mumble: friends sound like they're where their player is.", Category::Extras, gate::Scope::QoL) {}
    void onDisable() override { close(); }
    void onFrame() override {
        const ULONGLONG now = GetTickCount64();
        if (!m_mem && now - m_tryAt > 5000) {
            m_tryAt = now;
            m_map = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, L"MumbleLink");
            if (m_map) m_mem = static_cast<LinkedMem*>(MapViewOfFile(m_map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(LinkedMem)));
            if (m_map && !m_mem) close();
        }
        if (!m_mem) return;
        const auto me = sdk::localPlayer();
        if (!me.valid) return;
        if (m_mem->uiVersion != 2) {
            wcsncpy_s(m_mem->name, L"Minecraft Bedrock", _TRUNCATE);
            wcsncpy_s(m_mem->description, L"Minecraft Bedrock (Parasite Client)", _TRUNCATE);
            m_mem->uiVersion = 2;
        }
        m_mem->uiTick++;
        const float yaw = me.yaw * 3.14159265f / 180.f, pitch = me.pitch * 3.14159265f / 180.f;
        const float f[3] = { -std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch) };
        const float up[3] = { 0, 1, 0 };
        const float pos[3] = { me.pos.x, me.pos.y, me.pos.z };
        for (int i = 0; i < 3; ++i) {
            m_mem->fAvatarPosition[i] = m_mem->fCameraPosition[i] = pos[i];
            m_mem->fAvatarFront[i] = m_mem->fCameraFront[i] = f[i];
            m_mem->fAvatarTop[i] = m_mem->fCameraTop[i] = up[i];
        }
        // Players hear each other positionally only when their context (the world or server) matches.
        std::string ctx = rules::identityText();
        if (ctx.empty()) ctx = "world:" + gate::snapshot().worldId;
        m_mem->context_len = (uint32_t)std::min<size_t>(ctx.size(), sizeof(m_mem->context));
        memcpy(m_mem->context, ctx.data(), m_mem->context_len);
        if (!m_identitySet) { swprintf_s(m_mem->identity, L"player-%08X", GetTickCount()); m_identitySet = true; }
    }
private:
    void close() {
        if (m_mem) UnmapViewOfFile(m_mem);
        if (m_map) CloseHandle(m_map);
        m_mem = nullptr; m_map = nullptr; m_identitySet = false;
    }
    HANDLE m_map = nullptr;
    LinkedMem* m_mem = nullptr;
    ULONGLONG m_tryAt = 0;
    bool m_identitySet = false;
};

// ------------------------------------------------------------------ DVD screen
class DvdScreen final : public Module {
public:
    DvdScreen() : Module("extras.dvd", "DVD Screen", "A logo bouncing around your screen, changing colour when it hits an edge. Will it hit the corner?", Category::Extras, gate::Scope::QoL) {
        m_speed = &addFloat("speed", "Speed", 160, 40, 600, "%.0f px/s");
        m_size = &addFloat("size", "Size", 1.6f, 0.8f, 4.f, "%.1fx");
    }
    void onHud() override {
        const ImVec2 ds = ImGui::GetIO().DisplaySize;
        ImFont* f = ui::fontDisplay();
        const float fs = ImGui::GetStyle().FontSizeBase * *m_size;
        const ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0.f, "PARASITE");
        const ImVec2 box(ts.x + 24, ts.y + 12);
        const float dt = std::min(ImGui::GetIO().DeltaTime, 0.1f);
        m_x += m_vx * *m_speed * dt;
        m_y += m_vy * *m_speed * dt;
        bool hit = false;
        if (m_x < 0) { m_x = 0; m_vx = 1; hit = true; }
        if (m_y < 0) { m_y = 0; m_vy = 1; hit = true; }
        if (m_x + box.x > ds.x) { m_x = ds.x - box.x; m_vx = -1; hit = true; }
        if (m_y + box.y > ds.y) { m_y = ds.y - box.y; m_vy = -1; hit = true; }
        if (hit) m_colour = (m_colour + 1) % 6;
        static const ImVec4 kColours[] = { { 0.863f, 0.165f, 0.133f, 1 }, { 0.831f, 0.647f, 0.173f, 1 }, { 0.310f, 0.749f, 0.416f, 1 }, { 0.435f, 0.659f, 1, 1 }, { 0.8f, 0.45f, 0.95f, 1 }, { 0.95f, 0.95f, 0.95f, 1 } };
        ImDrawList* dl = ImGui::GetForegroundDrawList();
        dl->AddRect(ImVec2(m_x, m_y), ImVec2(m_x + box.x, m_y + box.y), ImGui::GetColorU32(kColours[m_colour]), 10.f, 0, 3.f);
        dl->AddText(f, fs, ImVec2(m_x + 12, m_y + 6), ImGui::GetColorU32(kColours[m_colour]), "PARASITE");
    }
private:
    float *m_speed, *m_size;
    float m_x = 40, m_y = 60, m_vx = 1, m_vy = 1;
    int m_colour = 0;
};

} // namespace

void addExtras(std::vector<std::unique_ptr<Module>>& v) {
    v.push_back(std::make_unique<DiscordStatus>());
    v.push_back(std::make_unique<EyeBreak>());
    v.push_back(std::make_unique<MumbleLink>());
    v.push_back(std::make_unique<DvdScreen>());
}

} // namespace pc::features
