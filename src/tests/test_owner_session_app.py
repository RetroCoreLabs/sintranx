#!/usr/bin/env python3
# test_owner_session_app.py - the lines a user types in a first session, typed at the real program
# through its MCP server: every XMSG-COMMAND version with LIST-SYSTEMS and LIST-PORTS, CONNECT-TO
# with no name, its own name and an unknown name, and the common @ commands.
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
# Usage: test_owner_session_app.py <path of sintranx> <path of tools/sintranx_mcp.py's folder>
#
# The programs are Norsk Data files that are not in this repository. SX_ND_SYSTEM_DIR names a folder
# that holds them (a sintranx root's SYSTEM folder): XMSG-COMMAND-J00.PROG, XMSG-COMMAND-L03.PROG,
# XMSG-COMMAND.PROG and CONNECT-TO.PROG. Without the folder or one of them the test says NOT RUN and
# ends with code 77.
#
# The cases come from nd-lang docs/measurements/owner-style-test-2026-12-13.md. A case that fails
# today is marked XFAIL with the BUGS entry that names it. An XFAIL case that passes is reported as
# XPASS and fails the test, so the mark is taken away by hand once the fix has landed; an XFAIL case
# is never skipped.
#
# The root is made for this run (no XMSG link: a test copy never connects to another machine).

import atexit
import json
import os
import shutil
import subprocess
import sys
import tempfile
import threading

sys.path.insert(0, sys.argv[2])
from sintranx_mcp import Sintranx, SintranxError  # noqa: E402

PROGRAMS = ["XMSG-COMMAND-J00.PROG", "XMSG-COMMAND-L03.PROG", "XMSG-COMMAND.PROG", "CONNECT-TO.PROG"]
ND_DIR = os.environ.get("SX_ND_SYSTEM_DIR", "")
MISSING = [p for p in PROGRAMS if not ND_DIR or not os.path.isfile(os.path.join(ND_DIR, p))]
if MISSING:
    print("NOT RUN: set SX_ND_SYSTEM_DIR to a folder that holds " + ", ".join(MISSING))
    sys.exit(77)

ENV = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_RENDER_DRIVER="software")
CR = chr(13)

# (name, lines typed one after the other at a new terminal, text that must be in the output,
#  texts that must not be in it, the BUGS entry when the case fails today, else None).
# Every case also fails on "[STOP]" and on "not in sintranx yet".
CASES = [
    ("XMSG-COMMAND-J00 starts", ["XMSG-COMMAND-J00"], "X-C:", [], None),
    ("XMSG-COMMAND-J00 LIST-SYSTEMS", ["XMSG-COMMAND-J00", "LIST-SYSTEMS"], "X-C:", [], None),
    ("XMSG-COMMAND-J00 LIST-PORTS", ["XMSG-COMMAND-J00", "LIST-PORTS"], "X-C:", [], None),
    # LIST-SYSTEMS of the L03 program asks "XROUT system?" and "System?"; RETURN at both, then the
    # system table (nd-lang docs/measurements/xfabr-lane2-2026-12-13.md, lane 2).
    ("XMSG-COMMAND-L03 LIST-SYSTEMS", ["XMSG-COMMAND-L03", "LIST-SYSTEMS", "", ""], "System table status:", [],
     None),
    ("XMSG-COMMAND-L03 LIST-PORTS", ["XMSG-COMMAND-L03", "LIST-PORTS"], "X-C:", [], None),
    ("XMSG-COMMAND LIST-SYSTEMS", ["XMSG-COMMAND", "LIST-SYSTEMS", "", ""], "System table status:", [],
     None),
    ("XMSG-COMMAND LIST-PORTS", ["XMSG-COMMAND", "LIST-PORTS"], "X-C:", [], None),
    ("XMSG-COMMAND ? and EXIT", ["XMSG-COMMAND", "?", "EXIT"], "List-Version", [], None),
    ("CONNECT-TO with no name", ["CONNECT-TO"], "C-T:", [], None),
    ("CONNECT-TO an unknown name", ["CONNECT-TO NOSUCH"], "Unknown remote system name NOSUCH", [], None),
    ("CONNECT-TO its own name", ["CONNECT-TO SINTRANX"], "C-T:", [], None),
    ("WHO-IS-ON", ["WHO-IS-ON"], "SYSTEM", [], None),
    ("DATCL", ["DATCL"], "DECEMBER", [], None),
    ("TERMINAL-STATUS", ["TERMINAL-STATUS"], "@", [], "sintranx BUGS S94"),
    ("LIST-USERS", ["LIST-USERS", "", ""], "PACK-ONE:SYSTEM", [], None),
    ("file commands", ["CREATE-FILE OWNTEST:SYMB,0", 'COPY-FILE "OWNTEST2:SYMB",OWNTEST:SYMB',
                       "LIST-FILES OWNTEST,,TERMINAL", "DELETE-FILE OWNTEST2:SYMB",
                       "DELETE-FILE OWNTEST:SYMB", "LIST-FILES OWNTEST,,TERMINAL"],
     "OWNTEST2:SYMB;1", ["NO SUCH FILE NAME"], None),
    ("SET-TERMINAL-TYPE asks", ["SET-TERMINAL-TYPE", "", ""], "TERMINAL TYPE:", [], None),
]


def make_root():
    root = tempfile.mkdtemp(prefix="sxowner")
    atexit.register(shutil.rmtree, root, True)
    atexit.register(shutil.rmtree, root + "-DUMPS", True)
    system = {"name": "SYSTEM", "directory_index": 0, "user_index": 0, "ndfs.password": 0,
              "ndfs.last_entered": 3138388347, "ndfs.enter_count": 17, "ndfs.user_date_created": 3251425861,
              "ndfs.pages_reserved": 24750, "ndfs.pages_used": 0, "ndfs.default_file_access": 1271}
    with open(os.path.join(root, "USERS.JSON"), "w", encoding="ascii") as f:
        json.dump({"users": [system]}, f)
    for folder in ("SYSTEM", "SCRATCH", os.path.join("SINTRANX", "settings")):
        os.makedirs(os.path.join(root, folder))
    with open(os.path.join(root, "SINTRANX", "settings", "XMSG.json"), "w", encoding="ascii") as f:
        json.dump({"system_number": 900, "system_name": "SINTRANX"}, f)
    for p in PROGRAMS:
        shutil.copyfile(os.path.join(ND_DIR, p), os.path.join(root, "SYSTEM", p))
    return root


def wait_for_port(proc):
    for line in proc.stderr:
        if "MCP server on port " in line:
            threading.Thread(target=lambda: [None for _ in proc.stderr], daemon=True).start()
            return int(line.rsplit(" ", 1)[1])
    raise RuntimeError(f"sintranx ended early, code {proc.wait()}")


def typed(sx, term, lines):
    """Type each line with CR; after each, wait until the screen has been still for 1.5 s.
    Returns every byte written to the terminal, as text."""
    mark, _ = sx.output(term, 1 << 62)
    start = mark
    for line in lines:
        sx.send(term, line + CR)
        try:
            sx.settle(term, 1500, 30000)
        except SintranxError:
            pass
    _, data = sx.output(term, start)
    return data.decode("latin-1").replace(CR, "")


def failure(out, want, never):
    for bad in ["[STOP]", "not in sintranx yet"] + never:
        if bad in out:
            return "has " + repr(bad)
    if want not in out:
        return "no " + repr(want)
    return None


def main():
    proc = subprocess.Popen([sys.argv[1], "--root", make_root(), "--user", "SYSTEM", "--exit-after", "600000",
                             "--mcp-port", "0"], env=ENV, text=True,
                            stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    red = 0
    try:
        sx = Sintranx(wait_for_port(proc))
        for name, lines, want, never, bug in CASES:
            term = sx.open_terminal()
            sx.settle(term, 800, 30000)
            out = typed(sx, term, lines)
            why = failure(out, want, never)
            try:
                sx.close_terminal(term)
            except SintranxError:
                pass  # a line typed (EXIT, LOGOUT) closed it already
            for w in sx.window_rows():
                if w[1] != "terminal":  # a question the close asked (programs left)
                    sx.close_window(str(w[0]))
            if bug is None and why is None:
                print("PASS  " + name)
            elif bug is None:
                red += 1
                print("FAIL  " + name + ": " + why + "\n" + out)
            elif why is not None:
                print("XFAIL " + name + " (" + bug + "): " + why)
            else:
                red += 1
                print("XPASS " + name + " (" + bug + "): passes now, take the XFAIL mark away")
    finally:
        proc.kill()
        proc.wait()
    print(f"{len(CASES) - red} of {len(CASES)} as expected")
    return 1 if red else 0


if __name__ == "__main__":
    sys.exit(main())
