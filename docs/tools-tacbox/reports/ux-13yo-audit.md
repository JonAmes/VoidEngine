# TB.6.1 — Playtest audit: "hand it to a 13-year-old"
Simulated persona audit (no actual minor was given the tool — labelled as
required; persona: 13 y/o, plays KSP/Kerbal/Civilization, reads tooltips,
zero aerospace vocabulary, high patience for play, zero patience for
documentation). Every finding cites a real UI fact (DOM inventory of the
live seat at REV 010, 2026-12-17).

## What they'd instantly get
- Big buttons, two tabs, lights and bars that MOVE when you click things.
- REACTOR OFF → everything goes dark. This one lands immediately, and it
  is genuinely funny to a kid. (Keep it.)

## What they'd be missing (ranked by how fast they'd quit)

1. NO ON-RAMP. Zero tooltips on the page ([title]/[aria-label] count = 0),
   no "click here first", no goal. First screen is a drafting sheet with a
   legend written for engineers ("HY+44", "SIGNAL", "ΔW exact"). A 13-year-old
   does not know the page has TWO tabs; the TACTICAL one is the fun one.
2. NO LIVE MODE ON TACTICAL. The engineering tab has a RUN checkbox
   (~realtime); the tactical tab only has +60/+600 jumps. A duel you can't
   watch unfold frame-by-frame is a spreadsheet, not a battle. The scope
   shows nothing in flight between jumps — projectiles exist (proj A/B
   counts) but never APPEAR on the scope.
3. CAUSE AND EFFECT INVISIBLE. "Why did B's turret stop?" — it KO'd. The
   sheet shows `gunner=ko` in small text, but no event marker, no flash,
   no line in the log connecting hit → shield down → KO → silence. The
   log only echoes what YOU typed. A kid learns by seeing what their click
   DID; here the simulation's biggest moments (shield down, overheat, KO,
   hull breach of the enemy, withdraw) are silent to the page.
4. VOCABULARY WALL. Buttons: MAN A / ASSIST B / WEAPONS A. Console
   placeholder: "man|unman|assist|weapons|step|show|hash". Words like
   slant, closure, fsm, engage/withdraw/patrol, ΔW, facet, spool, KO —
   never explained. "MAN A" reads gendered/weird to a 13-year-old; "SEAT
   THE GUNNER"/"CREW TURRET" or just "Gunner: ✔/✖" toggles land instantly.
5. NO GOAL, NO STORY. Nothing says what winning looks like. Add a headline:
   "B's hull reaches 0 = YOU WIN (or the AI pilot does)". Scoreline: who's
   ahead, whose shields fell.
6. NUMBERS > SIGHTS. Shield 80.0/96 renders as numbers AND a bar — but
   hits never flash, the range line never trembles, no tracers. A 13-year-old
   reads pictures; bars are half the fix, flashes/impact marks are the rest.
7. NO WAY BACK. RESET DUEL restarts the ENTIRE duel. There is no pause, no
   scrub, no "undo that button". After a bad click the only recourse is
   nuclear. (Engine law says no undo — but a CONFIRM on destructive buttons
   or a step-back-to-checkpoint ("CHECKPOINT / REWIND") would not lie.)
8. CLICKS VANISH. Deliberate SB.7 law hides step chatter; a kid also loses
   the echo of what the SIM said when they didn't type it (see 3). And
   refused buttons (e.g. UNMAN when nobody's seated) print a calm local
   note a kid won't connect to the greyed lamp they were staring at.
9. TOUCH/MOUSE TARGETS + MOBILE. Buttons are ~11px text on dense
   drafting chrome; the sheet is a fixed 1200×780 viewBox — on a laptop
   trackpad or tablet the sliders/gauges are small. A kid's first device
   is often a phone/tablet; the page is desktop-only.
10. NO SOUND AT ALL. Alarm chirp on shield-down / KO / overheat would do
    more teaching than any label. (Cheat-free: tiny WebAudio beeps, no deps.)

## What NOT to change (the audit explicitly approves)
- The engineering-drawing skin: the kid thought it "looks like a real
  spaceship computer". Keep the chrome; translate the CAPTIONS.
- Law-honesty (no fake medbay, no fake repair, no hidden state): invisible
  to a kid, harmless to keep — just don't let refusals be invisible too.
- Determinism/single-click protocol: not user-facing; untouched by anything
  in this list.

Suggested first-three fixes by impact-per-effort: #2 live watch + in-flight
tracers on the scope, #3 sim-event lines in the log (bridge already sees the
dashboard — diff consecutive states, emit "B shield DOWN", "B gunner KO",
"B WITHDREW"), #5 one-line goal headline + scoreline.
