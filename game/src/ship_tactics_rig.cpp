// TB.1 — see header. Per-tick ORDER is copied from duel_replay_hash
// (9.24) on purpose: the mockup must run the same composition the pinned
// capstone runs, so console/GUI observations speak about tested law.
#include "ve/game/ship_tactics_rig.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <string>
#include <vector>

#include "ve/core/sim/loadout.h"
#include "ve/core/sim/stats_hash.h"
#include "ve/game/role_tags.h"

namespace ve::game {
namespace {
using namespace ve::core;
using namespace ve::core::math;
using namespace ve::core::sim;

constexpr std::string_view kOffline = "ship.component.offline";
constexpr double kMuzzle = 500.0;  // m/s (9.24 fixture value)

modifier_desc mk(std::string_view attr, std::string_view id, mod_op op, float v) {
    auto m = modifier_desc{};
    m.target_attr = std::string(attr);
    m.stack_id = std::string(id);
    m.op = op;
    m.value = v;
    return m;
}
effect_desc ko_fx() {
    return effect_desc{"status.ko", {},
                       {mk("gun.aim_skill", "status.ko", mod_op::multiplier, 0.0f)}};
}
effect_desc inj_fx() {
    return effect_desc{"status.injured", {},
                       {mk("gun.aim_skill", "status.injured", mod_op::multiplier, 0.5f)}};
}

// The 9.19 minimal armed ship (same as the duel fixture): turret + fixed
// gun + pilot + gunner sockets. Composition data, not law.
Loadout armed_loadout() {
    hull_info h;
    h.class_tag = "class.shuttle";
    h.grid = grid_block{2.0, 4, 2.5, 0.05};
    h.hull_mass = 9000.0;
    std::vector<socket_desc> socks = {
        {"hp_turret", socket_category::gun_, {}, {}},
        {"hp_fixed", socket_category::gun_, {}, {}},
        {"hp_seat_pilot", socket_category::utility_, {}, {}},
        {"hp_seat_gunner", socket_category::utility_, {}, {}},
    };
    std::vector<component_type> cat = {
        {"turret.autocannon", socket_category::gun_},
        {"gun.fixed", socket_category::gun_},
        {"seat.station", socket_category::utility_},
    };
    std::vector<mount_request> mounts = {
        {"turret_1", "turret.autocannon", "hp_turret", {}, {}},
        {"gun_fixed", "gun.fixed", "hp_fixed", {}, {}},
        {"seat_pilot", "seat.station", "hp_seat_pilot", {}, {"station.pilot"}},
        {"seat_gunner", "seat.station", "hp_seat_gunner", {}, {"station.gunner"}},
    };
    auto r = Loadout::assemble(std::move(h), std::move(socks), std::move(cat),
                               std::move(mounts));
    return std::move(*r);  // bad input is an authoring bug, not runtime data
}

rail_world make_world() {
    rail_world w;
    body_def pl{};  // same 9.8-profile well the targeting duel used
    pl.surface_radius = 100.0;
    pl.well_taper_start = 200.0;
    pl.well_radius = 1000.0;
    pl.surface_g = 10.0;
    (void)w.add_body(pl);
    return w;
}

std::vector<comp_bounds> hull_at(const dvec3& c, std::uint32_t id) {
    return {comp_bounds{id, obb{c, {2.0, 2.0, 2.0}, {}}}};
}
rigid_state ship_at(const dvec3& p, const dvec3& v) {
    rigid_state s;
    s.pos = p;
    s.vel = v;
    return s;
}
}  // namespace

// ---- tac_track ----
math::dvec3 tac_track::pos(double t) const {
    const seg* s = nullptr;
    for (const auto& sg : segs)
        if (sg.t0 <= t && (!s || sg.t0 > s->t0)) s = &sg;
    return s ? s->pos0 + s->vel0 * (t - s->t0) : dvec3{};
}
math::dvec3 tac_track::vel(double t) const {
    const seg* s = nullptr;
    for (const auto& sg : segs)
        if (sg.t0 <= t && (!s || sg.t0 > s->t0)) s = &sg;
    return s ? s->vel0 : dvec3{};
}

// ---- rig ----
std::expected<ship_tactics_rig, std::string> ship_tactics_rig::create(tac_setup setup) {
    if (setup.track_a.segs.empty() || setup.track_b.segs.empty())
        return std::unexpected("tac_setup: empty track");
    if (setup.world_seed == 0)
        return std::unexpected("tac_setup: world_seed required (spread stream key)");

    ship_tactics_rig r;
    r.m_setup = std::move(setup);
    r.m_world = make_world();

    auto init_side = [&](side_state& s, const tac_side_setup& cfg, bool is_a) -> bool {
        s.st = std::make_unique<StatsSet>();
        s.ms = std::make_unique<ModifierStack>();
        s.st->set_base("weapon.rof", cfg.rof);
        s.st->set_base("weapon.spread", cfg.spread);
        s.st->set_base("weapon.heat_per_shot", cfg.heat_per_shot);
        s.st->set_base("weapon.heat_dissipate", cfg.heat_dissipate);
        s.st->set_base("weapon.heat_limit", cfg.heat_limit);
        s.st->set_base("pilot.gunnery", cfg.pilot_gunnery);
        s.st->set_base("shield.capacity", static_cast<float>(cfg.shield_capacity));
        s.st->set_base("shield.regen", static_cast<float>(cfg.shield_regen));
        s.sp = std::make_unique<StatsPipeline>(*s.st, *s.ms);
        s.fire_order = is_a ? r.m_setup.fire_a : r.m_setup.fire_b;
        s.assist = is_a ? r.m_setup.assist_a : r.m_setup.assist_b;

        std::vector<std::string> roles{kPhase5_role_tags.begin(),
                                       kPhase5_role_tags.end()};
        s.occ = std::make_unique<Occupancy>(armed_loadout(), std::move(roles));
        s.link = std::make_unique<SeatLink>(*s.occ, *s.ms);
        s.link->add_affordance(
            {"station.gunner",
             {mk("gun.aim_skill", "seat.grant", mod_op::multiplier, 1.0f)}, {}});
        s.ostack = std::make_unique<ModifierStack>();
        s.gunner_id = is_a ? 0x201ull : 0x202ull;
        if (r.m_setup.man_gunner &&
            !s.link->sit(s.gunner_id, "seat_gunner", *s.ostack).has_value())
            return false;

        // component ids: stream keys for the spread RNG (distinct per side)
        s.fixed_comp = is_a ? 71 : 81;
        s.turret_comp = is_a ? 72 : 82;
        gun_attrs ga{"weapon.rof",   "weapon.spread",  "weapon.heat_limit",
                     "weapon.heat_per_shot", "weapon.heat_dissipate",
                     "gun.overheat"};
        auto g1 = std::make_unique<gun_slot>();
        g1->component = s.fixed_comp;  // gunner_seat empty: fixed (pilot-op)
        gun_configure(*g1, *s.sp, ga);
        auto g2 = std::make_unique<gun_slot>();
        g2->component = s.turret_comp;
        g2->gunner_seat = "seat_gunner";  // crew-gated turret (9.19)
        gun_configure(*g2, *s.sp, ga);
        s.guns.push_back(std::move(g1));
        s.guns.push_back(std::move(g2));

        s.sink = std::make_unique<damage_sink>();
        sink_configure_shield(*s.sink, *s.sp,
            {"shield.regen", "shield.capacity",
             {reservoir_band{0.0, "shield.down", band_dir::at_or_below}}});
        if (!sink_add_component(*s.sink, "hull", cfg.hull_health, kOffline))
            return false;

        s.tc = targeting_computer{s.turret_comp, s.sp.get(), "pilot.gunnery", -1};
        s.wiring = std::make_unique<WiringReach>(*s.sp, *s.ms,
                                                 std::vector<wire_entry>{},
                                                 std::vector<wired_component>{});
        return true;
    };
    if (!init_side(r.m_a, r.m_setup.a, true) || !init_side(r.m_b, r.m_setup.b, false))
        return std::unexpected("tac_setup: spine composition refused");
    targeting_engage(r.m_a.tc, 0);
    targeting_engage(r.m_b.tc, 0);
    return r;
}

bool ship_tactics_rig::gunner_present(const side_state& s) {
    return s.occ->occupant_at("seat_gunner").has_value();
}

void ship_tactics_rig::set_assist(bool side_a, bool on) {
    auto& s = side(side_a);
    if (on && !s.assist)  // rising edge restarts the lock clock (9.17)
        targeting_engage(s.tc, static_cast<tick_t>(m_tick));
    s.assist = on;
}

ship_tactics_rig::man_out ship_tactics_rig::man_gunner(bool side_a) {
    auto& s = side(side_a);
    if (gunner_present(s)) return man_out::already_manned;
    if (s.gunner_ko) return man_out::ko_locked;  // medbay law is Phase 11
    if (!s.link->sit(s.gunner_id, "seat_gunner", *s.ostack).has_value())
        return man_out::already_manned;  // spine refused: composition detail
    return man_out::ok;
}

void ship_tactics_rig::deman_gunner(bool side_a) {
    auto& s = side(side_a);
    if (gunner_present(s)) (void)s.link->stand(s.gunner_id, "seat_gunner", *s.ostack);
}

void ship_tactics_rig::tick() {
    const auto t = static_cast<tick_t>(m_tick);
    const double tt = static_cast<double>(m_tick) / kSim_tick_hz;
    const dvec3 pA = m_setup.track_a.pos(tt), vA = m_setup.track_a.vel(tt);
    const dvec3 pB = m_setup.track_b.pos(tt), vB = m_setup.track_b.vel(tt);
    m_prev_slant = m_slant;
    m_slant = length(pA - pB);
    m_closure = m_prev_slant < 0.0 ? 0.0 : (m_slant - m_prev_slant) * kSim_tick_hz;

    // ---- pilot FSMs (9.21): intent only; integrity from each sink ----
    auto integrity = [&](const side_state& s, const tac_side_setup& cfg) {
        double hp = cfg.hull_health;
        for (const auto& c : s.sink->comps) hp = c->hp.value();
        return std::max(0.0, hp / cfg.hull_health);
    };
    const double int_a = integrity(m_a, m_setup.a), int_b = integrity(m_b, m_setup.b);
    const ai_pilot_attrs attrs_a{m_setup.a.engage_range, m_setup.a.disengage_range,
                                 m_setup.a.withdraw_integrity, m_setup.a.aggression};
    const ai_pilot_attrs attrs_b{m_setup.b.engage_range, m_setup.b.disengage_range,
                                 m_setup.b.withdraw_integrity, m_setup.b.aggression};
    m_a.fsm = ai_next_state(m_a.fsm, m_slant, true, int_a, attrs_a);
    m_b.fsm = ai_next_state(m_b.fsm, m_slant, true, int_b, attrs_b);

    // ---- fire gates: human order AND FSM intent AND (assist) lock ----
    auto fire = [&](side_state& me, std::vector<projectile>& ps,
                    const dvec3& pM, const dvec3& vM, const dvec3& pF,
                    const dvec3& vF) {
        const auto intent = ai_intent_of(me.fsm);
        if (!me.fire_order || !intent.weapons_free) return;
        const bool lock = me.assist && targeting_lock_ready(me.tc, t);
        if (!lock) return;
        const auto sol = targeting_solution(me.tc, {pM, vM, pF, vF, kMuzzle},
                                            m_world, t, 240);
        if (!sol) return;
        for (auto& g : me.guns) {
            if (const auto fr = gun_try_fire(*g, sol->aim_dir, t,
                                             m_setup.world_seed, me.occ.get()))
                ps.push_back(*spawn_projectile(ship_at(pM, vM), fr->aim,
                                               kMuzzle, t, 180, -1));
        }
    };
    fire(m_a, m_proj_a, pA, vA, pB, vB);
    fire(m_b, m_proj_b, pB, vB, pA, vA);

    // ---- projectiles fly; hits -> shield/hull sink + gunner KO roll ----
    auto fly = [&](side_state& foe, std::vector<projectile>& ps, const dvec3& pFoe,
                   std::uint32_t foe_comp, const tac_side_setup& foe_cfg,
                   std::uint64_t station_key_base) {
        std::vector<std::size_t> dead;
        for (std::size_t i = 0; i < ps.size(); ++i) {
            const auto res = projectile_step(m_world, ps[i], t, 1,
                                             hull_at(pFoe, foe_comp));
            if (res.life == projectile_life::struck) {
                const auto e = sink_apply_hit(*foe.sink, foe.wiring.get(), "hull",
                                              foe_cfg.hit_damage_J);
                // KO witness for the view only: station_hit drops the seat
                // on a KO roll (9.19). Presence is sampled BEFORE the roll:
                // a hit that hits an already-empty seat is NOT a KO.
                const bool was_manned = gunner_present(foe);
                if (e.has_value())
                    (void)foe.link->station_hit(
                        "seat_gunner", m_setup.world_seed, t, foe_cfg.seat_hit_input,
                        foe_cfg.ko_band, 10.0, ko_fx(), inj_fx(),
                        station_key_base + static_cast<std::uint64_t>(t),
                        *foe.ostack);
                if (!foe.gunner_ko && was_manned && e.has_value() &&
                    !gunner_present(foe))
                    foe.gunner_ko = true;
                dead.push_back(i);
            } else if (res.life != projectile_life::alive) {
                dead.push_back(i);
            }
        }
        std::sort(dead.begin(), dead.end());
        dead.erase(std::unique(dead.begin(), dead.end()), dead.end());
        for (std::size_t k = dead.size(); k-- > 0;)
            ps.erase(ps.begin() + static_cast<std::ptrdiff_t>(k));
    };
    fly(m_b, m_proj_a, pB, m_b.turret_comp, m_setup.b, 9000u);
    fly(m_a, m_proj_b, pA, m_a.turret_comp, m_setup.a, 7000u);

    // ---- world bit state -> hash stream (9.24 fields + our additions:
    // shield/hull/heat/seats so console tampering is detectable) ----
    for (const dvec3* p : {&pA, &pB})
        for (const double c : {p->x, p->y, p->z})
            m_hash.mix_u64(std::bit_cast<std::uint64_t>(c));
    for (const auto& pr : m_proj_a)
        for (const double c : {pr.state.pos.x, pr.state.pos.y, pr.state.pos.z})
            m_hash.mix_u64(std::bit_cast<std::uint64_t>(c));
    for (const auto& pr : m_proj_b)
        for (const double c : {pr.state.pos.x, pr.state.pos.y, pr.state.pos.z})
            m_hash.mix_u64(std::bit_cast<std::uint64_t>(c));
    auto mix_side = [&](side_state& s) {
        for (const auto& g : s.guns) {
            m_hash.mix_u64(g->shots);
            m_hash.mix_u64(std::bit_cast<std::uint64_t>(g->heat.value()));
        }
        m_hash.mix_u64(std::bit_cast<std::uint64_t>(s.sink->shield.value()));
        m_hash.mix_u64(stats_state_hash(*s.st));
        m_hash.mix_u64(gunner_present(s) ? 1u : 0u);
        m_hash.mix_u64(static_cast<std::uint64_t>(s.fsm));
    };
    mix_side(m_a);
    mix_side(m_b);
    ++m_tick;
}

ship_tactics_rig::view ship_tactics_rig::snap() const {
    const auto t = static_cast<tick_t>(m_tick);
    view v;
    v.tick_no = m_tick;
    v.slant = m_slant;
    v.closure = m_closure;
    v.proj_a = m_proj_a.size();
    v.proj_b = m_proj_b.size();
    // ranges are pure reads of live projectile state vs scripted tracks
    const double tt = static_cast<double>(m_tick) * kSim_dt;
    const dvec3 pA = m_setup.track_a.pos(tt), pB = m_setup.track_b.pos(tt);
    for (const auto& pr : m_proj_a) v.proj_a_r.push_back(length(pr.state.pos - pB));
    for (const auto& pr : m_proj_b) v.proj_b_r.push_back(length(pr.state.pos - pA));
    auto fill = [&](side_view& sv, const side_state& s, const tac_side_setup& cfg) {
        sv.id = cfg.id;
        sv.fsm = static_cast<int>(s.fsm);
        sv.lock_ready = s.assist && targeting_lock_ready(s.tc, t);
        sv.fire_order = s.fire_order;
        sv.assist = s.assist;
        sv.shield = s.sink->shield.value();
        sv.shield_cap = cfg.shield_capacity;
        sv.hull = cfg.hull_health;
        for (const auto& c : s.sink->comps) sv.hull = c->hp.value();
        sv.hull_max = cfg.hull_health;
        sv.gunner_manned = gunner_present(s);
        sv.gunner_ko = s.gunner_ko;
        for (const auto& g : s.guns) {
            gun_view gv;
            gv.name = g->gunner_seat.empty() ? "fixed" : "turret";
            gv.manned = g->gunner_seat.empty()
                            ? true
                            : s.occ->occupant_at(g->gunner_seat).has_value();
            gv.assist_on = s.assist;
            gv.shots = g->shots;
            gv.heat = g->heat.value();
            gv.heat_limit = s.sp->derived("weapon.heat_limit").value_or(0.0f);
            gv.overheated = gv.heat_limit > 0.0 && gv.heat >= gv.heat_limit;
            sv.guns.push_back(std::move(gv));
        }
    };
    fill(v.a, m_a, m_setup.a);
    fill(v.b, m_b, m_setup.b);
    return v;
}

}  // namespace ve::game