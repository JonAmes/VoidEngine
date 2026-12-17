// TB.1 — ship_tactics_rig tests. Doctrine mirrors simbox SB.1: pins are
// hand-computed or witnessed-structural; replay-hash equality pins the
// determinism claim; the human gates (crew / assist / fire order) each
// get their own witness so the console verbs cannot rot silently.
#include <doctest/doctest.h>

#include <cstdint>

#include "ve/game/sample_tac_setup.h"

namespace ve::game {
namespace {

constexpr std::uint64_t kDuelTicks = 600;  // 10 s scripted pass

// Duel facts witnessed tick-by-tick (9.24 style: facts, not timelines).
struct duel_facts {
    std::int64_t first_shot_a_tick = -1;  // lock completes at 1 s -> t60
    std::int64_t shield_down_a_tick = -1;
    std::int64_t hull_hit_a_tick = -1;
    std::int64_t ko_b_tick = -1;
    std::int64_t withdraw_b_tick = -1;
    std::int64_t overheat_a_tick = -1;
    std::uint64_t hash_end = 0;
    std::uint64_t shots_a_end = 0, shots_b_end = 0;
    std::uint64_t turret_b_at_ko = 0, turret_b_end = 0;
    std::uint64_t fixed_b_end = 0;
    bool b_offline_end = false;
    std::int64_t hull0_b_tick = -1;   // TB.7.4: the duel resolves to death
    double hull_a_end = -1.0;
};

duel_facts run_duel(tac_setup setup, std::uint64_t ticks) {
    auto rig = ship_tactics_rig::create(std::move(setup));
    REQUIRE(rig.has_value());
    duel_facts f;
    for (std::uint64_t i = 0; i < ticks; ++i) {
        rig->tick();
        const auto v = rig->snap();
        if (f.first_shot_a_tick < 0) {
            std::uint64_t s = 0;
            for (const auto& g : v.a.guns) s += g.shots;
            if (s > 0) f.first_shot_a_tick = static_cast<std::int64_t>(v.tick_no);
        }
        if (f.shield_down_a_tick < 0 && v.a.shield <= 0.0)
            f.shield_down_a_tick = static_cast<std::int64_t>(v.tick_no);
        if (f.hull_hit_a_tick < 0 && v.a.hull < v.a.hull_max)
            f.hull_hit_a_tick = static_cast<std::int64_t>(v.tick_no);
        if (f.ko_b_tick < 0 && v.b.gunner_ko) {
            f.ko_b_tick = static_cast<std::int64_t>(v.tick_no);
            for (const auto& g : v.b.guns)
                if (g.name == "turret") f.turret_b_at_ko = g.shots;
        }
        if (f.withdraw_b_tick < 0 && v.b.fsm == static_cast<int>(ai_state::withdraw))
            f.withdraw_b_tick = static_cast<std::int64_t>(v.tick_no);
        if (f.hull0_b_tick < 0 && v.b.hull <= 0.0)
            f.hull0_b_tick = static_cast<std::int64_t>(v.tick_no);
        if (f.overheat_a_tick < 0) {
            for (const auto& g : v.a.guns)
                if (g.overheated) { f.overheat_a_tick = static_cast<std::int64_t>(v.tick_no); break; }
        }
    }
    const auto v = rig->snap();
    for (const auto& g : v.a.guns) f.shots_a_end += g.shots;
    for (const auto& g : v.b.guns) {
        f.shots_b_end += g.shots;
        if (g.name == "turret") f.turret_b_end = g.shots;
        if (g.name == "fixed") f.fixed_b_end = g.shots;
    }
    f.b_offline_end = v.b.hull <= 0.0;
    f.hull_a_end = v.a.hull;
    f.hash_end = rig->state_hash();
    return f;
}

const ship_tactics_rig::side_view& sd(const ship_tactics_rig::view& v, bool a) {
    return a ? v.a : v.b;
}
std::uint64_t shots(const ship_tactics_rig::view& v, bool a) {
    std::uint64_t s = 0;
    for (const auto& g : sd(v, a).guns) s += g.shots;
    return s;
}
std::uint64_t gun_shots(const ship_tactics_rig::view& v, bool a, const char* name) {
    for (const auto& g : sd(v, a).guns)
        if (g.name == name) return g.shots;
    return 0;
}

}  // namespace

TEST_CASE("ship_tac_rig_duel") {
    // (1) determinism: the identical scripted duel replays bit-identical.
    auto r1 = ship_tactics_rig::create(sample_tac_setup());
    auto r2 = ship_tactics_rig::create(sample_tac_setup());
    REQUIRE(r1.has_value());
    REQUIRE(r2.has_value());
    for (std::uint64_t i = 0; i < 120; ++i) {
        r1->tick();
        r2->tick();
    }
    CHECK(r1->state_hash() == r2->state_hash());

    // (2) the scripted pass plays out every law the sheet renders.
    const duel_facts f = run_duel(sample_tac_setup(), kDuelTicks);

    // lock law (9.17): q=1 -> ~1 s; first shot lands the tick the lock
    // completes (observed exact tick, replay-pinned).
    CHECK(f.first_shot_a_tick == 60);
    // heat cycle visible: burst hits the 120 J cap...
    CHECK(f.overheat_a_tick > 0);
    // ...and the shield (96 J / 8 J = 12 hits) must fall before hull.
    CHECK(f.shield_down_a_tick > f.first_shot_a_tick);
    CHECK(f.hull_hit_a_tick > f.shield_down_a_tick);
    // crew gate (9.19): a KO'd B gunner drops the seat -> B turret stops;
    // the fixed mount keeps firing (occupancy only gates gunner seats).
    CHECK(f.ko_b_tick > 0);
    CHECK(f.turret_b_end == f.turret_b_at_ko);
    CHECK(f.fixed_b_end > 0);
    // hull took real damage and the FSM reacted (integrity < 0.30).
    CHECK(f.withdraw_b_tick > 0);
    // TB.7.4: with A fighting to the edge (authored), the duel RESOLVES:
    // B's hull reaches 0 inside the pass and A survives it.
    CHECK(f.hull0_b_tick > 0);
    CHECK(f.hull_a_end > 0.0);
    CHECK(f.shots_a_end > 0);
    CHECK(f.shots_b_end > 0);
}

TEST_CASE("ship_tac_rig_gates") {
    // Gate witnesses run armoured (shield/hull 999): an attrition-driven
    // FSM withdrawal would close the weapons_free gate and mask the gate
    // under test. Attrition itself is the ship_tac_rig_duel case's job.
    auto armoured = []() {
        auto s = sample_tac_setup();
        s.a.shield_capacity = s.b.shield_capacity = 999.0;
        s.a.hull_health = s.b.hull_health = 999.0;
        s.a.seat_hit_input = s.b.seat_hit_input = 0.0;  // no KO rolls: the
                                                        // gate under test
                                                        // must not be
                                                        // shadowed by crew
                                                        // drops
        return s;
    };
    // Demanned turret is silent; the fixed mount still fires (9.19).
    {
        auto s = armoured();
        s.man_gunner = false;
        auto rig = ship_tactics_rig::create(std::move(s));
        REQUIRE(rig.has_value());
        for (std::uint64_t i = 0; i < 300; ++i) rig->tick();
        const auto v = rig->snap();
        CHECK(gun_shots(v, true, "turret") == 0);
        CHECK(gun_shots(v, true, "fixed") > 0);
        CHECK(gun_shots(v, false, "turret") == 0);
        CHECK(gun_shots(v, false, "fixed") > 0);
        // man mid-duel -> the turret joins (shots start after ROF gate).
        REQUIRE(rig->man_gunner(true) == ship_tactics_rig::man_out::ok);
        for (std::uint64_t i = 0; i < 120; ++i) rig->tick();
        CHECK(gun_shots(rig->snap(), true, "turret") > 0);
        CHECK(gun_shots(rig->snap(), false, "turret") == 0);
    }
    // Assist off -> no lock -> the whole side holds fire (9.17 gate).
    {
        auto s = armoured();
        s.assist_b = false;
        auto rig = ship_tactics_rig::create(std::move(s));
        REQUIRE(rig.has_value());
        for (std::uint64_t i = 0; i < 300; ++i) rig->tick();
        CHECK(shots(rig->snap(), false) == 0);
        CHECK(shots(rig->snap(), true) > 0);
        // rising edge restarts the 1 s lock clock: silent for a second.
        rig->set_assist(false, true);
        for (std::uint64_t i = 0; i < 59; ++i) rig->tick();
        CHECK(shots(rig->snap(), false) == 0);
        for (std::uint64_t i = 0; i < 60; ++i) rig->tick();
        CHECK(shots(rig->snap(), false) > 0);
    }
    // Fire order: hold silences everything, fire resumes instantly
    // (the lock clock keeps running while held).
    {
        auto s = armoured();
        s.fire_b = false;
        auto rig = ship_tactics_rig::create(std::move(s));
        REQUIRE(rig.has_value());
        for (std::uint64_t i = 0; i < 300; ++i) rig->tick();
        CHECK(shots(rig->snap(), false) == 0);
        rig->set_fire(false, true);
        rig->tick();
        CHECK(shots(rig->snap(), false) > 0);
    }
    // Demane mid-duel silences only the turret from that tick on.
    {
        auto s = armoured();
        auto rig = ship_tactics_rig::create(std::move(s));
        REQUIRE(rig.has_value());
        for (std::uint64_t i = 0; i < 200; ++i) rig->tick();
        const auto before = gun_shots(rig->snap(), false, "turret");
        REQUIRE(before > 0);
        rig->deman_gunner(false);
        CHECK(gun_shots(rig->snap(), false, "turret") == before);
        for (std::uint64_t i = 0; i < 200; ++i) rig->tick();
        CHECK(gun_shots(rig->snap(), false, "turret") == before);
        CHECK(gun_shots(rig->snap(), false, "fixed") > 0);
    }
}

}  // namespace ve::game