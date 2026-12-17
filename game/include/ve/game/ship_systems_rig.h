#pragma once
// tools-simbox SB.1 — the ship-systems rig: ONE composition that wires the
// shipped Phase-6/9 machinery (section air + breach #19, power pool +
// priority shed #19e, wiring reachability #26, rail events #28b, cargo
// spares #20a) around a cooked hull so the systems gameplay loops can be
// driven and watched, not only asserted from inside a test. The rig owns
// NO new state kinds and NO sim law: every number moves through the
// shipped primitives; this class is the game-side glue that composes them
// (game concept names live here, AGENTS rule 1 — core stays concept-free).
//
// Composition rules (authored by the setup, applied at create):
//   * attribute seed: every mount attr is aggregated (summed, fp32 per the
//     6.1 policy, mount order) under its def key; role function attrs are
//     seeded per-instance from a named source attr; seed_attrs carries
//     authored keys no component declares (pump rates, extra-system draw).
//   * instance draw keys "power.draw.<instance>" + priority keys
//     "priority.<instance>" make each pool_managed role a PowerPool system
//     with a distinct attr pair (the def's shared "power.draw" would
//     collide; pool shedding needs per-system numbers).
//   * pump gating (#19e loadout tension): when pump_pool_system names a
//     pool system that is dark, every section refill attr reads x0 (one
//     tagged modifier set, remove_modifiers_tagged on restore) — a shed
//     life-support stops pumping, dark-not-dead, zero new machinery.
//   * two-tier breach (#19c + #51b): breach(section) vents AND severs
//     exactly the wires routed through the section (cooked index), in one
//     verb. Repair resolves its facet host automatically: the FIRST facet
//     row (authored order) declaring the repair action and naming the wire.
//
// Air-graph edges are AUTHORED config (section ids + door instance ids),
// NOT cooked-geometry-derived: loaded_hull carries section names but not
// the cell boxes (see checklist "Known simplifications"). Door identity =
// loadout mount index (the doors.h convention; payload carries index+1).
//
// Determinism: create validates and fails LOUD (first error string);
// verbs apply between ticks; tick() order is fixed and documented in the
// .cpp (rebalance -> pump gating -> air.step per the 9.12 vent law). The
// hull must outlive the rig (stored by pointer, read-only).

#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ve/core/sim/breach.h"
#include "ve/core/sim/cargo.h"
#include "ve/core/sim/doors.h"
#include "ve/core/sim/effect_bus.h"
#include "ve/core/sim/loadout_load.h"
#include "ve/core/sim/power.h"
#include "ve/core/sim/stats.h"
#include "ve/core/sim/stats_pipeline.h"
#include "ve/core/sim/wiring.h"

namespace ve::game {

namespace sim = ve::core::sim;

// One air seam: two sections, sealed by a door component ('' = an open
// passage with no door, air always flows — the breach.h edge law).
struct rig_air_edge {
    std::string section_a;
    std::string section_b;
    std::string door_instance;
};

// One component the rig lights and/or sheds. function_attr is the game
// attr zeroed while dark (""= no gate function); function_seed_attr names
// the component attr whose value seeds the function base (""= seed 1.0).
struct rig_component_role {
    std::string instance_id;
    std::string function_attr;
    std::string function_seed_attr;
    bool gate_power = false;
    bool gate_signal = false;
    bool power_source = false;
    bool signal_source = false;
    bool pool_managed = false;   // participates in priority shedding
    float priority = 0.0f;       // used iff pool_managed (authored, #19e)
};

// Everything the rig needs that the cooked hull does not carry: section
// capacities/bands, the air seams, the role table, authored seed attrs.
struct rig_setup {
    std::vector<sim::section_air_setup> sections;
    std::vector<rig_air_edge> edges;
    std::vector<rig_component_role> roles;
    // attr-only pool systems (no component backing, e.g. the slice's
    // life-support draw until a component type ships): their attrs must
    // appear in seed_attrs (validated at create).
    std::vector<sim::power_system> extra_systems;
    std::vector<std::pair<std::string, double>> seed_attrs;
    std::string pump_pool_system;   // ''= pumps never shed (SB default)
    std::string supply_attr = "power.supply";    // summed across mounts
    std::string draw_attr = "power.draw";        // per-component source
    std::string repair_facet_action = "repair.target";
    std::string hold_tag = "cargo.hold";         // cargo ctor (no holds in
    std::string hold_capacity_attr = "cargo.capacity_m3";  // the sample hull;
    std::string hold_gate_prefix = "cargo.gate.";          // spares ride free)
};

// The drivable ship. Verbs fire between ticks; reads are pure.
class ship_systems_rig {
public:
    static std::expected<ship_systems_rig, std::string> create(
        const sim::loaded_hull& hull, rig_setup setup);

    // ---- verbs (deterministic; all refuse with zero state change) ----
    struct breach_result {
        bool vented = false;                 // air opened (idempotent law)
        std::vector<std::string> severed;    // wires the cooked index cuts
    };
    breach_result breach(std::string_view section, double rate_per_tick);
    bool patch(std::string_view section);
    // cut/sever one wire by id (targeted damage, no air effect).
    bool cut_wire(std::string_view wire_id);
    // Field repair (#26d): facet host auto-resolves to the first authored
    // facet naming this wire; consumes one cargo spare.
    std::expected<void, sim::wire_repair_error> repair_wire(
        std::string_view wire_id, std::string_view spare_instance_id);
    // Door flip + the #28b door_flip rail event (a = mount index + 1).
    bool set_door(std::string_view instance, bool open);
    std::expected<void, sim::cargo_error> add_spare(std::string_view instance_id,
                                                    std::string_view type_id);

    // One fixed sim tick (order documented at the definition).
    void tick();
    [[nodiscard]] std::uint64_t tick_no() const { return m_tick_no; }

    // ---- dashboard reads (all pure) ----
    [[nodiscard]] std::optional<double> air(std::string_view section) const;
    [[nodiscard]] std::vector<std::string> air_tags(std::string_view section) const;
    [[nodiscard]] std::vector<std::string> dark_set() const;
    [[nodiscard]] bool pool_lit(std::string_view system_id) const;
    [[nodiscard]] double pool_supply() const;
    [[nodiscard]] double pool_draw() const;
    // Bit-exact stats fingerprint: warms every derived read first
    // (recompute-on-read, 9.13 lesson), then folds stats_state_hash.
    [[nodiscard]] std::uint64_t state_hash();
    [[nodiscard]] std::optional<float> derived(std::string_view attr);

    // Pass-through for rail consumers and later glue (damage modifiers,
    // seat stacks): the rig never hides the shipped surfaces.
    ve::core::EffectEventBus& bus() { return m_bus; }
    ve::core::StatsSet& stats() { return *m_stats; }
    ve::core::ModifierStack& mods() { return *m_stack; }
    ve::core::StatsPipeline& pipe() { return *m_pipe; }
    sim::section_air& air_field() { return *m_air; }
    sim::WiringReach& net() { return *m_net; }
    sim::PowerPool& pool() { return *m_pool; }
    sim::CargoManifest& cargo() { return *m_cargo; }
    const sim::loaded_hull& hull() const { return *m_hull; }
    // SB.2: the console renders in this order — section ids, system ids,
    // supply attr name — so the dashboard's byte-identity rests on it.
    [[nodiscard]] const rig_setup& setup() const { return m_setup; }

private:
    ship_systems_rig() = default;
    void gate_pumps();  // pump x0 modifiers vs the pump pool system's lit set

    const sim::loaded_hull* m_hull = nullptr;
    rig_setup m_setup;
    // Construction order is load-bearing: the pipeline references the set
    // and stack; reservoirs bind to the pipeline (air_configure); pool and
    // net hold pipeline/stack pointers and are built in create() AFTER the
    // seed pass (they read base values at apply-dark time, not ctor time,
    // but their systems list must match the seeded keys).
    // Heap-indirected on purpose: the pipeline/pool/net hold POINTERS into
    // the set and stack, and create() returns the rig BY VALUE — a
    // stack-resident StatsSet would dangle the moment create() returns
    // (ASan caught exactly this on the first run).
    std::unique_ptr<ve::core::StatsSet> m_stats;
    std::unique_ptr<ve::core::ModifierStack> m_stack;
    std::unique_ptr<ve::core::StatsPipeline> m_pipe;
    std::unique_ptr<sim::section_air> m_air;
    std::unique_ptr<sim::DoorField> m_doors;
    std::unique_ptr<sim::PowerPool> m_pool;
    std::unique_ptr<sim::WiringReach> m_net;
    ve::core::EffectEventBus m_bus;
    std::unique_ptr<sim::CargoManifest> m_cargo;
    std::vector<std::string> m_refill_attrs;  // pump gating targets (config order)
    std::uint64_t m_tick_no = 0;

    // Rig-owned modifier source for pump gating; far from PowerPool
    // (0xF000...) and WiringReach (0xE000...) reserves.
    static constexpr std::uint64_t kPumpSource = 0xD000'0000'0000'0000ull;
    static constexpr std::string_view kPumpTag = "simbox.pump_dark";
};

}  // namespace ve::game
