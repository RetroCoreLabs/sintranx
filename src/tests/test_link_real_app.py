#!/usr/bin/env python3
# test_link_real_app.py - sintranx linked over HDLC-over-TCP with a real SINTRAN III on nd100x, the real
# CONNECT-TO from each into the other (ctest entry link_real_app; PLAN.md Phase 2).
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
# Usage: test_link_real_app.py <path of sintranx> <path of tools/sintranx_mcp.py's folder>
# Needs Norsk Data files that are not in this repository; without any of them the test says NOT RUN and
# ends with code 77:
#   SX_COS_CONN_TO_PROG  COS-CONN-TO-E02:PROG
#   SX_ND100X            the nd100x program (the run-one-machine emulator)
#   SX_ND100_PACK        the SMD pack with SINTRAN III VSX/500 L (ND5000.IMG of the nd100x repository)
#   ndtool on PATH       to put COS-CONN-TO-E02:PROG on a copy of the pack
#
# The real side is system 100 (LANEA), the pack's own CPU number, on a copy of the pack made for this run;
# its HDLC line 1 connects as a client to sintranx, which is system 200 (LANEB) and listens (the key
# "link" of SINTRANX/settings/XMSG.json, net/xlink.h). The real side's set-up is the one of nd-lang
# docs/measurements/connect-to-sintranx-lane2-2026-12-08.md: SET-AVAILABLE, XMSG-COMMAND
# DEFINE-LOCAL-SYSTEM 100, DEFINE-REMOTE-NAME 100,LANEA,100, START-LINK,1360,,,-1,,,
# DEFINE-REMOTE-NAME 100,LANEB,200, DEFINE-FRIEND-SYSTEM LANEB, EXIT, START-TADADM.
# Then: CONNECT-TO on sintranx into LANEA (ESCAPE, SYSTEM, empty password, WHO-IS-ON, LOGOUT, the LOCAL
# character NUL, back to @), and the real CONNECT-TO into LANEB (the same, back to @ after its own
# one-minute idle time). Both programs are this test's own children and are ended by their handles.

import atexit
import json
import os
import re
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
ND100X = os.environ.get("SX_ND100X", "")
PACK = os.environ.get("SX_ND100_PACK", "")
missing = [name for name, path in (("SX_COS_CONN_TO_PROG", PROG), ("SX_ND100X", ND100X), ("SX_ND100_PACK", PACK))
           if not path or not os.path.isfile(path)]
if shutil.which("ndtool") is None:
    missing.append("ndtool on PATH")
if missing:
    print("NOT RUN: missing " + ", ".join(missing))
    sys.exit(77)

ENV = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_RENDER_DRIVER="software")
CR = "\r"
WORK = tempfile.mkdtemp(prefix="sxlinkreal")
atexit.register(shutil.rmtree, WORK, True)

# The machine of nd-lang tools/image/lane2-lib.sh (lane2_machine_ini) plus HDLC line 1.
MACHINE = """[machine]
cpu = ND120CX
fpp = 32

[controller.smd.0]
enabled = yes
disk0 = ND5000.IMG

[boot]
device = smd.0.0

[mfbus]
size      = 8
base_page = 04100B

[mfbus.part.0]
pages   = 4096
nd100   = yes
nd500_p = yes
nd500_d = yes

[controller.octobus.0]
enabled = yes

[nd5000.1]
enabled = yes
station = 070B

[controller.hdlc.1]
mode = client
host = 127.0.0.1
port = {port}
"""


def free_port():
    """A TCP port nobody listens on now, never 5800 or 5811 (in use by other sessions)."""
    while True:
        s = socket.socket()
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
        s.close()
        if port not in (5800, 5811):
            return port


def text_of(screen):
    return "\n".join(line.rstrip() for line in screen.splitlines())


class Real:
    """The real SINTRAN on nd100x --pipe: keys go to its standard input, the console to a file."""

    def __init__(self, port):
        self.dir = os.path.join(WORK, "real")
        os.makedirs(self.dir)
        pack = os.path.join(self.dir, "ND5000.IMG")
        shutil.copyfile(PACK, pack)
        r = subprocess.run(["ndtool", "--put", PROG, "SYSTEM/COS-CONN-TO-E02:PROG", pack],
                           capture_output=True, text=True)
        if r.returncode != 0:
            raise RuntimeError("ndtool --put: " + r.stdout + r.stderr)
        with open(os.path.join(self.dir, "machine.ini"), "w", encoding="ascii") as f:
            f.write(MACHINE.format(port=port))
        self.log = open(os.path.join(self.dir, "console.log"), "wb")
        self.proc = subprocess.Popen([ND100X, "--config", "machine.ini", "--pipe"], cwd=self.dir,
                                     stdin=subprocess.PIPE, stdout=self.log, stderr=subprocess.DEVNULL)
        self.mark = 0

    def text(self):
        with open(os.path.join(self.dir, "console.log"), "rb") as f:
            data = f.read()
        return data, re.sub(r"\x1b\[[0-9;]*[A-Za-z]", "", data.decode("latin-1")).replace("\r", "").replace("\0", "")

    def keys(self, s):
        self.mark = len(self.text()[0])
        self.proc.stdin.write(s.encode("latin-1"))
        self.proc.stdin.flush()

    def expect(self, want, secs):
        end = time.monotonic() + secs
        while time.monotonic() < end:
            data, _ = self.text()
            new = re.sub(r"\x1b\[[0-9;]*[A-Za-z]", "", data[self.mark:].decode("latin-1"))
            if want in new.replace("\r", "").replace("\0", ""):
                return True
            if self.proc.poll() is not None:
                return False
            time.sleep(0.1)
        return False

    def say(self, line, want, secs=30):
        self.keys(line + CR)
        return self.expect(want, secs)

    def end(self):
        self.proc.kill()
        self.proc.wait()
        self.log.close()


def run_steps(sx, t, steps, bad, who):
    screen = ""
    for text, keys, want in steps:
        sx.send(t, text, keys)
        end = time.monotonic() + 90
        screen = text_of(sx.settle(t, 1500, 60000))
        while want and want not in screen and "[STOP]" not in screen and time.monotonic() < end:
            screen = text_of(sx.settle(t, 1500, 60000))
        if "[STOP]" in screen or (want and want not in screen):
            bad.append(f"{who}: {want!r} not seen after {text or keys!r}:\n{screen}")
            return None
    return screen


def main():
    sx_port = free_port()
    root = os.path.join(WORK, "sx")
    for folder in ("SYSTEM", "SCRATCH", os.path.join("SINTRANX", "settings")):
        os.makedirs(os.path.join(root, folder))
    system = {"name": "SYSTEM", "directory_index": 0, "user_index": 0, "ndfs.password": 0,
              "ndfs.last_entered": 3138388347, "ndfs.enter_count": 17, "ndfs.user_date_created": 3251425861,
              "ndfs.pages_reserved": 24750, "ndfs.pages_used": 0, "ndfs.default_file_access": 1271}
    with open(os.path.join(root, "USERS.JSON"), "w", encoding="ascii") as f:
        json.dump({"users": [system]}, f)
    with open(os.path.join(root, "SINTRANX", "settings", "XMSG.json"), "w", encoding="ascii") as f:
        json.dump({"system_number": 200, "system_name": "LANEB",
                   "link": {"mode": "listen", "address": "127.0.0.1", "port": sx_port, "logical_unit": 752,
                            "remote_number": 100, "remote_name": "LANEA"}}, f)
    shutil.copyfile(PROG, os.path.join(root, "SYSTEM", "COS-CONN-TO-E02.PROG"))
    proc = subprocess.Popen([sys.argv[1], "--root", root, "--user", "SYSTEM", "--exit-after", "900000",
                             "--mcp-port", "0"], env=ENV, text=True, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    log = []
    port = None
    for line in proc.stderr:
        log.append(line.rstrip())
        if "MCP server on port " in line:
            port = int(line.rsplit(" ", 1)[1])
            break
    if port is None:
        print("FAIL: sintranx ended early:\n" + "\n".join(log))
        return 1
    threading.Thread(target=lambda: [log.append(x.rstrip()) for x in proc.stderr], daemon=True).start()
    real = Real(sx_port)
    bad = []
    try:
        sx = Sintranx(port)
        t = sx.terminals()[0]
        sx.settle(t, 1000, 30000)
        if not real.expect("SINTRAN III RUNNING", 240):
            bad.append("real: no SINTRAN III RUNNING in 240 s")
            return 1
        real.expect("MTAD server initiated", 60)
        for _ in range(10):
            real.keys("\033")
            if real.expect("ENTER", 3):
                break
        real.keys("SYSTEM\r\r")
        setup = [("SET-AVAILABLE", "@"), ("XMSG-COMMAND", "XMSG"), ("DEFINE-LOCAL-SYSTEM 100", "Ok"),
                 ("DEFINE-REMOTE-NAME 100,LANEA,100", "Ok"), ("START-LINK,1360,,,-1,,", "Link started"),
                 ("DEFINE-REMOTE-NAME 100,LANEB,200", "Ok"), ("DEFINE-FRIEND-SYSTEM", "ystem"), ("LANEB", "Ok"),
                 ("EXIT", "@"), ("START-TADADM", "@")]
        if not real.expect("@", 30):
            bad.append("real: no log-in as SYSTEM")
            return 1
        for line, want in setup:
            if not real.say(line, want, 60):
                bad.append(f"real: {want!r} not seen after {line!r}")
                return 1
        if run_steps(sx, t, [("START-TADADM" + CR, None, None)], bad, "LANEB") is None:
            return 1
        screen = run_steps(sx, t, [("COS-CONN-TO-E02 LANEA" + CR, None, "TAD LOGICAL UNIT NO:"),
                                   ("", ["ESCAPE"], "ENTER"),
                                   ("SYSTEM" + CR, None, "PASSWORD:"),
                                   (CR, None, "OK"),
                                   ("WHO-IS-ON" + CR, None, "768  SYSTEM"),
                                   ("LOGOUT" + CR, None, "--EXIT--"),
                                   ("", ["NUL"], "Returning to: LANEB")], bad, "LANEB -> LANEA")
        if screen is not None:
            lines = [x for x in screen.splitlines() if x.strip()]
            if not lines or lines[-1].strip() != "@":
                bad.append(f"LANEB -> LANEA: the last line is not the @ prompt: {lines[-1:]!r}")
        steps = [("COS-CONN-TO-E02", "C-T:"), ("CONNECT-TO LANEB", "ESTABLISHED")]
        ok = all(real.say(line, want, 60) for line, want in steps)
        ok = ok and (real.keys("\033") or real.expect("ENTER", 30))
        ok = ok and (real.keys("SYSTEM\r") or real.expect("PASSWORD", 30))
        ok = ok and real.say("", "OK") and real.say("WHO-IS-ON", "768  SYSTEM") and real.say("LOGOUT", "--EXIT--")
        ok = ok and real.expect("Returning to: LANEA", 120) and real.expect("\n@", 30)
        if not ok:
            bad.append("LANEA -> LANEB: the real CONNECT-TO did not come back to @:\n" + real.text()[1][-2000:])
    finally:
        real.end()
        try:
            Sintranx(port).quit()
            proc.wait(timeout=30)
        except Exception:  # noqa: BLE001 - the handle below ends it in any case
            pass
        proc.kill()
        proc.wait()
        for b in bad:
            print("FAIL: " + b)
    if bad:
        print("\n".join(log[-40:]))
        return 1
    print("PASS: CONNECT-TO sintranx -> real SINTRAN and real SINTRAN -> sintranx, both back to @")
    return 0


sys.exit(main())
