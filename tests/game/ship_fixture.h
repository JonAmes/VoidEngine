#pragma once
// tools-simbox test fixture (SB.1/SB.2): cook+load the sample hull exactly
// like the 9.13 fixture and hand out the AUTHORED rig config. Lives in a
// header because both simbox test translation units (and only those) need
// the identical fixture — same assets 9.13 pins, so the wire table /
// sections / facets pinned in tests are the ones 9.13 pins.
#include <doctest/doctest.h>

#include <filesystem>
#include <string>

#include "../ve_test_portability.h"  // getpid

#include <ve/cook/cook.h>
#include <ve/core/cooked.h>

#include "ve/game/ship_systems_rig.h"

#ifndef VE_SOURCE_DIR
#error "VE_SOURCE_DIR must be defined by CMake"
#endif

namespace ve_test::shipfixture {

using ve::game::rig_component_role;
using ve::game::rig_setup;
using ve::game::ship_systems_rig;

inline std::string tmp_root(const std::string& name) {
    auto p = std::filesystem::temp_directory_path() /
             (std::string("ve_simbox_") + name + "_" +
              std::to_string(ve_test::pid()));
    std::filesystem::remove_all(p);
    std::filesystem::create_directories(p);
    return p.string();
}

inline ve::core::sim::loaded_hull cook_and_load(const std::string& tag) {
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
    ve::core::cooked::Unit def0, sock;
    REQUIRE(ve::cook::read_unit_file(out + "/units/defs/test_ship.def.toml.ck", def0, &err));
    REQUIRE(ve::cook::read_unit_file(out + "/units/samples/test_ship.glb.sock.ck", sock, &err));
    auto loaded = ve::core::sim::load_hull_loadout(def0, sock, 0xA5EEDULL);
    REQUIRE_MESSAGE(loaded.has_value(), loaded.error());
    return *loaded;
}

// Authored ship config shared by every case. Bands (game vocabulary —
// core never names "atmo"): low at <= 40, empty at <= 0. Pump 1.875/s;
// capacity 100 per section. Life support starts highest-priority (never
// sheds in cases 1/3); case 2 overrides its seed pair to author the shed.
inline rig_setup make_setup() {
    using namespace ve::core;
    using namespace ve::core::sim;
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

}  // namespace ve_test::shipfixture
