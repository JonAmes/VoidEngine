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

#include "ve/game/sample_ship_setup.h"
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

// Authored ship config shared by every case: now a thin call into the
// game-side sample_ship_setup.h (SB.3 shares the SAME authored numbers, so
// the host's replay-hash self-check speaks about the ship these pins
// assert). Case 2 (ship_rig_shed_and_dark) overrides the life-support
// (draw, priority) seed pair after this to author the shed path.
inline rig_setup make_setup() { return ve::game::sample_rig_setup(); }

}  // namespace ve_test::shipfixture
