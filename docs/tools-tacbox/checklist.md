# Sidecar: tactical sandbox (tacbox) — test the Phase 9 combat loops live
Status: DONE (2026-12-17) (gate ci_local GREEN 485.5 s at d54bda3, /tmp/ci_tb3.log)

Cheap-end probe of the TACTICAL gameplay loops (user request 2026-12-17:
"mockup for Tactical as well"). The sim law already ships and is pinned
(Phase 9 DONE: gun cycle 9.10, damage sink 9.11, breach field 9.12, hull
integrity #56, targeting 9.17, crewed stations 9.19, FSM pilots 9.21,
duel capstone 9.24). What is missing, exactly as before SB.1 on the
systems side, is a DRIVER. Same rules as tools-simbox: game/ composes,
tools/ hosts, core/gfx untouched, no new deps, headless, one commit per
box, QA seat review per task.

Control model (user answer, 2026-12-17): WATCH-AND-POKE — both pilots run
the FSM; the human toggles targeting assists, mans/demants seats, and
orders fire. One hostile (mirrors the 9.24 duel). Seat = SAME web seat
as simbox, second TAB on the same bridge page.

## Tasks — execute top to bottom, one commit each
- [x] TB.0 boxes — this commit (docs-only)
- [x] TB.1 rig `game/ship_tactics_rig.{h,cpp}`: lift the 9.24 duel scenario (test_duel_replay.cpp) into a composed rig — own hull + hostile hull (same cooked sample hull, two instances + crew seed), scripted tracks, guns mounted per authored sockets, shield pool + integrity + contact plumbing over the shipped spine; per-tick `tac_state` snapshot (range, closure, per-ship integrity/shield/FSM/seats, per-gun heat/rof/lock, projectiles, shot/hit counts). — test: `ship_tac_rig_duel` (hand-computed anchors from the 9.24 pins: empty-seat turret silent, KO silences B turret, FSM withdraw band) — commit: 8a46e00 (KO-witness race fix folded into a5a4028)
- [x] TB.2 console `game/tacbox_console.{h,cpp}`: verbs man|unman <ship> <seat>, assist <A|B> on|off, fire <A|B> <gun>|hold, track <script> <n>, step <n>, show, hash, quit. Determinism law identical to SB.2 (transcript byte-pinned; %.5f where fractions exist). — test: `tacbox_script_duel` whole-transcript pin + hash equality — commit: a5a4028 (83 asserts incl. refusal-crash catch)
- [x] TB.3 host `tools/tacbox` (ve_tac): REPL + --script + --canned + replay self-check (two rigs, identical transcript+hash, exit 0; --inject desync -> exit 4; exit 3 usage) — ve_tac needs NO cook (rig is pure game/ authored data, dev from box text noted here). — witnessed: ve_tac --canned=0 transcript_identical=1, --inject=4, --bogus=3 (terminal ladder, 2026-12-17) — commit: d54bda3
- [x] TB.4 web seat, tab 2: bridge grows to two children (systems + tactics) behind routes; page gains TABS (ENGINEERING | TACTICAL); tactical sheet = polar contact scope (own ship center, contact at bearing/range + uncertainty ring, projectile ticks, ghost note), per-side bars (integrity, shield), gun heat gauges + lock lamps, seat manning/KO lamps, FSM state readout, assist toggles + man/unman + fire/hold buttons + free console line. — test: smoke pins (duel progresses, KO silences turret counts, assist toggle changes lock lamps) + headless-browser drive — commit: 3b29388 (dev: per-gun fire|hold simplified to side-level weapons on|off, seat token dropped — recorded in console header)
- [x] TB.5 evidence + README row + QA seat per task + checklist closed + push — commit: this docs commit

## Done-when (mirrors simbox discipline)
- [x] (a) scripted duel replays byte-identical transcript + hash on two rigs ← TB.2/TB.3
- [x] (b) human pokes change the duel within the pinned law (demanned turret silent; assist off -> lock lamp dark -> hits stop) witnessed in tests ← TB.1/TB.2
- [x] (c) ci_local green with all tacbox tests inside ← TB.1+
- [x] (d) live seat tab drives a duel end-to-end in the browser ← TB.4
- [x] (e) QA seat PASS (false alarms adjudicated with evidence) per code task

## Known simplifications (record up front)
- Ship tracks are SCRIPTED (as in 9.24: kinematics are not the subject;
  every SIM decision — FSM, lock, spread, hits, KO, withdraw — is spine
  output). No flight controls in the mockup.
- Contacts are driven from the same fixture sensor numbers the 9.20 tests
  pin; the scope renders contact records, never hidden truth (ghosts and
  uncertainty rings are honest by construction).
- One hostile; two-ship geometry only. No asteroids, no third parties.

## Follow-up: usability pass (user request 2026-12-17)
- [x] TB.6.1 persona audit report "what a 13-year-old finds missing" (simulated playtest - labelled as such; grounded in real DOM strings, not imagination) - commit: 511e923
- [x] TB.6.2 QA-seat adjudication of the audit (accept/reject + change spec per item) - commit: this docs commit
- [x] TB.6.3 developer change report (synthesized, prioritized) - commit: this docs commit
(nothing gets implemented until the user picks from TB.6.3)

## Follow-up: usability Tranche 1 (user approved 2026-12-17; per developer-change-spec.md)
Gate read-back (2026-12-17, /tmp/doctest_tb74.txt): 266 cases / 13,379,737 asserts, 0 failed; ci_local GREEN 485.4 s. (The 2e56646 commit message's "265" was quoted before read-back - corrected here, history left intact.)
- [x] TB.7.1 GOAL + SCORELINE (F5): headline ("B's hull hits 0 = you win — B's AI pilot fights back") + live per-side scoreline + winner banner when a hull reaches 0. — test: browser probe: scoreline 100%->20% live; breaking-off witness; final YOU WIN after 7.4 — commit: 16f0e69
- [x] TB.7.2 SIM-EVENT LINES (F3+F8): renderTac diffs consecutive dashboards and logs plain-English sim events (SHIELD DOWN / IMPACT / gunner KO / OVERHEAT / WITHDREW / locked). GUI-only; derived only from state deltas. — test: t240 jump logged exactly the transition set (SHIELD DOWN, IMPACT, gunner KO, pilot WITHDRAW, LOCKED ON, OVERHEAT x2) — commit: 109f7f7
- [x] TB.7.3 LIVE WATCH + TRACER COUNT (F2A): RUN checkbox on TACTICAL (step 18 @ 300 ms, eng-tab pattern) + proj counts drawn as tick-marks on the range line, labeled "count". — test: tick 240->402 unattended; scope lines 21 == 1+10+10 mid-burst; auto-stop at hull 0; fixup keeps SB.7 chatter law — commit: b241360 + a2187e8
- [x] TB.7.4 WINNABLE DUEL (found by 7.1's witness): authored asymmetry - A fights to 0.05 integrity + cooler guns (6 J/shot); B keeps 0.30. Shield REGEN (6 J/s) vs heat-throttled drip (~4 J/s) had made the duel a permanent stalemate at hull 20%. New pins: hull0_b_tick>0, A survives. — test: tac subset 4/85; ve_tac t600 B hull 0.00000/40.00000; LIVE WATCH -> YOU WIN t234 — commit: 592efb9
(no engine/console changes in this tranche; index.html + smoke only)

## Follow-up: usability Tranches 2+3 (user: "get all the issues addressed", 2026-12-17)
QA-seat close-out (2026-12-17): per-diff review of `14d68eb..HEAD` -> 7/7 PASS, OVERALL ACCEPT, zero CONCERNs; all 7 cited quotes grep-verified verbatim. Raw + adjudication: reports/qa-adjudication-tb89.md. Usability program QA-closed end to end.
Two-seat rule (user 2026-12-17: every QA pass includes the 13-year-old playtester seat): persona RE-AUDIT of the fixed tool -> 8/10 FIXED accepted, #9 STILL-BAD adjudicated evidence-gap (600px CSS witness already proves it), #10 FIXED-with-wrong-reason corrected (sound is WebAudio, not the log); NEW accepted annoyance: console placeholder now teaches by EXAMPLE + self-label tooltips curated - commit 8ae928f, DOM re-witnessed live. Raw + adjudication: reports/playtest-recheck-13yo-tb89.md.
- [x] TB.8.1 LABELS (F4): seat-gunner verbs relabeled in the GUI (console verbs unchanged) + plain-word legend. — test: DOM probe: YOUR/ENEMY GUN CREW, SEAT/VACATE GUNNER x2, legend present — commit: db27770
- [x] TB.8.2 IMPACT FLASH (F6): hull/shield bars flash + impact star on hit, driven by the state-diff engine. — test: star in scope at t165 (first pinned impact); flash class witnessed — commit: 77730dc
- [x] TB.8.3 TOOLTIPS + START CARD (F1): title attrs on every control + dismissible start-here card (sessionStorage). — test: [title] count 38; #startcard fresh-present, gone after GOT IT, stays gone after reload — commit: 7ff0d6f + f4fa782
- [x] TB.9.1 CHECKPOINT/REWIND (F7): page-side record-since-checkpoint + REWIND = reset child + replay list (deterministic replay is a pinned property). Both tabs. — test: step120/cp/step400/rewind -> hash a1df79dd == checkpoint hash at tick 120 (mid-duel 2fa599 differs) — commit: 49c2956 + fixes 8b7453d (empty cmd not recorded), 557ffd3 (RESET recorded+replayed), d035669 (replay runs every cmd)
- [x] TB.9.2 RESPONSIVE PASS (F9): touch targets >= 32 px, wrapping, fluid SVG; verified at 600 px via CDP metrics override. — test: flex-wrap wrap, btn 34 px, no horizontal overflow — commit: fd29093
- [x] TB.9.3 SFX (F10): WebAudio chirps mapped to event classes; AudioContext armed on first gesture (autoplay law). — test: 12 oscillators fired during a 240-tick duel (stubbed AudioContext) — commit: 0f6dd6e
- [x] TB.9.4 TELEMETRY (F2B): ve_tac show gains `projs <A|B> <range>...` real projectile ranges (rig view + console line; block 9 -> 11 lines; tests re-pinned); scope draws tracers at TRUE ranges. — test: gate GREEN /tmp/ci_tb9.log 496.5 s; doctest read-back 266/13,379,739/0 (/tmp/doctest_tb9.txt); SMOKE PASS; browser t100 ranges 3 == counts 3 == marks 3 — commit: 4c44d53 + b189053 + 6ef1b7b
(no core/gfx edits; game/ view + console dashboard extension only; ci_local re-run at TB.9.4)
