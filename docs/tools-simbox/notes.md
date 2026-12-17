# tools-simbox — notes

Findings worth keeping from building the sidecar. (Checklist: `checklist.md`.)

## What the rig proved about shipped law (2026-12-17)

1. **Ceiling swallows the pump on the first vent step from full.**
   `reservoir::step` integrates `+supply*dt` and clamps to the ceiling
   BEFORE the breach drain lands (breach step is separate, after
   `air.step`). So a section at capacity that takes a breach goes down by
   exactly the breach rate for that step — the pump credit only starts on
   the NEXT step. All vent arithmetic pins must use
   `v(k) = cap - k*rate + (k-1)*pump*dt` for a k-step vent from full.
   (Discovered red-first when the naive `cap - k*(rate - pump*dt)` was off
   by exactly one pump tick.)

2. **Deep oversubscription = full brownout + greedy trial-lift, not a
   minimal shed.** `power_pool::rebalance` sheds lowest-priority-first,
   but if even a full shed is needed to close the budget, EVERY system
   brown-outs; the same call then re-lights highest-first by trial lift.
   Net (pinned): supply 20000 vs draws {engL 25000/30, engR 25000/30,
   turret 5000/25, sensor 1500/20, rcs 800/10, LS 20000/5} ends with
   turret+sensor+rcs LIT (draw 7300) and BOTH engines + life_support
   dark — the engines never fit the lift trial. A "lowest priority sheds
   first" reading alone predicts the wrong lit set here.

3. **Pump gating is same-tick only if the gate pass runs BEFORE
   `air.step`.** The rig tick order is pool.rebalance → gate pump tags →
   air.step; the mutation ladder (M6) proves the test discriminates the
   swapped order via an air-level pin (50.0 + 5·0.03125 vs +6·… at the
   shed tick). Derived-attr reads CANNOT witness step ordering — they
   read post-tick state; only reservoir levels can.

4. **fp64 + kSim_dt exactness:** 1.875·fl64(1/60) rounds to exactly
   0.03125 (product error 4.3e-19 < half-ulp 3.5e-18), so pump-per-tick
   arithmetic is binary-exact for this rate; hand pins like
   `100 - 31*2 + 30*0.03125` hold bit-exactly under `==`.

5. **Move-semantics trap for pointer-owning composition:** the
   pipeline/pool/net hold raw pointers into the StatsSet/ModifierStack;
   a composition object returned BY VALUE must heap-indirect the
   pointees or the move-out of `create()` dangles them (ASan caught it
   on first run; fix = `unique_ptr<StatsSet/ModifierStack>` members).

6. **Redundancy diagnosis, not test failure:** the rig's facet
   auto-resolution filter (action AND target) initially survived an
   ignore-target mutation because the sample hull's only repair-facet
   host named every wire — action-vs-target selection is unobservable
   until a second host names a strict subset. Discriminator added as a
   test-scoped synthetic facet row on the loaded hull (seat_pilot names
   w_engL only, berth_1 names w_engR): M3 then caught in 1 assertion.

## SB.2 console findings (2026-12-17)

7. **A zero-value flat_add is not a legal modifier** — `ModifierStack`
   rejects it. The reactor restore path therefore DROPS the source's
   modifiers (`remove_source`) at cumulative delta 0; leaving the old one
   in place silently keeps a damaged supply (mutation C2, 4 assertions).

8. **Net-dark zeroes draws too, not just functions.** After the two-tier
   breach severs the section's wire row, the powered systems'
   `power.draw.<instance>` attrs read 0 through the net — the pool sees
   only life support's authored draw. Oversubscription arithmetic must be
   computed on NET-surviving draws, not the authored table (predicted
   17300, real 10000; the pinned transcript caught it).

9. **Console transcript = one byte-pinned string.** The whole 43-tick
   session (echoes + five dashboards + refusals + two hash lines) is
   asserted equal to a hand-written expectation, and run twice. This
   catches format drift, ordering drift (C5), double-newline (C1), and
   refusal-text drift (C7) that per-line CHECKs would miss.

10. **Single-separator law:** `show()` ends its block with '\n'; the
    script runner appends one only when output doesn't already end in
    '\n'. (Mutation C1: 9 assertions — the transcript layout is load-
    bearing for the byte pin.)

## SB.3 host findings (2026-12-17)

11. **State convergence makes the HASH check alone insufficient.** The
    `--inject` probe (one extra tick on the replay rig) shifts every
    timeline echo and dashboard air value — the TRANSCRIPT check fires —
    yet the FINAL stats hash can still match, because the canned script's
    end-state depends only on per-section vent/pump step COUNTS, which the
    shift preserves (breach/door/patch verbs are absolute set-ops). The
    replay self-check is therefore an OR over (transcript, final hash);
    the evidence file shows exactly this case: "transcript DIFFERS,
    hash 0e09... vs 0e09...". A hash-only determinism check would call
    that run clean.

## Composition decisions made here (PLAN #19e "later composition")

- Life-support attrs are keyed per SECTION (`atmo.pump.<section>`,
  `atmo.leak.dmg.<section>`, `atmo.<section>`), function attrs per
  INSTANCE (`thrust.force.<instance>`), power draw/priority per
  MANAGED role (`power.draw.<instance>`, `priority.<instance>`) so one
  def type (life_support) can drive many pools independently. This is
  the shape the simbox proved playable; Phase 11 crew verbs should reuse
  it unchanged.
- The rig refuses at create() on any authored/cooked mismatch
  (unmounted role, duplicate role, edge section not in graph, NaN seed)
  with deterministic messages — never fails open.
- Rail discipline: door flips ride `rail_kind::door_flip` (index =
  mount index + 1) so a future player/crew verb feeds the SAME channel
  the rig's scripted verbs use.

## What is NOT here (deliberately)

- No continuous physical sims (node voltages, fluid atmosphere, packet
  nets) — PLAN #26b/#62d decided graph-facts + reservoir primitives.
- No player verbs (rung C) and no NPC crew (rung D / Phase 11): the rig
  is verb-channel-neutral.

## Findings 12-15 (SB.9-SB.11, 2026-12-17)
12. The def golden is load-bearing: any cooked-def edit must regen via
    VE_GOLDEN_UPDATE=1 AND re-pin the stream CHECKs (count + payload bytes)
    - the stream pin proves layout, the payload pin catches drift.
13. ModifierStack::remove_source UNREGISTERS the source ("drops its
    modifiers with it", modifiers.h:90). add_modifier on an unregistered
    source returns source_unknown - if the caller ignores the result it is
    a silent no-op. Console reactor full-restore hit exactly this.
14. stack_policy::exclusive REJECTS identity collisions (modifiers.cpp:78)
    rather than replacing - a "set the value again" verb must swap
    (remove source / re-add), never re-add. Pre-fix the console's 2nd+
    non-restore 'reactor' delta was silently dropped; the web slider
    surfaced it because setpoints emit repeated increments.
15. GUI lesson: queue user INTENTS as closures re-evaluated after the
    round-trip, never raw command strings - a replayed string acts on
    stale world state (produced the refused: cut 'w_fire_ctrl' double).
