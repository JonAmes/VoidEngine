# TB evidence — the tactical sandbox (tools-tacbox)

## TB.1 rig + TB.2 console (C++)
- `ship_tac_rig_duel` + `ship_tac_rig_gates`: 2 cases / 35 asserts. Witnessed:
  lock completes tick 59 -> first shot visible tick 60 (9.17 q=1 = 1 s);
  overheat band bites mid-burst; shield (96 J / 8 J hits) falls BEFORE hull;
  KO'd B gunner drops the seat (9.19 station_hit semantics) and the B turret
  shot count freezes from that tick while the fixed mount keeps firing;
  hull integrity < 0.30 flips the FSM to withdraw (9.21).
  Gate witnesses run ARMORED (shield/hull 999, seat_hit_input 0): an
  attrition-driven withdrawal otherwise masks the gate under test.
- Mutation probe (self-attestation): replace the assist gate with
  `const bool lock = true && ...` -> ship_tac_rig_gates 2 fails; restore ->
  35/35. The suite is load-bearing, not decorative.
- `tacbox_script_duel` + `tacbox_console_refusals`: transcripts byte-identical
  across two rigs AND final bit-state hashes equal; 9 refusal strings echo
  with zero world movement (hash + tick + gate defaults witnessed).
  The refusal test caught a real crash: the console dereferenced an empty
  `expected` on the invalid-side path (SIGABRT under ASan before the fix).
- ve_tac host contract (terminal ladder, not ctest): `--canned` -> 0 with
  `selfcheck: transcript_identical=1`; `--inject` -> 4 (replay rig given one
  extra tick up front - whole transcript diverges, check is not vacuous);
  bad flags -> 3. Final canned duel hash observed 54fd7d57c20730db.
- QA seat (gemma4:e4b via Ollama) on the rig diff: 3 PASS + Q3 a REAL
  finding (KO witness could false-positive if a human unmans a hair before
  a hit) — fixed by sampling seat presence BEFORE the station_hit roll;
  plus man_gunner now refuses a KO'd gunner (`ko_locked`): medbay law is
  Phase 11, so the sandbox refuses the affordance instead of faking it
  (SB.8 doctrine, extended: no affordance for unbuilt law either).
- Full gate: `./tools/ci_local.sh` GREEN (485.5 s, no display/compositor/
  headset) at d54bda3 with the tac tests inside (TB.4 changed no C++).

## TB.4 TACTICAL tab (web seat, REV 010)
- Bridge (simbox_web.py): Sim generalized (show_lines/name/_parse overrides),
  Tac subclass spawns the second ve_tac child; routes `/api/tac/run`,
  `/api/tac/state` ride the same lock + `__end__` sentinel protocol; one
  child per channel, so engineering and tactical rounds never interleave.
- Smoke (host gate, never ctest): 21 existing simbox pins UNCHANGED +
  9 new tac pins -> `SMOKE PASS (0 fails)`. Seat-verb pins run on the FRESH
  duel before any steps: mid-duel a KO drops the seat and shadows the
  unman/man echoes (same masking lesson as the C++ gate pins).
- Live browser drive (headless Chromium, DOM textContent probes):
  tab switch flips panes; tick witness t300 -> t600 -> t1000 via buttons +
  queue (SB.7 step-chatter law reused: echoes surface, no "> step" lines);
  scope shows SLANT 280.0 m CLOSURE 0.0 on the hold segment; gauges render
  shield 96.0/96, hull, gun rows `shots=10 OVERHEAT`, `turret empty` after
  the mid-duel KO; `ASSIST B` button click -> `assist B off` echo -> B's
  shot counts freeze across 400 more ticks; RESET DUEL respawns tick 0.
- Child-process note (process hygiene): the first delegated attempt at this
  task left a SyntaxError-ruined simbox_web.py; reverted with git checkout
  and finished surgically. Delegation lesson recorded in notes.md.
