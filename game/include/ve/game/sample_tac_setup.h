#pragma once
// TB.1 sample — the authored duel the tacbox console/GUI run by default.
// Same shape as the 9.24 capstone fixture (kMuzzle, hit damage, KO rolls)
// with the mockup additions: shields (9.11 pool) and live gun heat
// (9.10 reservoir) so the sheet has gauges to watch. 9.24 doctrine: the
// tracks are scripted; everything that DECIDES is spine output.
#include "ve/game/ship_tactics_rig.h"

namespace ve::game {

inline tac_setup sample_tac_setup() {
    tac_setup s;
    s.world_seed = 0xABCDull;  // spread stream key (9.24 uses 42; ours)

    // Heat law (gun.cpp): reject while heat >= limit, +per_shot per shot,
    // -dissipate*dt per tick -> one ~2 s burst at max ROF, then a slow
    // 6 J/s drip cycle: the gauge visibly cycles during a duel.
    auto side = [](std::string id) {
        tac_side_setup c;
        c.id = std::move(id);
        c.engage_range = 4000.0;   // always inside at these ranges
        c.disengage_range = 6000.0;
        c.withdraw_integrity = 0.30;
        c.aggression = 0.5;
        c.rof = 5.0f;
        c.spread = 0.004f;
        c.heat_per_shot = 12.0f;
        c.heat_dissipate = 6.0f;
        c.heat_limit = 120.0f;     // 10-shot burst at full ROF
        c.pilot_gunnery = 1.0f;    // q=1 -> lock in 1 s (9.17 pin)
        c.shield_capacity = 96.0;  // 12 hits at 8 J
        c.shield_regen = 6.0;
        c.hull_health = 40.0;      // 5 more hits -> offline
        c.hit_damage_J = 8.0;
        c.seat_hit_input = 100.0;  // 9.19 KO roll inputs (duel values)
        c.ko_band = 20.0;
        return c;
    };
    s.a = side("A");
    s.b = side("B");
    // TB.7.4 authoring asymmetry (usability: the duel must be WINNABLE):
    // with both sides withdrawing at 0.30 and tracks holding station, the
    // shipped FSM law (withdraw only exits when the contact leaves
    // disengage_range) stalemates at hull ~20% forever. A ("your" pilot)
    // fights to the edge; B keeps the coward threshold so the witness
    // "the pilot reacts to attrition" (9.21) stays pinned and the sheet
    // gets its "B is breaking off" beat. Authored data only - no law edit.
    s.a.withdraw_integrity = 0.05;
    // ...and A's guns run cooler (6 J/shot vs B's 12): without this, B's
    // shield REGEN (6 J/s, 9.11 law) outpaces A's heat-throttled drip
    // (~4 J/s) once the shield recharges - an unwinnable stalemate.
    // Authored balance, witnessed by hull0_b_tick in the duel test.
    s.a.heat_per_shot = 6.0f;

    // Tracks: close fast, then hold station at 280 m so the whole
    // engagement (lock, bursts, shield drain, hull, KO, withdraw) plays
    // out inside the 10 s scripted pass without kinematics deciding.
    using V = ve::core::math::dvec3;
    s.track_a.segs = {{0.0, V{-300.0, 0.0, 0.0}, V{40.0, 0.0, 0.0}},
                      {4.0, V{-140.0, 0.0, 0.0}, V{0.0, 0.0, 0.0}}};
    s.track_b.segs = {{0.0, V{300.0, 0.0, 0.0}, V{-40.0, 0.0, 0.0}},
                      {4.0, V{140.0, 0.0, 0.0}, V{0.0, 0.0, 0.0}}};
    return s;
}

}  // namespace ve::game