#!/usr/bin/env python3
# test_connect_to_commands_app.py - the C-T: commands and the local character of the real CONNECT-TO,
# driven through the MCP server (ctest entry connect_to_commands_app).
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
# Usage: test_connect_to_commands_app.py <path of sintranx> <path of tools/sintranx_mcp.py's folder>
# Needs COS-CONN-TO-E02:PROG (a Norsk Data file not in this repository) named in SX_COS_CONN_TO_PROG;
# without it the test says NOT RUN and ends with code 77. SX_TEST_SHOW=1 prints every output.
#
# The items are those of the COSMOS User Guide ND-60.163.4 (ids as in NDInsight
# Operations/Cosmos/COSMOS-USER-COMMANDS-COMPACT.md and nd-lang docs/cosmos-coverage.md). The texts
# looked for are the ones the same program printed on lane 2 (SINTRAN III VSX/500 L on nd100x, nd-lang
# docs/measurements/cosmos-user-commands-lane2-2026-12-09.md section 1); where they differ from the
# manual's version D texts, that file says so. Not checked here because sintranx is not there yet:
# the CR LF that lane 2 echoes after a C-T: command, LIST-SYSTEMS and CONNECT-TO of an unknown name
# (both stop by name), listed in nd-lang docs/not-implemented-stops.md.
#
# One sintranx (system 100, LANE2) runs TADADM and the real CONNECT-TO on terminal 0:
#   CT1  COS-CONN-TO-E02 with no system gives the C-T: prompt;
#   CT9  HELP,,, lists the commands, the local-character sentence first;
#   CT11 LIST-LOCAL-CHARACTER, CT12 LIST-TIMEOUT-VALUES;
#   CT17 CONNECT-TO a system no link reaches (LANEB 200 named with the real XMSG-COMMAND, no link
#        started): "UNSUCCESSFUL CONNECT:" / "Remote system LANEB not available", as lane 2 printed
#        (nd-lang docs/measurements/xmsg-command-lane2-2026-12-09.md section 5). Needs XMSG-COMMAND.PROG
#        (SX_XMSG_COMMAND_PROG, default beside COS-CONN-TO-E02.PROG); without it this item says NOT RUN.
#   CT14 SERVICE-PROGRAM: CT-SERV:, HELP asks COMMAND:, CHANGE-LOCAL-CHARACTER 0 prints nothing,
#        EXIT back to C-T: (nd-lang docs/measurements/connect-to-g9-lane2-2026-12-12.md);
#   CT15 SCRIPT at CT-SERV: is Illegal command (same page);
#   CT13 EXIT back to @;
#   CT2  COS-CONN-TO-E02 100: the number is taken as a name, UNSUCCESSFUL CONNECT (same page);
#   CT3  COS-CONN-TO-E02 LANE2: the LOCAL CHARACTER line;
#   CT6  the local character once while logged in: the RETYPE line, and the connection stays;
#   CT16 COS-CONN-TO-E02 LANE2 inside the connection: TERMINAL ACCESS DENIED (same page);
#   CT5  the local character twice while logged in: disconnected, back at @;
#   CT2  CONNECT-TO with an empty SYSTEM NAME: connects to the own system (same page).
# The program is this test's own child and is ended by its handle.

import atexit
import json
import os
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

XMSG_COMMAND = os.environ.get("SX_XMSG_COMMAND_PROG",
                              os.path.join(os.path.dirname(PROG), "XMSG-COMMAND.PROG"))
SHOW = os.environ.get("SX_TEST_SHOW", "") == "1"
ENV = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_RENDER_DRIVER="software")
CR = chr(13)


def make_root():
    root = tempfile.mkdtemp(prefix="sxctcmd")
    atexit.register(shutil.rmtree, root, True)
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
    if os.path.isfile(XMSG_COMMAND):
        shutil.copyfile(XMSG_COMMAND, os.path.join(root, "SYSTEM", "XMSG-COMMAND.PROG"))
    return root


def wait_for_port(proc):
    for line in proc.stderr:
        if "MCP server on port " in line:
            threading.Thread(target=lambda: [None for _ in proc.stderr], daemon=True).start()
            return int(line.rsplit(" ", 1)[1])
    raise RuntimeError(f"sintranx ended early, code {proc.wait()}")


class Term:
    """Terminal 0: what is typed, and the text written to the terminal since the last step."""

    def __init__(self, sx):
        self.sx = sx
        self.t = sx.terminals()[0]
        self.count, _ = sx.output(self.t, 0)
        sx.settle(self.t, 1000, 30000)
        self.count, _ = sx.output(self.t, 0)

    def step(self, text, keys=None, want=None, quiet_ms=1500, limit_s=60):
        """Type text (and keys); wait until want is in the new output (or the screen is quiet when
        want is None). Returns the new output as text, CR LF made LF, NUL shown as <NUL>."""
        self.sx.send(self.t, text, keys)
        end = time.monotonic() + limit_s
        got = b""
        while True:
            self.sx.settle(self.t, quiet_ms, 60000)
            self.count, more = self.sx.output(self.t, self.count)
            got += more
            out = got.decode("latin-1").replace("\r\n", "\n").replace("\r", "").replace("\0", "<NUL>")
            if want is None or want in out or "[STOP]" in out or time.monotonic() > end:
                break
        if SHOW:
            print(f"---- {text!r} {keys or ''}\n{out}")
        return out


def main():
    proc = subprocess.Popen([sys.argv[1], "--root", make_root(), "--user", "SYSTEM", "--exit-after", "280000",
                             "--mcp-port", "0"], env=ENV, text=True,
                            stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    bad = []

    def expect(out, what, texts):
        for text in texts:
            if text not in out:
                bad.append(f"{what}: {text!r} not in the output:\n{out}")

    try:
        sx = Sintranx(wait_for_port(proc))
        t = Term(sx)
        if os.path.isfile(XMSG_COMMAND):
            t.step("XMSG-COMMAND" + CR, want=":")
            t.step("DEFINE-REMOTE-NAME,,LANEB,200" + CR, want="Ok")
            t.step("EXIT" + CR, want="@")
        else:
            print("connect_to_commands: CT17 NOT RUN: no XMSG-COMMAND.PROG at", XMSG_COMMAND)
        t.step("START-TADADM" + CR)
        out = t.step("COS-CONN-TO-E02" + CR, want="C-T:")
        expect(out, "CT1", ["COSMOS CONNECT-TO PROGRAM VERSION - E02", "C-T:"])
        out = t.step("HELP,,," + CR, want="SERVICE-PROGRAM")
        expect(out, "CT9", ["The ASCII character : 0 octal, will terminate your connection if",
                            "typed twice within 3 seconds.After you log out, the remote connection",
                            "can be terminated by typing this character once.",
                            "HELP  <COMMAND: >", "LIST-SYSTEMS  <SYSTEM-NAME: >", "CONNECT-TO  <SYSTEM NAME: >",
                            "LIST-LOCAL-CHARACTER", "LIST-TIMEOUT-VALUES", "EXIT", "SERVICE-PROGRAM"])
        out = t.step("LIST-LOCAL-CHARACTER" + CR, want="C-T:")
        expect(out, "CT11", ["OCTAL VALUE OF LOCAL CHARACTER: 0\nC-T:"])
        out = t.step("LIST-TIMEOUT-VALUES" + CR, want="C-T:")
        expect(out, "CT12", ["TIMEOUT ON\nNumber of minutes inactive when not logged in: 1\n"
                             "Number of minutes inactive when logged in    : 30\nC-T:"])
        if os.path.isfile(XMSG_COMMAND):
            out = t.step("CONNECT-TO LANEB" + CR, want="C-T:")
            expect(out, "CT17", ["\nUNSUCCESSFUL CONNECT:\nRemote system LANEB not available\n"])
        out = t.step("SERVICE-PROGRAM" + CR, want="CT-SERV:")
        expect(out, "CT14", ["\nCONNECT-TO service-program - Version E02.\nCT-SERV: "])
        out = t.step("HELP" + CR, want="COMMAND:")
        expect(out, "CT14", ["COMMAND: "])
        out = t.step("CHANGE-LOCAL-CHARACTER" + CR, want="CT-SERV:")
        expect(out, "CT14", ["\n          CHANGE-LOCAL-CHARACTER  <ASCII VALUE: >\nCT-SERV: "])
        out = t.step("SCRIPT" + CR, want="CT-SERV:")
        expect(out, "CT15", ["\n\nIllegal command\nCT-SERV: "])
        out = t.step("CHANGE-LOCAL-CHARACTER 0" + CR, want="CT-SERV:")
        expect(out, "CT14", ["CHANGE-LOCAL-CHARACTER 0\n\nCT-SERV: "])
        out = t.step("EXIT" + CR, want="C-T:")
        expect(out, "CT14", ["EXIT\n\nC-T: "])
        out = t.step("EXIT" + CR, want="@")
        expect(out, "CT13", ["@"])
        if "C-T:" in out.split("EXIT", 1)[-1]:
            bad.append("CT13: still at C-T: after EXIT:\n" + out)
        out = t.step("COS-CONN-TO-E02 100" + CR, want="C-T:")
        expect(out, "CT2", ["\nUNSUCCESSFUL CONNECT:\nUnknown remote system name 100\nC-T: "])
        out = t.step("EXIT" + CR, want="@")
        out = t.step("COS-CONN-TO-E02 LANE2" + CR, want="TAD LOGICAL UNIT NO:")
        expect(out, "CT3", ["=== CONNECTION ESTABLISHED ===", "TAD LOGICAL UNIT NO: 768"])
        out = t.step("", ["ESCAPE"], want="ENTER")
        out = t.step("SYSTEM" + CR + CR, want="OK")
        out = t.step("", ["NUL"], quiet_ms=1000)
        # Lane 2 printed nothing for one local character; the manual's "-- To disconnect, RETYPE
        # local-character --" (ND-60.163.4 page 17) is not in E02.
        if out.strip():
            bad.append("CT6: one local character printed something (lane 2: nothing):\n" + out)
        time.sleep(5)  # past the 3-second window: the connection must stay
        out += t.step("WHO-IS-ON" + CR, want="768")
        expect(out, "CT6", ["768"])
        if "DISCONNECTED" in out:
            bad.append("CT6: one local character disconnected:\n" + out)
        out = t.step("COS-CONN-TO-E02 LANE2" + CR, want="R@")
        expect(out, "CT16", ["\nTERMINAL ACCESS DENIED:\nYou are already remotely connected. Please return to\n"
                             "your local system and disconnect before new connection.\n"])
        out = t.step("", ["NUL"], quiet_ms=300, limit_s=1)
        out += t.step("", ["NUL"], want="Returning to:")
        expect(out, "CT5", ["-- DISCONNECTED FROM: LANE2 --", "Returning to: LANE2 , as user: SYSTEM"])
        out = t.step("COS-CONN-TO-E02" + CR, want="C-T:")
        out = t.step("CONNECT-TO" + CR, want="SYSTEM NAME:")
        expect(out, "CT2", ["\nSYSTEM NAME: "])
        out = t.step(CR, want="TAD LOGICAL UNIT NO:")
        expect(out, "CT2", ["\n\n=== CONNECTION ESTABLISHED ===\n    (REMOTE AND LOCAL SYSTEMS ARE THE SAME)\n"
                            "    TAD LOGICAL UNIT NO: "])
        sx.quit()
        proc.wait(timeout=30)
    finally:
        proc.kill()
        proc.wait()
    for what in bad:
        print("connect_to_commands: " + what)
    print("connect_to_commands: " + ("passed" if not bad else f"{len(bad)} failed"))
    return 1 if bad else 0


sys.exit(main())
