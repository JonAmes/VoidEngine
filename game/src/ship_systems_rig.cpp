// tools-simbox SB.1 — see ship_systems_rig.h for the composition law.
// This file owns only the deterministic ORDER of composition and of one
// tick; every state transition is the shipped machinery's own.
#include "ve/game/ship_systems_rig.h"

#include <cmath>

#include "ve/core/sim/stats_hash.h"
#include <map>  // section-name -> index at configure only (not sim iteration;
               // the resolved edge vectors are ordered by authored config)

namespace ve::game {

using ve::core::mod_op;
using ve::core::mod_add_result;
using ve::core::modifier_desc;
using ve::core::rail_kind;
using ve::core::stack_policy;
using ve::core::sim::air_edge;
using ve::core::sim::section_air_setup;
using ve::core::sim::power_system;
using ve::core::sim::wire_repair_error;
using ve::core::stats_state_hash;
using ve::core::sim::wired_component;

std::expected<ship_systems_rig, std::string> ship_systems_rig::create(
    const sim::loaded_hull& hull, rig_setup setup) {
    ship_systems_rig r;
    r.m_hull = &hull;
    r.m_setup = setup;
    r.m_stats = std::make_unique<ve::core::StatsSet>();
    r.m_stack = std::make_unique<ve::core::ModifierStack>();

    // ---- validate the authored side against the cooked side (fail loud) ----
    std::map<std::string, std::uint32_t> sec_index;
    for (const auto& s : setup.sections) {
        if (!sec_index.emplace(s.section_id, static_cast<std::uint32_t>(sec_index.size()))
                  .second)
            return std::unexpected("rig: duplicate section '" + s.section_id + "'");
    }
    std::vector<air_edge> edges;
    for (const auto& e : setup.edges) {
        auto a = sec_index.find(e.section_a);
        auto b = sec_index.find(e.section_b);
        if (a == sec_index.end() || b == sec_index.end())
            return std::unexpected("rig: edge section unknown ('" + e.section_a +
                                   "', '" + e.section_b + "')");
        std::optional<std::uint32_t> door;
        if (!e.door_instance.empty()) {
            const auto& mounts = hull.loadout.mounts();
            bool found = false;
            for (std::size_t i = 0; i < mounts.size(); ++i) {
                if (mounts[i].instance_id == e.door_instance) {
                    door = static_cast<std::uint32_t>(i);
                    found = true;
                    break;
                }
            }
            if (!found)
                return std::unexpected("rig: door instance not mounted: '" +
                                       e.door_instance + "'");
        }
        edges.push_back(air_edge{a->second, b->second, door});
    }

    // ---- seed pass 1: aggregate every mount attr (sum, fp32 policy 6.1,
    // mount order = deterministic accumulation order) ----
    for (const auto& mc : hull.loadout.mounts()) {
        for (const auto& ap : mc.attrs) {
            const double sum = r.m_stats->has(ap.key) ? static_cast<double>(*r.m_stats->base(ap.key)) + ap.value
                                                     : ap.value;
            r.m_stats->set_base(ap.key, static_cast<float>(sum));
        }
    }
    // ---- seed pass 2: authored attrs no component declares ----
    for (const auto& [k, v] : setup.seed_attrs) {
        if (!std::isfinite(v))
            return std::unexpected("rig: seed attr non-finite: '" + k + "'");
        r.m_stats->set_base(k, static_cast<float>(v));
    }

    // ---- role pass: per-instance pool keys + wiring roles (config order) ----
    std::vector<power_system> systems = setup.extra_systems;
    std::vector<wired_component> comps;
    std::vector<std::pair<std::string, std::string>> role_mounts;  // ref, socket
    for (const auto& role : setup.roles) {
        const auto* mc = hull.loadout.mount(role.instance_id);
        if (!mc)
            return std::unexpected("rig: role instance not mounted: '" +
                                   role.instance_id + "'");
        if (comps.size() > 0) {
            for (const auto& c : comps)
                if (c.ref == role.instance_id)
                    return std::unexpected("rig: duplicate role for '" +
                                           role.instance_id + "'");
        }
        if (!role.function_attr.empty()) {
            // Seed the function base from the component's own attr (its
            // per-part number, not the aggregate): fail-open 1.0 when the
            // seed attr is absent, mirroring the reservoir flow law.
            const auto v = hull.loadout.attr(*mc, role.function_seed_attr);
            r.m_stats->set_base(role.function_attr,
                               role.function_seed_attr.empty()
                                   ? 1.0f
                                   : static_cast<float>(v.value_or(1.0)));
        }
        std::string draw_key, fn_key = role.function_attr;
        if (role.pool_managed) {
            draw_key = setup.draw_attr + "." + role.instance_id;
            const auto d = hull.loadout.attr(*mc, setup.draw_attr);
            r.m_stats->set_base(draw_key, static_cast<float>(d.value_or(0.0)));
            if (fn_key.empty()) {  // pool sheds need a fn attr to zero
                fn_key = "func." + role.instance_id;
                r.m_stats->set_base(fn_key, 1.0f);
            }
            r.m_stats->set_base("priority." + role.instance_id, role.priority);
            systems.push_back(power_system{role.instance_id, draw_key, fn_key,
                                           "priority." + role.instance_id});
        }
        comps.push_back(wired_component{role.instance_id, role.function_attr,
                                        role.pool_managed ? draw_key : std::string{},
                                        role.gate_power, role.gate_signal,
                                        role.power_source, role.signal_source});
        role_mounts.emplace_back(role.instance_id, mc->socket_id);
    }
    for (const auto& sys : systems) {
        for (const char* k : {sys.draw_attr.c_str(), sys.function_attr.c_str(),
                              sys.priority_attr.c_str()}) {
            if (!r.m_stats->has(k))
                return std::unexpected("rig: system '" + sys.id +
                                       "' attr not seeded: '" + k + "'");
        }
    }

    // ---- compose the shipped machinery ----
    r.m_pipe = std::make_unique<ve::core::StatsPipeline>(*r.m_stats, *r.m_stack);
    r.m_air = std::make_unique<sim::section_air>();
    if (!sim::air_configure(*r.m_air, setup.sections, edges, *r.m_pipe))
        return std::unexpected("rig: air_configure refused (bad section authoring)");
    r.m_doors = std::make_unique<sim::DoorField>(hull.loadout.mounts().size());
    r.m_pool = std::make_unique<sim::PowerPool>(*r.m_pipe, *r.m_stack,
                                                setup.supply_attr, std::move(systems));
    r.m_net = std::make_unique<sim::WiringReach>(*r.m_pipe, *r.m_stack,
                                                 hull.wires, std::move(comps));
    for (const auto& [ref, sock] : role_mounts) {
        // #46a attach bond: the wire table names hardpoint sockets, so the
        // mount hop is what lights the part bolted there (9.13 law).
        if (!r.m_net->mount(ref, sock))
            return std::unexpected("rig: net mount refused for '" + ref + "'");
    }
    r.m_cargo = std::make_unique<sim::CargoManifest>(
        hull.loadout, setup.hold_tag, setup.hold_capacity_attr, setup.hold_gate_prefix);
    for (const auto& s : setup.sections)
        if (!s.refill_attr.empty()) r.m_refill_attrs.push_back(s.refill_attr);
    return r;
}

// One fixed tick. Order (deterministic, load-bearing):
//   1. bus tick stamp,
//   2. pool rebalance (idempotent; sheds/restores ride current attrs),
//   3. pump gating against the FRESH lit set (a life-support shed takes
//      effect in the SAME tick it sheds),
//   4. air.step: reservoirs integrate (pumps gated), then each open
//      breach drains its reachable region — the 9.12 vent law.
void ship_systems_rig::tick() {
    m_bus.begin_tick(m_tick_no);
    m_pool->rebalance();
    gate_pumps();
    m_air->step(*m_doors);
    ++m_tick_no;
}

void ship_systems_rig::gate_pumps() {
    if (m_setup.pump_pool_system.empty() || m_refill_attrs.empty()) return;
    if (m_pool->lit(m_setup.pump_pool_system)) {
        m_stack->remove_modifiers_tagged(kPumpTag);
        return;
    }
    m_stack->add_source(kPumpSource);  // dup = no-op
    for (const auto& attr : m_refill_attrs) {
        auto md = modifier_desc{};
        md.target_attr = attr;
        md.stack_id = std::string(kPumpTag);
        md.op = mod_op::multiplier;
        md.value = 0.0f;
        md.policy = stack_policy::exclusive;  // repeat ticks = rejected, idempotent
        md.tags = {std::string(kPumpTag)};
        const auto res = m_stack->add_modifier(kPumpSource, md);
        if (res != mod_add_result::added && res != mod_add_result::rejected_exclusive)
            return;  // impossible for well-formed keys; refuse loudly by omission
    }
}

ship_systems_rig::breach_result ship_systems_rig::breach(
    std::string_view section, double rate_per_tick) {
    breach_result out;
    out.vented = m_air->breach_open(section, rate_per_tick);
    // #51b: a hull hit on a sectioned wall severs exactly the wires routed
    // through it (cooked index), cascading through the shipped flood.
    out.severed = sim::sever_wires_in_section(*m_net, *m_hull, section);
    return out;
}

bool ship_systems_rig::patch(std::string_view section) {
    return m_air->breach_patch(section);
}

bool ship_systems_rig::cut_wire(std::string_view wire_id) {
    return m_net->sever_wire(wire_id);
}

std::expected<void, wire_repair_error> ship_systems_rig::repair_wire(
    std::string_view wire_id, std::string_view spare_instance_id) {
    // #28a + #26d: the repair happens at a facet that names this wire;
    // first facet row in authored order wins (deterministic tie law).
    for (const auto& cf : m_hull->facets) {
        for (const auto& f : cf.facets) {
            if (f.action == m_setup.repair_facet_action && f.target == wire_id) {
                return sim::repair_wire_at_facet(
                    *m_net, *m_cargo, *m_hull, m_setup.repair_facet_action,
                    cf.instance_id, wire_id, spare_instance_id);
            }
        }
    }
    return std::unexpected(wire_repair_error::no_facet);
}

bool ship_systems_rig::set_door(std::string_view instance, bool open) {
    const auto& mounts = m_hull->loadout.mounts();
    for (std::size_t i = 0; i < mounts.size(); ++i) {
        if (mounts[i].instance_id == instance) {
            m_doors->set_open(static_cast<std::uint32_t>(i), open);
            // door_flip rail (#28b): index + 1 payload convention (seat-link).
            m_bus.emit(rail_kind::door_flip, i + 1, open ? 1u : 0u);
            return true;
        }
    }
    return false;
}

std::expected<void, sim::cargo_error> ship_systems_rig::add_spare(
    std::string_view instance_id, std::string_view type_id) {
    return m_cargo->add_spare(instance_id, type_id);
}

std::optional<double> ship_systems_rig::air(std::string_view section) const {
    const auto* res = m_air->air(section);
    return res ? std::optional<double>(res->value()) : std::nullopt;
}

std::vector<std::string> ship_systems_rig::air_tags(std::string_view section) const {
    const auto* tags = m_air->section_tags(section);
    return tags ? tags->tags() : std::vector<std::string>{};
}

std::vector<std::string> ship_systems_rig::dark_set() const {
    return m_net->dark_set();
}

bool ship_systems_rig::pool_lit(std::string_view system_id) const {
    return m_pool->lit(system_id);
}

double ship_systems_rig::pool_supply() const { return m_pool->supply(); }
double ship_systems_rig::pool_draw() const { return m_pool->total_draw(); }

std::optional<float> ship_systems_rig::derived(std::string_view attr) {
    return m_pipe->derived(attr);
}

std::uint64_t ship_systems_rig::state_hash() {
    // Warm every derived read first: recompute-on-read means an unwarmed
    // attr's stored bits may lag its modifiers (9.13 lesson) — the hash
    // must fingerprint what the sim actually sees, entry order stable.
    for (const auto& e : m_stats->entries()) (void)m_pipe->derived(e.key);
    return stats_state_hash(*m_stats);
}

}  // namespace ve::game
