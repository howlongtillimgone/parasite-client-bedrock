#include "pch.hpp"
#include "test/GameTest.hpp"
#include "core/GameInfo.hpp"
#include "core/GameOptions.hpp"
#include "core/Log.hpp"
#include "core/Paths.hpp"
#include "gate/ModeGate.hpp"
#include "input/GameInputBlock.hpp"
#include "modules/ModuleManager.hpp"
#include "render/Overlay.hpp"
#include "render/PostFx.hpp"
#include "rules/ServerRules.hpp"
#include "sdk/Camera.hpp"
#include "sdk/Chat.hpp"
#include "sdk/Combat.hpp"
#include "sdk/GameData.hpp"
#include "sdk/GameUi.hpp"
#include "sdk/Gameplay.hpp"
#include "sdk/Render.hpp"
#include "modules/Registry.hpp"
#include "sdk/Signatures.hpp"
#include "sdk/Stats.hpp"
#include "sdk/World.hpp"
#include "sdk/Entt.hpp"
#include "ui/HudEditor.hpp"
#include "ui/QuickWheel.hpp"
#include "ui/Theme.hpp"
#include "ui/Art.hpp"
#include "ui/Sound.hpp"
#include "ui/Splash.hpp"
#include "ui/Ui.hpp"
#include "core/ProfilesLocal.hpp"
#include "Version.hpp"
#include "input/Input.hpp"

#include <fstream>
#include <set>

namespace pc::gametest {
namespace {

enum class R { Pass, Fail, Skip };
struct Result { R r; std::string group, name, detail; };

struct Step {
    const char* group;
    const char* name;
    int frames;                                   // how long the step runs
    std::function<void()> begin;                  // first frame
    std::function<void(int)> each;                // every frame (frame number in the step)
    std::function<void()> end;                    // after the last frame
};

bool g_running = false;
bool g_waiting = false;
uint64_t g_waitFrom = 0, g_waitToast = 0, g_liveSince = 0;
int g_check = 0;
std::vector<Step> g_steps;
size_t g_step = 0;
int g_frame = 0;
std::vector<Result> g_results;
std::map<std::string, bool> g_wasEnabled;
std::filesystem::path g_dir;
int g_shot = 0;
uint64_t g_startMs = 0;

// scratch values shared between a step's begin and end
sdk::camera::Counters g_c0;
uint64_t g_u0 = 0, g_u1 = 0;
bool g_sneaked = false, g_focusLost = false, g_sentKey = false;
float g_health = -1.f;                            // yours, last frame
float g_f0 = 0;
std::vector<Module*> g_queue;
sdk::render::Counters g_rc0{};
sdk::gameui::Counters g_gu0{};
sdk::Vec3 g_pos0{}, g_cam0{}, g_view{}, g_drawn{};
ui::Theme g_hudTheme;
ui::hudeditor::DragResult g_editRes;
ImVec2 g_editFrom{};
std::vector<std::pair<Module*, bool>> g_favs;

void setBool(Module* m, const char* id, bool v) { for (auto& st : m->settings()) if (st.id == id) st.b = v; }

void add(R r, const char* group, const std::string& name, const std::string& detail = {}) { g_results.push_back({ r, group, name, detail }); }
void check(bool ok, const char* group, const std::string& name, const std::string& detail = {}) { add(ok ? R::Pass : R::Fail, group, name, detail); }

// Where the test is: every step and feature goes to the client log, the latest also to progress.txt, so a crash
// still says what was running.
void progress(const std::string& what) {
    log::info("Self-test: {}", what);
    std::ofstream(g_dir / L"progress.txt", std::ios::binary | std::ios::trunc) << what << "\n";
}

void writeReport(bool final, const std::string& last = {});
void showcaseOn(bool on);

// A real-looking press or release of your forward key, sent to the game's window like Windows does.
void sendForwardKey(bool down) {
    const int k = gameoptions::key("forward", 'W');
    if (k <= 0 || k > 255) return;
    PostMessageW(input::window(), down ? WM_KEYDOWN : WM_KEYUP, (WPARAM)k, (LPARAM)(1u | (MapVirtualKeyW((UINT)k, MAPVK_VK_TO_VSC) << 16) | (down ? 0u : 0xC0000000u)));
}

void shot(const char* name) {
    const auto file = g_dir / std::format(L"{:02}-{}.png", ++g_shot, std::wstring(name, name + strlen(name)));
    overlay::requestCapture(file.wstring());
}

bool inWorld() { return gate::snapshot().signals.inWorld == gate::Tri::Yes && sdk::localPlayer().valid; }
// In a world, not paused, and the client has had a few seconds to read your player.
bool worldLive() { return inWorld() && sdk::stats::attributesReady() && sdk::playerDataValid(); }
bool local() { return gate::mode() != gate::Mode::Server; }

Module* find(const char* id) { return modules::find(id); }

// Features the sweep never switches on: things that act outside the game, and the older overpowered features that
// break blocks or hit mobs around you (they were confirmed by hand). Overpowered features only run where the gate
// allows them (your own worlds).
bool skipFeature(const Module* m) {
    if (m->isAction() || m->alwaysOn()) return true;
    if (gate::isOverpowered(m->scope()) && !gate::allows(m->scope())) return true;
    static const std::set<std::string> kSkip = { "extras.discord", "chat.autogg", "view.cleanmode", "input.centrecursor", "extras.mumble",
                                                 "world.nuker", "combat.killaura", "world.veinminer", "world.tunneller", "world.tower",
                                                 "combat.trigger", "move.home", "move.vclip" };
    return kSkip.count(m->id()) > 0;
}

// A jump test for an overpowered movement feature: switch it on, "press" jump (only our features see it), check your
// velocity, switch it off again.
void jumpStep(const char* id, const char* name, uint32_t keys, std::function<bool(const sdk::LocalSnapshot&)> ok, const char* want, bool brake = false) {
    struct S { float peakY = 0, peakXZ = 0; bool braked = false; };
    static S s;
    g_steps.push_back({ "Movement", name, 50, [id, keys] {
            s = S{};
            if (Module* m = modules::find(id)) m->setEnabled(true);
            input::setTestKeys(keys | input::keys::Playing, GetTickCount64() + 150);
        },
        [brake](int f) {
            const auto me = sdk::localPlayer();
            s.peakY = std::max(s.peakY, me.velocity.y);
            s.peakXZ = std::max(s.peakXZ, std::sqrt(me.velocity.x * me.velocity.x + me.velocity.z * me.velocity.z));
            // A leap would carry you about 10 blocks (into whatever is there): stop it once it's measured.
            if (brake && !s.braked && (s.peakXZ > 0.6f || f >= 12)) { s.braked = true; sdk::gameplay::requestBrake(2000); }
        },
        [id, name, ok, want] {
            input::setTestKeys(0, 0);
            if (Module* m = modules::find(id); m && !g_wasEnabled[id]) m->setEnabled(false);
            sdk::LocalSnapshot peak{};
            peak.velocity = { s.peakXZ, s.peakY, 0 };
            check(ok(peak), "Movement", name, std::format("peak up {:.2f}, sideways {:.2f} blocks/tick ({})", s.peakY, s.peakXZ, want));
        } });
}

void buildSteps() {
    using namespace std::string_literals;
    g_steps.clear();

    // ---------------------------------------------------------- static checks
    g_steps.push_back({ "Setup", "game data and hooks", 2, [] {
        int found = 0;
        for (const auto& e : sdk::sigs::entries()) {
            if (e.found) ++found;
            else add(R::Fail, "Setup", "signature " + e.name, e.detail);
        }
        check(found == (int)sdk::sigs::entries().size(), "Setup", std::format("signatures {}/{}", found, sdk::sigs::entries().size()));
        const bool live = worldLive();
        for (const auto& it : sdk::status().items) {
            // Some parts start only when a feature first needs them; others need you in a world.
            const bool lazy = it.detail.find("not used yet") != std::string::npos || it.detail.find("not searched yet") != std::string::npos;
            add(it.found ? R::Pass : (lazy || !live) ? R::Skip : R::Fail, "Setup", it.name, !it.found && !live && !lazy ? it.detail + " (needs a world)" : it.detail);
        }
        check(postfx::supported(), "Setup", "screen effects (DirectX 11)", postfx::status());
        const auto snap = gate::snapshot();
        add(R::Pass, "Setup", "mode", std::format("{} ({})", gate::modeName(snap.mode), snap.reason));
    }, nullptr, nullptr });
    // Hooking a GameInput version the game doesn't use looks fine but does nothing, so count what really arrives.
    g_steps.push_back({ "Setup", "the game reads the mouse through the client", 20, [] { g_u0 = input::gameinput::counters().mouseReads; }, nullptr, [] {
        const std::string status = input::gameinput::status();
        const uint64_t reads = input::gameinput::counters().mouseReads - g_u0;
        if (status == "not checked yet") add(R::Skip, "Setup", "game input", "no mouse movement yet, so it couldn't be checked");
        else check(reads > 0, "Setup", "game input (Sensitivity, CPS Limiter, Disable Mouse Wheel, Quick Wheel)", std::format("{}; {} mouse readings in 20 frames", status, reads));
    } });

    if (!inWorld()) return;   // the rest needs a world

    // ---------------------------------------------------------- stats, items, entities
    g_steps.push_back({ "Stats", "health, hunger, items, entities", 2, [] {
        const auto s = sdk::stats::get();
        check(s.attributes && s.maxHealth > 0 && s.health >= 0 && s.health <= s.maxHealth, "Stats", "health and hunger",
              std::format("health {:.1f}/{:.1f} (+{:.0f}), hunger {:.0f}, saturation {:.1f}, level {:.0f} ({:.0f}%)", s.health, s.maxHealth, s.absorption, s.hunger, s.saturation, s.level, s.progress * 100));
        int filled = 0;
        for (const auto& i : s.inventory) if (!i.empty()) ++filled;
        std::string armour;
        for (const auto& a : s.armour) armour += (a.empty() ? "-" : a.shortName()) + " ";
        check(s.items && s.selectedSlot >= 0 && s.selectedSlot <= 8 && s.inventory.size() == 36, "Stats", "items",
              std::format("slot {} = {}{}; {} of 36 slots used; armour: {}; offhand: {}", s.selectedSlot, s.mainHand.empty() ? "nothing" : s.mainHand.shortName(),
                          s.mainHand.maxDamage > 0 ? std::format(" ({}/{})", s.mainHand.maxDamage - s.mainHand.damage, s.mainHand.maxDamage) : "", filled, armour,
                          s.offHand.empty() ? "nothing" : s.offHand.shortName()));
        check(s.lookType >= 0, "Stats", "what you're looking at", s.lookType >= 0 ? std::format("type {} at {} {} {} ({})", s.lookType, s.lookPos[0], s.lookPos[1], s.lookPos[2], s.lookBlock) : sdk::stats::lookDiagnostic());
        const auto ents = sdk::world::entities();
        add(R::Pass, "Stats", "entities nearby", std::to_string(ents.size()));
        check(sdk::combat::ready(), "Stats", "attack watch (combo/reach)");
    }, nullptr, nullptr });

    // ---------------------------------------------------------- camera
    g_steps.push_back({ "Camera", "zoom (field of view x0.5)", 45, [] { g_c0 = sdk::camera::counters(); },
        [](int f) { sdk::camera::frameRequests().fovMultiplier *= 0.5f; if (f == 35) shot("zoom"); },
        [] {
            const auto c = sdk::camera::counters();
            const float want = c.fovLastOrig * 0.5f;
            check(c.fovCalls > g_c0.fovCalls && std::fabs(c.fovLastResult - want) < 1.5f, "Camera", "zoom",
                  std::format("{} calls, game FOV {:.1f} -> {:.1f}", c.fovCalls - g_c0.fovCalls, c.fovLastOrig, c.fovLastResult));
        } });
    g_steps.push_back({ "Camera", "FOV changer (120)", 30, [] { g_c0 = sdk::camera::counters(); },
        [](int) { auto& r = sdk::camera::frameRequests(); r.fovDegrees = 120; r.fovKeepEffects = false; },
        [] { const auto c = sdk::camera::counters(); check(std::fabs(c.fovLastResult - 120.f) < 1.f, "Camera", "FOV changer", std::format("result {:.1f}", c.fovLastResult)); } });
    g_steps.push_back({ "Camera", "perspective (front)", 50, [] { g_c0 = sdk::camera::counters(); },
        [](int f) { sdk::camera::frameRequests().perspective = 2; if (f == 40) shot("perspective-front"); },
        [] { const auto c = sdk::camera::counters(); check(c.perspCalls > g_c0.perspCalls && c.perspLast == 2, "Camera", "snap look / perspective", std::format("{} calls, last {}", c.perspCalls - g_c0.perspCalls, c.perspLast)); } });
    g_steps.push_back({ "Camera", "freelook", 50, [] { g_c0 = sdk::camera::counters(); g_f0 = sdk::localPlayer().yaw; },
        [](int f) { auto& r = sdk::camera::frameRequests(); r.perspective = 1; r.freezePlayer = true; if (f == 40) shot("freelook"); },
        [] { const auto c = sdk::camera::counters(); check(c.freezeSkips > g_c0.freezeSkips, "Camera", "freelook keeps your player still", std::format("{} player updates held back", c.freezeSkips - g_c0.freezeSkips)); } });
    g_steps.push_back({ "Camera", "freelook release", 30, [] {}, nullptr,
        [] {
            const auto c = sdk::camera::counters();
            const float dy = std::fabs(sdk::localPlayer().yaw - g_f0);
            check(dy < 2.f, "Camera", "freelook: you face the same way afterwards", std::format("turned {:.1f}°, {} look restore(s)", dy, c.lookRestores - g_c0.lookRestores));
        } });
    g_steps.push_back({ "Camera", "no hurt cam / view bob", 30, [] { g_c0 = sdk::camera::counters(); },
        [](int) { auto& r = sdk::camera::frameRequests(); r.noHurtCam = true; r.noViewBob = true; },
        [] {
            const auto c = sdk::camera::counters();
            check(c.hurtSkips > g_c0.hurtSkips && c.bobSkips > g_c0.bobSkips, "Camera", "no hurt cam / minimal view bobbing",
                  std::format("hurt {} of {} skipped, bob {} of {} skipped", c.hurtSkips - g_c0.hurtSkips, c.hurtCalls - g_c0.hurtCalls, c.bobSkips - g_c0.bobSkips, c.bobCalls - g_c0.bobCalls));
        } });

    // ---------------------------------------------------------- world look
    g_steps.push_back({ "World look", "time (midnight)", 50, [] { g_c0 = sdk::camera::counters(); },
        [](int f) { sdk::camera::frameRequests().timeOfDay = 18000; if (f == 40) shot("time-midnight"); },
        [] { const auto c = sdk::camera::counters(); check(c.timeOverrides > g_c0.timeOverrides, "World look", "time changer", std::format("{} of {} calls changed", c.timeOverrides - g_c0.timeOverrides, c.timeCalls - g_c0.timeCalls)); } });
    g_steps.push_back({ "World look", "weather (storm)", 60, [] { g_c0 = sdk::camera::counters(); },
        [](int f) { sdk::camera::frameRequests().weather = 2; if (f == 50) shot("weather-storm"); },
        [] { const auto c = sdk::camera::counters(); check(c.weatherOverrides > g_c0.weatherOverrides, "World look", "weather changer", std::format("{} of {} ticks changed", c.weatherOverrides - g_c0.weatherOverrides, c.weatherCalls - g_c0.weatherCalls)); } });
    g_steps.push_back({ "World look", "fog colour (red)", 50, [] { g_c0 = sdk::camera::counters(); },
        [](int f) { auto& r = sdk::camera::frameRequests(); r.fog = true; r.fogColour[0] = 0.8f; r.fogColour[1] = 0.05f; r.fogColour[2] = 0.05f; r.fogColour[3] = 1; if (f == 40) shot("fog-red"); },
        [] { const auto c = sdk::camera::counters(); check(c.fogOverrides > g_c0.fogOverrides, "World look", "fog colour", std::format("{} of {} calls changed", c.fogOverrides - g_c0.fogOverrides, c.fogCalls - g_c0.fogCalls)); } });

    // ---------------------------------------------------------- screen effects
    g_steps.push_back({ "Screen effects", "upside down + hue", 30, [] { g_u0 = postfx::appliedFrames(); },
        [](int f) { auto& p = postfx::frameParams(); p.flipY = true; p.hue = 120; if (f == 20) shot("screen-effects"); },
        [] { check(postfx::appliedFrames() > g_u0, "Screen effects", "drawn", std::format("{} frames", postfx::appliedFrames() - g_u0)); } });

    // ---------------------------------------------------------- chat
    g_steps.push_back({ "Chat", "show a line in your chat", 90, [] {
            g_u0 = sdk::chat::lastSeq();
            check(sdk::chat::readReady(), "Chat", "reading chat");
            if (!sdk::chat::showLocal("[Parasite Client] self-test: reading your chat")) add(R::Fail, "Chat", "local line", "couldn't queue it");
        }, nullptr,
        [] {
            bool seen = false;
            for (const auto& l : sdk::chat::linesSince(g_u0)) if (l.message.find("self-test: reading your chat") != std::string::npos) seen = true;
            check(seen, "Chat", "a local line shows and is read back", std::format("{} line(s) read, {} local shown", sdk::chat::linesSince(g_u0).size(), sdk::chat::counters().localShown));
        } });
    if (gate::mode() == gate::Mode::SinglePlayer) {
        g_steps.push_back({ "Chat", "send a chat line (single-player only)", 420, [] {
                g_u0 = sdk::chat::lastSeq(); g_u1 = sdk::chat::counters().chatSent;
                check(sdk::chat::send("Parasite Client self-test"), "Chat", "queue a chat line");
            }, nullptr,
            [] {
                bool seen = false;
                for (const auto& l : sdk::chat::linesSince(g_u0)) if (l.message.find("Parasite Client self-test") != std::string::npos) seen = true;
                check(sdk::chat::counters().chatSent > g_u1 && seen, "Chat", "chat line sent and echoed back",
                      std::string(seen ? "seen in chat" : "not seen") + (sdk::chat::signedChat() ? " (signed chat)" : " (old-style chat)"));
            } });
    }
    if (gate::mode() == gate::Mode::SinglePlayer) {
        g_steps.push_back({ "Chat", "run a command (single-player only)", 150, [] {
                g_u0 = sdk::chat::lastSeq(); g_u1 = sdk::chat::counters().commandsRun;
                sdk::chat::send("/time query daytime");
            }, nullptr,
            [] {
                const auto lines = sdk::chat::linesSince(g_u0);
                check(sdk::chat::counters().commandsRun > g_u1 && !lines.empty(), "Chat", "command ran (/time query daytime)", lines.empty() ? "no reply" : "reply: " + lines.back().message.substr(0, 80));
            } });
    } else {
        add(R::Skip, "Chat", "sending chat and commands", "only tested in single-player");
    }

    // ---------------------------------------------------------- your-worlds movement (only where the gate allows it)
    if (gate::allows(gate::Scope::OpSelf)) {
        if (sdk::localPlayer().onGround) {
            // No fall damage while the jump checks run (put back afterwards).
            g_steps.push_back({ "Movement", "no fall damage for the jump checks", 1, [] {
                g_pos0 = sdk::localPlayer().pos;
                if (Module* m = find("move.nofall"); m && m->available()) m->setEnabled(true);
            }, nullptr, nullptr });
            jumpStep("move.highjump", "High Jump", input::keys::Jump, [](const sdk::LocalSnapshot& p) { return p.velocity.y > 0.55f; }, "a normal jump peaks at 0.42");
            g_steps.push_back({ "Movement", "land", 60, nullptr, nullptr, nullptr });
            jumpStep("move.longjump", "Long Jump", input::keys::Jump | input::keys::W, [](const sdk::LocalSnapshot& p) { return p.velocity.x > 0.6f; }, "walking is about 0.2; stopped straight after", true);
            g_steps.push_back({ "Movement", "land", 60, nullptr, nullptr, [] {
                    const auto p = sdk::localPlayer().pos;
                    const float moved = std::sqrt((p.x - g_pos0.x) * (p.x - g_pos0.x) + (p.z - g_pos0.z) * (p.z - g_pos0.z));
                    check(moved < 4.f, "Movement", "Long Jump test stopped the leap", std::format("you moved {:.1f} blocks", moved));
                    if (Module* m = find("move.nofall"); m && !g_wasEnabled["move.nofall"]) m->setEnabled(false);
                } });
        } else {
            add(R::Skip, "Movement", "jump tests", "you weren't standing on the ground");
        }
    }

    // ---------------------------------------------------------- round 2: players and inventory
    g_steps.push_back({ "Players", "status flags, hurt time, player list", 2, nullptr, nullptr, [] {
        namespace gp = sdk::gameplay;
        const auto f = gp::localFlags();
        check(f.valid, "Players", "status flags", std::format("sneaking {}, sprinting {}, gliding {}, swimming {}, riding {}, sleeping {}",
              f.sneaking, f.sprinting, f.gliding, f.swimming, f.riding, f.sleeping));
        check(!f.gliding && !f.sleeping, "Players", "status flags make sense", "not gliding or sleeping while the test runs");
        check(f.hurtTime >= 0 && f.hurtTime <= 10, "Players", "your hurt time", std::to_string(f.hurtTime));
        const auto list = gp::players();
        bool you = false;
        for (const auto& p : list) you |= p.you;
        check(gp::playersReady() && !list.empty() && you, "Players", "player list", std::format("{} listed, {}", list.size(), you ? "you included" : "you not found"));
    } });
    g_steps.push_back({ "Players", "tab list", 30, [] { if (Module* m = find("hud.tablist")) { g_u0 = m->enabled(); m->setEnabled(true); setBool(m, "always", true); } },
        [](int f) { if (f == 20) shot("tab-list"); },
        [] { if (Module* m = find("hud.tablist")) { setBool(m, "always", false); m->setEnabled(g_u0 != 0); } } });
    if (gate::allows(gate::Scope::OpSelf) && gate::mode() != gate::Mode::Server) {
        g_steps.push_back({ "Inventory", "server-side inventory and tool speeds", 30, [] { sdk::gameplay::requestProbe(); }, nullptr, [] {
            const auto p = sdk::gameplay::probe();
            check(p.done && p.inventory, "Inventory", "your inventory on the in-game server", p.done ? (p.inventory ? std::format("slot {}, {} of 36 used, holding {}",
                  p.selected, p.filled, p.held.empty() ? "nothing" : p.held) : p.why) : "the in-game server didn't tick");
            if (p.inventory) check(p.best >= 0 && p.best <= 8, "Inventory", "best tool (the game's mining speeds)",
                  std::format("for {} under you: hotbar slot {}", p.under.empty() ? "the block" : p.under, p.best + 1));
        } });
        g_steps.push_back({ "Inventory", "move an item to an empty slot and back", 30, [] { sdk::gameplay::requestSwapTest(); }, nullptr, [] {
            const auto r = sdk::gameplay::swapTest();
            const char* what = "an item moved to another slot and back (Hotbar Refill)";
            if (r.done && !r.tried) add(R::Skip, "Inventory", what, r.detail);
            else check(r.ok, "Inventory", what, r.done ? r.detail : "the in-game server didn't tick");
        } });
        g_steps.push_back({ "Movement", "safe walk looks at the ground, standing and sneaking", 80, [] {
                g_sneaked = g_focusLost = false;
                g_u0 = features::safeWalkScan().scans;
                if (Module* m = find("move.safewalk"); m && m->available()) m->setEnabled(true);
            },
            [](int f) {
                if (f == 35) { const auto s = features::safeWalkScan(); g_u1 = s.edges; g_f0 = s.feet; }
                if (f < 36) return;
                const int key = gameoptions::key("sneak", VK_SHIFT);
                input::gameinput::frameTweaks().hold(key > 0 && key < 256 ? key : VK_SHIFT);   // sneak for the second half
                g_focusLost |= !input::gameplayFocus();   // held keys are let go in a screen or another window
                g_sneaked = sdk::gameplay::localFlags().sneaking;
            },
            [] {
                const auto s = features::safeWalkScan();
                if (Module* m = find("move.safewalk"); m && !g_wasEnabled["move.safewalk"]) m->setEnabled(false);
                if (!sdk::localPlayer().onGround) add(R::Skip, "Movement", "Safe Walk checks the ground around you", "you weren't standing on the ground");
                else check(s.scans > g_u0, "Movement", "Safe Walk checks the ground around you", std::format("{} checks, {}", s.scans - g_u0, s.edges ? "a drop next to you" : "no drop next to you"));
                const char* held = "a held sneak key reaches the game (Toggle Sneak, Safe Walk)";
                const char* floor = "Safe Walk sees the same floor while you sneak";
                if (!sdk::localPlayer().onGround || g_focusLost) {
                    const char* why = g_focusLost ? "Minecraft wasn't in front, or a screen was open" : "you weren't standing on the ground";
                    add(R::Skip, "Movement", held, why);
                    add(R::Skip, "Movement", floor, why);
                    return;
                }
                check(g_sneaked, "Movement", held, std::format("sneaking {}, {} key presses given to the game so far", g_sneaked, input::gameinput::counters().keysHeld));
                // If sneaking changed where it thinks the floor is, it could hold sneak for ever.
                check(g_sneaked && std::abs(s.feet - g_f0) < 0.05f && s.edges == g_u1, "Movement", floor,
                      std::format("feet {:.2f} then {:.2f}, edges {:X} then {:X}, sneaking {}", g_f0, s.feet, g_u1, s.edges, g_sneaked));
            } });
        g_steps.push_back({ "Movement", "the sneak key is let go again", 40, nullptr, nullptr, [] {
                const char* what = "a held key is let go again";
                if (!g_sneaked) { add(R::Skip, "Movement", what, "it wasn't held in the step before"); return; }
                Module* sneak = find("input.togglesneak"), *walk = find("move.safewalk");
                if ((sneak && sneak->enabled()) || (walk && walk->enabled())) add(R::Skip, "Movement", what, "Toggle Sneak or Safe Walk is on, so it may be held on purpose");
                else check(!sdk::gameplay::localFlags().sneaking, "Movement", what, sdk::gameplay::localFlags().sneaking ? "still sneaking" : "standing again");
            } });
        g_steps.push_back({ "World", "portal calculator and path trail", 40, [] {
                for (const char* id : { "world.portalcalc", "vision.trail" }) if (Module* m = find(id)) m->setEnabled(true);
            },
            [](int f) { if (f == 30) shot("portal-calculator"); },
            [] {
                const int dim = sdk::world::dimensionKind();
                Module* m = find("world.portalcalc");
                const bool drawn = m && m->hudLastDrawn() && GetTickCount64() - m->hudLastDrawn() < 1000;
                check(dim >= 0, "World", "the dimension you're in is known", dim == 0 ? "Overworld" : dim == 1 ? "Nether" : dim == 2 ? "the End" : "unknown");
                check(drawn == (dim == 0 || dim == 1), "World", "Portal Calculator shows the matching spot", dim == 2 ? "hidden in the End" : drawn ? "shown" : "not shown");
                for (const char* id : { "world.portalcalc", "vision.trail" }) if (Module* x = find(id); x && !g_wasEnabled[id]) x->setEnabled(false);
            } });
        const auto held = sdk::stats::get().mainHand;
        if (sdk::localPlayer().onGround && !held.empty() && features::scaffoldPlaceable(held.name)) {
            g_steps.push_back({ "Building", "scaffold (jumps, places blocks under you, breaks them again)", 60, [] {
                    g_u0 = sdk::gameplay::counters().placed;
                    for (const char* id : { "world.scaffold", "move.highjump" }) if (Module* m = find(id)) m->setEnabled(true);
                    input::setTestKeys(input::keys::Jump | input::keys::Playing, GetTickCount64() + 150);
                },
                [](int f) { if (f == 30) shot("scaffold"); },
                [] {
                    input::setTestKeys(0, 0);
                    for (const char* id : { "world.scaffold", "move.highjump" }) if (Module* m = find(id); m && !g_wasEnabled[id]) m->setEnabled(false);
                    const uint64_t placed = sdk::gameplay::counters().placed - g_u0;
                    check(placed > 0, "Building", "scaffold placed blocks under you", std::format("{} placed (they're broken again next)", placed));
                    auto log = sdk::gameplay::placedLog();
                    if (placed && placed <= log.size()) sdk::gameplay::requestBreak(std::vector<sdk::blocks::BlockPos>(log.end() - (ptrdiff_t)placed, log.end()));
                } });
            g_steps.push_back({ "Building", "land", 60, nullptr, nullptr, nullptr });
        } else {
            add(R::Skip, "Building", "scaffold", held.empty() ? "hold a block to test it" : "you weren't holding a block on the ground");
        }
        if (!sdk::render::freecamWorks())
            add(R::Skip, "Camera", "freecam", "not working yet: the picture doesn't follow the free camera (only the game's culling origin does)");
        else g_steps.push_back({ "Camera", "freecam (flies forward, you stay put)", 60, [] {
                g_sentKey = false;
                g_rc0 = sdk::render::counters();
                g_pos0 = sdk::localPlayer().pos;
                g_cam0 = sdk::render::cameraPos();
                if (Module* m = find("vision.freecam")) m->setEnabled(true);
                input::setTestKeys(input::keys::W | input::keys::Playing, GetTickCount64() + 1200);
            },
            [](int f) {
                if (f == 50) {
                    g_view = sdk::world::cameraOrigin();   // culling origin (LevelRendererPlayer+0x72C)
                    g_drawn = {};                          // the drawn camera position (LevelRendererPlayer+0x654, FINDINGS-5)
                    if (const uintptr_t lrp = sdk::world::levelRendererPlayer()) sdk::entt::safeRead(reinterpret_cast<void*>(lrp + 0x654), &g_drawn, sizeof(g_drawn));
                }
                if (f == 55) shot("freecam");
                // Your player would walk off if Freecam let this through.
                if (f == 15 && input::gameplayFocus()) { g_sentKey = true; sendForwardKey(true); }
                if (f == 45 && g_sentKey) sendForwardKey(false);
            },
            [] {
                input::setTestKeys(0, 0);
                if (g_sentKey) sendForwardKey(false);
                const auto d = sdk::render::drawnFrom();
                if (Module* m = find("vision.freecam"); m && !g_wasEnabled["vision.freecam"]) m->setEnabled(false);
                const float flew = std::sqrt((d.x - g_cam0.x) * (d.x - g_cam0.x) + (d.y - g_cam0.y) * (d.y - g_cam0.y) + (d.z - g_cam0.z) * (d.z - g_cam0.z));
                float ly = 0, lp = 0;
                const bool look = sdk::camera::lookAngles(ly, lp);
                const float viewMoved = std::sqrt((g_view.x - g_cam0.x) * (g_view.x - g_cam0.x) + (g_view.y - g_cam0.y) * (g_view.y - g_cam0.y) + (g_view.z - g_cam0.z) * (g_view.z - g_cam0.z));
                check(flew > 3.f, "Camera", "freecam position flies forward (W for 1.2 s)", std::format("{:.1f} blocks away; look direction {}", flew, look ? std::format("yaw {:.0f} pitch {:.0f}", ly * 57.2958f, lp * 57.2958f) : "unknown"));
                const float drawnMoved = std::sqrt((g_drawn.x - g_cam0.x) * (g_drawn.x - g_cam0.x) + (g_drawn.y - g_cam0.y) * (g_drawn.y - g_cam0.y) + (g_drawn.z - g_cam0.z) * (g_drawn.z - g_cam0.z));
                check(drawnMoved > 3.f, "Camera", "the picture is drawn from the free camera", std::format("the renderer's camera position moved {:.1f} blocks (compare picture 'freecam' with 'tab-list')", drawnMoved));
                check(viewMoved > 3.f, "Camera", "culling follows the free camera", std::format("moved {:.1f} blocks", viewMoved));
                const auto c = sdk::render::counters();
                const auto p = sdk::localPlayer().pos;
                const float moved = std::sqrt((p.x - g_pos0.x) * (p.x - g_pos0.x) + (p.z - g_pos0.z) * (p.z - g_pos0.z));
                check(c.freecamWrites > g_rc0.freecamWrites, "Camera", "freecam moves the camera", std::format("{} frames drawn from the free camera", c.freecamWrites - g_rc0.freecamWrites));
                check(moved < 0.5f, "Camera", "freecam: your player stays put", std::format("you moved {:.2f} blocks{}", moved, g_sentKey ? " with your forward key pressed for half a second" : ""));
            } });
        if (sdk::render::freecamWorks()) g_steps.push_back({ "Camera", "freecam release", 20, nullptr, nullptr, nullptr });
    }

    // ---------------------------------------------------------- round 2: what the game draws
    g_steps.push_back({ "Render", "sky and weather hidden", 40, [] { g_rc0 = sdk::render::counters(); },
        [](int f) { auto& r = sdk::render::frameRequests(); r.hideSky = true; r.hideWeather = true; if (f == 30) shot("no-sky"); },
        [] { const auto c = sdk::render::counters(); check(c.skySkips > g_rc0.skySkips, "Render", "hide the sky", std::format("{} sky passes skipped", c.skySkips - g_rc0.skySkips)); } });
    g_steps.push_back({ "Render", "entities and hand hidden", 40, [] { g_rc0 = sdk::render::counters(); },
        [](int f) { auto& r = sdk::render::frameRequests(); r.hideEntities = true; r.hideHand = true; sdk::camera::frameRequests().perspective = 0; if (f == 30) shot("no-entities-hand"); },
        [] {
            const auto c = sdk::render::counters();
            check(c.entitySkips > g_rc0.entitySkips, "Render", "hide entities", std::format("{} entity passes skipped", c.entitySkips - g_rc0.entitySkips));
            check(c.handSkips > g_rc0.handSkips, "Render", "hide your hand", std::format("{} hand passes skipped", c.handSkips - g_rc0.handSkips));
        } });
    g_steps.push_back({ "Render", "block outline (green, thick)", 40, [] { g_rc0 = sdk::render::counters(); },
        [](int f) {
            auto& r = sdk::render::frameRequests();
            r.outline = true; r.outlineColour[0] = 0.1f; r.outlineColour[1] = 1.f; r.outlineColour[2] = 0.2f; r.outlineColour[3] = 1.f; r.outlineWidth = 0.012f;
            sdk::camera::frameRequests().perspective = 0;
            if (f == 30) shot("block-outline");
        },
        [] {
            const auto c = sdk::render::counters();
            // The game draws an outline only round a block you're aiming at (type 0); the pass itself runs every frame.
            if (c.hitSelect == g_rc0.hitSelect || sdk::stats::get().lookType != 0) { add(R::Skip, "Render", "block outline", "you weren't looking at a block"); return; }
            check(c.outlineColoured > g_rc0.outlineColoured, "Render", "block outline colour", std::format("{} outline draws recoloured, {} edge widths set", c.outlineColoured - g_rc0.outlineColoured, c.edgeWidths - g_rc0.edgeWidths));
        } });
    g_steps.push_back({ "Render", "hurt colour", 5, nullptr,
        [](int) { auto& r = sdk::render::frameRequests(); r.hurtColour = true; r.hurt[0] = 0.2f; r.hurt[1] = 0.5f; r.hurt[2] = 1.f; r.hurt[3] = 0.4f; },
        [] { check(sdk::render::counters().hurtPatched, "Render", "hurt colour in place", sdk::render::hurtColourReady() ? "redirected to our colour" : "not found"); } });
    g_steps.push_back({ "Render", "view model", 40, [] { g_rc0 = sdk::render::counters(); },
        [](int f) {
            auto& r = sdk::render::frameRequests();
            r.viewModel = true; r.vmPos[0] = -0.25f; r.vmPos[1] = 0.15f; r.vmRot[1] = 45.f; r.vmScale = 1.4f;
            sdk::camera::frameRequests().perspective = 0;
            if (f == 30) shot("view-model");
        },
        [] {
            const auto c = sdk::render::counters();
            if (sdk::stats::get().mainHand.empty() && c.viewModels == g_rc0.viewModels) { add(R::Skip, "Render", "view model", "your hand was empty"); return; }
            check(c.viewModels > g_rc0.viewModels, "Render", "view model moves the held item", std::format("{} held-item draws changed", c.viewModels - g_rc0.viewModels));
        } });
    check(sdk::render::swingReady(), "Render", "swing speed hook", "checked by hand: hit something with Swing Animation on");
    check(sdk::render::particlesReady(), "Render", "particle hook", "checked by hand: break a block with More Particles on");
    check(sdk::render::itemPhysicsReady(), "Render", "item physics hook", "checked by hand: drop an item with Item Physics on");
    check(sdk::gameplay::knockbackReady() && sdk::gameplay::fastPlaceReady(), "Render", "knockback and place-delay hooks", "checked by hand: get hit / hold right-click");

    // ---------------------------------------------------------- round 2: the game's own UI
    g_steps.push_back({ "Game UI", "chat timestamps", 60, [] {
            g_gu0 = sdk::gameui::counters();
            sdk::gameui::setTimestamps(0);
            sdk::chat::showLocal("[Parasite Client] self-test: this line has the time in front");
        },
        [](int f) { if (f == 50) shot("chat-timestamps"); },
        [] {
            if (Module* m = find("chat.timestamps"); !m || !m->enabled()) sdk::gameui::setTimestamps(-1);
            const auto c = sdk::gameui::counters();
            check(c.linesStamped > g_gu0.linesStamped, "Game UI", "chat timestamps", std::format("{} line(s) stamped", c.linesStamped - g_gu0.linesStamped));
        } });
    g_steps.push_back({ "Game UI", "vanilla HUD moved (hotbar up, chat right)", 45, [] {
            g_gu0 = sdk::gameui::counters();
            sdk::gameui::setControlTweaks({ { "centered_gui_elements_at_bottom_middle", 0, -50, false }, { "chat_panel", 80, 0, false } });
        },
        [](int f) { if (f == 35) shot("vanilla-hud-moved"); },
        [] {
            const auto seen = sdk::gameui::controlsSeen();
            std::string names, roots;
            bool moved = false;
            for (const auto& c : seen) { names += (names.empty() ? "" : ", ") + c.name + (c.moved ? " (moved)" : ""); moved |= c.moved; }
            for (const auto& r : sdk::gameui::rootsSeen()) roots += (roots.empty() ? "" : ", ") + r;
            const auto c = sdk::gameui::counters();
            check(moved && c.controlsMoved > g_gu0.controlsMoved, "Game UI", "movable vanilla HUD", std::format("found: {}; screens: {}", names.empty() ? "none" : names, roots.empty() ? "none" : roots));
            sdk::gameui::setControlTweaks({});
        } });
    g_steps.push_back({ "Game UI", "vanilla HUD back", 15, nullptr, nullptr, nullptr });
    g_steps.push_back({ "Game UI", "scoreboard hidden", 20, [] { g_gu0 = sdk::gameui::counters(); sdk::gameui::setHideSidebar(true); }, nullptr, [] {
            if (Module* m = find("input.clearscoreboard"); !m || !m->enabled()) sdk::gameui::setHideSidebar(false);
            const auto c = sdk::gameui::counters();
            if (c.sidebarHidden == g_gu0.sidebarHidden) add(R::Skip, "Game UI", "clear scoreboard", "no scoreboard on screen to hide");
            else add(R::Pass, "Game UI", "clear scoreboard", std::format("hidden {} times", c.sidebarHidden - g_gu0.sidebarHidden));
        } });
    g_steps.push_back({ "Game UI", "clear chat", 25, [] { g_gu0 = sdk::gameui::counters(); sdk::gameui::requestClearChat(); },
        [](int f) { if (f == 20) shot("chat-cleared"); },
        [] { const auto c = sdk::gameui::counters(); check(c.chatClears > g_gu0.chatClears, "Game UI", "clear chat", std::format("{} clear(s)", c.chatClears - g_gu0.chatClears)); } });
    check(sdk::gameui::containerReady(), "Game UI", "inventory screen hooks", "checked by hand: open your inventory and press 1-9 over an item");

    // ---------------------------------------------------------- the HUD look, editor, quick wheel, profiles
    g_steps.push_back({ "HUD", "ParasiteGames look with frosted panels", 45, [] {
            g_hudTheme = ui::theme();
            ui::theme().hudPreset = 0; ui::theme().hudBlur = true; ui::theme().hudAnim = true; ui::theme().hudAccentEdge = true;
            g_u0 = postfx::blurFrames();
            showcaseOn(true);
            modules::notify("Self-test: a notification", ui::accent());
            modules::notify("Profile: Self-test", ui::gold());
        },
        [](int f) { if (f == 38) shot("hud-look"); },
        [] {
            const uint64_t frames = postfx::blurFrames() - g_u0;
            if (!postfx::supported() && frames == 0) add(R::Skip, "HUD", "frosted blur", postfx::status());
            else check(frames > 0, "HUD", "frosted blur behind panels", std::format("{} blurred frames", frames));
            Module* af = find("hud.arraylist");
            check(af && af->hudLastDrawn() && GetTickCount64() - af->hudLastDrawn() < 1000, "HUD", "Active Features list drawn", "picture 'hud-look'");
            check(!modules::notices().empty(), "HUD", "notifications shown", "picture 'hud-look', bottom right");
        } });
    g_steps.push_back({ "HUD", "classic look (no blur, no edge)", 30, [] { ui::theme().hudPreset = 2; ui::theme().hudBlur = false; },
        [](int f) { if (f == 25) shot("hud-classic"); },
        [] { ui::theme() = g_hudTheme; add(R::Pass, "HUD", "classic look drawn", "compare pictures 'hud-look' and 'hud-classic'"); } });
    g_steps.push_back({ "HUD", "live HUD editor (snap to the centre, undo)", 45, [] { showcaseOn(false); ui::hudeditor::start(); },
        [](int f) {
            if (f != 12) { if (f == 30) shot("hud-editor"); return; }
            Module* fps = find("hud.fps");
            if (!fps || !fps->enabled()) { g_editRes = {}; return; }
            const ImVec2 ds = ImGui::GetIO().DisplaySize, p = fps->hudLastPos(), s = fps->hudLastSize();
            g_editFrom = p;
            // Drop it 3 px off the centre line: snapping should put it exactly on the centre.
            g_editRes = ui::hudeditor::testDrag("hud.fps", (ds.x - s.x * ds.x) * 0.5f - p.x * ds.x + 3.f, 0.f);
        },
        [] {
            if (!g_editRes.ok) { add(R::Skip, "HUD", "HUD editor drag", "FPS wasn't on screen"); ui::hudeditor::stop(); return; }
            const float centre = (ImGui::GetIO().DisplaySize.x - find("hud.fps")->hudLastSize().x * ImGui::GetIO().DisplaySize.x) * 0.5f;
            check(std::fabs(g_editRes.x - centre) < 1.f && g_editRes.snappedTo == "the centre", "HUD", "HUD editor: snapping", std::format("dropped 3 px off, landed on {}", g_editRes.snappedTo.empty() ? "nothing" : g_editRes.snappedTo));
            const bool undone = ui::hudeditor::testUndo();
            const ImVec2 back = find("hud.fps")->hudPosition(ImVec2(-1, -1));
            check(undone && std::fabs(back.x - g_editFrom.x) < 0.002f, "HUD", "HUD editor: undo", std::format("back at {:.3f} (was {:.3f})", back.x, g_editFrom.x));
            ui::hudeditor::stop();
        } });
    g_steps.push_back({ "HUD", "quick wheel", 40, [] {
            g_favs.clear();
            for (const char* id : { "hud.clock", "hud.cps", "hud.arraylist", "hud.keybinds" })
                if (Module* m = find(id)) { g_favs.push_back({ m, m->favourite() }); m->setFavourite(true); }
            ui::wheel::testOpen(true);
        },
        [](int f) { if (f == 25) shot("quick-wheel"); },
        [] {
            const auto ids = ui::wheel::slotIds();
            check(ui::wheel::isOpen(), "HUD", "quick wheel opens", ui::wheel::isOpen() ? std::format("{} slots", ids.size()) : "it closed: " + ui::wheel::lastCloseReason());
            // Your own favourites come first and the wheel only has 8 places, so use whichever HUD item is on it.
            const auto slot = std::find_if(ids.begin(), ids.end(), [](const std::string& id) { const Module* m = find(id.c_str()); return id.starts_with("hud.") && m && !m->isAction(); });
            if (Module* m = slot != ids.end() ? find(slot->c_str()) : nullptr) {
                const bool before = m->enabled(), acted = ui::wheel::testToggle(m->id());
                check(acted && m->enabled() != before, "HUD", "quick wheel switches a favourite", std::format("{} {} -> {}", m->name(), before ? "on" : "off", m->enabled() ? "on" : "off"));
                if (m->enabled() != before) m->setEnabled(before);
            } else add(R::Skip, "HUD", "quick wheel switches a favourite", "no HUD feature is among the first 8 favourites");
            ui::wheel::testOpen(false);
            check(!ui::wheel::isOpen(), "HUD", "quick wheel closes (the game gets its mouse back)");
            for (auto& [m, was] : g_favs) m->setFavourite(was);
        } });
    g_steps.push_back({ "HUD", "a profile applied in the game", 2, nullptr, nullptr, [] {
            Module* clock = find("hud.clock");
            if (!clock) return;
            const bool before = clock->enabled();
            const auto file = paths::dataDir() / L"profiles" / L"Parasite self-test.json";
            std::error_code ec;
            std::filesystem::create_directories(file.parent_path(), ec);
            std::ofstream(file, std::ios::binary | std::ios::trunc) << "{\"name\":\"Parasite self-test\",\"modules\":{\"hud.clock\":{\"enabled\":" << (before ? "false" : "true") << "}}}";
            const int n = profiles::apply("Parasite self-test");
            check(n > 0 && clock->enabled() != before, "HUD", "profile applied in the game", std::format("{} change(s); Clock {} -> {}", n, before ? "on" : "off", clock->enabled() ? "on" : "off"));
            clock->setEnabled(before);
            std::filesystem::remove(file, ec);
        } });

    // ---------------------------------------------------------- the overlay redesign: art, sound, splash, the in-game menu
    g_steps.push_back({ "Overlay", "pictures and sound", 2, nullptr, nullptr, [] {
            check(ui::art::loadedCount() == (int)ui::art::Image::Count, "Overlay", "emblem, smoke and vein pictures loaded", std::format("{} of {}", ui::art::loadedCount(), (int)ui::art::Image::Count));
            const uint64_t before = ui::sound::played();
            ui::sound::play(ui::sound::Sfx::Tick, 0.3f);
            if (!ui::sound::ready()) add(R::Skip, "Overlay", "sound effects", "the sound engine isn't ready (no audio device?)");
            else if (ui::theme().soundVolume <= 0.f) add(R::Skip, "Overlay", "sound effects", "sound effects are off in the HUD look");
            else check(ui::sound::played() > before, "Overlay", "sound effects play", "a soft tick");
        } });
    g_steps.push_back({ "Overlay", "frame rate held at 30", 50, nullptr, [](int) { overlay::requestFpsLimit(30.f); }, [] {
        const float fps = overlay::status().fps;
        check(fps > 26.f && fps < 34.f, "Overlay", "frame limit for the background (Background FPS Saver)", std::format("{:.0f} fps with a limit of 30", fps));
    } });
    g_steps.push_back({ "Overlay", "splash", 80, [] { g_u0 = ui::splash::shownCount(); ui::splash::play(); },
        [](int f) { if (f == 70) shot("splash"); },
        [] { check(ui::splash::shownCount() > g_u0, "Overlay", "splash plays", "picture 'splash'"); } });
    g_steps.push_back({ "Overlay", "splash fades away", 100, nullptr, nullptr, [] { check(!ui::splash::active(), "Overlay", "splash ends by itself"); } });
    g_steps.push_back({ "Overlay", "in-game menu (Insert): HUD features", 50, [] {
            ui::menuTestPage(1);   // HUD
            ui::menuTestExpand("hud.keystrokes");
            input::setMenuOpen(true);
        },
        [](int f) { if (f == 42) shot("menu-hud"); },
        [] { check(input::menuOpen(), "Overlay", "in-game menu opens", "picture 'menu-hud' (Keystrokes' settings open)"); } });
    g_steps.push_back({ "Overlay", "in-game menu: HUD look page", 35, [] { ui::menuTestExpand(nullptr); ui::menuTestPage(11); },
        [](int f) { if (f == 28) shot("menu-look"); },
        [] {
            ui::menuTestPage(-1);
            input::setMenuOpen(false);
            add(R::Pass, "Overlay", "HUD look page drawn", "picture 'menu-look'");
        } });
    g_steps.push_back({ "Overlay", "in-game menu closes", 20, nullptr, nullptr, [] { check(!input::menuOpen(), "Overlay", "in-game menu closes (the game gets its mouse back)"); } });
    g_steps.push_back({ "Overlay", "a profile saved from the game", 2, nullptr, nullptr, [] {
            Module* clock = find("hud.clock");
            if (!clock) return;
            const bool before = clock->enabled();
            const bool saved = profiles::save("Parasite self-test");
            clock->setEnabled(!before);
            const int n = profiles::apply("Parasite self-test");
            check(saved && n >= 0 && clock->enabled() == before, "Overlay", "profile saved and applied in the game", std::format("Clock back {} ({} changes)", clock->enabled() ? "on" : "off", n));
            clock->setEnabled(before);
            profiles::remove("Parasite self-test");
        } });

    // ---------------------------------------------------------- every safe feature on and off
    g_steps.push_back({ "Features", "each feature on and off", 0, [] {
        g_queue.clear();
        for (Module* m : modules::all()) if (!skipFeature(m)) g_queue.push_back(m);
    }, nullptr, nullptr });
}

Module* g_cur = nullptr;
int g_curFrames = 0;
int g_tail = 0;

// One feature per 8 frames: switch on, let it run, check it stayed on, put it back. False when all are done.
bool featureSweep() {
    Module*& cur = g_cur;
    int& frames = g_curFrames;
    if (!cur) {
        if (g_queue.empty()) return false;
        cur = g_queue.front();
        g_queue.erase(g_queue.begin());
        frames = 0;
        progress(std::format("feature sweep: {} ({})", cur->id(), cur->name()));
        if (g_queue.size() % 10 == 0) writeReport(false, "feature sweep, before " + cur->id());
        if (!cur->available()) { add(R::Skip, "Features", cur->name(), "needs game data: " + cur->unavailableReason()); cur = nullptr; return true; }
        if (!cur->enabled()) cur->setEnabled(true);
        return true;
    }
    if (++frames < 8) return true;
    const bool stayed = cur->enabled();
    std::string detail = stayed ? "ran" : "switched itself off";
    if (cur->scope() == gate::Scope::Restricted) detail += cur->permitted() ? " (server rules: allowed here)" : " (server rules: paused here)";
    check(stayed, "Features", cur->name(), detail);
    if (!g_wasEnabled[cur->id()]) cur->setEnabled(false);
    cur = nullptr;
    return true;
}

void showcaseOn(bool on) {
    static const char* kIds[] = { "hud.direction", "hud.speed", "hud.entities", "hud.memory", "hud.armour", "hud.potions", "hud.health", "hud.xp",
                                  "hud.hunger", "hud.lookingat", "hud.combo", "hud.reach", "hud.arrows", "hud.mousestrokes", "view.chunkborders", "view.hitboxes",
                                  "hud.arraylist", "hud.keybinds", "hud.session" };
    for (const char* id : kIds)
        if (Module* m = find(id)) {
            if (on) m->setEnabled(true);
            else if (!g_wasEnabled[id]) m->setEnabled(false);
        }
}

// The report so far. Written after every step too, so a crash leaves what had been checked (marked unfinished).
void writeReport(bool final, const std::string& last) {
    int pass = 0, fail = 0, skip = 0;
    for (const auto& r : g_results) (r.r == R::Pass ? pass : r.r == R::Fail ? fail : skip)++;
    std::ofstream f(g_dir / L"report.txt", std::ios::binary | std::ios::trunc);
    const auto snap = gate::snapshot();
    const std::string& running = game::info().version;
    f << std::format("Parasite Client {} self-test - game {}{} - {} ({}) - {:.0f} s\n", PC_VERSION, running.empty() ? "unknown" : running,
                     running == PC_TESTED_GAME_VERSION ? "" : std::format(" (tested: {})", PC_TESTED_GAME_VERSION), gate::modeName(snap.mode), snap.reason, (GetTickCount64() - g_startMs) / 1000.0);
    if (!final) f << "UNFINISHED - the test was still running (last: " << last << ")\n";
    f << std::format("{} passed, {} failed, {} skipped\n\n", pass, fail, skip);
    std::string group;
    for (const auto& r : g_results) {
        if (r.group != group) { group = r.group; f << "\n[" << group << "]\n"; }
        f << (r.r == R::Pass ? "PASS  " : r.r == R::Fail ? "FAIL  " : "SKIP  ") << r.name << (r.detail.empty() ? "" : "  -  " + r.detail) << "\n";
    }
}

void finish() {
    for (Module* m : modules::all()) {
        const bool was = g_wasEnabled[m->id()];
        if (m->enabled() != was && !m->alwaysOn()) m->setEnabled(was);
    }
    int pass = 0, fail = 0, skip = 0;
    for (const auto& r : g_results) (r.r == R::Pass ? pass : r.r == R::Fail ? fail : skip)++;
    writeReport(true);
    progress("finished");
    std::ofstream(g_dir / L"done.flag") << std::format("{} passed, {} failed, {} skipped\n", pass, fail, skip);
    log::info("Self-test finished: {} passed, {} failed, {} skipped", pass, fail, skip);
    modules::notify(std::format("Self-test done: {} passed, {} failed", pass, fail), fail ? ImVec4(0.863f, 0.165f, 0.133f, 1) : ImVec4(0.310f, 0.749f, 0.416f, 1));
    g_running = false;
}

// You stand still for the whole test, so stop at once when something hurts you. True when it stopped.
bool stopIfHurt() {
    const auto s = sdk::stats::get();
    const float before = std::exchange(g_health, inWorld() && s.attributes ? s.health : -1.f);
    if (before < 0.f || g_health < 0.f || g_health > before - 0.1f) return false;
    std::string at = "the feature sweep";
    if (g_step < g_steps.size()) {
        const Step& step = g_steps[g_step];
        at = std::format("{} - {}", step.group, step.name);
        const size_t kept = g_results.size();
        if (g_frame > 0 && step.end) step.end();   // it puts back what it changed; what it measured doesn't count
        g_results.resize(kept);
    }
    input::setTestKeys(0, 0);
    if (input::menuOpen()) input::setMenuOpen(false);
    add(R::Fail, "Setup", "the test ran to the end", std::format("stopped during '{}': you got hurt (health {:.0f} to {:.0f}). Use a Creative or Peaceful world, or a safe spot", at, before, g_health));
    finish();
    modules::notify("Self-test stopped: you're being hurt. You can move again", ImVec4(0.863f, 0.165f, 0.133f, 1));
    return true;
}

void start() {
    g_dir = paths::dataDir() / L"selftest";
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(g_dir, ec))
        if (e.path().extension() == L".png" || e.path().filename() == L"report.txt" || e.path().filename() == L"done.flag" || e.path().filename() == L"progress.txt")
            std::filesystem::remove(e.path(), ec);
    g_results.clear();
    g_wasEnabled.clear();
    for (Module* m : modules::all()) g_wasEnabled[m->id()] = m->enabled();
    g_shot = 0;
    g_health = -1.f;
    g_startMs = GetTickCount64();
    g_steps.clear();
    g_waiting = true;
    g_waitFrom = GetTickCount64();
    g_waitToast = 0;
    g_liveSince = 0;
    g_step = 0;
    g_frame = 0;
    g_cur = nullptr;
    g_tail = 0;
    g_queue.clear();
    g_running = true;
    log::info("Self-test requested; waiting for a live world");
}

// Waits (up to 3 minutes) until you're in a world that isn't paused, then builds the steps.
void waitForWorld() {
    const uint64_t now = GetTickCount64();
    // Live for 4 seconds, so the mode has settled (it takes 1.5 s to confirm your own world). Playing, too: no inventory,
    // chat or pause screen open (the game doesn't draw its HUD or take chat then).
    if (!worldLive() || !input::gameplayFocus()) g_liveSince = 0;
    else if (!g_liveSince) g_liveSince = now;
    const bool live = g_liveSince && now - g_liveSince > 4000;
    if (!live && now - g_waitFrom < 180000) {
        if (now - g_waitToast > 8000) {
            g_waitToast = now;
            modules::notify(worldLive() ? "Self-test waiting: close your inventory, chat or menu (Esc) and keep playing"
                                        : "Self-test waiting: click into Minecraft and close the pause menu (stay in a world)", ImVec4(0.831f, 0.647f, 0.173f, 1));
        }
        return;
    }
    g_waiting = false;
    buildSteps();
    if (!live) add(R::Skip, "Setup", "world checks", "no live world within 3 minutes (game paused, minimised or in the menus)");
    log::info("Self-test started ({} steps{})", g_steps.size(), live ? "" : ", setup checks only");
    modules::notify(live ? "Parasite Client self-test running (about a minute) - hands off the mouse and keyboard" : "Self-test: no live world, setup checks only",
                    ImVec4(0.831f, 0.647f, 0.173f, 1));
}

} // namespace

bool running() { return g_running; }

void frame() {
    if (!g_running) {
        if (++g_check % 60) return;
        const auto flag = paths::dataDir() / L"selftest" / L"run.flag";
        std::error_code ec;
        if (!std::filesystem::exists(flag, ec)) return;
        std::filesystem::remove(flag, ec);
        start();
        return;
    }
    if (g_waiting) { waitForWorld(); return; }
    if (stopIfHurt()) return;
    // The feature sweep, then a picture of the HUD with a set of features on, then the report.
    if (g_step >= g_steps.size()) {
        if (g_tail == 0) { if (!featureSweep()) g_tail = inWorld() ? 1 : 50; return; }
        if (g_tail == 1) { progress("HUD picture with a set of features on"); showcaseOn(true); ++g_tail; return; }
        if (g_tail < 50) { if (++g_tail == 45) shot("hud"); return; }
        showcaseOn(false);
        finish();
        return;
    }
    Step& s = g_steps[g_step];
    if (g_frame == 0) {
        progress(std::format("step {}/{}: {} - {}", g_step + 1, g_steps.size(), s.group, s.name));
        if (s.begin) s.begin();
    }
    if (s.each) s.each(g_frame);
    if (++g_frame >= std::max(1, s.frames)) {
        if (s.end) s.end();
        writeReport(false, std::format("{} - {}", s.group, s.name));
        ++g_step;
        g_frame = 0;
    }
}

} // namespace pc::gametest
