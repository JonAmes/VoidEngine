# Sidecar: tools-simbox — ship-systems sandbox driver
Status: DONE (2026-12-17) — SB.1 27e5204, SB.2 0a563ea, SB.3 16c9a3d, SB.4 687d801; reopened same day by user request -> SB.5 web GUI DONE (314a90a boxes, f9102cc bridge, 76fad0d dashboard+evidence, 0dc1821 docs)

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
- [x] SB.3 ve_sim host — `tools/simbox/src/main.cpp` + CMake (`add_subdirectory(simbox)`): cook `assets/` defs via `ve::cook::cook_incremental` into a per-pid scratch dir (ve_edit scripted-mode rule), build the rig over the sample hull with the SHARED authored setup (lifted to `game/include/ve/game/sample_ship_setup.h` — host and tests now speak of the same ship; fixture delegates, SB.1/SB.2 pins unchanged), REPL on stdin/stdout; `--canned` / `--script FILE [--out DIR]` self-attesting modes (exit 0 = full scripted run + replay self-check: same script on a fresh rig -> byte-identical transcript + final stats hash; 2 init refusal; 3 usage/unreadable; 4 replay mismatch; `--inject` desyncs the replay rig and MUST exit 4 — non-vacuity witness). Needs no display; never a ctest case (2.9 pattern). — test: SB.2's console tests cover the logic in-process; smoke ladder run in-terminal: canned 0 / inject 4 / REPL 0 / bad-script 3 (`evidence/selfattest.txt`) — commit: 16c9a3d (QA seat 6/6; ci_local GREEN 457 s)
- [x] SB.4 evidence pass + docs — evidence: full `tools/ci_local.sh` GREEN x3 (438 s / 457 s logs; SB.1+2+3 each gated), suite 261 cases / 13,379,617 assertions / 0 skipped, ve_sim exit ladder 0/4/0/3 in `evidence/selfattest.txt` (+ `transcript.txt`, `selfcheck.txt`), README interlude paragraph + table row, notes.md complete (11 findings) — commit: (this docs commit)

## Done-when
- [x] (a) a breach in one section, opened and left open, vents that section and its open-door neighbors to 0.0 while a door-isolated section stays full — pinned at hand-computed ticks ← SB.1
- [x] (b) severing one wire through a section cascades the exact dark set; repair-at-facet from a cargo spare restores all aggregates bit-exactly inside the same replay hash ← SB.1
- [x] (c) dropping reactor supply oversubscribes the pool and drops the lowest-priority system first; restoring re-lights highest-first ← SB.1 (deep oversubscription brown-outs fully, then the trial-lift restores highest-first — pinned lit set turret+sensor+rcs, engines stay dark; see notes.md finding 2)
- [x] (d) the same command script run twice produces byte-identical dashboard snapshots and stats-state hashes ← SB.2
- [x] (e) `ve_sim --script` exits 0 on the canned breach/shed/repair script (self-attesting), nonzero on injected hash mismatch ← SB.3
- [x] (f) `tools/ci_local.sh` green with no display; README documents the tool ← SB.4

## SB.5 — web GUI (inserted 2026-12-17 per AGENTS rule 3: user asked for an interactive seat)
- [x] SB.5.1 checklist box insertion — 314a90a
- [ ] SB.5.2 `tools/simbox/web/simbox_web.py` — stdlib-only HTTP bridge keeping ONE live `ve_sim` REPL child: every browser action POSTs one console line; the bridge appends `show` + a sentinel (`__end__` -> deterministic `unknown command:` line, mutates nothing), reads until the sentinel, parses the fixed 12-line dashboard (`tick` + 4 `air` + `power` + 6 `sys`) + echo into JSON. ZERO engine/console changes: door/wire/spare GUI state derives from echoes (breach lists severed wires; cut/repaired echo the verb; doors start closed, all wires intact). — test: `web/smoke_test.py` self-attest (fresh Sim: all-lit + supply 170000 + air 100s; breach engineering severs the 5-wire row; 10 steps vent; 31 more -> atmo.low; cut w_engL -> engine_L dark after one tick; spare+repair -> lit; door_2 open + bridge breach -> midship vents; exit 0 = PASS) — commit: f9102cc
- [ ] SB.5.3 `tools/simbox/web/index.html` — dark dashboard, no CDN/framework deps: 4 section cards (air bar 0..100, tag badges, breach/patch), 3 door toggles (door_1 midship↔engineering, door_2 bridge↔midship, door_3 bridge↔engine_bay), power card (supply/draw, reactor delta + restore, 6 lamps), wiring card (6 chips + cut/repair, spares add), time controls (1/10/60/600 + watch auto-step), transcript log, reset (respawns the child). — test: smoke gate + curl smoke + headless-browser drive (evidence/web_gui.md); never a ctest case (2.9 host pattern) — commit: 76fad0d
- [ ] SB.5.4 evidence + docs: `evidence/web_gui.md` (run line, exit contract, UFW one-liners tailnet+LAN), README sidecar sentence extended, smoke PASS log — commit: 76fad0d (+ this docs tick)
- [x] (g) smoke_test.py green (21 pins, exit 0); server boots headless and answers /api/run with parsed JSON state ← SB.5.2–SB.5.4

## SB.6 — engineering-diagram skin (inserted 2026-12-17, user: "make the GUI look like an Engineering Diagram")
- [x] SB.6.1 boxes — 1c890b2
- [ ] SB.6.2 rewrite `tools/simbox/web/index.html` as one blueprint-style SVG drawing, protocol UNCHANGED (same /api/run verbs, same echo-derived client state): hull general arrangement along the z-axis (engine_bay z-3, bridge z-2, midship z-1..0, engineering z+1..3, widths proportional), air shown as hatched tank level + LT bubbles, breach = red rupture glyph + leak arrows, doors = P&ID bowtie valves at the seams (clickable), ducts with animated dash when open; electrical single-line under the hull: reactor source -> bus -> feeder branches per wire with breaker squares (click = cut, click-open = repair-with-spare), load circles lit/dark, w_fire_ctrl drawn as dashed signal branch; ISA instrument bubbles, symbol legend, title block (sheet/rev/date/tick). Event log + free console line stay. No bridge/smoke changes (protocol identical). - test: headless-browser drive re-run (DOM textContent probes + two screenshots; vision pass demoted to layout-only QA — it misreads small SVG text) — commit: 4fb06e3
- [x] SB.6.3 evidence `evidence/web_gui.md` extended + checklist closed — commit: (this docs commit)
- [x] (h) drawing renders and drives the full loop (breach/door/breaker/step/reactor-shed/repair/reset) from the browser ← SB.6.2

## SB.7 — log hygiene tweak  **DONE 2026-12-17** (inserted 2026-12-17, user: "Remove step messages, we have a ships clock")
- [x] SB.7.1 GUI only: suppress step chatter in the event log (the '> step N' echo for step-verb commands and any 'stepped N -> tick M' console echo); clock in the title block is the time witness. Console/bridge/tests UNTOUCHED. REV 003->004. — test: browser probe — after +60 and a watch burst, log contains no step lines and clock advanced — commit: see docs tick below

## SB.8 — repair-facet visibility  **DONE 2026-12-17** (inserted 2026-12-17, user hit: "refused: repair w_turret (no facet names the wire)")
- [x] SB.8.1 GUI only, no law/def/test change (panel_main names ONLY w_engL/w_engR in the cooked hull): (a) annotate the power sheet with 'REPAIR PANEL: w_engL w_engR ONLY'; (b) cut wires outside that set get a '(no facet)' note; (c) clicking their open breaker logs the reason client-side instead of round-tripping a doomed repair (ground-truth refusal echoes for every OTHER case unchanged). — test: browser probe (cut w_turret -> '(no facet)' label + explanatory log, no send; w_engL cut->repair loop still round-trips and closes; refusal hygiene: spare count unchanged) — commit: see docs tick below

## SB.9 — sample hull: full power-wire splice coverage  **DONE 2026-12-17** (inserted 2026-12-17, user pasted the w_turret no-facet refusal)
- [ ] SB.9.1 boxes — this commit
- [ ] SB.9.2 authored def: panel_main gains repair.target rows w_rcs/w_sensor/w_turret (power splices all field-repairable). w_fire_ctrl DELIBERATELY stays un-named (control-signal splice; keeps the no_facet error path witnessed). Cook byte-pin in tests/cook/test_hulldef.cpp re-pinned (panel_main facets 3->6). SB.1 M3 no_facet CHECK retargeted w_turret->w_fire_ctrl + new unknown_wire CHECK (repair an uncut wire). GUI NOFACET list -> [w_fire_ctrl], note reworded. — test: subsets green; ci_local GREEN (after golden regen, see SB.9.2a) — commit: 2bdcb76
- [x] (i) GUI: cutting w_turret and repairing with a spool closes the loop ← SB.9.2

## SB.10 — reactor slider + on/off  **DONE 2026-12-17** (inserted 2026-12-17, user: "slider for the Reactor as well as an on/off button, remove the reactor buttons")
- [x] SB.10.1 GUI only: replace the three reactor delta buttons with a 0..170000 W setpoint slider (emits console 'reactor <inc>' computed from tracked cumulative rdelta; send on release, label live) + one REACTOR ON/OFF toggle (OFF->setpoint 0, ON->setpoint 170000 = full authored supply). Console/protocol untouched. — test: browser probe: slider->60k supply exactly 60000; OFF->0 (button flips to ON); ON->170000; slider->120k after ON BITES (needs SB.11); free-line -5000 -> 115000 with slider synced — commit: see docs tick below

## SB.11 — console reactor re-arm bug  **DONE 2026-12-17** (inserted 2026-12-17, found by SB.10 slider drive)
Symptom: OFF -> ON -> any new delta left supply unchanged (echo claimed a
delta the stack never carried). Root cause, two layers, both in the console's
reactor branch (game side; core law untouched):
  (a) full-restore path calls remove_source, which UNREGISTERS the source
      (modifiers.h:90) - the next add_modifier hit source_unknown and was
      ignored;
  (b) the stack's exclusive policy REJECTS a colliding identity
      (modifiers.cpp:78-79) - so even without (a), the 2nd+ non-restore
      adjustment was silently dropped. Pre-existing (any two consecutive
      non-restore 'reactor' commands), surfaced by the setpoint slider.
- [x] SB.11.1 fix: reactor branch swaps its modifier atomically (remove
      source if present, re-add, add_modifier; refuse-with-reason if the
      stack still rejects). New TEST_CASE simbox_reactor_recycle pins
      -170000 -> +170000 (drop) -> -5000 -> +2000 -> +3000 echo sequence +
      show witnesses. Pinned SB.2 transcript UNCHANGED (single-delta path
      identical). — test: mutation probe (fix disabled -> 3 fails; restored -> green) + full ci_local GREEN (ci_sb10) — commit: 9e028a7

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
