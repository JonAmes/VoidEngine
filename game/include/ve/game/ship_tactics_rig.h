#pragma once
// TB.1 — composed tactical duel rig over the SHIPPED Phase 9 spine
// (sidecar tools-tacbox; the law lives in core/, this file only composes:
// occupancy/seat link 9.19, gun cycle 9.10, targeting 9.17, projectiles
// 9.8, damage sink + shield pool 9.11, hull component health + offline
// band, FSM pilots 9.21 - same members, same per-tick order, as pinned
// by duel_replay_hash 9.24). Human inputs are GATES, never new state
// kinds: fire order (fire|hold), assist toggle (lock gate), and
// man/demane of gunner seats (the crew gate itself).
//
// Tracks are SCRIPTED (9.24 doctrine: kinematics are not the subject;
// every sim decision - FSM, lock, spread, hits, KO, withdraw, shield,
// overheat - is spine output). Determinism rides the same fixed-tick
// law; state_hash() accumulates the same bit state as the duel test.
#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <vector>

#include "ve/core/fnv.h"
#include "ve/core/math/vec.h"
#include "ve/core/sim/damage.h"
#include "ve/core/sim/gun.h"
#include "ve/core/sim/loadout.h"
#include "ve/core/sim/occupancy.h"
#include "ve/core/sim/projectile.h"
#include "ve/core/sim/rails.h"
#include "ve/core/sim/seat_link.h"
#include "ve/core/sim/stats.h"
#include "ve/core/sim/stats_pipeline.h"
#include "ve/core/sim/targeting.h"
#include "ve/core/sim/wiring.h"

#include "ve/game/ai_pilot.h"

namespace ve::game {

namespace sim = ve::core::sim;

// One authored side of the duel. Values are game-side numbers (like the
// 9.24 fixture's kMuzzle/kHitJ): the rig owns no law, only these knobs.
struct tac_side_setup {
    std::string id = "A";
    // FSM pilot attrs (9.21)
    double engage_range = 4000.0, disengage_range = 6000.0;
    double withdraw_integrity = 0.30, aggression = 0.5;
    // authored stats (base attrs)
    float rof = 5.0f;             // 1/s
    float spread = 0.004f;        // rad cone half-angle
    float heat_per_shot = 40.0f;  // J
    float heat_dissipate = 15.0f; // J/s
    float heat_limit = 300.0f;    // J (overheat band)
    float pilot_gunnery = 1.0f;   // assist quality q (1 -> 1 s lock)
    double shield_capacity = 300.0;   // J pool
    double shield_regen = 6.0;        // J/s
    double hull_health = 40.0;        // J on the "hull" component
    double hit_damage_J = 8.0;        // per projectile hit
    double seat_hit_input = 100.0;    // 9.19 station-hit input
    double ko_band = 20.0;            // KO roll band edge
};

// Scripted track: piecewise-linear segments {t0 [s], pos0, vel0};
// pos(t) = pos0 + vel0 * (t - t0) on the segment starting at the largest
// t0 <= t. Deterministic pure functions of t (9.24's pos_a/pos_b shape).
struct tac_track {
    struct seg { double t0; ve::core::math::dvec3 pos0, vel0; };
    std::vector<seg> segs;
    ve::core::math::dvec3 pos(double t) const;
    ve::core::math::dvec3 vel(double t) const;
};

struct tac_setup {
    std::uint64_t world_seed = 0;
    tac_side_setup a, b;
    tac_track track_a, track_b;
    // initial human gates (console verbs change them later)
    bool fire_a = true, fire_b = true;
    bool assist_a = true, assist_b = true;
    bool man_gunner = true;  // both sides' turret seats manned at spawn
};

class ship_tactics_rig {
public:
    static std::expected<ship_tactics_rig, std::string> create(tac_setup setup);

    ship_tactics_rig(ship_tactics_rig&&) = default;  // ref-holders are all
    ship_tactics_rig& operator=(ship_tactics_rig&&) = default;  // heap-held

    // One fixed sim tick of the whole duel (order copied from 9.24:
    // FSMs -> fire gates -> projectile flight -> hits/sink/KO -> hash).
    void tick();

    // ---- human gates (take effect at the next tick) ----
    void set_fire(bool side_a, bool on) { side(side_a).fire_order = on; }
    void set_assist(bool side_a, bool on);
    // man/unman the gunner seat. man refuses while the authored gunner is
    // KO'd: recovery is MEDBAY law (Phase 11) - faking it here would put
    // an affordance the shipped law refuses onto the sheet (SB.8 lesson).
    enum class man_out : std::uint8_t { ok, already_manned, ko_locked };
    man_out man_gunner(bool side_a);
    void deman_gunner(bool side_a);  // stand them (no-op if absent)

    // ---- read view for console/GUI (rendering data, not new state) ----
    struct gun_view {
        std::string name;
        bool manned = false;   // fixed mounts: always true (pilot-op)
        bool assist_on = false;
        std::uint64_t shots = 0;
        double heat = 0.0, heat_limit = 0.0;
        bool overheated = false;
    };
    struct side_view {
        std::string id;
        int fsm = 0;             // ai_state as int
        bool lock_ready = false;
        bool fire_order = false, assist = false;
        double shield = 0.0, shield_cap = 0.0;
        double hull = 0.0, hull_max = 0.0;
        bool gunner_manned = false, gunner_ko = false;
        std::vector<gun_view> guns;
    };
    struct view {
        std::uint64_t tick_no = 0;
        double slant = 0.0, closure = 0.0;
        std::size_t proj_a = 0, proj_b = 0;
        // TB.9.4 telemetry: each fired round's current slant range to ITS
        // target (read-only dashboard fact; hash does NOT mix view data).
        std::vector<double> proj_a_r, proj_b_r;
        side_view a, b;
    };
    [[nodiscard]] view snap() const;

    [[nodiscard]] std::uint64_t state_hash() const { return m_hash.value(); }
    [[nodiscard]] std::uint64_t tick_no() const { return m_tick; }
    [[nodiscard]] const tac_setup& setup() const { return m_setup; }

private:
    ship_tactics_rig() = default;

    // One ship's spine members. Every reference-holding or self-
    // referencing type is heap-held (gun.h "store in place"; damage_sink,
    // StatsPipeline, SeatLink, component_hp all alias their own parts):
    // create() returns the rig BY VALUE, so no member may dangle on move.
    struct side_state {
        std::unique_ptr<core::StatsSet> st;
        std::unique_ptr<core::ModifierStack> ms;
        std::unique_ptr<core::StatsPipeline> sp;
        std::unique_ptr<sim::Occupancy> occ;
        std::unique_ptr<sim::SeatLink> link;
        std::unique_ptr<core::ModifierStack> ostack;  // occupant-granted stacks
        std::vector<std::unique_ptr<sim::gun_slot>> guns;
        std::unique_ptr<sim::damage_sink> sink;
        sim::targeting_computer tc;                   // pipe ptr -> heap sp
        std::unique_ptr<sim::WiringReach> wiring;
        bool fire_order = true, assist = true;
        bool gunner_ko = false;
        std::uint64_t gunner_id = 0;
        ai_state fsm = ai_state::patrol;
        std::int32_t fixed_comp = -1, turret_comp = -1;
    };
    side_state& side(bool a) { return a ? m_a : m_b; }
    const side_state& side(bool a) const { return a ? m_a : m_b; }
    static bool gunner_present(const side_state& s);

    tac_setup m_setup;
    side_state m_a, m_b;
    std::vector<sim::projectile> m_proj_a, m_proj_b;
    sim::rail_world m_world;
    std::uint64_t m_tick = 0;
    double m_prev_slant = -1.0, m_slant = 0.0, m_closure = 0.0;
    core::Fnv1a64 m_hash;
};

}  // namespace ve::game