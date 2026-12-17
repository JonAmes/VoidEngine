// test: simbox_script_breach_run — tools-simbox SB.2: the console is a pure
// function of the rig, so one script pins the ENTIRE session transcript
// byte-for-byte (echo lines + five dashboard blocks), and the same script on
// a second rig must produce the identical transcript (done-when (d)).
// Every dashboard number is hand-computed from the pinned law (pump
// 0.03125/tick, breach 2.0/tick, ceiling swallows the first pump step):
//   t10 all full, draw 67300 (LS 10000 + engines 50000 + rcs/sensor/turret).
//   t11 breach engineering: 98.0 (pump swallowed at the full ceiling), the
//     cooked #51b row severs -> engine/rcs/sensor/turret draws all zeroed
//     through the net (draw 10000 = life support alone).
//   t41 after door_1 open 3 steps / closed at 14: engineering is on its
//     31st vent step -> 38.9375 AND the atmo.low tag; midship 94.90625.
//   t42 reactor -161000 (supply 9000): the only system WITH draw,
//     life_support (10000), cannot fit -> it alone sheds, which GATES the
//     pumps this same step (engineering drops by the bare 2.0, midship
//     stops rising); every net-dark system trial-lifts around it (0 draw).
//   t43 reactor restored (delta 0 DROPS the modifier): life_support
//     relights, pumps resume; engineering 34.96875.
#include <doctest/doctest.h>

#include <string>

#include "ve/game/simbox_console.h"

#include "ship_fixture.h"

namespace {

using ve::game::simbox_console;

bool is_hexdig(char ch) {
    return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
}
using ve_test::shipfixture::cook_and_load;
using ve_test::shipfixture::make_setup;
using ve_test::shipfixture::ship_systems_rig;

constexpr const char* kLitBlock =
    "sys life_support lit\n"
    "sys engine_L lit\n"
    "sys engine_R lit\n"
    "sys rcs_wt lit\n"
    "sys sensor_scan lit\n"
    "sys turret_dorsal lit\n";

}  // namespace

TEST_CASE("simbox_script_breach_run") {
    auto hull = cook_and_load("console");
    auto r1 = ship_systems_rig::create(hull, make_setup());
    REQUIRE_MESSAGE(r1.has_value(), r1.error());
    auto r2 = ship_systems_rig::create(hull, make_setup());
    REQUIRE_MESSAGE(r2.has_value(), r2.error());

    const std::string script =
        "step 10\nshow\n"
        "breach engineering\n"
        "step 1\nshow\n"
        "door door_1 open\n"
        "step 3\n"
        "door door_1 close\n"
        "door door_1 foo\n"
        "step 27\nshow\n"
        "step 0\n"
        "reactor -161000\n"
        "step 1\nshow\n"
        "reactor 161000\n"
        "step 1\nshow\n"
        "patch bridge\n"
        "repair w_engR nosuchspare\n"
        "junk\n"
        "hash\nhash\n"
        "quit\n";

    const std::string expected =
        "stepped 10 -> tick 10\n"
        "tick 10\n"
        "air bridge=100.00000 tags=-\nair midship=100.00000 tags=-\n"
        "air engine_bay=100.00000 tags=-\nair engineering=100.00000 tags=-\n"
        "power supply=170000.00000 draw=67300.00000\n" +
        std::string(kLitBlock) +
        "breach 'engineering' severed w_engL w_engR w_rcs w_sensor w_turret\n"
        "stepped 1 -> tick 11\n"
        "tick 11\n"
        "air bridge=100.00000 tags=-\nair midship=100.00000 tags=-\n"
        "air engine_bay=100.00000 tags=-\nair engineering=98.00000 tags=-\n"
        "power supply=170000.00000 draw=10000.00000\n" +
        std::string(kLitBlock) +
        "door door_1 open\n"
        "stepped 3 -> tick 14\n"
        "door door_1 close\n"
        "refused: door <instance> open|close\n"
        "stepped 27 -> tick 41\n"
        "tick 41\n"
        "air bridge=100.00000 tags=-\nair midship=94.90625 tags=-\n"
        "air engine_bay=100.00000 tags=-\n"
        "air engineering=38.93750 tags=atmo.low\n"
        "power supply=170000.00000 draw=10000.00000\n" +
        std::string(kLitBlock) +
        "refused: step <n> (1..1000000)\n"
        "reactor delta -161000.00000 -> supply 9000.00000\n"
        "stepped 1 -> tick 42\n"
        "tick 42\n"
        "air bridge=100.00000 tags=-\nair midship=94.90625 tags=-\n"
        "air engine_bay=100.00000 tags=-\n"
        "air engineering=36.93750 tags=atmo.low\n"
        "power supply=9000.00000 draw=0.00000\n"
        "sys life_support dark\nsys engine_L lit\nsys engine_R lit\n"
        "sys rcs_wt lit\nsys sensor_scan lit\nsys turret_dorsal lit\n"
        "reactor delta 0.00000 -> supply 170000.00000\n"
        "stepped 1 -> tick 43\n"
        "tick 43\n"
        "air bridge=100.00000 tags=-\nair midship=94.93750 tags=-\n"
        "air engine_bay=100.00000 tags=-\n"
        "air engineering=34.96875 tags=atmo.low\n"
        "power supply=170000.00000 draw=10000.00000\n" +
        std::string(kLitBlock) +
        "refused: no breach in 'bridge'\n"
        "refused: repair w_engR (spare not in cargo)\n";

    simbox_console c1(*r1), c2(*r2);
    const std::string o1 = c1.exec_script(script);
    const std::string o2 = c2.exec_script(script);
    CHECK(o1 == o2);  // done-when (d): byte-identical double run
    // Everything up to the hash block must match the hand-computed
    // transcript exactly; then two identical 16-hex hash lines; then the
    // unknown-command refusal; quit stops the script (nothing runs after).
    CHECK(o1.rfind(expected, 0) == 0);
    const std::string rest = o1.substr(expected.size());
    CHECK(rest.substr(0, 22) == "unknown command: junk\n");
    const std::string tail = rest.substr(22);
    const auto nl1 = tail.find('\n');
    const auto nl2 = tail.find('\n', nl1 + 1);
    REQUIRE(nl1 != std::string::npos);
    REQUIRE(nl2 != std::string::npos);
    const std::string hA = tail.substr(0, nl1);
    const std::string hB = tail.substr(nl1 + 1, nl2 - nl1 - 1);
    CHECK(hA.size() == 16);
    CHECK(hA == hB);
    for (char ch : hA) CHECK(is_hexdig(ch));
    CHECK(tail.substr(nl2 + 1).empty());  // quit stops the script
}

// SB.11 (2026-12-17): reactor OFF -> full ON -> damage again. The full
// restore path calls remove_source, which UNREGISTERS the source
// (modifiers.h:90 "drops its modifiers with it"); add_modifier on an
// unregistered source is a silent false. Before the fix the second
// activation echoed a stale supply while changing nothing (user caught it
// via the web seat's ON/OFF toggle). Re-arm before re-applying.
TEST_CASE("simbox_reactor_recycle") {
    auto hull = cook_and_load("recycle");
    auto r = ship_systems_rig::create(hull, make_setup());
    REQUIRE_MESSAGE(r.has_value(), r.error());
    simbox_console con(*r);
    CHECK(con.exec_line("reactor -170000").out ==
          "reactor delta -170000.00000 -> supply 0.00000");
    CHECK(con.exec_line("reactor 170000").out ==
          "reactor delta 0.00000 -> supply 170000.00000");   // source dropped
    CHECK(con.exec_line("reactor -5000").out ==
          "reactor delta -5000.00000 -> supply 165000.00000");  // must re-arm
    CHECK(con.exec_line("reactor 2000").out ==
          "reactor delta -3000.00000 -> supply 167000.00000");  // cumulative
    CHECK(con.exec_line("reactor 3000").out ==
          "reactor delta 0.00000 -> supply 170000.00000");    // clean again
    CHECK(con.exec_line("step 1").out == "stepped 1 -> tick 1");
    // Supply law witness without string math: pool draw is unchanged and
    // everything is lit at full supply after the recycle.
    const auto dash = con.exec_line("show").out;
    CHECK(dash.find("power supply=170000.00000 draw=67300.00000") !=
          std::string::npos);
    CHECK(dash.find("sys engine_L lit") != std::string::npos);
}
