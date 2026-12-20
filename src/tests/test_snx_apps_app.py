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
# a key sort. Then, as SYSTEM, the dialogs: Add system (LANEB 200, LANE2 100), the same name again
# refused with XROUT's XRDDF text, Add route (LANEB via LANE2), a route via an unknown name refused,
# Save as mode file (XMSG-SAVED:MODE holds XMSG-COMMAND's lines), Remove route (the
# name stays). The close box ends the program.
# The round trip, when the real XMSG-COMMAND is at hand (SINTRANX_XMSG_COMMAND, default
# ~/sintranx-test/root/SYSTEM/XMSG-COMMAND.PROG): a fresh root runs @MODE XMSG-SAVED,TERMINAL and
# the window there must show the same systems and routes. sintranx is this test's own child, ended
# by its handle.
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
import sx_testdata  # noqa: E402

ENV = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_RENDER_DRIVER="software")
TITLE = "XMSG systems and routes"


def wait_for_port(proc):
    while True:
        line = proc.stderr.readline()
        if line == "":
            raise SystemExit("sintranx ended before its MCP server listened")
        if "MCP server on port " in line:
            return int(line.rsplit(" ", 1)[1])


def until(what, check, seconds=20, show=None):
    """check() becomes true within seconds; returns its last value. show: what to print on a failure."""
    end = time.monotonic() + seconds
    got = check()
    while not got and time.monotonic() < end:
        time.sleep(0.05)
        got = check()
    if not got:
        if show is not None:
            print(show())
        raise SystemExit(f"FAIL: {what}")
    return got


def dialog(sx, keys_to_open, title, steps):
    """Open a dialog from the main window with a key, then type each (text, keys) into it."""
    sx.type_into(TITLE, text=keys_to_open)
    until(f"the {title} dialog opens", lambda: title in sx.windows())
    for text, keys in steps:
        sx.type_into(title, text=text, keys=keys)


def rows_of(sx):
    """The rows of both lists, without the chosen-row mark."""
    return [[w for w in line.split() if w != ">"] for line in sx.read_window(TITLE).splitlines()
            if line.startswith("  ")]


def start(root, env, port_arg="0"):
    proc = subprocess.Popen([sys.argv[1], "--root", root, "--user", "SYSTEM", "--exit-after",
                             "90000", "--mcp-port", port_arg], env=env, text=True,
                            stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    return proc, Sintranx(wait_for_port(proc))


def make_root(built):
    root = tempfile.mkdtemp(prefix="sxsnxapps")
    atexit.register(shutil.rmtree, root, True)
    with open(os.path.join(root, "USERS.JSON"), "w", encoding="ascii") as f:
        json.dump({"users": [{"name": "SYSTEM", "directory_index": 0, "user_index": 0}]}, f)
    os.mkdir(os.path.join(root, "SYSTEM"))
    os.makedirs(os.path.join(root, "SINTRANX", "settings"))
    with open(os.path.join(root, "SINTRANX", "settings", "XMSG.json"), "w", encoding="ascii") as f:
        json.dump({"system_number": 900, "system_name": "SINTRANX"}, f)
    shutil.copy(os.path.join(built, "XMSG-SYSTEMS.SNX"), os.path.join(root, "SYSTEM"))
    return root


def changes(sx, root, bad):
    """The dialogs, as SYSTEM; returns the rows shown after them."""
    dialog(sx, "A", "Add system", [("LANEB", ["Tab"]), ("200", ["Return"])])
    until("LANEB 200 is shown", lambda: ["200", "LANEB", "UNAVAIL."] in rows_of(sx),
          show=lambda: "\n".join(sx.read_window(w) for w in (TITLE, "Add system") if w in sx.windows()))
    dialog(sx, "A", "Add system", [("LANE2", ["Tab"]), ("100", ["Return"])])
    until("LANE2 100 is shown", lambda: ["100", "LANE2", "UNAVAIL."] in rows_of(sx))
    dialog(sx, "A", "Add system", [("LANEB", ["Tab"]), ("300", ["Return"])])
    until("the same name again is refused",
          lambda: "Another port already has this name" in sx.read_window("Add system"))
    sx.type_into("Add system", keys=["Escape"])
    until("Esc closes the dialog", lambda: "Add system" not in sx.windows())
    dialog(sx, "T", "Add route", [("LANEB", ["Tab"]), ("NOSUCH", ["Return"])])
    until("a route via an unknown name is refused",
          lambda: "System name NOSUCH is not known" in sx.read_window("Add route"))
    sx.type_into("Add route", keys=["Escape"])
    until("Esc closes the route dialog", lambda: "Add route" not in sx.windows())
    dialog(sx, "T", "Add route", [("LANEB", ["Tab"]), ("LANE2", ["Return"])])
    until("the route is shown", lambda: "1 route." in sx.read_window(TITLE))
    dialog(sx, "S", "Save as mode file", [("XMSG-SAVED", ["Return"])])
    until("the file is saved", lambda: '"Saved."' in sx.read_window(TITLE))
    with open(os.path.join(root, "SYSTEM", "XMSG-SAVED.MODE"), "rb") as f:
        text = f.read()
    want = (b"@XMSG-COMMAND\r\nDEFINE-LOCAL-SYSTEM,900\r\nDEFINE-REMOTE-NAME,,LANE2,100\r\n"
            b"DEFINE-REMOTE-NAME,,LANEB,200\r\nDEFINE-SYSTEM-ROUTE,,LANEB,LANE2\r\nEXIT\r\n")
    if text != want:
        bad.append(f"XMSG-SAVED.MODE is {text!r}")
    saved_rows = rows_of(sx)
    # Remove route: choose the route row, Del, the question, Remove (Enter). REMOVE-SYSTEM's XSDSY
    # with parameter 1 only; the name LANEB stays.
    sx.click(TITLE, 100, 318)
    sx.type_into(TITLE, keys=["Delete"])
    until("Del asks before removing", lambda: "Remove route" in sx.windows())
    if "Remove the route to 200 LANEB via 100?" not in sx.read_window("Remove route"):
        bad.append("the remove question")
    sx.type_into("Remove route", keys=["Return"])
    until("the route is removed", lambda: "0 routes." in sx.read_window(TITLE))
    if ["200", "LANEB"] not in rows_of(sx) and ["200", "LANEB", "UNAVAIL."] not in rows_of(sx):
        bad.append(f"LANEB should keep its name after the route is removed: {rows_of(sx)}")
    return saved_rows, text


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
        shown_rows, saved = changes(sx, root, bad)
        sx.close_window(TITLE)
        until("the close box ends the program", lambda: TITLE not in sx.windows())
        prog = sx_testdata.path("SINTRANX_XMSG_COMMAND", "XMSG-COMMAND.PROG")
        sx_testdata.need([prog])
        if os.path.isfile(prog):
            fresh = make_root(built)
            shutil.copy(prog, os.path.join(fresh, "SYSTEM", "XMSG-COMMAND.PROG"))
            with open(os.path.join(fresh, "SYSTEM", "XMSG-SAVED.MODE"), "wb") as f:
                f.write(saved)
            proc2, sx2 = start(fresh, ENV)
            try:
                sx2.send(1, "MODE XMSG-SAVED,TERMINAL", ["Return"])
                sx2.waitfor(1, "EXIT", 30000)
                sx2.settle(1)
                sx2.send(1, "XMSG-SYSTEMS:SNX", ["Return"])
                until("the window opens on the fresh root", lambda: TITLE in sx2.windows())
                until("the fresh root shows the route",
                      lambda: "1 route." in sx2.read_window(TITLE))
                again = rows_of(sx2)
                if again != shown_rows:
                    bad.append(f"after @MODE the rows are {again}, not {shown_rows}")
            finally:
                proc2.kill()
                proc2.wait()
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
