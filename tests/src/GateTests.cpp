// Tests for the mode gate's pure logic (client/src/gate/GateLogic.hpp) and the decisions some features make
// (client/src/modules/FeatureLogic.hpp). Runs without the game.
#include "gate/GateLogic.hpp"
#include "gate/ServerRulesLogic.hpp"
#include "modules/FeatureLogic.hpp"
#include "input/InputLogic.hpp"

#include <cstdio>
#include <map>
#include <string>

using namespace pc::gate;

static int g_failed = 0, g_passed = 0;

#define CHECK(cond) do { if (cond) ++g_passed; else { ++g_failed; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)

static Signals good(int others = 0, const char* world = "world-A") {
    Signals s;
    s.inWorld = Tri::Yes;
    s.worldDbOpen = Tri::Yes;
    s.inProcessServer = Tri::Yes;
    s.remoteJoinSeen = Tri::No;
    s.otherPlayers = others;
    s.worldKey = world;
    return s;
}

static void testEvaluate() {
    CHECK(evaluate(Signals{}).mode == Mode::Server);                 // nothing known
    CHECK(evaluate(good(0)).mode == Mode::SinglePlayer);
    CHECK(evaluate(good(1)).mode == Mode::Hosted);
    CHECK(evaluate(good(7)).mode == Mode::Hosted);
    CHECK(evaluate(good(-1)).mode == Mode::Hosted);                   // count unknown -> the stricter local mode

    for (Tri bad : { Tri::Unknown, Tri::No }) {
        Signals s = good(); s.inWorld = bad; CHECK(evaluate(s).mode == Mode::Server);
        s = good(); s.worldDbOpen = bad; CHECK(evaluate(s).mode == Mode::Server);
        s = good(); s.inProcessServer = bad; CHECK(evaluate(s).mode == Mode::Server);
    }
    {
        Signals s = good(); s.remoteJoinSeen = Tri::Yes; CHECK(evaluate(s).mode == Mode::Server);
        s = good(); s.remoteJoinSeen = Tri::Unknown; CHECK(evaluate(s).mode == Mode::Server);
        s = good(); s.worldKey.clear(); CHECK(evaluate(s).mode == Mode::Server);
    }
}

// The safety property, over every combination: OP features are only ever allowed
// when every signal positively says "your own world".
static void testExhaustive() {
    const Tri tris[] = { Tri::Unknown, Tri::No, Tri::Yes };
    int combos = 0;
    for (Tri inWorld : tris) for (Tri db : tris) for (Tri srv : tris) for (Tri join : tris)
    for (int others : { -1, 0, 1, 3 }) for (const char* world : { "", "w" }) {
        Signals s;
        s.inWorld = inWorld; s.worldDbOpen = db; s.inProcessServer = srv; s.remoteJoinSeen = join;
        s.otherPlayers = others; s.worldKey = world;
        const Mode m = evaluate(s).mode;
        const bool local = inWorld == Tri::Yes && db == Tri::Yes && srv == Tri::Yes && join == Tri::No && world[0] != 0;
        if (!local) CHECK(m == Mode::Server);
        if (local) CHECK(m != Mode::Server);
        if (m == Mode::SinglePlayer) CHECK(others == 0);
        CHECK(allows(m, Scope::OpSolo) == (m == Mode::SinglePlayer));
        CHECK(allows(m, Scope::OpSelf) == (m != Mode::Server));
        CHECK(allows(m, Scope::QoL));
        ++combos;
    }
    CHECK(combos == 3 * 3 * 3 * 3 * 4 * 2);
}

static void testStabilizer() {
    Stabilizer st(1500);
    // upgrade needs to hold for 1.5 s
    CHECK(st.update(evaluate(good()), "world-A", 0) == Mode::Server);
    CHECK(st.update(evaluate(good()), "world-A", 1000) == Mode::Server);
    CHECK(st.update(evaluate(good()), "world-A", 1499) == Mode::Server);
    CHECK(st.update(evaluate(good()), "world-A", 1500) == Mode::SinglePlayer);

    // a friend joins: down to HOSTED at once
    CHECK(st.update(evaluate(good(1)), "world-A", 1600) == Mode::Hosted);
    // they leave: back up only after holding
    CHECK(st.update(evaluate(good(0)), "world-A", 1700) == Mode::Hosted);
    CHECK(st.update(evaluate(good(0)), "world-A", 3199) == Mode::Hosted);
    CHECK(st.update(evaluate(good(0)), "world-A", 3200) == Mode::SinglePlayer);

    // any signal lost: SERVER at once
    Signals lost = good(); lost.inProcessServer = Tri::Unknown;
    CHECK(st.update(evaluate(lost), "world-A", 3300) == Mode::Server);

    // flickering signals never upgrade
    uint64_t t = 4000;
    for (int i = 0; i < 20; ++i) {
        CHECK(st.update(evaluate(good()), "world-A", t) == Mode::Server); t += 700;
        CHECK(st.update(evaluate(lost), "world-A", t) == Mode::Server); t += 700;
    }
}

static void testWorldChange() {
    Stabilizer st(1500);
    st.update(evaluate(good()), "world-A", 0);
    CHECK(st.update(evaluate(good()), "world-A", 2000) == Mode::SinglePlayer);
    // a different world opens: back to SERVER and re-check from scratch
    CHECK(st.update(evaluate(good(0, "world-B")), "world-B", 2100) == Mode::Server);
    CHECK(st.update(evaluate(good(0, "world-B")), "world-B", 3000) == Mode::Server);
    CHECK(st.update(evaluate(good(0, "world-B")), "world-B", 3600) == Mode::SinglePlayer);
    // leaving the world (no key) resets
    Signals none;
    CHECK(st.update(evaluate(none), "", 3700) == Mode::Server);
    // a server join right after the world opened keeps SERVER forever while it's seen
    Signals joined = good(0, "world-C"); joined.remoteJoinSeen = Tri::Yes;
    for (uint64_t tt = 4000; tt < 20000; tt += 250) CHECK(st.update(evaluate(joined), "world-C", tt) == Mode::Server);
}

static void testNames() {
    CHECK(std::string(modeName(Mode::Server)) == "SERVER");
    CHECK(std::string(modeName(Mode::Hosted)) == "HOSTED");
    CHECK(std::string(modeName(Mode::SinglePlayer)) == "SINGLE-PLAYER");
}

// Server rules (borderline features): own worlds always; servers only when known and not banned.
static void testServerRules() {
    const auto rules = defaultServerRules();
    ServerIdentity hive{ true, "geo.hivebedrock.network", "1.2.3.4" };
    ServerIdentity other{ true, "play.example.net", "5.6.7.8" };
    ServerIdentity byIp{ true, "", "139.99.38.170" };
    ServerIdentity byIpOnly{ true, "", "9.9.9.9" };
    ServerIdentity unknown{};
    ServerIdentity knownButEmpty{ true, "", "" };

    // The scope itself, for every mode and verdict.
    for (Mode m : { Mode::Server, Mode::Hosted, Mode::SinglePlayer })
        for (ServerRule r : { ServerRule::Unknown, ServerRule::Allowed, ServerRule::Banned }) {
            const bool want = m != Mode::Server || r == ServerRule::Allowed;
            CHECK(allows(m, Scope::Restricted, r) == want);
            // The other scopes ignore the verdict.
            CHECK(allows(m, Scope::QoL, r));
            CHECK(allows(m, Scope::OpSelf, r) == (m != Mode::Server));
            CHECK(allows(m, Scope::OpSolo, r) == (m == Mode::SinglePlayer));
        }
    CHECK(!allows(Mode::Server, Scope::Restricted));            // default verdict is Unknown -> off on servers
    CHECK(isOverpowered(Scope::OpSelf) && isOverpowered(Scope::OpSolo));
    CHECK(!isOverpowered(Scope::QoL) && !isOverpowered(Scope::Restricted));

    // Judging.
    CHECK(judge(rules, hive, "view.freelook").rule == ServerRule::Banned);
    CHECK(judge(rules, hive, "view.freelook").bannedBy == "The Hive");
    CHECK(judge(rules, hive, "view.snaplook").rule == ServerRule::Banned);
    CHECK(judge(rules, hive, "view.hitboxes").rule == ServerRule::Allowed);     // not on the Hive's list
    CHECK(judge(rules, other, "view.freelook").rule == ServerRule::Allowed);
    CHECK(judge(rules, byIp, "view.freelook").rule == ServerRule::Banned);       // exact address rule
    CHECK(judge(rules, byIpOnly, "view.freelook").rule == ServerRule::Allowed);
    CHECK(judge(rules, unknown, "view.freelook").rule == ServerRule::Unknown);
    CHECK(judge(rules, knownButEmpty, "view.freelook").rule == ServerRule::Unknown);
    CHECK(judge({}, other, "view.freelook").rule == ServerRule::Allowed);         // empty list

    // Matching details.
    ServerIdentity upper{ true, "GEO.HiveBedrock.Network", "1.2.3.4" };
    CHECK(judge(rules, upper, "view.freelook").rule == ServerRule::Banned);       // any case
    std::vector<ServerRuleEntry> all = { { "  127.0.0.1 ", "Local test", { "*" } } };
    ServerIdentity local{ true, "", "127.0.0.1" };
    CHECK(judge(all, local, "view.freelook").rule == ServerRule::Banned);         // "*" and trimmed match
    CHECK(judge(all, local, "anything.else").rule == ServerRule::Banned);
    ServerIdentity local2{ true, "", "127.0.0.10" };
    CHECK(judge(all, local2, "view.freelook").rule == ServerRule::Allowed);       // addresses match exactly
    std::vector<ServerRuleEntry> empty = { { "   ", "blank", { "*" } } };
    CHECK(judge(empty, other, "view.freelook").rule == ServerRule::Allowed);      // a blank match never matches
    std::vector<ServerRuleEntry> noName = { { "example", "", { "*" } } };
    CHECK(judge(noName, other, "x").bannedBy == "example");

    // Fail-safe end to end: Unknown never allows on a server.
    for (const auto& id : { unknown, knownButEmpty })
        CHECK(!allows(Mode::Server, Scope::Restricted, judge(rules, id, "view.hitboxes").rule));
    CHECK(allows(Mode::Server, Scope::Restricted, judge(rules, other, "view.freelook").rule));
    CHECK(!allows(Mode::Server, Scope::Restricted, judge(rules, hive, "view.freelook").rule));
    CHECK(allows(Mode::SinglePlayer, Scope::Restricted, judge(rules, hive, "view.freelook").rule));   // own world: rules don't apply
}

static void testFeatureLogic() {
    using namespace pc::logic;
    // Session Stats: walking counts, teleports and gaps don't.
    Odometer o;
    o.add(0, 64, 0, 0); CHECK(o.total == 0);
    o.add(3, 64, 4, 1.0); CHECK(std::abs(o.total - 5) < 1e-3);
    o.add(1000, 64, 4, 0.05); CHECK(std::abs(o.total - 5) < 1e-3);
    o.add(1001, 64, 4, 0.05); CHECK(std::abs(o.total - 6) < 1e-3);
    o.lift(); o.add(1003, 64, 4, 0.05); CHECK(std::abs(o.total - 6) < 1e-3);

    // Portal Calculator, with negative coordinates rounded down like the game's block positions.
    CHECK(otherPortal(0, 100.5f, -100.5f).x == 12 && otherPortal(0, 100.5f, -100.5f).z == -13);
    CHECK(otherPortal(0, -0.5f, 7.9f).x == -1 && otherPortal(0, -0.5f, 7.9f).z == 0);
    CHECK(otherPortal(1, 12.3f, -12.3f).x == 96 && otherPortal(1, 12.3f, -12.3f).z == -104);
    CHECK(!otherPortal(2, 1, 1).ok && !otherPortal(-1, 1, 1).ok);

    // Low Item Warning
    using Ev = LowStock::Event;
    std::map<std::string, int> bag{ { "stone", 10 }, { "bread", 1 } };
    const auto total = [&](const std::string& n) { const auto it = bag.find(n); return it == bag.end() ? 0 : it->second; };
    LowStock w;
    CHECK(w.update("stone", 8, total) == Ev::None);
    bag["stone"] = 9; CHECK(w.update("stone", 8, total) == Ev::None);
    bag["stone"] = 8; CHECK(w.update("stone", 8, total) == Ev::Low && w.about == "stone");
    CHECK(w.update("stone", 8, total) == Ev::None);                       // says it once per item used
    bag["stone"] = 20; CHECK(w.update("stone", 8, total) == Ev::None);    // picked some up
    CHECK(w.update("bread", 8, total) == Ev::None);                       // switching to a small stack isn't running out
    CHECK(w.update("stone", 8, total) == Ev::None);                       // nor is switching away from it
    CHECK(w.update("bread", 8, total) == Ev::None);
    bag["bread"] = 0; CHECK(w.update("", 8, total) == Ev::Out && w.about == "bread");
    CHECK(w.update("", 8, total) == Ev::None);
    bag["stone"] = 64; w.update("stone", 8, total);
    bag["stone"] = 0; CHECK(w.update("", 8, total) == Ev::None);          // a whole stack gone at once: thrown or stored

    // Hotbar Refill
    CHECK(usedUp(1, true, 65, 64));
    CHECK(!usedUp(1, false, 65, 64));      // something is still there
    CHECK(!usedUp(1, true, 65, 65));       // moved to another slot
    CHECK(!usedUp(64, true, 128, 64));     // a whole stack thrown away
    CHECK(!usedUp(0, true, 0, 0));
    struct Slot { std::string name; int count = 0, aux = 0, maxDamage = 0; bool empty() const { return count <= 0; } };
    Slot s[36];
    const Slot stone{ "stone", 1, 0, 0 }, healing{ "potion", 1, 21, 0 }, pick{ "pickaxe", 1, 0, 250 };
    CHECK(refillSource(s, stone) == -1);
    s[3] = { "stone", 64, 0, 0 }; CHECK(refillSource(s, stone) == -1);    // the hotbar is never a source
    s[20] = { "stone", 12, 0, 0 }; CHECK(refillSource(s, stone) == 20);
    s[9] = { "potion", 1, 5, 0 }; CHECK(refillSource(s, healing) == -1);  // another kind of potion
    s[35] = { "potion", 1, 21, 0 }; CHECK(refillSource(s, healing) == 35);
    s[10] = { "pickaxe", 1, 7, 250 }; CHECK(refillSource(s, pick) == 10);

    // Safe Walk: a platform from x = 0 to 10, z = 0 to 10; everything around it is a drop.
    const auto open = [](float x, float z) { return x < 0 || x >= 10 || z < 0 || z >= 10; };
    CHECK(edges(open, 5, 5, 0.28f, 0) == 0);                               // in the middle, running
    CHECK(!holdAtEdge(edges(open, 9.7f, 5, 0, 0), 0, 0));                  // standing near the edge
    CHECK(holdAtEdge(edges(open, 9.7f, 5, 0, 0), 1, 0));                   // ...and walking at it
    CHECK(!holdAtEdge(edges(open, 9.7f, 5, 0, 0), -1, 0));                 // ...or away from it
    CHECK(!holdAtEdge(edges(open, 9.7f, 5, 0, 0.28f), 0, 1));              // ...or along it
    CHECK(holdAtEdge(edges(open, 9.3f, 5, 0.28f, 0), 1, 0));               // running at it, three ticks early
    CHECK(holdAtEdge(edges(open, 10.1f, 5, 0, 0), 0, 0));                  // past the edge: held even with no key down
    for (int i = 0; i < 8; ++i) CHECK(dirIndex(dirX(i), dirZ(i)) == i);
    // Walking straight at the edge from every spot and heading: held before the middle is 0.3 past it (where you'd fall).
    for (int a = 0; a < 360; a += 5)
        for (float v : { 0.1f, 0.22f, 0.28f, 0.36f }) {
            const float dx = std::cos(a * 0.01745329f), dz = std::sin(a * 0.01745329f);
            float x = 5, z = 5;
            bool held = false;
            for (int t = 0; t < 200 && !open(x, z); ++t) {
                held = holdAtEdge(edges(open, x, z, dx * v, dz * v), dx, dz);
                x += dx * v; z += dz * v;
            }
            CHECK(held);
        }

    // Chunk, dimension, faces, chat words, inventory helpers, radar, movement decisions.
    const auto c0 = chunkOf(0.5f, 0.5f); CHECK(c0.cx == 0 && c0.cz == 0 && c0.lx == 0 && c0.lz == 0);
    const auto c1 = chunkOf(16.f, -0.1f); CHECK(c1.cx == 1 && c1.cz == -1 && c1.lx == 0 && c1.lz == 15);
    const auto c2 = chunkOf(-1.f, -16.f); CHECK(c2.cx == -1 && c2.cz == -1 && c2.lx == 15 && c2.lz == 0);
    CHECK(std::string(dimensionName(0)) == "Overworld" && std::string(dimensionName(1)) == "Nether" && std::string(dimensionName(2)) == "The End");
    CHECK(std::string(faceName(1)) == "Top" && std::string(faceName(9)) == "?");
    CHECK(containsFold("Diamond_Ore", "diamond"));
    CHECK(!containsFold("stone", "dirt"));
    const auto words = splitWords(" Notch, dinnerbone | ");
    CHECK(words.size() == 2 && words[0] == "notch" && words[1] == "dinnerbone");
    CHECK(anyWordIn("Hello Notch!", words) && !anyWordIn("Hello Steve", words));
    CHECK(mentioned("hey Parasite look", "Parasite") && !mentioned("hello", "Parasite") && !mentioned("x", "A"));
    struct FindSlot { std::string name; int count = 0; bool empty() const { return count <= 0 || name.empty(); } };
    FindSlot slots[36]{};
    slots[0] = { "minecraft:stone", 32 };
    slots[9] = { "minecraft:diamond_ore", 4 };
    CHECK(filledSlots(slots) == 2);
    CHECK(countMatching(slots, 36, "diamond") == 4 && countMatching(slots, 36, "stone") == 32 && countMatching(slots, 36, "") == 0);
    SampleRing ring;
    ring.push(10); ring.push(30); ring.push(20);
    CHECK(ring.n == 3 && ring.at(0) == 10 && ring.at(2) == 20 && ring.peak() == 30);
    CHECK(nextPerspective(-1) == 1 && nextPerspective(0) == 1 && nextPerspective(2) == 0);
    CHECK(shouldBunnyHop(true, true, false) && !shouldBunnyHop(true, true, true) && !shouldBunnyHop(false, true, false));
    CHECK(fastFall(-0.1f, 0.8f) == -0.8f && fastFall(-1.2f, 0.8f) == -1.2f);
    CHECK(finitePos(0, 64, 0) && !finitePos(0, 900, 0) && !finitePos(0, NAN, 0));
    CHECK(triggerInRange(3.f, 4.f) && !triggerInRange(5.f, 4.f) && !triggerInRange(-1.f, 4.f));
    float rx = 0, ry = 0;
    radarDot(0, 10, 0, 20, rx, ry); CHECK(std::abs(rx) < 1e-4f && ry < 0);          // south, looking south: ahead is up
    radarDot(10, 0, 0, 20, rx, ry); CHECK(rx < 0);                                  // east while looking south is left
    CHECK(oreBlock("minecraft:diamond_ore") && oreBlock("minecraft:ancient_debris") && !oreBlock("minecraft:stone"));
    CHECK(sameVein("minecraft:iron_ore", "minecraft:iron_ore") && !sameVein("minecraft:iron_ore", "minecraft:gold_ore"));
    CHECK(facing4(0) == 0 && facing4(90) == 1 && facing4(180) == 2 && facing4(-90) == 3);
    int dx = 0, dz = 0; facingStep(0, dx, dz); CHECK(dx == 0 && dz == 1);
    facingStep(2, dx, dz); CHECK(dx == 0 && dz == -1);
    CHECK(drinkablePotion("minecraft:potion") && drinkablePotion("minecraft:healing_potion") && !drinkablePotion("minecraft:bread"));
}

static void testInputLogic() {
    using namespace pc::input::logic;
    // Mouse: untouched by default.
    ClickLog clicks[2];
    float dx = 0, dy = 0;
    MouseTweaks t;
    MouseFeed m;
    const auto at = [](int64_t x, int64_t y, uint32_t buttons = 0, int64_t wheel = 0) { return MouseSample{ buttons, x, y, x + 5000, y + 5000, 0, wheel }; };
    MouseSample s = at(100, 200, 1, 120);
    m.apply(s, t, 0, clicks, dx, dy);
    CHECK(s.x == 100 && s.y == 200 && s.screenX == 5100 && s.buttons == 1 && s.wheelY == 120 && dx == 0 && dy == 0);
    s = at(110, 195, 0, 240); m.apply(s, t, 10, clicks, dx, dy);
    CHECK(s.x == 110 && s.y == 195 && s.wheelY == 240 && dx == 10 && dy == -5);
    // Blocked: nothing moves for the game, the real movement is still reported, and there's no jump afterwards.
    t.block = true;
    s = at(400, 500, 3, 600); m.apply(s, t, 20, clicks, dx, dy);
    CHECK(s.x == 110 && s.y == 195 && s.screenX == 5110 && s.screenY == 5195 && s.wheelY == 240 && s.buttons == 0 && dx == 290 && dy == 305);
    t.block = false;
    s = at(403, 500, 0, 600); m.apply(s, t, 30, clicks, dx, dy);
    CHECK(s.x == 113 && s.y == 195 && s.wheelY == 240 && s.screenX == 5403);
    // Sensitivity changes how far it moves from here on, without a jump; the wheel can be held still by itself.
    t.scale = 0.5; t.wheel = false;
    s = at(423, 500, 0, 720); m.apply(s, t, 40, clicks, dx, dy);
    CHECK(s.x == 123 && s.wheelY == 240 && dx == 20);
    t.scale = 2.0; t.wheel = true;
    s = at(433, 500, 0, 840); m.apply(s, t, 50, clicks, dx, dy);
    CHECK(s.x == 143 && s.wheelY == 360);
    // Two mice: each one keeps its own position.
    MouseFeed other;
    s = at(-9000, 7); other.apply(s, MouseTweaks{}, 60, clicks, dx, dy);
    CHECK(s.x == -9000 && s.y == 7 && dx == 0);
    // Click limiter: three a second, extra ones dropped until the button is let go.
    MouseFeed c;
    ClickLog log[2];
    MouseTweaks limit; limit.cps[0] = 3;
    int through = 0;
    for (int i = 0; i < 10; ++i) {
        s = at(0, 0, 3); c.apply(s, limit, 1000 + i * 50, log, dx, dy); through += s.buttons & 1; CHECK(s.buttons & 2);
        s = at(0, 0, 0); c.apply(s, limit, 1025 + i * 50, log, dx, dy); CHECK(s.buttons == 0);
    }
    CHECK(through == 3);
    s = at(0, 0, 1); c.apply(s, limit, 2600, log, dx, dy); CHECK(s.buttons == 1);

    // Keys
    using Keys = KeyFeed::Keys;
    const auto keys = [](std::initializer_list<int> l) { Keys k; for (int v : l) k.set((size_t)v); return k; };
    std::map<int, bool> real;                                     // what you're really holding
    const auto physical = [&](int vk) { return real[vk]; };
    std::map<int, bool> game;                                     // what the game thinks
    const auto send = [&](const std::vector<KeyFeed::Event>& ev) { for (const auto& e : ev) game[e.vk] = e.down; return ev.size(); };
    KeyFeed f;
    const auto press = [&](int vk, bool down) { real[vk] = down; if (f.pass((uint8_t)vk, down)) game[vk] = down; };
    constexpr int Shift = 0x10, W = 'W', S = 'S';
    // Held for you, then let go.
    CHECK(send(f.wish(keys({ Shift }), {}, physical)) == 1 && game[Shift]);
    CHECK(send(f.wish(keys({ Shift }), {}, physical)) == 1 && game[Shift]);   // repeated
    CHECK(send(f.wish({}, {}, physical)) == 1 && !game[Shift]);
    CHECK(send(f.wish({}, {}, physical)) == 0);
    // Toggle Sneak: tap, keep sneaking after you let go, tap again to stop.
    press(Shift, true); send(f.wish(keys({ Shift }), {}, physical));
    press(Shift, false); CHECK(game[Shift]);
    press(Shift, true); send(f.wish({}, {}, physical)); CHECK(game[Shift]);   // your finger is still on it
    press(Shift, false); CHECK(!game[Shift]);
    // Held while you press it too, then the feature stops first.
    send(f.wish(keys({ Shift }), {}, physical)); press(Shift, true); send(f.wish({}, {}, physical));
    CHECK(game[Shift]); press(Shift, false); CHECK(!game[Shift]);
    // Hidden (menu, Quick Wheel, Freecam): let go now, new presses don't arrive, and it comes back if you're still holding it.
    press(W, true);
    Keys all; all.set();
    CHECK(send(f.wish({}, all, physical)) == 1 && !game[W]);
    press(S, true); CHECK(!game[S]);
    CHECK(send(f.wish({}, {}, physical)) == 1 && game[W] && !game[S]);        // S (or Esc) pressed in the menu isn't handed over
    press(S, false); press(W, false); CHECK(!game[W] && !game[S]);
    press(W, true); send(f.wish({}, all, physical)); press(W, false); press(W, true); send(f.wish({}, {}, physical)); CHECK(!game[W]);
    press(W, false);
    // Hidden wins over held, and held comes back afterwards.
    send(f.wish(keys({ Shift }), {}, physical)); send(f.wish(keys({ Shift }), keys({ Shift }), physical)); CHECK(!game[Shift]);
    send(f.wish(keys({ Shift }), {}, physical)); CHECK(game[Shift]);
    send(f.wish({}, {}, physical)); CHECK(!game[Shift]);
    for (const auto& [vk, down] : game) CHECK(!down);                          // nothing left stuck
}

int main() {
    testEvaluate();
    testServerRules();
    testExhaustive();
    testStabilizer();
    testWorldChange();
    testNames();
    testFeatureLogic();
    testInputLogic();
    std::printf("GateTests: %d passed, %d failed\n", g_passed, g_failed);
    return g_failed ? 1 : 0;
}
