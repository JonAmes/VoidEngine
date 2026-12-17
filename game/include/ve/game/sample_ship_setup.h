#pragma once
// tools-simbox — the AUTHORED rig config for the sample `test_ship` hull.
// Which component plays which role (power source, gated function, pool
// priority), the air-graph seams (which section touches which, sealed by
// which door), the section capacities/bands and the seed attrs no component
// declares: this is GAME content (it names bridge/engineering/atmo.low/
// life_support — AGENTS rule 1 keeps those out of core/), so it lives here
// where BOTH the simbox host and the simbox tests draw the same numbers.
// That shared source is what lets the SB.3 host's replay-hash self-check
// speak about the SAME ship the SB.1/SB.2 pins assert.
//
// The sample hull is cooked from assets/defs/test_ship.def.toml (sections
// bridge / midship / engine_bay / engineering; wires w_engL..w_fire_ctrl;
// door_1..door_3), so the edges/roles below must track that def — they are
// the authored counterpart of its cooked section_wires rows (9.13).
//
// Bands (game vocabulary — core never names "atmo"): low at <= 40, empty at
// <= 0. Pump 1.875/s; capacity 100 per section. Life support starts at the
// HIGHEST priority (never sheds under baseline damage); a caller that wants
// to witness the shed path overrides its (draw, priority) seed pair — see
// the SB.1 ship_rig_shed_and_dark case.
#include <string>
#include <vector>

#include "ve/game/ship_systems_rig.h"

namespace ve::game {

// The rig_setup for the sample hull, exactly as the SB.1/SB.2 pins author
// it. Order is load-bearing (dashboard byte-identity rests on it).
inline rig_setup sample_rig_setup() {
    rig_setup s;
    for (const char* sec : {"bridge", "midship", "engine_bay", "engineering"}) {
        s.sections.push_back(sim::section_air_setup{
            sec, 100.0,
            {{40.0, "atmo.low", sim::band_dir::at_or_below},
             {0.0, "atmo.empty", sim::band_dir::at_or_below}},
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

}  // namespace ve::game
