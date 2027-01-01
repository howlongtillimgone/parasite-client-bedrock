// Extra HUD items (QoL): frame time, graphs, dimension, players, inventory, hotbar, fall, velocity,
// status, chunk (hidden on servers like coordinates), item finder, block face, uptime.
#include "pch.hpp"
#include "modules/Registry.hpp"
#include "modules/FeatureLogic.hpp"
#include "modules/HudText.hpp"
#include "gate/ModeGate.hpp"
#include "net/Net.hpp"
#include "render/Overlay.hpp"
#include "sdk/GameData.hpp"
#include "sdk/Gameplay.hpp"
#include "sdk/Stats.hpp"
#include "sdk/World.hpp"
#include "ui/HudKit.hpp"

namespace pc::features {
namespace {
using hud::labelValue;

void drawGraph(const logic::SampleRing& ring, float w, float h, ImVec4 colour) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float peak = std::max(1.f, ring.peak());
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), IM_COL32(0, 0, 0, 60), 3.f);
    if (ring.n >= 2) {
        ImVec2 prev{};
        for (int k = 0; k < ring.n; ++k) {
            const float x = p.x + w * k / (float)(logic::SampleRing::kMax - 1);
            const float y = p.y + h - h * (ring.at(k) / peak);
            const ImVec2 cur(x, y);
            if (k) dl->AddLine(prev, cur, ImGui::GetColorU32(colour), 1.4f);
            prev = cur;
        }
    }
    ImGui::Dummy(ImVec2(w, h));
}

class FrameTime final : public Module {
public:
    FrameTime() : Module("hud.frametime", "Frame Time", "How long each frame takes, in milliseconds.", Category::Hud, gate::Scope::QoL) {
        addHudStyle();
    }
    void onHud() override {
        const float fps = overlay::status().fps;
        const float ms = fps > 1.f ? 1000.f / fps : 0.f;
        if (hudBegin(ImVec2(0.006f, 0.100f))) labelValue("FRAME", std::format("{:.1f} ms", hud::glide("frametime", ms)), ui::accent());
        hudEnd();
    }
};

class FpsGraph final : public Module {
public:
    FpsGraph() : Module("hud.fpsgraph", "FPS Graph", "A small graph of the last few seconds of frame rate.", Category::Hud, gate::Scope::QoL) {
        addHudStyle();
        m_width = &addFloat("width", "Width", 120, 60, 240, "%.0f px");
    }
    void onFrame() override {
        const uint64_t now = GetTickCount64();
        if (now - m_at < 80) return;
        m_at = now;
        m_ring.push(overlay::status().fps);
    }
    void onHud() override {
        if (hudBegin(ImVec2(0.006f, 0.115f))) {
            labelValue("FPS", std::format("{:.0f}", overlay::status().fps), ui::accent());
            drawGraph(m_ring, *m_width, 28.f, ui::accent());
        }
        hudEnd();
    }
private:
    float* m_width;
    logic::SampleRing m_ring;
    uint64_t m_at = 0;
};

class PingGraph final : public Module {
public:
    PingGraph() : Module("hud.pinggraph", "Ping Graph", "A small graph of ping to the server you're on.", Category::Hud, gate::Scope::QoL) {
        addHudStyle();
        m_width = &addFloat("width", "Width", 120, 60, 240, "%.0f px");
    }
    void onFrame() override {
        const uint64_t now = GetTickCount64();
        if (now - m_at < 250) return;
        m_at = now;
        const int p = net::info().pingMs;
        m_ring.push(p < 0 ? 0.f : (float)p);
    }
    void onHud() override {
        const int p = net::info().pingMs;
        if (hudBegin(ImVec2(0.006f, 0.145f))) {
            labelValue("PING", p < 0 ? "n/a" : std::format("{} ms", p), ui::accent());
            drawGraph(m_ring, *m_width, 28.f, ui::gold());
        }
        hudEnd();
    }
private:
    float* m_width;
    logic::SampleRing m_ring;
    uint64_t m_at = 0;
};

class DimensionHud final : public Module {
public:
    DimensionHud() : Module("hud.dimension", "Dimension", "Whether you're in the Overworld, the Nether or the End.", Category::Hud, gate::Scope::QoL) {
        addHudStyle();
    }
    bool available() const override { return sdk::world::dimensionKind() >= 0; }
    std::string unavailableReason() const override { return "the dimension isn't known yet (join a world)"; }
    void onHud() override {
        const int d = sdk::world::dimensionKind();
        if (d < 0) return;
        if (hudBegin(ImVec2(0.42f, 0.055f))) labelValue("WORLD", logic::dimensionName(d), ui::accent());
        hudEnd();
    }
};

class PlayerCount final : public Module {
public:
    PlayerCount() : Module("hud.players", "Player Count", "How many players are in the world or on the server.", Category::Hud, gate::Scope::QoL) {
        addHudStyle();
    }
    bool available() const override { return sdk::gameplay::playerListUsable(); }
    std::string unavailableReason() const override { return "the player list isn't readable on this game version"; }
    void onHud() override {
        const int n = (int)sdk::gameplay::players().size();
        if (hudBegin(ImVec2(0.006f, 0.175f))) labelValue("PLAYERS", std::format("{:.0f}", hud::glide("players", n)), ui::accent());
        hudEnd();
    }
};

class InventoryFill final : public Module {
public:
    InventoryFill() : Module("hud.inventory", "Inventory Fill", "How many of your 36 inventory slots are in use.", Category::Hud, gate::Scope::QoL) {
        addHudStyle();
        m_empty = &addBool("empty", "Show empty slots instead", false);
    }
    bool available() const override { return sdk::stats::itemsReady(); }
    std::string unavailableReason() const override { return "your items can't be read on this game version (or you're not in a world yet)"; }
    void onHud() override {
        const auto s = sdk::stats::get();
        if (!s.items || s.inventory.size() < 36) return;
        const int used = logic::filledSlots(s.inventory.data(), 36);
        if (hudBegin(ImVec2(0.86f, 0.55f)))
            labelValue(*m_empty ? "EMPTY" : "SLOTS", std::format("{}", *m_empty ? 36 - used : used), ui::accent());
        hudEnd();
    }
private:
    bool* m_empty;
};

class HotbarHud final : public Module {
public:
    HotbarHud() : Module("hud.hotbar", "Hotbar", "The nine hotbar slots, with how many of each item you hold.", Category::Hud, gate::Scope::QoL) {
        addHudStyle();
        m_counts = &addBool("counts", "Show counts", true);
    }
    bool available() const override { return sdk::stats::itemsReady(); }
    std::string unavailableReason() const override { return "your items can't be read on this game version (or you're not in a world yet)"; }
    void onHud() override {
        const auto s = sdk::stats::get();
        if (!s.items || s.inventory.size() < 9) return;
        if (hudBegin(ImVec2(0.32f, 0.92f))) {
            for (int i = 0; i < 9; ++i) {
                if (i) ImGui::SameLine(0, 10);
                const auto& it = s.inventory[i];
                const bool sel = s.selectedSlot == i;
                std::string t = it.empty() ? "-" : it.shortName();
                if (*m_counts && !it.empty() && it.count > 1) t += std::format(" x{}", it.count);
                if (sel) ImGui::TextColored(ui::accent(), "%s", t.c_str());
                else ImGui::TextUnformatted(t.c_str());
            }
        }
        hudEnd();
    }
private:
    bool* m_counts;
};

class FallDistanceHud final : public Module {
public:
    FallDistanceHud() : Module("hud.fall", "Fall Distance", "How far you've fallen since you last stood on something.", Category::Hud, gate::Scope::QoL) {
        addHudStyle();
        m_hide = &addBool("hide", "Hide while on the ground", true);
    }
    void onHud() override {
        const auto me = sdk::localPlayer();
        if (!me.valid) return;
        if (*m_hide && me.onGround && me.fallDistance < 0.2f) return;
        if (hudBegin(ImVec2(0.006f, 0.250f))) labelValue("FALL", std::format("{:.1f} m", me.fallDistance), ui::accent());
        hudEnd();
    }
private:
    bool* m_hide;
};

class VelocityHud final : public Module {
public:
    VelocityHud() : Module("hud.velocity", "Velocity", "Your speed on each axis, in blocks per second.", Category::Hud, gate::Scope::QoL) {
        addHudStyle();
    }
    void onHud() override {
        const auto me = sdk::localPlayer();
        if (!me.valid) return;
        if (hudBegin(ImVec2(0.006f, 0.220f)))
            labelValue("VEL", std::format("{:.2f}  {:.2f}  {:.2f}", me.velocity.x * 20.f, me.velocity.y * 20.f, me.velocity.z * 20.f), ui::accent());
        hudEnd();
    }
};

class StatusHud final : public Module {
public:
    StatusHud() : Module("hud.status", "Status", "Whether you're sprinting, sneaking, swimming, gliding, riding or sleeping.", Category::Hud, gate::Scope::QoL) {
        addHudStyle();
    }
    bool available() const override { return sdk::gameplay::statusFlagsReady(); }
    std::string unavailableReason() const override { return "your player's status flags aren't readable on this game version"; }
    void onHud() override {
        const auto f = sdk::gameplay::localFlags();
        if (!f.valid) return;
        std::string t;
        auto add = [&](bool on, const char* n) { if (on) { if (!t.empty()) t += "  "; t += n; } };
        add(f.sprinting, "Sprinting");
        add(f.sneaking, "Sneaking");
        add(f.swimming, "Swimming");
        add(f.gliding, "Gliding");
        add(f.riding, "Riding");
        add(f.sleeping, "Sleeping");
        add(f.crawling, "Crawling");
        if (t.empty()) t = "Standing";
        if (hudBegin(ImVec2(0.006f, 0.280f))) labelValue("STATUS", t, ui::accent());
        hudEnd();
    }
};

class ChunkHud final : public Module {
public:
    ChunkHud() : Module("hud.chunk", "Chunk", "The chunk you're in, and where you stand inside it. Shown in your own worlds only: on servers it stays hidden, because the client can't check whether the server allows coordinates.",
                        Category::Hud, gate::Scope::QoL) {
        addHudStyle();
        m_local = &addBool("local", "Show position inside the chunk", true);
    }
    void onHud() override {
        if (gate::mode() == gate::Mode::Server) return;
        const auto me = sdk::localPlayer();
        if (!me.valid) return;
        const auto c = logic::chunkOf(me.pos.x, me.pos.z);
        if (hudBegin(ImVec2(0.006f, 0.205f))) {
            labelValue("CHUNK", std::format("{}  {}", c.cx, c.cz), ui::accent());
            if (*m_local) ImGui::TextDisabled("in chunk  %d  %d", c.lx, c.lz);
        }
        hudEnd();
    }
private:
    bool* m_local;
};

class ItemFinder final : public Module {
public:
    ItemFinder() : Module("hud.itemfinder", "Item Finder", "How many of an item you named you're carrying, and which slots they sit in.", Category::Hud, gate::Scope::QoL) {
        addHudStyle();
        m_q = &addText("item", "Item name contains", "diamond", 64);
    }
    bool available() const override { return sdk::stats::itemsReady(); }
    std::string unavailableReason() const override { return "your items can't be read on this game version (or you're not in a world yet)"; }
    void onHud() override {
        const auto s = sdk::stats::get();
        if (!s.items || s.inventory.size() < 36) return;
        const int n = logic::countMatching(s.inventory.data(), 36, *m_q);
        if (hudBegin(ImVec2(0.86f, 0.48f))) {
            labelValue("FIND", std::format("{}  x{}", m_q->empty() ? "-" : *m_q, n), ui::accent());
            std::string slots;
            for (int i = 0; i < 36; ++i) {
                if (s.inventory[i].empty() || !logic::containsFold(s.inventory[i].name, *m_q)) continue;
                if (!slots.empty()) slots += " ";
                slots += std::to_string(i);
            }
            if (!slots.empty()) ImGui::TextDisabled("slots %s", slots.c_str());
        }
        hudEnd();
    }
private:
    std::string* m_q;
};

class BlockFaceHud final : public Module {
public:
    BlockFaceHud() : Module("hud.blockface", "Block Face", "Which side of the block you're looking at: top, bottom, north and so on.", Category::Hud, gate::Scope::QoL) {
        addHudStyle();
    }
    void onHud() override {
        const auto s = sdk::stats::get();
        if (s.lookType != 0 || s.lookFace < 0) return;
        if (hudBegin(ImVec2(0.44f, 0.085f))) labelValue("FACE", logic::faceName(s.lookFace), ui::accent());
        hudEnd();
    }
};

class UptimeHud final : public Module {
public:
    UptimeHud() : Module("hud.uptime", "Uptime", "How long Minecraft has been running with the client loaded.", Category::Hud, gate::Scope::QoL) {
        addHudStyle();
        m_hundredths = &addBool("hundredths", "Show hundredths", false);
    }
    void onEnable() override { if (!m_since) m_since = GetTickCount64(); }
    void onHud() override {
        if (!m_since) m_since = GetTickCount64();
        const double seconds = (GetTickCount64() - m_since) / 1000.0;
        if (hudBegin(ImVec2(0.006f, 0.310f))) labelValue("UPTIME", hud::mmss(seconds, *m_hundredths), ui::accent());
        hudEnd();
    }
private:
    bool* m_hundredths;
    uint64_t m_since = 0;
};

} // namespace

void addMoreHud(std::vector<std::unique_ptr<Module>>& v) {
    v.push_back(std::make_unique<FrameTime>());
    v.push_back(std::make_unique<FpsGraph>());
    v.push_back(std::make_unique<PingGraph>());
    v.push_back(std::make_unique<DimensionHud>());
    v.push_back(std::make_unique<PlayerCount>());
    v.push_back(std::make_unique<InventoryFill>());
    v.push_back(std::make_unique<HotbarHud>());
    v.push_back(std::make_unique<FallDistanceHud>());
    v.push_back(std::make_unique<VelocityHud>());
    v.push_back(std::make_unique<StatusHud>());
    v.push_back(std::make_unique<ChunkHud>());
    v.push_back(std::make_unique<ItemFinder>());
    v.push_back(std::make_unique<BlockFaceHud>());
    v.push_back(std::make_unique<UptimeHud>());
}

} // namespace pc::features
