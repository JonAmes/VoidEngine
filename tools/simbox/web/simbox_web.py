#!/usr/bin/env python3
"""tools-simbox SB.5.2 — web bridge over the ve_sim REPL.

Stdlib only. Keeps exactly ONE live ve_sim child (REPL mode) behind a lock;
every browser action POSTs one console line. The bridge always appends
`show` + a sentinel line (`__end__`, which the console answers with the
deterministic `unknown command: __end__` and mutates nothing), then reads
until the sentinel. The sample rig's show block is FIXED at 12 lines
(tick + 4 air + power + 6 sys), so state = the 12 lines before the
sentinel and the command echo = everything before that.

Zero engine/console changes (SB.5 doctrine): doors/wires/spares render
state is derived client-side from the echoes themselves.

Exit contract (main): 0 on clean Ctrl-C; 2 cannot spawn ve_sim (path
printed); the module refuses an unreadable index.html at boot. smoke_test.py
is this bridge's gate — run it, not ctest (2.9 host pattern: never a ci case).
"""
import argparse
import json
import os
import re
import subprocess
import sys
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HERE = os.path.dirname(os.path.abspath(__file__))
INDEX = os.path.join(HERE, "index.html")
DEFAULT_BIN = os.path.abspath(os.path.join(HERE, "..", "..", "..",
                                          "build", "tools", "simbox", "ve_sim"))
SENTINEL = "__end__"
SENTINEL_ECHO = "unknown command: " + SENTINEL
SHOW_LINES = 12  # tick + 4 air + power + 6 sys for the sample hull

AIR_RE = re.compile(r"^air (\S+)=([-\d.]+) tags=(.*)$")
POW_RE = re.compile(r"^power supply=([-\d.]+) draw=([-\d.]+)$")
TICK_RE = re.compile(r"^tick (\d+)$")
SYS_RE = re.compile(r"^sys (\S+) (lit|dark)$")

DEFAULT_TAC_BIN = os.path.abspath(os.path.join(HERE, "..", "..", "..",
                                               "build", "tools", "tacbox",
                                               "ve_tac"))
# TB.4: ve_tac's show block is FIXED at 9 lines (tick + slant + proj +
# per side: side line + 2 gun lines).
TAC_TICK_RE = re.compile(r"^tick (\d+)$")
TAC_SLANT_RE = re.compile(r"^slant ([-\d.]+) closure ([-\d.]+)$")
TAC_PROJ_RE = re.compile(r"^proj A (\d+) B (\d+)$")
TAC_SIDE_RE = re.compile(
    r"^([AB]) fsm=(\w+) lock=(lit|dark) weapons=(on|off) assist=(on|off) "
    r"shield=([-\d.]+)/([-\d.]+) hull=([-\d.]+)/([-\d.]+) "
    r"gunner=(manned|empty|ko)$")
TAC_PROJS_RE = re.compile(r"^projs (A|B) (.+)$")
TAC_GUN_RE = re.compile(
    r"^  gun (\w+) (manned|empty) shots=(\d+) heat=([-\d.]+)/([-\d.]+)"
    r"( OVERHEAT)?$")


class SimError(Exception):
    pass


class Sim:
    """One live REPL child (ve_sim or ve_tac, same protocol);
    run(cmd) -> (echo_lines, state_dict). Subclasses override the
    dashboard geometry (show_lines) and _parse."""

    show_lines = SHOW_LINES
    name = "ve_sim"

    def __init__(self, bin_path):
        self.bin_path = bin_path
        self.lock = threading.Lock()
        self.p = None
        self._spawn()

    def _spawn(self):
        if self.p is not None:
            try:
                self.p.stdin.write(b"quit\n")
                self.p.stdin.flush()
            except OSError:
                pass
            self.p.kill()
        self.p = subprocess.Popen([self.bin_path],
                                  stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE)
        assert self.p.stdin and self.p.stdout  # PIPE contract above
        banner = self.p.stdout.readline()
        if not banner:
            raise SimError(self.name + " died at startup: " + self.bin_path)

    def reset(self):
        with self.lock:
            self._spawn()
        return self.run("")

    def run(self, cmd):
        cmd = " ".join(str(cmd).split())[:256]
        if cmd == "quit":
            raise SimError("quit is the GUI's reset button, not a verb")
        with self.lock:
            if self.p.poll() is not None:
                self._spawn()
            w = self.p.stdin
            try:
                if cmd:
                    w.write((cmd + "\n").encode())
                w.write(b"show\n" + SENTINEL.encode() + b"\n")
                w.flush()
            except OSError:
                self._spawn()
                raise SimError(self.name + " child died mid-run; reset performed")
            lines = []
            while True:
                raw = self.p.stdout.readline()
                if not raw:
                    self._spawn()
                    raise SimError(self.name + " child died mid-run; reset performed")
                line = raw.decode(errors="replace").rstrip("\r\n")
                if line == SENTINEL_ECHO:
                    break
                if line:  # the REPL adds one blank separator after blocks
                    lines.append(line)
        if len(lines) < self.show_lines:
            raise SimError("short dashboard: " + repr(lines))
        block = lines[len(lines) - self.show_lines:]
        echo = lines[:len(lines) - self.show_lines]
        return echo, self._parse(block)

    @staticmethod
    def _parse(block):
        st = {"tick": None, "sections": [], "power": {}, "systems": []}
        for ln in block:
            m = TICK_RE.match(ln)
            if m:
                st["tick"] = int(m.group(1))
                continue
            m = AIR_RE.match(ln)
            if m:
                tags = [t for t in m.group(3).split(",") if t and t != "-"]
                st["sections"].append({"id": m.group(1),
                                       "air": float(m.group(2)),
                                       "tags": tags})
                continue
            m = POW_RE.match(ln)
            if m:
                st["power"] = {"supply": float(m.group(1)),
                               "draw": float(m.group(2))}
                continue
            m = SYS_RE.match(ln)
            if m:
                st["systems"].append({"id": m.group(1),
                                      "lit": m.group(2) == "lit"})
        if st["tick"] is None or len(st["sections"]) != 4 or len(st["systems"]) != 6:
            raise SimError("unparseable dashboard: " + repr(block))
        return st


class Tac(Sim):
    """TB.4/TB.9.4: ve_tac child (same REPL protocol, 11-line dashboard)."""

    show_lines = 11
    name = "ve_tac"

    @staticmethod
    def _parse(block):
        st = {"tick": None, "slant": None, "closure": None, "proj": {},
              "projs": {"A": [], "B": []}, "A": None, "B": None}
        for ln in block:
            m = TAC_TICK_RE.match(ln)
            if m:
                st["tick"] = int(m.group(1)); continue
            m = TAC_SLANT_RE.match(ln)
            if m:
                st["slant"] = float(m.group(1)); st["closure"] = float(m.group(2))
                continue
            m = TAC_PROJ_RE.match(ln)
            if m:
                st["proj"] = {"A": int(m.group(1)), "B": int(m.group(2))}
                continue
            m = TAC_PROJS_RE.match(ln)
            if m:
                rest = m.group(2)
                st["projs"][m.group(1)] = (
                    [] if rest == "-" else [float(x) for x in rest.split()])
                continue
            m = TAC_SIDE_RE.match(ln)
            if m:
                st[m.group(1)] = {
                    "id": m.group(1), "fsm": m.group(2),
                    "lock": m.group(3) == "lit",
                    "weapons": m.group(4) == "on", "assist": m.group(5) == "on",
                    "shield": float(m.group(6)), "shield_cap": float(m.group(7)),
                    "hull": float(m.group(8)), "hull_max": float(m.group(9)),
                    "gunner": m.group(10), "guns": []}
                continue
            m = TAC_GUN_RE.match(ln)
            if m and st["A"] is not None:
                gun = {"name": m.group(1), "manned": m.group(2) == "manned",
                       "shots": int(m.group(3)), "heat": float(m.group(4)),
                       "heat_limit": float(m.group(5)),
                       "overheat": m.group(6) is not None}
                (st["B"] if st["B"] is not None else st["A"])["guns"].append(gun)
        if (st["tick"] is None or st["A"] is None or st["B"] is None
                or len(st["A"]["guns"]) != 2 or len(st["B"]["guns"]) != 2):
            raise SimError("unparseable tac dashboard: " + repr(block))
        return st


class Handler(BaseHTTPRequestHandler):
    sim = None      # set on the class before serve_forever
    tac = None      # TB.4: the ve_tac child (TACTICAL tab)
    index_html = b""

    def log_message(self, format, *args):  # quiet
        pass

    def _send(self, code, body, ctype="application/json"):
        data = body if isinstance(body, bytes) else json.dumps(body).encode()
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Access-Control-Allow-Origin", "*")
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        if self.path in ("/", "/index.html"):
            self._send(200, self.index_html, "text/html; charset=utf-8")
        elif self.path == "/api/state":
            try:
                self._send(200, {"echo": [], "state": self.sim.run("")[1]})
            except SimError as e:
                self._send(500, {"error": str(e)})
        elif self.path == "/api/tac/state":
            try:
                self._send(200, {"echo": [], "state": self.tac.run("")[1]})
            except SimError as e:
                self._send(500, {"error": str(e)})
        else:
            self._send(404, {"error": "not found"})

    def do_POST(self):
        if self.path == "/api/run":
            sess = self.sim
        elif self.path == "/api/tac/run":
            sess = self.tac
        else:
            self._send(404, {"error": "not found"})
            return
        n = int(self.headers.get("Content-Length", 0))
        try:
            req = json.loads(self.rfile.read(n).decode() or "{}")
            cmd = str(req.get("cmd", ""))
            if req.get("reset"):
                echo, state = sess.reset()
            else:
                echo, state = sess.run(cmd)
            self._send(200, {"echo": echo, "state": state})
        except (json.JSONDecodeError, SimError) as e:
            self._send(500, {"error": str(e)})


def main():
    ap = argparse.ArgumentParser(description="ve_sim web seat (SB.5)")
    ap.add_argument("--port", type=int, default=8090)
    ap.add_argument("--host", default="0.0.0.0")
    ap.add_argument("--bin", default=DEFAULT_BIN)
    ap.add_argument("--tac-bin", default=DEFAULT_TAC_BIN)
    args = ap.parse_args()
    if not os.path.isfile(INDEX):
        print("index.html missing next to this script", file=sys.stderr)
        return 2
    Handler.index_html = open(INDEX, "rb").read()
    try:
        Handler.sim = Sim(args.bin)
        Handler.tac = Tac(args.tac_bin)
    except (SimError, FileNotFoundError) as e:
        print("cannot start ve_sim/ve_tac: %s" % e, file=sys.stderr)
        return 2
    srv = ThreadingHTTPServer((args.host, args.port), Handler)
    echo, st = Handler.sim.run("")
    print("simbox web seat on http://%s:%d  (tick %s, supply %.0f W, all "
          "systems %s)" % (args.host, args.port, st["tick"],
                           st["power"]["supply"],
                           "lit" if all(s["lit"] for s in st["systems"])
                           else "mixed"), flush=True)
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        Handler.sim.p.kill()
        Handler.tac.p.kill()
    return 0


if __name__ == "__main__":
    sys.exit(main())
