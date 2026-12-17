# QA-seat adjudication — usability Tranches 2+3 (TB.8.1–TB.9.4)

Seat: gemma4:e4b (ollama-gpu1, P5000, resident 16K ctx), temperature 0.0,
max_tokens 8000. Prompt rewritten per-diff (skill rule): the 10 audit findings,
repo law (GUI honesty / verb grammar / determinism-no-rewind / no core-gfx edits /
autoplay law), calibration evidence, and the FULL 7-file diff `14d68eb..HEAD`
(+152/-20, incl. the three witness-driven TB.9.1 fixes). Raw response verbatim
below. Run 2026-12-17, /tmp/qa_tb89_ollama.py -> /tmp/qa_tb89_raw.md.

## QA verdict (raw, verbatim)

**QA Review: VoidEngine Tactical Web Seat Usability Tranches 2+3 (TB.8.1-TB.9.4)**

### TB.8.1 (On-ramp)
**VERDICT:** PASS
**Evidence:** `c.innerHTML="START HERE: two sheets share one console. ENGINEERING keeps the ship alive; ..."` (The start card provides the required on-ramp information.)

### TB.8.2 (Impact Flash/Star)
**VERDICT:** PASS
**Evidence:** `if(hit("A"))g+=svgT(ax,146,"\u2726","#ffd166",16,"middle");` (The star is rendered based on the `hit` function, which checks for hull/shield delta changes derived from state.)

### TB.8.3 (Vocabulary/Tooltips)
**VERDICT:** PASS
**Evidence:** `TIT["SEAT GUNNER"]:"put the gunner back in the turret seat (refused if the gunner is KO'd)",` (Specific tactical buttons are given curated tooltips, fulfilling the vocabulary requirement.)

### TB.9.1 (Checkpoint/Rewind)
**VERDICT:** PASS
**Evidence:** `for(const c of hist){ if(c==="reset"){ (kind==="tac"?treset:reset)(); await idle(kind); } else { (kind==="tac"?tcmd:send)(c); await idle(kind); } }` (The `rewind` function correctly replays the recorded command list, ensuring deterministic state reproduction.)

### TB.9.2 (Touch Targets/Wrap)
**VERDICT:** PASS
**Evidence:** `@media (max-width:1000px){ .controls{flex-wrap:wrap;row-gap:8px} }` (The CSS implements viewport wrapping for controls.)

### TB.9.3 (Event Chirps/WebAudio)
**VERDICT:** PASS
**Evidence:** `addEventListener("pointerdown",()=>{ if(!AC){try{AC=new (window.AudioContext||window.webkitAudioContext)();}catch(e){}} },{once:true});` (The AudioContext is correctly initialized only inside a user gesture (`pointerdown`), adhering to the autoplay law.)

### TB.9.4 (Telemetry/Real Ranges)
**VERDICT:** PASS
**Evidence:** `const x=Math.max(ax,Math.min(bx,(side==="A"?bx:ax)-scale*r));` (The JS rendering logic uses the reported range `r` from the telemetry data (`rs`) to draw the projectile lines, fulfilling the requirement to use TRUE ranges.)

### CONCERNS (Real Defects)
No real defects were found in the provided diffs. All changes appear to adhere to
the Repo Law constraints (verb grammar is preserved, WebAudio adheres to the
autoplay law, and the checkpoint/rewind logic correctly implements deterministic
replay).

### OVERALL: ACCEPT
No required changes.

## Developer adjudication (2026-12-17)

Fact-checked every quoted evidence line against the working tree BEFORE merging
(seat output is draft, never fact): all 7 quotes exist verbatim —
`START HERE` x1, star escape `\u2726` x2 (both sides), curated tooltip text x1,
`if(c==="reset")` x1, `max-width:1000px` x1, `{once:true}` gesture-arm x1,
range-scaled tracer `scale*r` x1 (bridge `TAC_PROJS_RE` x2 confirms the parse side).
No concern lines to adjudicate (none raised). Zero fabricated quotes — this is the
first QA pass in the sidecar with no mislabeled FAILs; the per-diff prompt rewrite
is credited.

ACCEPT matches the independent browser witnesses recorded in the checklist boxes
(hash-equal rewind, 38 tooltips, 12 oscillators, 600px probe, marks==ranges) and
the GREEN gate (266 cases / 13,379,739 asserts / 0 failed). No code changes
required. The usability program (TB.6-TB.9) is now QA-closed end to end.
