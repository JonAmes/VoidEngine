// test: ship_rig_* — tools-simbox SB.1: the composed ship-systems rig
// (section air + breach, power pool + priority shed, wiring reach, rail
// events, cargo spares) driven through the gameplay-loop beats with every
// expected value hand-computed. Dyadic pins (pump 1.875/s = 0.03125/tick:
// 1.875*fl(1/60) rounds to EXACTLY 0.03125 in fp64 — product error 4.3e-19
// < half-ulp 3.5e-18 — breach 2.0/tick): air values pin with == per the
// determinism policy. Net per vented step = +0.03125 - 2 = -1.96875.
//
//   ship_rig_breach_cycle: a hull hit on engineering (#19c two-tier: vents
//     AND severs exactly the cooked #51b row) vents engineering ALONE while
//     door_1 stands shut; opening it pulls midship into the vent region for
//     exactly the steps it stands open; closing isolates and the pump
//     recovers; atmo.low throws at the hand-computed tick (31st vent step)
//     and un-throws on recovery (hysteresis-free); patch stops the drain;
//     door_flip rails land on door_1's mount index + 1. Authoring
//     refusals (unknown door/role) fail loud with zero state.
//   ship_rig_shed_and_dark: reactor damage modifier (supply 20000) forces
//     the 6.10 brownout+trial-lift path: every system sheds, then the
//     greedy highest-first restore relights what fits — engines (25000
//     each) do not fit, turret/sensor/rcs (7300 total) do, and
//     life_support re-sheds. A shed life_support gates every pump attr to
//     derived 0 IN THE SHED TICK and un-gates on restore (#19e load
//     tension); severing w_engL darkens exactly engine_L (per-instance fn
//     attrs keep the engine_R read live); repair-at-facet from a spare
//     restores aggregates AND stats_state_hash bit-exactly. Refusals
//     (no facet names the wire) consume nothing.
//   ship_rig_replay_stable: one 50-tick op script (breach, door cycle, two
//     field repairs from spares) run twice -> identical per-tick
//     fingerprints (hash, four air levels, dark set, pool draw) +
//     non-vacuity witnesses: a dark window, a band tag, and engine_L
//     leaving the dark set exactly at its repair tick.
#include <doctest/doctest.h>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "../ve_test_portability.h"  // getpid

#include <ve/cook/cook.h>
#include <ve/core/cooked.h>
#include <ve/core/sim/reservoir.h>  // kSim_dt

#include "ve/game/ship_systems_rig.h"

#ifndef VE_SOURCE_DIR
#error "VE_SOURCE_DIR must be defined by CMake"
#endif

namespace {

using namespace ve::core;
using namespace ve::core::sim;
using ve::game::rig_component_role;
using ve::game::rig_setup;
using ve::game::ship_systems_rig;

std::string tmp_root(const std::string& name) {
    auto p = std::filesystem::temp_directory_path() /
             (std::string("ve_simbox_") + name + "_" + std::to_string(ve_test::pid()));
    std::filesystem::remove_all(p);
    std::filesystem::create_directories(p);
    return p.string();
}

// Cook the sample hull exactly like the 9.13 fixture (same assets, so the
// wire table / sections / facets pinned here are the ones 9.13 pins).
loaded_hull cook_and_load(const std::string& tag) {
    const std::string src = tmp_root("src_" + tag);
    const std::string out = tmp_root("out_" + tag);
    std::filesystem::create_directories(src + "/samples");
    std::filesystem::create_directories(src + "/defs");
    std::filesystem::copy(std::string(VE_SOURCE_DIR) + "/assets/samples/test_ship.glb",
                          src + "/samples/test_ship.glb");
    std::filesystem::copy(std::string(VE_SOURCE_DIR) + "/assets/defs/test_ship.def.toml",
                          src + "/defs/test_ship.def.toml");
    std::filesystem::copy(std::string(VE_SOURCE_DIR) + "/assets/defs/comptypes",
                          src + "/defs/comptypes", std::filesystem::copy_options::recursive);
    std::filesystem::copy(std::string(VE_SOURCE_DIR) + "/assets/samples/component_gizmos.glb",
                          src + "/samples/component_gizmos.glb");
    auto cres = ve::cook::cook_incremental(src, out);
    REQUIRE_MESSAGE(cres.ok, cres.error);
    std::string err;
    cooked::Unit def0, sock;
    REQUIRE(ve::cook::read_unit_file(out + "/units/defs/test_ship.def.toml.ck", def0, &err));
    REQUIRE(ve::cook::read_unit_file(out + "/units/samples/test_ship.glb.sock.ck", sock, &err));
    auto loaded = load_hull_loadout(def0, sock, 0xA5EEDULL);
    REQUIRE_MESSAGE(loaded.has_value(), loaded.error());
    return *loaded;
}

// Authored ship config shared by every case. Bands (game vocabulary —
// core never names "atmo"): low at <= 40, empty at <= 0. Pump 1.875/s;
// capacity 100 per section. Life support starts highest-priority (never
// sheds in cases 1/3); case 2 overrides its seed pair to author the shed.
rig_setup make_setup() {
    rig_setup s;
    for (const char* sec : {"bridge", "midship", "engine_bay", "engineering"}) {
        s.sections.push_back(section_air_setup{
            sec, 100.0,
            {{40.0, "atmo.low", band_dir::at_or_below},
             {0.0, "atmo.empty", band_dir::at_or_below}},
            std::string("atmo.pump.") + sec});
        s.seed_attrs.emplace_back("atmo.pump." + std::string(sec), 1.875);
    }
    s.edges = {
        {"bridge", "midship", "door_2"},
        {"midship", "engineering", "door_1"},
        {"bridge", "engine_bay", "door_3"},
    };
    s.roles = {
        {"reactor_1", "", "", false, false, true, false, false, 0.0f},
        {"battery_1", "", "", false, false, true, false, false, 0.0f},
        {"seat_pilot", "", "", false, false, false, true, false, 0.0f},
        {"engine_L", "thrust.force.engine_L", "thrust.force", true, false,
         false, false, true, 30.0f},
        {"engine_R", "thrust.force.engine_R", "thrust.force", true, false,
         false, false, true, 30.0f},
        {"rcs_wt", "thrust.force.rcs_wt", "thrust.force", true, false,
         false, false, true, 10.0f},
        {"sensor_scan", "sensor.fn", "", true, false,
         false, false, true, 20.0f},
        {"turret_dorsal", "gun.fire.turret", "", true, true,
         false, false, true, 25.0f},
    };
    // Life support: attr-only pool system until a component type ships
    // (#19e draw rides the pool; pump gating is the rig's composition).
    s.extra_systems = {{"life_support", "power.draw.life_support",
                        "func.life_support", "priority.life_support"}};
    s.seed_attrs.emplace_back("power.draw.life_support", 10000.0);
    s.seed_attrs.emplace_back("func.life_support", 1.0);
    s.seed_attrs.emplace_back("priority.life_support", 90.0);
    s.pump_pool_system = "life_support";
    return s;
}

bool has_tag(const std::vector<std::string>& tags, std::string_view want) {
    for (const auto& t : tags) if (t == want) return true;
    return false;
}

}  // namespace

TEST_CASE("ship_rig_breach_cycle") {
    auto hull = cook_and_load("cycle");
    auto rig = ship_systems_rig::create(hull, make_setup());
    REQUIRE_MESSAGE(rig.has_value(), rig.error());

    // Authoring refusals (fail-loud gates).
    {
        rig_setup bad = make_setup();
        bad.edges.back().door_instance = "nope";
        auto f = ship_systems_rig::create(hull, bad);
        REQUIRE(f.has_value() == false);
        REQUIRE(f.error().find("door instance not mounted") != std::string::npos);
        bad = make_setup();
        bad.roles.back().instance_id = "ghost_part";
        auto g = ship_systems_rig::create(hull, bad);
        REQUIRE(g.has_value() == false);
        REQUIRE(g.error().find("role instance not mounted") != std::string::npos);
        bad = make_setup();
        bad.edges.front().section_b = "no_sec";
        auto e = ship_systems_rig::create(hull, bad);
        REQUIRE(e.has_value() == false);
        REQUIRE(e.error().find("edge section unknown") != std::string::npos);
        bad = make_setup();
        bad.roles.push_back(bad.roles.front());  // duplicate role ref
        auto d = ship_systems_rig::create(hull, bad);
        REQUIRE(d.has_value() == false);
        REQUIRE(d.error().find("duplicate role") != std::string::npos);
        bad = make_setup();
        bad.seed_attrs.emplace_back("nan_attr", 0.0);
        bad.extra_systems.push_back(power_system{"ghost_sys", "nan_attr", "missing_attr", "p"});
        auto h = ship_systems_rig::create(hull, bad);
        REQUIRE(h.has_value() == false);
        REQUIRE(h.error().find("attr not seeded") != std::string::npos);
    }

    for (std::uint64_t t = 0; t <= 75; ++t) {
        if (rig->tick_no() == 10) {
            auto br = rig->breach("engineering", 2.0);
            CHECK(br.vented);
            // #51b: exactly the engineering row, ascending (9.13 pin).
            const std::vector<std::string> cut_row = {
                "w_engL", "w_engR", "w_rcs", "w_sensor", "w_turret"};
            CHECK(br.severed == cut_row);
            // ...cascading every gated part those hardpoints feed; dark
            // set lands in role registration order (6.12 law).
            const std::vector<std::string> all_dark = {
                "engine_L", "engine_R", "rcs_wt", "sensor_scan", "turret_dorsal"};
            CHECK(rig->dark_set() == all_dark);
            CHECK_FALSE(rig->breach("engineering", 1.0).vented);  // idempotent
        }
        if (rig->tick_no() == 12) CHECK(rig->set_door("door_1", true));
        if (rig->tick_no() == 15) CHECK(rig->set_door("door_1", false));
        if (rig->tick_no() == 41) CHECK(rig->patch("engineering"));
        CHECK_FALSE(rig->set_door("ghost_door", true));  // unknown: no rail
        rig->tick();

        const auto t_now = rig->tick_no();  // steps 0..t done
        if (t_now == 11) {  // 1 vent step: pump clamps at the full ceiling
            // (law: reservoir step, then drain) -> exactly 100 - 2.
            CHECK(rig->air("engineering").value() == 98.0);
            CHECK(rig->air("midship").value() == 100.0);    // door shut: isolated
            CHECK(rig->air("bridge").value() == 100.0);
            CHECK(rig->air("engine_bay").value() == 100.0);
        }
        if (t_now == 40) {  // 30 vent steps: 100-60+29*0.03125=40.90625>40
            CHECK(rig->air("engineering").value() == 40.90625);
            CHECK_FALSE(has_tag(rig->air_tags("engineering"), "atmo.low"));
        }
        if (t_now == 18) {
            // door_1 open over exactly steps 12,13,14: 3 vent steps for
            // midship (first one swallows its pump at the full ceiling),
            // then 3 pump-only steps: 100 - 6 + 5 * 0.03125.
            CHECK(rig->air("midship").value() == 100.0 - 3 * 2 + 5 * 0.03125);
            CHECK(rig->air("bridge").value() == 100.0);
        }
        if (t_now == 41) {  // 31st vent step crosses the band, same tick
            CHECK(rig->air("engineering").value() == 100.0 - 31 * 2 + 30 * 0.03125);
            CHECK(has_tag(rig->air_tags("engineering"), "atmo.low"));
            CHECK_FALSE(has_tag(rig->air_tags("engineering"), "atmo.empty"));
            CHECK_FALSE(has_tag(rig->air_tags("midship"), "atmo.low"));
        }
        if (t_now == 44) {  // patched before step 41: steps 41,42,43 pump
            CHECK(rig->air("engineering").value() == 38.9375 + 3 * 0.03125);
        }
    }
    // Hysteresis-free recovery: 35 pump steps after the patch put
    // engineering at 38.9375 + 35 * 0.03125 = 40.03125 > 40 -> tag GONE.
    CHECK(rig->air("engineering").value() == 38.9375 + 35 * 0.03125);
    CHECK_FALSE(has_tag(rig->air_tags("engineering"), "atmo.low"));

    // door_flip rails: exactly two, on door_1's mount index + 1 (authored
    // def mount order puts door_1 7th -> payload a = 7).
    auto evs = rig->bus().drain();
    std::vector<std::uint64_t> flip_a, flip_b;
    for (const auto& e : evs) {
        if (e.kind == rail_kind::door_flip) {
            flip_a.push_back(e.a);
            flip_b.push_back(e.b);
        }
    }
    REQUIRE(flip_a.size() == 2);
    CHECK(flip_a[0] == 7);
    CHECK(flip_a[1] == 7);  // index + 1 convention
    CHECK(flip_b[0] == 1);  // open
    CHECK(flip_b[1] == 0);  // close
}

TEST_CASE("ship_rig_shed_and_dark") {
    auto hull = cook_and_load("shed");
    // Synthetic #28a rows (test-level fixture on the loaded hull, both
    // instances mounted): an EARLIER repair.target host (seat_pilot) that
    // names w_engL only, and a LATER one (berth_1) naming w_engR. The
    // rig's facet auto-resolution must filter by TARGET (first row in
    // authored order that names the wire), not by action alone — w_engR
    // repairs only at berth_1. (M3 mutation pin.)
    for (auto& cf : hull.facets) {
        if (cf.instance_id == "seat_pilot")
            cf.facets.push_back({"repair.target", 1.2, false, "w_engL"});
        if (cf.instance_id == "berth_1")
            cf.facets.push_back({"repair.target", 1.2, false, "w_engR"});
    }
    rig_setup setup = make_setup();
    // Re-author life support LOWEST priority + a bigger draw so the shed
    // drama lands on it (seed pass is in order: the override wins).
    setup.seed_attrs.emplace_back("power.draw.life_support", 20000.0);
    setup.seed_attrs.emplace_back("priority.life_support", 5.0);
    auto rig = ship_systems_rig::create(hull, setup);
    REQUIRE_MESSAGE(rig.has_value(), rig.error());

    // Baseline pool: supply 120000 + 50000 = 170000; live draw
    // 25000+25000+800+1500+5000+20000 = 77300 -> everything lit.
    CHECK(rig->pool_supply() == 170000.0);
    CHECK(rig->pool_draw() == 77300.0);
    for (const char* sys : {"life_support", "engine_L", "engine_R", "rcs_wt",
                            "sensor_scan", "turret_dorsal"})
        CHECK(rig->pool_lit(sys));
    CHECK(rig->derived("thrust.force.engine_L").value() == 320000.0f);
    CHECK(rig->derived("atmo.pump.bridge").value() == 1.875f);  // pump live

    ModifierStack& ms = rig->mods();
    // Put one section below the ceiling so pump ticks are VISIBLE in the
    // air value: 5 pump ticks before the gate (steps 0..4), step 5 gated.
    REQUIRE(rig->air_field().air("bridge") != nullptr);
    rig->air_field().air("bridge")->set_value(50.0);
    std::uint64_t hash_pre = 0;
    for (std::uint64_t t = 0; t <= 13; ++t) {
        if (rig->tick_no() == 5) {
            CHECK(ms.add_source(999));
            auto md = modifier_desc{};
            md.target_attr = "power.supply"; md.stack_id = "damage";
            md.op = mod_op::flat_add; md.value = -150000.0f;  // supply 20000
            md.policy = stack_policy::exclusive;
            ms.add_modifier(999, md);
        }
        if (rig->tick_no() == 8) CHECK(ms.remove_source(999));  // repair dock
        if (rig->tick_no() == 10) hash_pre = rig->state_hash();
        if (rig->tick_no() == 12) {
            CHECK(rig->cut_wire("w_engL"));
            CHECK(rig->cut_wire("w_engR"));
            const std::vector<std::string> two_dark = {"engine_L", "engine_R"};
            CHECK(rig->dark_set() == two_dark);
            CHECK(rig->derived("thrust.force.engine_L").value() == 0.0f);
            CHECK(rig->derived("thrust.force.engine_R").value() == 0.0f);
        }
        if (rig->tick_no() == 13) {
            REQUIRE(rig->add_spare("spare_w1", "wire.spool").has_value());
            REQUIRE(rig->add_spare("spare_w2", "wire.spool").has_value());
            // No facet names w_turret -> refused, spares untouched.
            CHECK(rig->repair_wire("w_turret", "spare_w1").error() ==
                  wire_repair_error::no_facet);
            const std::vector<std::string> still_two = {"engine_L", "engine_R"};
            CHECK(rig->dark_set() == still_two);
            // w_engR: only berth_1 (row pushed last) and panel_main name it;
            // the scan must step past the seat_pilot row (authored earlier,
            // names w_engL only). Target match, not action match.
            auto rep_r = rig->repair_wire("w_engR", "spare_w1");
            REQUIRE_MESSAGE(rep_r.has_value(), "w_engR repair refused");
            // w_engL: resolves at seat_pilot's own facet row (first match).
            auto rep_l = rig->repair_wire("w_engL", "spare_w2");
            REQUIRE_MESSAGE(rep_l.has_value(), "w_engL repair refused");
            CHECK(rig->dark_set().empty());
            CHECK(rig->derived("thrust.force.engine_L").value() == 320000.0f);
            CHECK(rig->derived("thrust.force.engine_R").value() == 320000.0f);
            CHECK(rig->cargo().spares().empty());  // both spares consumed
            CHECK(rig->state_hash() == hash_pre);  // done-when (b) round trip
        }
        rig->tick();
        const auto t_now = rig->tick_no();
        if (t_now == 5)  // pre-damage state (damage lands before step 5)
            CHECK(rig->derived("atmo.pump.bridge").value() == 1.875f);
        if (t_now == 6) {
            // Oversubscription law (6.10): lowest-priority shed cannot
            // close the budget (LS alone draws 20000 vs supply 20000 but
            // lifts last) -> everything browned out, then the trial-lift
            // pass re-lights highest-first: engines (25000 each) do NOT
            // fit under supply 20000; turret+sensor+rcs (7300) do; LS
            // re-darkens (its lift would overrun). The shed tick gates
            // the pumps in the SAME step (#19e composition).
            CHECK_FALSE(rig->pool_lit("life_support"));
            CHECK_FALSE(rig->pool_lit("engine_L"));
            CHECK_FALSE(rig->pool_lit("engine_R"));
            CHECK(rig->pool_lit("turret_dorsal"));
            CHECK(rig->pool_lit("sensor_scan"));
            CHECK(rig->pool_lit("rcs_wt"));
            CHECK(rig->pool_draw() == 7300.0);
            CHECK(rig->derived("atmo.pump.bridge").value() == 0.0f);  // gated
            // Order witness: gating landed BEFORE this step's air.step —
            // 5 pump ticks (steps 0..4), not 6.
            CHECK(rig->air("bridge").value() == 50.0 + 5 * 0.03125);
        }
        if (t_now == 9) {  // damage source gone at step 8: full relight
            CHECK(rig->pool_lit("life_support"));
            CHECK(rig->pool_lit("engine_L"));
            CHECK(rig->pool_lit("engine_R"));
            CHECK(rig->pool_draw() == 77300.0);
            CHECK(rig->derived("atmo.pump.bridge").value() == 1.875f);
            CHECK(rig->derived("gun.fire.turret").value() == 1.0f);
            // steps 6,7 stayed gated; step 8 pumped again:
            CHECK(rig->air("bridge").value() == 50.0 + 6 * 0.03125);
        }
    }

    // Post-restore baseline stands (the wire phase below round-tripped
    // on top of it):
    CHECK(rig->pool_lit("life_support"));
    CHECK(rig->pool_lit("rcs_wt"));
    CHECK(rig->pool_draw() == 77300.0);
    CHECK(rig->derived("atmo.pump.bridge").value() == 1.875f);
    // Duplicate-spare refusal costs nothing (spares side-by-side with
    // commodity capacity, #20a).
    REQUIRE(rig->add_spare("spare_x", "wire.spool").has_value());
    CHECK(rig->add_spare("spare_x", "wire.spool").error() ==
          ve::core::sim::cargo_error::duplicate_spare);
    CHECK(rig->cargo().spares().size() == 1);
}

TEST_CASE("ship_rig_replay_stable") {
    struct fingerprint {
        std::uint64_t hash;
        double bridge, midship, engine_bay, engineering;
        std::string dark;
        double draw;
    };
    auto run = [&]() {
        auto hull = cook_and_load("replay");
        auto rig = ship_systems_rig::create(hull, make_setup());
        REQUIRE(rig.has_value());
        std::vector<fingerprint> fp;
        for (std::uint64_t t = 0; t < 50; ++t) {
            if (rig->tick_no() == 10) rig->breach("engineering", 2.0);
            if (rig->tick_no() == 12) rig->set_door("door_1", true);
            if (rig->tick_no() == 15) rig->set_door("door_1", false);
            if (rig->tick_no() == 21) {
                REQUIRE(rig->add_spare("spare_L", "wire.spool").has_value());
                // w_engL was severed by the breach at step 10: a legal
                // field splice at the panel facet naming it.
                CHECK(rig->repair_wire("w_engL", "spare_L").has_value());
            }
            if (rig->tick_no() == 25) {
                REQUIRE(rig->add_spare("spare_R", "wire.spool").has_value());
                CHECK(rig->repair_wire("w_engR", "spare_R").has_value());
            }
            if (rig->tick_no() == 30) rig->patch("engineering");
            rig->tick();
            std::string joined;
            for (const auto& d : rig->dark_set()) joined += d + ";";
            fp.push_back(fingerprint{rig->state_hash(),
                                     rig->air("bridge").value(),
                                     rig->air("midship").value(),
                                     rig->air("engine_bay").value(),
                                     rig->air("engineering").value(),
                                     joined, rig->pool_draw()});
        }
        // Non-vacuity witnesses: the script really darkened, really
        // crossed a band, and the repair really moved state.
        CHECK(fp[20].dark.find("engine_L;") != std::string::npos);   // dark
        CHECK(fp[21].dark.find("engine_L;") == std::string::npos);   // repaired at 21
        CHECK(fp[24].dark.find("engine_R;") != std::string::npos);   // still dark
        CHECK(fp[25].dark.find("engine_R;") == std::string::npos);   // repaired at 25
        return fp;
    };
    const auto a = run();
    const auto b = run();
    REQUIRE(a.size() == b.size());
    std::size_t differing_hashes = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        CHECK(a[i].hash == b[i].hash);
        CHECK(a[i].bridge == b[i].bridge);
        CHECK(a[i].midship == b[i].midship);
        CHECK(a[i].engine_bay == b[i].engine_bay);
        CHECK(a[i].engineering == b[i].engineering);
        CHECK(a[i].dark == b[i].dark);
        CHECK(a[i].draw == b[i].draw);
        if (i + 1 < a.size() && a[i].hash != a[i + 1].hash) ++differing_hashes;
    }
    CHECK(differing_hashes > 0);          // the script moved stat bits (dark sources)
    CHECK(a[11].engineering < a[9].engineering);  // air really vented
}
