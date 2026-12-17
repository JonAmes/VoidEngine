# tests/ — doctest suites, per-module (Tier 1 here; gfx Tier 2 + xr_mock Tier 3
# suites arrive with their phases). ctest must stay green with no $DISPLAY.
# The doctest FetchContent lives in the top-level CMakeLists (hoisted there in
# 7.16.2 so tools/ve_demo can link the header-only target); it is available
# here by the time this file runs.
# doctest 2.4.11 specializes std::tuple, which VS 18's STL now flags (C5285:
# forbidden by N5014). Third-party code never governs our warning wall
# (docs/CHEATS.md) — the suppression is scoped to the doctest interface target,
# so it lands only on TUs that include that header, and /W4 /WX still apply to
# everything of ours. Pinned tag stays as-is: bumping doctest is its own decision.
if(MSVC)
    # doctest::doctest is an ALIAS; flags have to go on the real target (same
    # alias-vs-real rule as TracyClient in the top-level CMakeLists).
    target_compile_options(doctest INTERFACE /wd5285)
    # MSVC 14.51 moved string_view's operator<< into __msvc_string_view.hpp,
    # which needs the *complete* std::basic_ostream. doctest 2.4.11's default
    # mode forward-declares it instead (UB per the standard), so any test TU
    # that includes <string> without <ostream> fails to compile (badbit /
    # undefined-type errors in test_occupancy.cpp were the first casualty).
    # DOCTEST_CONFIG_USE_STD_HEADERS is doctest's supported switch to include
    # the real std headers; scoped to MSVC so the Linux gate is untouched.
    target_compile_definitions(doctest INTERFACE DOCTEST_CONFIG_USE_STD_HEADERS)
endif()

add_executable(engine_tests
    core/test_smoke.cpp
    core/test_log.cpp
    core/test_assert.cpp
    core/test_profile.cpp
    core/test_math_base.cpp
    core/test_math_vec.cpp
    core/test_math_dvec3.cpp
    core/test_math_mat4.cpp
    core/test_math_quat.cpp
    core/test_math_dquat.cpp
    core/test_sim_rails.cpp
    core/test_sim_spin.cpp
    core/test_terrain_sampler.cpp
    core/test_terrain_stamps.cpp
    core/test_terrain_streaming.cpp
    core/test_swept_contact.cpp
    core/test_weapon_laser.cpp
    core/test_projectile.cpp
    core/test_gun_cycle.cpp
    core/test_damage_pipeline.cpp
    core/test_breach_venting.cpp
    core/test_wire_sever_cascade.cpp
    core/test_hull_breach.cpp
    core/test_combat_repair_roundtrip.cpp
    core/test_contact_map.cpp
    core/test_targeting.cpp
  core/test_turret_seat.cpp
    core/test_ecs.cpp
    core/test_sim_aero.cpp
    core/test_aero_heat.cpp
    core/test_planet_looks.cpp
    core/test_land_contacts.cpp
    core/test_pad_capture.cpp
    core/test_docking_clamp.cpp
    core/test_docked_walk.cpp
    core/test_eva_surface.cpp
    core/test_airlock_cycle.cpp
    core/test_foot_verb_events.cpp
    core/test_flight_landing_scenario.cpp
    gfx/test_flight_visible.cpp
    core/test_sim_gravity.cpp
    core/test_sim_well_blend.cpp
    core/test_sim_integrator.cpp
    core/test_sim_replay.cpp
    core/test_sim_origin.cpp
    core/test_sim_assist.cpp
    core/test_sim_assist_translation.cpp
    core/test_sim_ghost.cpp
    core/test_sim_flight_figure8.cpp
    core/test_loadout.cpp
    core/test_loadout_load.cpp
    core/test_occupancy.cpp
    core/test_cargo.cpp
    core/test_stats_set.cpp
    core/test_gameplay_tags.cpp
    core/test_modifier_stack.cpp
    core/test_stats_aggregation.cpp
    core/test_stats_event_bus.cpp
    core/test_stats_hash.cpp
    core/test_effects_conditions.cpp
    core/test_effect_bus_rails.cpp
    core/test_seat_stats_linkage.cpp
    core/test_flight_stats_linkage.cpp
    core/test_reservoir.cpp
    core/test_power_pool.cpp
    core/test_propellant_burn.cpp
    core/test_ftl_flow.cpp
    core/test_ftl_spool.cpp
    core/test_safe_bubble.cpp
    core/test_warp_leg_scenario.cpp
    core/test_time_compression_lod.cpp
    core/test_nested_wells_compressed.cpp
    core/test_wiring_reach.cpp
    core/test_wiring_dark_set.cpp
    core/test_market_price.cpp
    core/test_reputation_tags.cpp
    core/test_faction_power_bands.cpp
    core/test_replay_scrubber.cpp
    core/test_ship_designer_flight.cpp
    core/test_sim_inertia.cpp
    core/test_sim_tensor.cpp
    core/test_sim_thruster.cpp
    game/test_game_attr_keys.cpp
    game/test_scrubber_panel.cpp
    game/test_def_fields.cpp
    game/test_def_forms_panel.cpp
    game/test_inspector_panel.cpp
    game/test_inspector_panel_schematic.cpp
    game/test_station_growth.cpp
    game/test_station_growth_clamp.cpp
    game/test_mission_director.cpp
    game/test_ship_systems_rig.cpp
    game/test_simbox_console.cpp
    game/test_ship_tactics_rig.cpp
    game/test_tacbox_console.cpp
    game/test_ai_pilot.cpp
    game/test_nav_graph.cpp
    game/test_separation.cpp
    game/test_duel_replay.cpp
    game/test_manifest_browser_panel.cpp
    game/test_loadout_editor_panel.cpp
    core/test_stats_combat_scenario.cpp
    core/test_math_projection.cpp
    core/test_math_coords.cpp
    tools/test_container.cpp
    cook/test_toml.cpp
    cook/test_hulldef.cpp
    cook/test_hull_validate.cpp
    cook/test_worlddef.cpp
    cook/test_realscale_world.cpp
    cook/test_author_gizmos.cpp
    tools/test_glb.cpp
    tools/test_mikktspace.cpp
    tools/test_incremental.cpp
    tools/test_watch.cpp
    tools/test_font_atlas.cpp
    gfx/test_texture.cpp
    gfx/test_texture_gpu.cpp
    gfx/test_instance.cpp
    gfx/test_device.cpp
    gfx/test_offscreen_target.cpp
    tools/test_shader_cook.cpp
    gfx/test_shader_module.cpp
    gfx/test_triangle_golden.cpp
    gfx/test_golden_harness.cpp
    gfx/gfx_golden.cpp
    gfx/test_frame_sync.cpp
    gfx/test_xr_present.cpp
    gfx/test_camera_rig.cpp
    gfx/test_depth_reversed_z.cpp
    gfx/test_logzoom_depth.cpp
    gfx/test_author_gizmo_pick.cpp
    gfx/test_terrain_descent_golden.cpp
    gfx/test_pipeline_cache.cpp
    gfx/test_mesh_upload.cpp
    gfx/test_instanced_eyes.cpp
    gfx/test_pbr_lite.cpp
    gfx/test_shadow_map.cpp
    gfx/test_text_draw.cpp
    gfx/test_ui_immediate.cpp
    cook/test_world_empty.cpp
    cook/test_def_schema_world.cpp
    platform/test_input_adapter.cpp
    platform/test_xr_sdk_link_smoke.cpp
    platform/test_xr_mock_session.cpp
    platform/test_xr_session_states.cpp
    platform/test_xr_frame_loop_mock.cpp
    platform/test_xr_swapchain.cpp
    platform/test_xr_layers.cpp
    gfx/test_world_canvas.cpp
    gfx/test_scene_orbit.cpp
    gfx/test_wsi_compile.cpp
    gfx/test_validation_strict.cpp
)
target_compile_definitions(engine_tests PRIVATE
    VE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    # $<TARGET_FILE:...> is the only spelling that is right on every generator:
    # the hardcoded tools/cook/ve_cook path assumes Ninja's layout AND a no-suffix
    # executable, so it breaks under Visual Studio generators and on Windows
    # (.exe). Same string on Linux, exact path everywhere else (#38).
    VE_COOK_TOOL="$<TARGET_FILE:ve_cook>")
target_link_libraries(engine_tests PRIVATE
    ve_core ve_gfx ve_platform ve_game ve_cooklet
    # ve_xr's include dir carries <ve/xr/sdk_probe.h>; the loader itself is
    # linked PRIVATE inside ve_xr, so no openxr path reaches this target
    # (boundary 2 stays compiled, not conventional).
    ve_xr
    ve_xr_mock
    doctest::doctest stb_headers
)
# The crash suite forks a child and reads the parent's stack symbols
# (sys/wait.h, unistd.h, execinfo.h) — POSIX by nature, and ve_core only builds
# src/crash.cpp on those platforms. Excluded on MSVC, where the crash handler
# itself is still decision #38 work; every other suite stays in the binary.
if(NOT MSVC)
    target_sources(engine_tests PRIVATE core/test_crash.cpp)
endif()
# stb implementation macro in this TU: same scoped suppressions as png.cpp.
# GCC/Clang spellings only — under MSVC they become D9002 "unknown option" and
# /WX would turn that into a build failure, so the block is scoped, not skipped.
if(NOT MSVC)
set_source_files_properties(gfx/gfx_golden.cpp PROPERTIES COMPILE_OPTIONS
    "-Wno-pedantic;-Wno-unused-function;-Wno-unused-variable;-Wno-unused-but-set-variable;-Wno-implicit-fallthrough;-Wno-shift-negative-value;-Wno-maybe-uninitialized;-Wno-class-memaccess;-Wno-stringop-overflow;-Wno-missing-field-initializers")
endif()
# backtrace_symbols needs dynamic symbols for readable frames. The flag is a
# linker option, so a linker that does not know it never sees it: an unknown
# option to link.exe is a warning, and the warning wall makes warnings fatal.
if(NOT MSVC)
target_link_options(engine_tests PRIVATE -rdynamic)
endif()

add_test(NAME engine_tests COMMAND engine_tests)
