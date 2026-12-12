#!/usr/bin/env python3
# test_link_app.py - two sintranx linked over TCP on 127.0.0.1, the real CONNECT-TO from each to the
# other, driven through their MCP servers (ctest entry link_app; PLAN.md Phase 2).
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
# Usage: test_link_app.py <path of sintranx> <path of tools/sintranx_mcp.py's folder>
# The program COS-CONN-TO-E02:PROG is a Norsk Data file that is not in this repository: its path is
# taken from SX_COS_CONN_TO_PROG. Without it the test says NOT RUN and ends with code 77.
#
# System SXA (number 100) listens, system SXB (number 901) connects; each names the other in the key
# "link" of SINTRANX/settings/XMSG.json (net/xlink.h). Each has its own root, made for this run, and
# its own MCP port (--mcp-port 0). On the target, terminal 1 types START-TADADM; on the other,
# COS-CONN-TO-E02 <target>, ESCAPE, ENTER SYSTEM with no password, WHO-IS-ON, LOGOUT and the LOCAL
# character (NUL), the steps test_connect_to_app.py takes on one machine, then the same the other way.
# Both programs are this test's own children and are ended by their handles.

import atexit
import json
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time

sys.path.insert(0, sys.argv[2])
from sintranx_mcp import Sintranx  # noqa: E402

PROG = os.environ.get("SX_COS_CONN_TO_PROG", "")
if not PROG or not os.path.isfile(PROG):
    print("NOT RUN: set SX_COS_CONN_TO_PROG to the path of COS-CONN-TO-E02:PROG")
    sys.exit(77)

ENV = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_RENDER_DRIVER="software")
CR = chr(13)
LU = 752  # START-LINK,1360 on lane 2 (1360B)


def free_port():
    """A TCP port nobody listens on now, never 5800 or 5811 (in use by other sessions)."""
    while True:
        s = socket.socket()
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
        s.close()
        if port not in (5800, 5811):
            return port


def make_root(number, name, link):
    root = tempfile.mkdtemp(prefix="sxlink")
    atexit.register(shutil.rmtree, root, True)
    # The dumps of ended programs go beside the root (root + "-DUMPS", as test_run.c remove_tree).
    atexit.register(shutil.rmtree, root + "-DUMPS", True)
    system = {"name": "SYSTEM", "directory_index": 0, "user_index": 0, "ndfs.password": 0,
              "ndfs.last_entered": 3138388347, "ndfs.enter_count": 17, "ndfs.user_date_created": 3251425861,
              "ndfs.pages_reserved": 24750, "ndfs.pages_used": 0, "ndfs.default_file_access": 1271}
    with open(os.path.join(root, "USERS.JSON"), "w", encoding="ascii") as f:
        json.dump({"users": [system]}, f)
    for folder in ("SYSTEM", "SCRATCH", os.path.join("SINTRANX", "settings")):
        os.makedirs(os.path.join(root, folder))
    with open(os.path.join(root, "SINTRANX", "settings", "XMSG.json"), "w", encoding="ascii") as f:
        json.dump({"system_number": number, "system_name": name, "link": link}, f)
    shutil.copyfile(PROG, os.path.join(root, "SYSTEM", "COS-CONN-TO-E02.PROG"))
    return root


def text_of(screen):
    return "\n".join(line.rstrip() for line in screen.splitlines())


class Side:
    def __init__(self, exe, number, name, link):
        self.name = name
        self.log = []
        self.proc = subprocess.Popen([exe, "--root", make_root(number, name, link), "--user", "SYSTEM",
                                      "--exit-after", "280000", "--mcp-port", "0"], env=ENV, text=True,
                                     stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
        port = None
        for line in self.proc.stderr:
            self.log.append(line.rstrip())
            if "MCP server on port " in line:
                port = int(line.rsplit(" ", 1)[1])
                break
        if port is None:
            raise RuntimeError(f"{name} ended early, code {self.proc.wait()}:\n" + "\n".join(self.log))
        threading.Thread(target=lambda: [self.log.append(x.rstrip()) for x in self.proc.stderr], daemon=True).start()
        self.sx = Sintranx(port)
        self.t = self.sx.terminals()[0]
        self.sx.settle(self.t, 1000, 30000)

    def end(self):
        try:
            self.sx.quit()
            self.proc.wait(timeout=30)
        except Exception:  # noqa: BLE001 - the handle below ends it in any case
            pass
        self.proc.kill()
        self.proc.wait()


def run_steps(side, steps, bad):
    screen = ""
    for text, keys, want in steps:
        side.sx.send(side.t, text, keys)
        end = time.monotonic() + 60
        screen = text_of(side.sx.settle(side.t, 1500, 60000))
        while want is not None and want not in screen and "[STOP]" not in screen and time.monotonic() < end:
            screen = text_of(side.sx.settle(side.t, 1500, 60000))
        if "[STOP]" in screen:
            bad.append(f"{side.name} stopped after {text or keys!r}:\n{screen}")
            return None
        if want is not None and want not in screen:
            bad.append(f"{side.name}: {want!r} not on the screen after {text or keys!r}:\n{screen}")
            return None
    return screen


def connect(src, dst, bad, first=None):
    """The real CONNECT-TO from src to dst, as test_connect_to_app.py does it on one machine. first: the
    command typed to start it (default the program with dst's name, from @)."""
    if run_steps(dst, [("START-TADADM" + CR, None, None)], bad) is None:
        return
    steps = [((first or "COS-CONN-TO-E02 " + dst.name) + CR, None, "TAD LOGICAL UNIT NO:"),
             ("", ["ESCAPE"], "ENTER"),
             ("SYSTEM" + CR, None, "PASSWORD:"),
             (CR, None, "OK"),
             ("WHO-IS-ON" + CR, None, "SYSTEM"),
             ("LOGOUT" + CR, None, "--EXIT--"),
             ("", ["NUL"], "Returning to: " + src.name)]
    screen = run_steps(src, steps, bad)
    if screen is None:
        return
    for need in ("=== CONNECTION ESTABLISHED ===", "-- DISCONNECTED FROM: " + dst.name + " --"):
        if need not in screen:
            bad.append(f"{src.name} -> {dst.name}: {need!r} not on the screen")
    lines = [line.rstrip() for line in screen.splitlines() if line.strip()]
    if not lines or lines[-1] != "@":
        bad.append(f"{src.name} -> {dst.name}: the last line is not the @ prompt: {lines[-1:]!r}")


def not_running(src, dst, bad):
    """CONNECT-TO from src into dst before dst has TADADM: nobody on dst holds the name *TADADM, so dst's
    XROUT sends the letter back with byte 1 = 02 and src's CONNECT-TO says so (nd-lang
    docs/measurements/connect-to-remote-lane2-2026-12-08.md section 6, lane 2: "UNSUCCESSFUL CONNECT:" and
    "Remote terminal access not running on LANEB")."""
    steps = [("COS-CONN-TO-E02 " + dst.name + CR, None, "Remote terminal access not running on " + dst.name)]
    screen = run_steps(src, steps, bad)
    if screen is None:
        return
    print(f"{src.name} -> {dst.name} with no TADADM there:\n{screen}")
    lines = [line.rstrip() for line in screen.splitlines() if line.strip()]
    if "UNSUCCESSFUL CONNECT:" not in screen or not lines or lines[-1] != "C-T:":
        bad.append(f"{src.name} -> {dst.name}: 'UNSUCCESSFUL CONNECT:' and the C-T: prompt not on the screen")


def main():
    port = free_port()
    exe = sys.argv[1]
    sides = []
    bad = []
    try:
        a = Side(exe, 100, "SXA", {"mode": "listen", "address": "127.0.0.1", "port": port, "logical_unit": LU,
                                    "remote_number": 901, "remote_name": "SXB"})
        sides.append(a)
        b = Side(exe, 901, "SXB", {"mode": "connect", "address": "127.0.0.1", "port": port, "logical_unit": LU,
                                    "remote_number": 100, "remote_name": "SXA"})
        sides.append(b)
        not_running(a, b, bad)
        # CONNECT-TO waits at its own C-T: prompt; lane 2 typed CONNECT-TO <name> there (section 6)
        if not bad:
            connect(a, b, bad, "CONNECT-TO " + b.name)
        if not bad:
            connect(b, a, bad)
    finally:
        for s in sides:
            s.end()
    for s in sides:
        for line in s.log:
            if "XMSG link" in line:
                print(f"{s.name}: {line}")
    for what in bad:
        print("link: " + what)
    print("link: " + ("passed" if not bad else f"{len(bad)} failed"))
    return 1 if bad else 0


sys.exit(main())
