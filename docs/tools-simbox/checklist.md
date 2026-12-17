# Sidecar: tools-simbox — ship-systems sandbox driver
Status: in progress (SB.1+SB.2 DONE 2026-12-17; tasks execute top to bottom, one commit each)

Sidecar spine (tooling-editorkit precedent, #54): NOT a PLAN phase — it composes
shipped machinery (#19 reservoirs/breach, #19e power pool, #26 wiring reach,
#28 rails) into a live, drivable ship so the SYSTEMS gameplay loops (breach →
vent → isolate → patch; wire sever → dark cascade → spare repair; power
oversubscribe → priority shed → restore) can be poked and watched, not just
asserted from inside a test. No core/ or gfx/ change, no new dependency.
Composition (which component plays which role, air-graph edges, shed order)
names game concepts, so it lives in `game/` per AGENTS rule 1; `tools/simbox`
is a thin stdio host over it (ve_edit host shape, no UI).

## Tasks — execute top to bottom, one commit each
- [x] SB.1 systems rig composition — `game/include/ve/game/ship_systems_rig.h` + `game/src/ship_systems_rig.cpp`: over a `loaded_hull` (sample `test_ship` hull cooked in-process, 9.13 `cook_and_load` pattern), build StatsPipeline+ModifierStack + per-section air Reservoirs + SectionBreach + DoorField + Airlock + PowerPool + WiringReach + EffectEventBus + CargoManifest spares; role table (type id → power/signal source, gates) and the authored air-graph edge table (section ids, capacity, bands, edges + door component instance ids → mount indices) are config the host passes in. `tick()` order per breach.h vent law (reservoir steps first, then breach region drain; pool.rebalance after stats mutation). — test: `ship_rig_breach_cycle` (hand-computed vent levels + tag ticks, door close isolates at T, patch + refill clears bands), `ship_rig_shed_and_dark` (supply drop sheds by priority; wire sever cascades exact dark set; spare repair restores aggregates bit-exactly), `ship_rig_replay_stable` (same op script twice → identical stats_state_hash + tag snapshot per tick) — commit: 27e5204 (3 cases / 555 assertions; mutation ladder 8/8 caught; QA seat 6/6; ci_local GREEN)
- [x] SB.2 script console — `game/include/ve/game/simbox_console.h` + src: line parser (`breach <sec>`, `patch <sec>`, `cut <wire>`, `repair <wire> <spare>`, `spare <id> <tag>`, `door <instance> open|close`, `reactor <deltaW>`, `step <n>`, `show`, `hash`, `quit`) → rig ops; `show` renders a plain-text dashboard (air per section + live tags, power supply/draw, lit/dark systems, tick). Console is a pure function of the injected rig — no file IO, no cooklet (panel doctrine, #16). Deviations from the first-pass box (recorded): NO `airlock out|in` (the SB.1 rig carries no Airlock — airlock verbs wait for crew/EVA scope); `door` takes the instance id, not an index; `reactor <deltaW>` is a flat_add on the supply attr (zero-delta restore drops the modifier — a zero flat_add is not a legal modifier). — test: `simbox_script_breach_run` (one 43-tick script pinned as the ENTIRE session transcript byte-for-byte: echoes + five dashboards at hand-computed ticks; two runs byte-identical) — commit: 0a563ea (transcript byte-pin; mutation ladder 8/8; QA seat 5 PASS + 1 doctrine-wording false alarm; ci_local GREEN 261 cases)
- [ ] SB.3 ve_sim host — `tools/simbox/src/main.cpp` + CMake (`add_subdirectory(simbox)`): cook `assets/` defs via `ve::cook::cook_incremental` into a scratch dir (per-pid work dir, ve_edit scripted-mode rule), build the rig over the sample hull, REPL on stdin/stdout; `--script FILE [--out DIR]` self-attesting mode (exit 0 = full scripted run + replay-hash self-check pass; distinct exit codes for cook/load refusal vs hash mismatch, 2.9 pattern). Needs no display. — test: SB.2's console tests cover the logic in-process; the binary's self-attest mode is its own gate (exit code), smoke-run scripted in the terminal (Tier-1 binary, no Xvfb driver needed) — commit: —
- [ ] SB.4 evidence pass + docs — commit: this docs commit (evidence: full `tools/ci_local.sh` GREEN logged, standalone suite case/assert counts, scripted ve_sim run output shown, README tools list updated) — notes.md complete, checklist DONE

## Done-when
- [x] (a) a breach in one section, opened and left open, vents that section and its open-door neighbors to 0.0 while a door-isolated section stays full — pinned at hand-computed ticks ← SB.1
- [x] (b) severing one wire through a section cascades the exact dark set; repair-at-facet from a cargo spare restores all aggregates bit-exactly inside the same replay hash ← SB.1
- [x] (c) dropping reactor supply oversubscribes the pool and drops the lowest-priority system first; restoring re-lights highest-first ← SB.1 (deep oversubscription brown-outs fully, then the trial-lift restores highest-first — pinned lit set turret+sensor+rcs, engines stay dark; see notes.md finding 2)
- [x] (d) the same command script run twice produces byte-identical dashboard snapshots and stats-state hashes ← SB.2
- [ ] (e) `ve_sim --script` exits 0 on the canned breach/shed/repair script (self-attesting), nonzero on injected hash mismatch ← SB.3
- [ ] (f) `tools/ci_local.sh` green with no display; README documents the tool ← SB.4

## Known simplifications (record 2026-12-17)
- Air-graph edges (which sections touch, which door seals the seam) are an
  AUTHORED config table for the sample hull, not cooked-geometry-derived:
  `loaded_hull` carries section NAMES (section_wires rows) but not the cell
  boxes, so adjacency would need a loader carry (DEF0 section rows) — core
  change, deferred. The slice (Phase 11) decides whether the cook ships
  adjacency; the rig's config struct is written so deriving it later is a
  config-source swap, not a rig change.
- Suit/propellant reservoir instances (same primitive) stay out of scope —
  the sandbox is the SHIP's systems; crew EVA rides Phase 11.
