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


class SimError(Exception):
    pass


class Sim:
    """One live ve_sim REPL child; run(cmd) -> (echo_lines, state_dict)."""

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
            raise SimError("ve_sim died at startup: " + self.bin_path)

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
                raise SimError("ve_sim child died mid-run; reset performed")
            lines = []
            while True:
                raw = self.p.stdout.readline()
                if not raw:
                    self._spawn()
                    raise SimError("ve_sim child died mid-run; reset performed")
                line = raw.decode(errors="replace").rstrip("\r\n")
                if line == SENTINEL_ECHO:
                    break
                if line:  # the REPL adds one blank separator after blocks
                    lines.append(line)
        if len(lines) < SHOW_LINES:
            raise SimError("short dashboard: " + repr(lines))
        block = lines[len(lines) - SHOW_LINES:]
        echo = lines[:len(lines) - SHOW_LINES]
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


class Handler(BaseHTTPRequestHandler):
    sim = None      # set on the class before serve_forever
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
        else:
            self._send(404, {"error": "not found"})

    def do_POST(self):
        if self.path != "/api/run":
            self._send(404, {"error": "not found"})
            return
        n = int(self.headers.get("Content-Length", 0))
        try:
            req = json.loads(self.rfile.read(n).decode() or "{}")
            cmd = str(req.get("cmd", ""))
            if req.get("reset"):
                echo, state = self.sim.reset()
            else:
                echo, state = self.sim.run(cmd)
            self._send(200, {"echo": echo, "state": state})
        except (json.JSONDecodeError, SimError) as e:
            self._send(500, {"error": str(e)})


def main():
    ap = argparse.ArgumentParser(description="ve_sim web seat (SB.5)")
    ap.add_argument("--port", type=int, default=8090)
    ap.add_argument("--host", default="0.0.0.0")
    ap.add_argument("--bin", default=DEFAULT_BIN)
    args = ap.parse_args()
    if not os.path.isfile(INDEX):
        print("index.html missing next to this script", file=sys.stderr)
        return 2
    Handler.index_html = open(INDEX, "rb").read()
    try:
        Handler.sim = Sim(args.bin)
    except (SimError, FileNotFoundError) as e:
        print("cannot start ve_sim: %s" % e, file=sys.stderr)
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
    return 0


if __name__ == "__main__":
    sys.exit(main())
