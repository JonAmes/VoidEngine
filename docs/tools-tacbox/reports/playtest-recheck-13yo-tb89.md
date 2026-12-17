# 13-year-old persona RE-AUDIT — the fixed tool (TB.8/TB.9 close-out)

Program rule (user, 2026-12-17): every QA pass now includes the 13-year-old
playtester seat alongside the QA seat. This is the persona's re-test of the
tool AFTER all ten original findings were implemented.
Labelled simulation — no actual minor was given the tool; every quote below is
the persona model's output, and every fact it leans on is a real DOM string
from the live seat (full inventory: /tmp/tb89_dom_inventory.json, captured via
CDP from the REV 013 seat, including a LIVE WATCH duel that ended
"★ B DESTROYED — YOU WIN!").

Seat: gemma4:e4b (ollama-gpu1, P5000, resident), temperature 0.0, /no_think.
Prompt: last visit's 10 complaints + the "keep the blueprint look" note + the
DOM inventory. Raw output verbatim below.

## Persona verdict (raw, verbatim)

1. no on-ramp — FIXED ("startcard gives a clear intro... tooltips like 'put the gunner back in the turret seat'")
2. no live mode — FIXED ("LIVE WATCH... see the duel run in real time")
3. cause/effect invisible — FIXED (quotes "IMPACT on A... hull 80% left", "B pilot: WITHDRAW")
4. vocabulary wall — FIXED (quotes the legend "SLANT = distance to the enemy")
5. no goal — FIXED (quotes GOAL line + "B DESTROYED — YOU WIN!")
6. numbers not sights — FIXED (quotes impact lines)
7. no way back — FIXED (REWIND on both panes' button lists)
8. clicks do nothing — FIXED (quotes the VACATE GUNNER tooltip)
9. too small on phone — **STILL BAD** ("no inventory line confirms the layout or size has been fixed")
10. silent — FIXED (quotes the log narration)

NEW ANNOYANCE: "the console placeholders are super confusing...
'tac console: man|unman|assist|weapons|step|show|hash ...'"
Also: "still feels like a lot of buttons to press" (general, unpinned).

OVERALL: "I would play it again... everything I complained about is fixed, and
the log actually tells me what is happening, which is huge... the console
placeholders are still a total mystery."

## Developer adjudication (2026-12-17) — evidence-checked

- #9 STILL BAD — ADJUDICATED NO-ACTION (evidence gap, not product gap): the
  inventory bundle is DOM TEXT only; CSS/layout facts are invisible in it. The
  600 px CDP witness (checklist TB.9.2 box) already proved flex-wrap wrap,
  34 px targets, no horizontal overflow. Re-probed during this close-out: wrap
  confirmed again. The persona correctly refused to believe what it could not
  see — honest behavior, credited; the fix stands.
- #10 FIXED-but-wrong-reason — NOTED: the persona credited the log narration,
  but sound is separate (WebAudio; 12-oscillator witness, TB.9.3). Outcome
  unchanged; reason corrected here so the record is truthful.
- NEW placeholder annoyance — ACCEPTED, FIXED: the console placeholder listed
  raw verb grammar. Now teaches by example:
  "type an order, e.g. step 60  -  weapons A off  -  assist A off  -  unman A gunner"
  (console verbs themselves are pinned law and unchanged). Commit 8ae928f,
  DOM re-witnessed live.
- Developer-side finding from the same inventory (persona did not flag it):
  ASSIST/WEAPONS/step/Checkpoint/Rewind tooltips were SELF-LABEL fallbacks
  ("ASSIST A :: ASSIST A") — fixed in the same commit with curated,
  law-honest explanations (e.g. "targeting assist: ON = the fire computer holds
  a firing solution on B; OFF = the guns cannot lock (click to toggle)"),
  re-witnessed live.
- "Lot of buttons" — noted, no action: the button set mirrors the authored
  gates; removing affordances would break the "affordances mirror law" rule.

VERDICT: the re-audit closes the loop — 8/10 accepted FIXED, 1 evidence gap
already disproven by witness, 1 new annoyance implemented same-day. The tool
passes the two-seat QA (QA seat 7/7 ACCEPT, qa-adjudication-tb89.md; persona
seat this doc).
