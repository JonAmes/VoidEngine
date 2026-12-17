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
