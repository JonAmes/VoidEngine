# tools/simbox — ship-systems sandbox host (docs/tools-simbox sidecar).
# ve_sim: cook the sample hull in-process, build the game/ systems rig over
# it, and drive the script console on stdio. NO display, NO window, NO gfx
# device — it links ve_game (which pulls gfx transitively) but includes no
# gfx/window headers, so it runs headless anywhere. ctest never runs this
# binary: the console logic is covered in-process by tests/game/
# test_simbox_console.cpp; this executable carries its OWN self-attesting
# exit-code contract (2.9 pattern), driven from the terminal:
#   ve_sim --canned              -> 0 (full scripted run + replay self-check)
#   ve_sim --canned --inject     -> 4 (self-check is NOT vacuous: a desync
#                                     replay rig must be caught)
add_executable(ve_sim src/main.cpp)
target_link_libraries(ve_sim PRIVATE ve_game ve_core ve_gfx ve_platform ve_cooklet volk)
target_compile_definitions(ve_sim PRIVATE VE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
