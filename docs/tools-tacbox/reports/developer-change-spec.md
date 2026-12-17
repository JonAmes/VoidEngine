# TB.6.3 — Developer change report (from the audit + QA adjudication)
Inputs: reports/ux-13yo-audit.md (persona, 10 findings) and
reports/qa-adjudication-ux-audit.md (QA seat: ACCEPT all 10, priority 2,3,5,1).
This spec adjudicates QA's verdicts against repo law and sequences the work.
Nothing here changes core/, gfx/, or the console VERB grammar; the console
DASHBOARD (show output) may gain read-only lines with its tests re-pinned.

## Adjudications (where QA's spec needs correcting)
- F2 "render projectile POSITIONS": the console dashboard exposes only
  in-flight COUNTS (proj A/B). Rendering invented positions would break the
  law-honesty rule. TWO STAGES: 2A (GUI-only, now): RUN checkbox on the
  TACTICAL tab (step 18 @ 300 ms — the engineering tab already has it) +
  render proj A/B as N tick MARKS on the range line (evenly spaced: the
  COUNT is the fact, the spacing is layout, labeled "in-flight (count)").
  2B (optional, later): extend ve_tac `show` with real projectile range
  lines, bump SHOW_LINES, re-pin tacbox_script_duel + smoke — then the
  scope can place tracers EXACTLY. 2A first; it is 90% of the kid-value.
- F7 "Checkpoint/Rewind provided the engine exposes a checkpoint": it does
  not — and never will (forward-only determinism). But the bridge can do it
  HONESTLY: record the command list since the last CHECKPOINT press;
  REWIND = reset the child and replay that list (byte-identical worlds are
  a PINNED PROPERTY of this stack, so the rewind provably lands on the same
  state). Spec: CHECKPOINT + REWIND buttons per tab; no engine change.
- F8 already half-shipped: user echoes AND rig refusals ARE logged
  (tlog/logLine paths). QA's test still runs; the REAL gap was sim-origin
  events, which F3's diff-engine covers. F8 folds into F3.
- F10 WebAudio: fine, zero deps; browser autoplay policy requires the first
  gesture to unlock AudioContext — arm on first button press, silent before.

## Tranche 1 (the priority stack: 5, 3, 2A — one commit each)
1. GOAL + SCORELINE (F5): one headline above the scope: "B's hull hits 0 =
   you win — but B's AI pilot is shooting back" + live scoreline "A hull 72%
   shields 100%  |  B hull 34% shields 68%" derived from st (state diff).
   TEST: DOM probe shows scoreline changing between two renders.
2. SIM-EVENT LINES (F3+F8): renderTac() diffs previous vs new state and
   appends plain-English event lines: "B SHIELD DOWN", "B gunner KO — turret
   silenced", "A gun OVERHEAT", "B WITHDREW", "IMPACT on B". Derived only
   from dashboard deltas; never invents. TEST: smoke/browser witness that a
   KO produces exactly one event line and it matches the state transition.
3. LIVE WATCH + TRACER COUNT (F2A): RUN checkbox (step 18/300 ms like eng
   tab) + proj tick-marks on the range line. TEST: browser probe tick grows
   unattended; tick-mark count == proj A + proj B.

## Tranche 2 (polish, one commit each)
4. LABEL TRANSLATION (F4): buttons -> "CREW GUNNER A"/"VACATE GUNNER A";
   tooltip row under tabs (title attrs); legend line explaining slant/
   closure/lock once, in plain words. Console verbs STAY English-law words
   (they are the pinned grammar) — the GUI labels them.
5. IMPACT FLASH (F6): shield/hull bars flash 300 ms when their delta is
   negative; impact star at the hit glyph; driven by the same state diff.
6. TOOLTIPS + FIRST-RUN CARD (F1): dismissible "start here" card; [title]
   attrs on every control; count witness: [title] attrs > 0 (was 0).

## Tranche 3 (deferred, needs the user's yes)
7. CHECKPOINT/REWIND (F7, bridge replay trick above).
8. RESPONSIVE PASS (F9): touch-target min + wrap fixes for small screens.
9. SFX (F10): WebAudio chirps on the F3 event classes, gesture-armed.
10. F2B real projectile telemetry in show + exact tracers (test re-pins).

Estimate: T1 ~ one session; T2 ~ half; T3 each sized on its own line.
