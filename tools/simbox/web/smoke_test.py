#!/usr/bin/env python3
"""SB.5.2 gate — self-attesting smoke for the web bridge's Sim class
(no HTTP layer here; that is 10 lines of plumbing around run()).

Pins the loop law THROUGH the bridge protocol (echo + parsed dashboard):
  fresh ship: tick 0, supply 170000, every system lit, every section 100;
  breach engineering: the cooked row severs w_engL w_engR w_rcs w_sensor
  w_turret; 10 steps vent to 100-10*1.96875-... exact-ish (< 81);
  21 more steps (31 total): atmo.low lands exactly at 38.9375;
  cut w_engL -> engine_L DARK after one tick (sever cascade);
  spare + repair -> lit again (field repair closes the loop);
  door_2 open + bridge breach -> midship vents (air graph through a door).
Exit 0 = all pins held; nonzero = RED with the failing CHECK printed.
Never a ctest case (2.9 host pattern); run after building ve_sim.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from simbox_web import Sim, SimError  # noqa: E402

BIN = os.environ.get("VE_SIM_BIN") or os.path.abspath(
    os.path.join(os.path.dirname(__file__), "..", "..", "..",
                 "build", "tools", "simbox", "ve_sim"))

fails = 0


def check(cond, what):
    global fails
    if not cond:
        fails += 1
        print("FAIL: " + what)
    else:
        print("ok:   " + what)


def air(st, sec):
    return next(s["air"] for s in st["sections"] if s["id"] == sec)


def lit(st, sysid):
    return next(s["lit"] for s in st["systems"] if s["id"] == sysid)


def main():
    try:
        sim = Sim(BIN)
    except SimError as e:
        print("cannot spawn ve_sim: %s (%s)" % (e, BIN))
        return 2

    echo, st = sim.run("")
    check(st["tick"] == 0, "fresh ship at tick 0")
    check(abs(st["power"]["supply"] - 170000.0) < 1e-6, "supply 170000")
    check(all(s["lit"] for s in st["systems"]), "all 6 systems lit")
    check(all(abs(s["air"] - 100.0) < 1e-9 for s in st["sections"]),
          "all 4 sections at 100")

    # cut/repair the SEVER->draw->repair loop on the fresh hull first:
    # draw is the witness (a severed wire zeroes that system's draw on the
    # next rebalance; pool_lit alone does NOT flip -- SB.2 t11 evidence).
    check(abs(st["power"]["draw"] - 67300.0) < 1e-6, "fresh draw 67300")
    echo, st = sim.run("cut w_engL")
    check(echo and echo[0] == "cut w_engL", "cut echo")
    _, st = sim.run("step 1")
    check(abs(st["power"]["draw"] - 42300.0) < 1e-6,
          "engine_L's 25000 W gone after sever (%.0f)" % st["power"]["draw"])
    echo, st = sim.run("spare sp1 wire.spool")
    check(echo and echo[0] == "spare sp1", "spare added")
    echo, st = sim.run("repair w_engL sp1")
    check(echo and echo[0] == "repaired w_engL", "field repair echo")
    _, st = sim.run("step 1")
    check(abs(st["power"]["draw"] - 67300.0) < 1e-6,
          "draw restored by repair (%.0f)" % st["power"]["draw"])

    echo, st = sim.run("breach engineering")
    check(echo and echo[0] == ("breach 'engineering' severed w_engL w_engR "
                               "w_rcs w_sensor w_turret"),
          "engineering breach severs the cooked 5-wire row: %r" % (echo[:1],))

    _, st = sim.run("step 10")
    check(air(st, "engineering") < 81.0 and air(st, "engineering") > 79.0,
          "engineering vented to ~80 after 10 steps (%.5f)"
          % air(st, "engineering"))
    check(abs(air(st, "midship") - 100.0) < 1e-9,
          "midship untouched while door_1 sealed")

    echo, st = sim.run("step 21")  # 31 vent steps total
    check(abs(air(st, "engineering") - 38.9375) < 1e-9,
          "31st vent step lands exactly 38.9375 (%.5f)"
          % air(st, "engineering"))
    check("atmo.low" in next(s["tags"] for s in st["sections"]
                             if s["id"] == "engineering"),
          "atmo.low tag present at <= 40")

    # after the 5-wire row severs, draw is LS-only; a dark life_support
    # would gate the pumps, but here supply holds, so LS stays lit and the
    # pumps keep working against the leak (the SB.2 brownout pins cover
    # the shed path).
    _, st = sim.run("step 1")
    check(abs(st["power"]["draw"] - 10000.0) < 1e-6,
          "all four component systems dark-draw after row sever (%.0f)"
          % st["power"]["draw"])

    echo, st = sim.run("door door_2 open")
    check(echo and echo[0] == "door door_2 open", "door_2 opened")
    echo, st = sim.run("breach bridge")
    check(echo and echo[0].startswith("breach 'bridge' severed"),
          "bridge breach echoes")
    _, st = sim.run("step 20")
    check(air(st, "midship") < 100.0,
          "midship vents through the open door_2 (%.5f)" % air(st, "midship"))

    echo, st = sim.run("patch bridge")
    check(echo and echo[0] == "patched bridge", "patch echo")

    _, st = sim.reset()
    check(st["tick"] == 0 and all(s["lit"] for s in st["systems"]),
          "reset respawns a fresh ship")

    # ---- TB.4: the TACTICAL channel rides the same bridge class ----
    from simbox_web import Tac
    tacbin = os.environ.get("VE_TAC_BIN") or os.path.abspath(
        os.path.join(os.path.dirname(__file__), "..", "..", "..",
                     "build", "tools", "tacbox", "ve_tac"))
    try:
        tac = Tac(tacbin)
    except SimError as e:
        print("cannot spawn ve_tac: %s (%s)" % (e, tacbin))
        return 2

    def tshots(st, side):
        return sum(g["shots"] for g in st[side]["guns"])

    echo, st = tac.run("")
    check(st["tick"] == 0 and st["A"]["assist"] and st["B"]["gunner"] == "manned",
          "fresh duel: tick 0, assists on, gunners manned")
    # Seat verbs first, on the clean fresh duel: mid-duel a KO can drop
    # the seat and shadow these echoes (same lesson as the C++ gate pins).
    echo, st = tac.run("unman B")
    check(echo and echo[0] == "unman B" and st["B"]["gunner"] == "empty",
          "unman B empties the turret seat")
    echo, st = tac.run("man Z")
    check(echo and echo[0].startswith("refused:"), "invalid side refused")
    echo, st = tac.run("man B")
    check(echo and echo[0] == "man B" and st["B"]["gunner"] == "manned",
          "man B re-seats the gunner")
    echo, st = tac.run("step 120")
    check(st["tick"] == 120 and tshots(st, "A") > 0 and tshots(st, "B") > 0,
          "both sides fire after the ~1 s lock")
    # TB.9.4 telemetry: projs ranges ride the block; counts must agree
    check(len(st["projs"]["A"]) == st["proj"]["A"]
          and len(st["projs"]["B"]) == st["proj"]["B"]
          and all(r > 0 for r in st["projs"]["A"]),
          "projs ranges match in-flight counts, all ranges > 0")
    echo, st = tac.run("assist B off")
    check(echo and echo[0] == "assist B off", "assist toggle echoes")
    b_frozen = tshots(st, "B")
    _, st = tac.run("step 420")
    check(tshots(st, "B") == b_frozen and tshots(st, "A") > 0,
          "assist B off freezes B's shots while A keeps firing")
    _, st = tac.reset()
    check(st["tick"] == 0 and tshots(st, "B") == 0,
          "reset respawns a fresh duel")
    tac.p.kill()

    print("SMOKE %s (%d fails)" % ("PASS" if fails == 0 else "FAIL", fails))
    return 0 if fails == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
