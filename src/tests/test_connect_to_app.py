#!/usr/bin/env python3
# test_connect_to_app.py - the real CONNECT-TO on this machine, driven through the MCP server
# (ctest entry connect_to_app; PLAN.md Phase 1).
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
# Usage: test_connect_to_app.py <path of sintranx> <path of tools/sintranx_mcp.py's folder>
# The program COS-CONN-TO-E02:PROG is a Norsk Data file that is not in this repository: its path is
# taken from SX_COS_CONN_TO_PROG. Without it the test says NOT RUN and ends with code 77.
#
# On a root made for this run (SYSTEM with its lane-2 user entry, XMSG system_name LANE2), terminal 1
# types START-TADADM, COS-CONN-TO-E02 LANE2, ESCAPE, ENTER SYSTEM with no password, WHO-IS-ON, LOGOUT
# and the LOCAL character (NUL). The texts looked for are the ones lane 2 printed (nd-lang
# docs/measurements/tad-login-lane2-2026-12-07.md): CONNECTION ESTABLISHED, TAD 768, OK, 768 SYSTEM in
# WHO-IS-ON, --EXIT--, "-- DISCONNECTED FROM: LANE2 --", "Returning to: LANE2 , as user: SYSTEM" and
# the @ prompt after it. The program is this test's own child and is ended by its handle.
#
# With a third argument "timeout" (ctest entry connect_timeout_app, PLAN G9, CT8) no LOCAL character is
# typed after LOGOUT: the TAD, no longer logged in, is held for its idle minute and then let go. Lane 2
# printed (nd-lang docs/measurements/connect-to-remote-lane2-2026-12-08.md section 3, and the same into
# sintranx in connect-to-sintranx-lane2-run2-2026-12-08.md section 2): "-- CONNECTION TIMEOUT --",
# "To ensure that the TADs are available to active users,", "a TAD not logged in cannot be held for more
# than 1 minute.", "-- DISCONNECTED FROM: <system> --", "Returning to: <system> , as user: SYSTEM", "@".

import atexit
import json
import os
import re
import shutil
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

# What lane 2 printed from LOGOUT on (nd-lang docs/measurements/tad-logout-lane2-2026-12-08.md section 3):
# "LOGOUT", the date line " 09.34.47     16 DECEMBER   1988", "--EXIT--", "(Allowed idle time: 1 minute)".
# The date is this machine's own, so only its form is compared.
LOGOUT_LINES = re.compile(r"R@LOGOUT\n \d\d\.\d\d\.\d\d +\d{1,2} [A-Z]+   \d{4}\n--EXIT--\n"
                          r"\(Allowed idle time: 1 minute\)")

TIMEOUT = len(sys.argv) > 3 and sys.argv[3] == "timeout"
# What lane 2 printed when the idle minute after LOGOUT ran out (see the head of this file), blank lines
# left out as text_of keeps them; each line must follow the one before.
TIMEOUT_LINES = ["-- CONNECTION TIMEOUT --",
                 "To ensure that the TADs are available to active users,",
                 "a TAD not logged in cannot be held for more than 1 minute.",
                 "-- DISCONNECTED FROM: LANE2 --",
                 "Returning to: LANE2 , as user: SYSTEM",
                 "@"]

ENV = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_RENDER_DRIVER="software")
CR = chr(13)


def make_root():
    root = tempfile.mkdtemp(prefix="sxconn")
    atexit.register(shutil.rmtree, root, True)
    # The dumps of ended programs go beside the root (root + "-DUMPS", as test_run.c remove_tree).
    atexit.register(shutil.rmtree, root + "-DUMPS", True)
    # SYSTEM as on the lane-2 pack (ndmonlib docs/users-json.md): a create with pages needs both page keys.
    # 44B GetUserEntry gives the whole entry, so every key it reads is there.
    system = {"name": "SYSTEM", "directory_index": 0, "user_index": 0, "ndfs.password": 0,
              "ndfs.last_entered": 3138388347, "ndfs.enter_count": 17, "ndfs.user_date_created": 3251425861,
              "ndfs.pages_reserved": 24750, "ndfs.pages_used": 0, "ndfs.default_file_access": 1271}
    with open(os.path.join(root, "USERS.JSON"), "w", encoding="ascii") as f:
        json.dump({"users": [system]}, f)
    for folder in ("SYSTEM", "SCRATCH", os.path.join("SINTRANX", "settings")):
        os.makedirs(os.path.join(root, folder))
    with open(os.path.join(root, "SINTRANX", "settings", "XMSG.json"), "w", encoding="ascii") as f:
        json.dump({"system_number": 100, "system_name": "LANE2"}, f)
    shutil.copyfile(PROG, os.path.join(root, "SYSTEM", "COS-CONN-TO-E02.PROG"))
    return root


def text_of(screen):
    """The screen with the trailing spaces of every line taken off (each line is padded to 80)."""
    return "\n".join(line.rstrip() for line in screen.splitlines())


def wait_for_port(proc):
    for line in proc.stderr:
        if "MCP server on port " in line:
            threading.Thread(target=lambda: [None for _ in proc.stderr], daemon=True).start()
            return int(line.rsplit(" ", 1)[1])
    raise RuntimeError(f"sintranx ended early, code {proc.wait()}")


def main():
    proc = subprocess.Popen([sys.argv[1], "--root", make_root(), "--user", "SYSTEM", "--exit-after", "240000",
                             "--mcp-port", "0"], env=ENV, text=True,
                            stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    bad = []
    try:
        sx = Sintranx(wait_for_port(proc))
        t = sx.terminals()[0]
        sx.settle(t, 1000, 30000)
        # (what is typed, named keys, the text that must be on the screen after it)
        steps = [("START-TADADM" + CR, None, None),
                 ("COS-CONN-TO-E02 LANE2" + CR, None, "TAD LOGICAL UNIT NO: 768"),
                 ("", ["ESCAPE"], "SINTRAN III - VSX/500 L\n\nENTER"),
                 ("SYSTEM" + CR, None, "PASSWORD:"),
                 (CR, None, "OK"),
                 ("WHO-IS-ON" + CR, None, "768  SYSTEM"),
                 ("LOGOUT" + CR, None, "--EXIT--"),
                 ("", ["NUL"], "Returning to: LANE2 , as user: SYSTEM")]
        if TIMEOUT:
            steps = steps[:-1]  # no LOCAL character: the idle minute runs out instead
        for text, keys, want in steps:
            sx.send(t, text, keys)
            end = time.monotonic() + 60
            screen = text_of(sx.settle(t, 1500, 60000))
            while want is not None and want not in screen and "[STOP]" not in screen and time.monotonic() < end:
                screen = text_of(sx.settle(t, 1500, 60000))
            if "[STOP]" in screen:
                bad.append("stopped after " + repr(text or keys) + ":\n" + screen)
                break
            if want is not None and want not in screen:
                bad.append(repr(want) + " not on the screen after " + repr(text or keys) + ":\n" + screen)
                break
            if text == "LOGOUT" + CR and not LOGOUT_LINES.search(screen):
                bad.append("the LOGOUT lines are not as on lane 2:\n" + screen)
                break
        if not bad and TIMEOUT:
            # 90 s for the minute, counted from the LOGOUT, and the poll that notices it.
            end = time.monotonic() + 90
            screen = text_of(sx.settle(t, 1500, 60000))
            while "Returning to:" not in screen and "[STOP]" not in screen and time.monotonic() < end:
                screen = text_of(sx.settle(t, 1500, 60000))
            lines = [line.rstrip() for line in screen.splitlines() if line.strip()]
            at = lines.index(TIMEOUT_LINES[0]) if TIMEOUT_LINES[0] in lines else -1
            if at < 0 or lines[at:at + len(TIMEOUT_LINES)] != TIMEOUT_LINES:
                bad.append("the idle-minute lines are not as on lane 2:\n" + screen)
        if not bad:
            lines = [line.rstrip() for line in screen.splitlines() if line.strip()]
            # In the timeout run the established lines may have gone off the top of the 25 lines.
            needs = ("-- DISCONNECTED FROM: LANE2 --",) if TIMEOUT else (
                "=== CONNECTION ESTABLISHED ===", "-- DISCONNECTED FROM: LANE2 --")
            for need in needs:
                if need not in screen:
                    bad.append(repr(need) + " not on the screen")
            if not lines or lines[-1] != "@":
                bad.append("the last line is not the @ prompt: " + repr(lines[-1:] if lines else ""))
        sx.quit()
        proc.wait(timeout=30)
    finally:
        proc.kill()
        proc.wait()
    for what in bad:
        print("connect_to: " + what)
    print("connect_to: " + ("passed" if not bad else f"{len(bad)} failed"))
    return 1 if bad else 0


sys.exit(main())
