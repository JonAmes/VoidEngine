# tools/tacbox — tactical-duel sandbox host (docs/tools-tacbox sidecar).
# ve_tac: builds the game/ tactics rig in-process and drives the script
# console on stdio. NO cook step, NO display. ctest never runs this
# binary; the executable self-attests (see src/main.cpp header):
#   ve_tac --canned            -> 0 (duel + replay self-check)
#   ve_tac --canned --inject   -> 4 (self-check is not vacuous)
add_executable(ve_tac src/main.cpp)
target_link_libraries(ve_tac PRIVATE ve_game ve_core)
