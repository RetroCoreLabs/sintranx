#!/usr/bin/env python3
# test_led_app.py - LED, the ND-500 screen editor, draws its screen in a terminal window (ctest entry
# led_app; BUGS S15, PLAN O7): the screen control it sends is carried out, not printed as text.
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
# Usage: test_led_app.py <path of sintranx> <path of tools/sintranx_mcp.py's folder>
# Needs files that are not in this repository; without them the test says NOT RUN, code 77:
#   SX_LED_DOM    the Norsk Data program LED-NEW.DOM
#   SX_ND_SYSTEM  the SYSTEM folder of an ND-500 root holding the Norsk Data VTM table
#                 DDBTABLES-E.VTM (DDBTABLES-D.VTM too when it is there), copied into the root's SYSTEM.
#                 Without the table LED prints 'DDBTABLES-D/E :VTM' FILE DOES NOT EXIST (PLAN P11).
#
# S15 (2026-12-02): the window showed `<[?3l=(B)0[1;1H[2J...`, the control sequences as text. Seen on
# 2026-12-12 (nd500x 56ef113): row 0 "LED:", row 1 the date, row 2 "Main" (inverse), a line drawing
# at the right of row 0. The test checks those rows and that no sequence of the S15 text shows.

import json
import os
import shutil
import subprocess
import sys
import tempfile
import threading

sys.path.insert(0, sys.argv[2])
from sintranx_mcp import Sintranx  # noqa: E402

LED = os.environ.get("SX_LED_DOM", "")
NDSYS = os.environ.get("SX_ND_SYSTEM", "")
TABLE_E = os.path.join(NDSYS, "DDBTABLES-E.VTM")
TABLE_D = os.path.join(NDSYS, "DDBTABLES-D.VTM")
if not LED or not os.path.isfile(LED) or not NDSYS or not os.path.isfile(TABLE_E):
    print("NOT RUN: set SX_LED_DOM (LED-NEW.DOM) and SX_ND_SYSTEM (a folder with DDBTABLES-E.VTM)")
    sys.exit(77)

ENV = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_RENDER_DRIVER="software")
CR = chr(13)


def make_root():
    root = tempfile.mkdtemp(prefix="sxled")
    with open(os.path.join(root, "USERS.JSON"), "w", encoding="ascii") as f:
        json.dump({"users": [{"name": "SYSTEM", "directory_index": 0, "user_index": 0},
                             {"name": "GUEST", "directory_index": 0, "user_index": 9}]}, f)
    # The terminal type is read from the root's DEVICES.JSON (sintranx 5c874e0, owner 2026-12-12); with none it
    # is 0 and the program asks "What is your terminal type?", as SINTRAN III does. 93: TDV 2200/9S ND-NOTIS,
    # the type make run gives a fresh root.
    with open(os.path.join(root, "DEVICES.JSON"), "w", encoding="ascii") as f:
        json.dump({"terminal_type": 93}, f)
    for user in ("SYSTEM", "GUEST"):
        os.mkdir(os.path.join(root, user))
    shutil.copyfile(LED, os.path.join(root, "SYSTEM", "LED-NEW.DOM"))
    for table in (TABLE_E, TABLE_D):
        if os.path.isfile(table):
            shutil.copyfile(table, os.path.join(root, "SYSTEM", os.path.basename(table)))
    return root


def copy_log(src, sink):
    for line in src:
        sink.write(line)


def wait_for_port(proc):
    for line in proc.stderr:
        if "MCP server on port " in line:
            threading.Thread(target=copy_log, args=(proc.stderr, open(os.devnull, "w")),
                             daemon=True).start()
            return int(line.rsplit(" ", 1)[1])
    raise RuntimeError(f"sintranx ended early, code {proc.wait()}")


def main():
    bad = []

    def check(ok, what):
        if not ok:
            bad.append(what)

    root = make_root()
    proc = subprocess.Popen([sys.argv[1], "--root", root, "--exit-after", "120000", "--mcp-port", "0",
                             "--user", "SYSTEM"], env=ENV, text=True, stdout=subprocess.DEVNULL,
                            stderr=subprocess.PIPE)
    try:
        sx = Sintranx(wait_for_port(proc))
        t = sx.open_terminal()
        sx.waitfor(t, "@", 30000)
        sx.send(t, "LED-NEW:DOM" + CR)
        sx.waitfor(t, "Main", 60000)
        sx.settle(t, 1000, 30000)
        screen = sx.screen(t)
        rows = screen.splitlines()
        check(len(rows) > 2 and rows[0].startswith("LED:"), "row 0 is not LED's prompt:\n" + screen)
        check(len(rows) > 2 and rows[2].startswith("Main"), "row 2 is not Main:\n" + screen)
        for text in ("[?3l", "[1;1H", "[2J", "(B)0", "\x1b"):
            check(text not in screen, f"control sequence {text!r} printed as text:\n" + screen)
        check("FILE DOES NOT EXIST" not in screen, "LED did not find its VTM table:\n" + screen)
        sx.quit()
        proc.wait(timeout=30)
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait()
        shutil.rmtree(root, True)
        shutil.rmtree(root + "-DUMPS", True)
    for what in bad:
        print("led_app: " + what)
    print("led_app: " + ("PASS" if not bad else f"{len(bad)} failed"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
