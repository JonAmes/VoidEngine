# ve_sim web seat SB.5 evidence (2026-12-17)

## run
`python3 tools/simbox/web/simbox_web.py --port 8090 --host 0.0.0.0`
readiness line: `simbox web seat on http://0.0.0.0:8090  (tick 0, supply 170000 W, all systems lit)`

## smoke gate (self-attest, never ctest)
`python3 tools/simbox/web/smoke_test.py` -> exit 0:
SMOKE PASS (0 fails) -- 21 pins: fresh hull all-lit/supply 170000/draw 67300;
cut w_engL -> draw 42300 one tick later; spare+repair -> draw 67300;
engineering breach severs the cooked 5-wire row; 10 steps vent to 80.28125;
31st vent step exactly 38.9375 with atmo.low; row-sever draw 10000;
door_2 open + bridge breach -> midship vents (60.59375); patch echo;
reset respawns tick 0 all-lit.

## bridge API smoke (curl)
POST /api/run {"cmd":"breach engineering"} ->
echo ["breach 'engineering' severed w_engL w_engR w_rcs w_sensor w_turret"],
parsed JSON state (tick/4 sections/power/6 systems).

## browser drive (headless Chromium, Tier-1)
clicked: breach engineering -> step 600 -> tick t605; engineering air 0.0
with atmo.low + atmo.empty badges; other sections hold 100.0 (doors sealed);
power draw dropped to 10000 W (row-sever witness); layout QA: no overflow,
bars/lamps/chips aligned.

## exposure (needs the user's sudo -- agent has no passwordless sudo)
tailnet peer:  sudo ufw allow in on tailscale0 to 100.92.77.66 port 8090 proto tcp comment 'simbox web seat via Tailscale'
LAN peer:      sudo ufw allow in from 100.140.0.0/24 to 10.140.0.212 port 8090 proto tcp comment 'simbox web seat LAN'
(no auth layer: any peer that can route the port can drive the sandbox)

## SB.6 engineering-diagram skin (same date)
Sheet VE-SB-001 (SVG, protocol UNCHANGED). Browser drive on the skin:
- hull strip: hatched air levels, LT bubbles, door bowties with captions
  BELOW the hull, LEAK glyph + arrows on the breached section, duct dash
  animation while any door open;
- single line: reactor source + bus; breakers tri-state colored -- cut=red
  open w/ slash + dashed tail, intact+pool-shed=dim w/ '(shed)' note,
  energized=filled cyan; on reactor -161000 (supply 9000) the drawing
  shows exactly the shipped law: rcs/sensor/turret trial-lifted (no note),
  both engines '(shed)' (25 kW each > budget), life_support dark (10 kW >
  9 kW); w_fire_ctrl drawn as dashed SIGNAL branch (no draw);
- legend box + title block (sheet/rev/scale/clock) asserted via DOM probes
  (vision pass unreliable at small text; DOM textContent probes used);
- reset rebuilds all client state (wires/doors/spares/breached/rdelta);
- spare-consumption fix: successful 'repaired' echo shifts the spare list
  (sp1, sp2 -> sp2 verified in-page);
- injection audit: console echo text reaches the page ONLY via logLine
  (textContent, inert); every SVG text node comes from fixed tables or
  parsed numbers -- free-typed console text cannot reach innerHTML.
Commit: 4fb06e3 (bridge/smoke untouched; smoke still green by construction).
