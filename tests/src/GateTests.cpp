// Tests for the mode gate's pure logic (client/src/gate/GateLogic.hpp). Runs without the game.
#include "gate/GateLogic.hpp"
#include "gate/ServerRulesLogic.hpp"

#include <cstdio>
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

int main() {
    testEvaluate();
    testServerRules();
    testExhaustive();
    testStabilizer();
    testWorldChange();
    testNames();
    std::printf("GateTests: %d passed, %d failed\n", g_passed, g_failed);
    return g_failed ? 1 : 0;
}
