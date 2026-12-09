#!/usr/bin/env python3
# test_snx_apps_app.py - the .snx programs of src/snx-apps in the real program, driven through its
# MCP server (ctest entry snx_apps_app).
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
# Usage: test_snx_apps_app.py <path of sintranx> <tools folder> <src/snx-apps folder>
# Needs wasi-sdk (WASI_SDK in the environment) to build the programs; without it NOT RUN (77).
#
# XMSG-SYSTEMS:SNX on a fresh root whose XMSG system is 900, named SINTRANX: its window (MON 175B
# from a .snx program) shows the local system from XROUT's own answers (XSGNI and XSGSY letters
# through MON 513B) as LIST-SYSTEMS and the route walk give it, no routes; a click on a heading and
# a key sort; the close box ends the program. sintranx is this test's own child, ended by its handle.
import atexit
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, sys.argv[2])
from sintranx_mcp import Sintranx, SintranxError  # noqa: E402

ENV = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_RENDER_DRIVER="software")
TITLE = "XMSG systems and routes"


def wait_for_port(proc):
    while True:
        line = proc.stderr.readline()
        if line == "":
            raise SystemExit("sintranx ended before its MCP server listened")
        if "MCP server on port " in line:
            return int(line.rsplit(" ", 1)[1])


def until(what, check, seconds=20):
    """check() becomes true within seconds; returns its last value."""
    end = time.monotonic() + seconds
    got = check()
    while not got and time.monotonic() < end:
        time.sleep(0.05)
        got = check()
    if not got:
        raise SystemExit(f"FAIL: {what}")
    return got


def main():
    wasi = os.environ.get("WASI_SDK", "")
    if not wasi or not os.access(os.path.join(wasi, "bin", "clang"), os.X_OK):
        print("NOT RUN: WASI_SDK does not name a wasi-sdk folder")
        return 77
    root = tempfile.mkdtemp(prefix="sxsnxapps")
    atexit.register(shutil.rmtree, root, True)
    built = os.path.join(root, "built")
    subprocess.run([os.path.join(sys.argv[3], "build-snx-apps.sh"), built], check=True,
                   stdout=subprocess.DEVNULL)
    with open(os.path.join(root, "USERS.JSON"), "w", encoding="ascii") as f:
        json.dump({"users": [{"name": "SYSTEM", "directory_index": 0, "user_index": 0}]}, f)
    os.mkdir(os.path.join(root, "SYSTEM"))
    os.makedirs(os.path.join(root, "SINTRANX", "settings"))
    with open(os.path.join(root, "SINTRANX", "settings", "XMSG.json"), "w", encoding="ascii") as f:
        json.dump({"system_number": 900, "system_name": "SINTRANX"}, f)
    shutil.copy(os.path.join(built, "XMSG-SYSTEMS.SNX"), os.path.join(root, "SYSTEM"))

    proc = subprocess.Popen([sys.argv[1], "--root", root, "--user", "SYSTEM", "--exit-after",
                             "60000", "--mcp-port", "0"], env=ENV, text=True,
                            stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    try:
        sx = Sintranx(wait_for_port(proc))
        sx.send(1, "XMSG-SYSTEMS:SNX", ["Return"])
        until("the window opens", lambda: TITLE in sx.windows())
        shown = until("the tables are filled",
                      lambda: (lambda t: t if "This system: 900" in t else "")(sx.read_window(TITLE)))
        rows = [line for line in shown.splitlines() if line.startswith("  ")]
        bad = []
        if len(rows) != 1 or rows[0].split() != [">", "900", "SINTRANX", "LOCAL"]:
            bad.append(f"rows {rows}, not the one local system 900 SINTRANX LOCAL")
        if "1 system, 0 routes. This system: 900" not in shown:
            bad.append("the count line")
        if 'button 8,32,144,28 "Number ^"' not in shown:
            bad.append("the systems sorted by number at the start")
        sx.click(TITLE, 200, 46)  # the Name heading
        until("a click on Name sorts by name", lambda: '"Name ^"' in sx.read_window(TITLE))
        sx.type_into(TITLE, text="1")
        until("key 1 sorts by number again", lambda: '"Number ^"' in sx.read_window(TITLE))
        sx.type_into(TITLE, text="5")  # routes by name
        until("key 5 sorts the routes by name",
              lambda: sx.read_window(TITLE).count('"Name ^"') == 1)
        sx.close_window(TITLE)
        until("the close box ends the program", lambda: TITLE not in sx.windows())
        for b in bad:
            print("FAIL:", b)
        print("snx_apps_app:", "failed" if bad else "passed")
        return 1 if bad else 0
    except SintranxError as e:
        print("FAIL:", e)
        return 1
    finally:
        proc.kill()
        proc.wait()


if __name__ == "__main__":
    sys.exit(main())
