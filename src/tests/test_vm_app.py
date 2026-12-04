#!/usr/bin/env python3
# test_vm_app.py - the VM manager in the real program, through its MCP server on a free port:
# the start menu row "Virtual machines" opens the window for SYSTEM only, the vm_* tools are
# SYSTEM's only and make, show, edit and delete the JSON definition files in SINTRANX/vms, and
# start and stop are refused because the VM engine is not built
# (src/docs/plan-virtual-machines.md).
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
# Usage: test_vm_app.py <sintranx binary> <folder of sintranx_mcp.py>
import json
import os
import shutil
import subprocess
import sys
import tempfile
import threading
import time

sys.path.insert(0, sys.argv[2])
from sintranx_mcp import Sintranx, SintranxError  # noqa: E402

ENV = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_RENDER_DRIVER="software")
NO_ENGINE = "VM engine not built yet (plan-virtual-machines.md)"
FAILED = []


def check(ok, what):
    print(("ok   " if ok else "FAIL ") + what)
    if not ok:
        FAILED.append(what)


def refused(call, *args, **kwargs):
    """What the tool says when it refuses; None when it does not refuse."""
    try:
        call(*args, **kwargs)
        return None
    except SintranxError as e:
        return str(e)


def drain(stream):
    for _ in stream:
        pass


def wait_window(sx, title, seconds=20):
    """The window list once title is in it: the program makes the window on its own thread."""
    deadline = time.monotonic() + seconds
    windows = sx.windows()
    while title not in windows and time.monotonic() < deadline:
        time.sleep(0.1)
        windows = sx.windows()
    return windows


def main():
    root = tempfile.mkdtemp(prefix="sxvmapp")
    proc = None
    try:
        with open(os.path.join(root, "USERS.JSON"), "w", encoding="ascii") as f:
            json.dump({"users": [{"name": "SYSTEM", "directory_index": 0, "user_index": 0},
                                 {"name": "GUEST", "directory_index": 0, "user_index": 9}]}, f)
        for user in ("SYSTEM", "GUEST"):
            os.mkdir(os.path.join(root, user))
        proc = subprocess.Popen([sys.argv[1], "--root", root, "--exit-after", "60000",
                                 "--mcp-port", "0"], env=ENV, text=True,
                                stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
        port = None
        for line in proc.stderr:
            if "MCP server on port " in line:
                port = int(line.rsplit(" ", 1)[1])
                break
        if port is None:
            check(False, f"sintranx ended early, code {proc.wait()}")
            return
        threading.Thread(target=drain, args=(proc.stderr,), daemon=True).start()
        sx = Sintranx(port)

        sx.login("GUEST")
        why = refused(sx.call, "vm_list")
        check(why is not None and "only SYSTEM" in why, f"GUEST is refused the list: {why}")
        why = refused(sx.menu_open, "Virtual machines")
        check(why is not None, f"GUEST is refused the menu row: {why}")
        sx.logout("anyway")

        sx.login("SYSTEM")
        machine = {"name": "LAB1", "kind": "SINTRAN-ND100", "cpu_number": 102, "memory_kw": 1024,
                   "disks": [{"unit": "SMD.0.0", "image": "lab1.img"}], "boot": "SMD.0.0",
                   "terminals": [{"line": 0, "type": "TDV2200"}],
                   "hdlc": [{"line": 0, "cable": "VM", "machine": "LAB2", "machine_line": 0}]}
        check("LAB1 created" in sx.call("vm_create", text=json.dumps(machine)), "vm_create LAB1")
        path = os.path.join(root, "SINTRANX", "vms", "LAB1.json")
        check(os.path.exists(path), "the file SINTRANX/vms/LAB1.json is there")
        with open(path, encoding="ascii") as f:
            stored = json.load(f)
        check(stored["hdlc"][0]["machine"] == "LAB2" and stored["cpu_number"] == 102,
              "the file is JSON with arrays and numbers")
        listed = sx.call("vm_list")
        check("LAB1" in listed and "off" in listed and "CPU 102" in listed, f"listed: {listed!r}")
        check(json.loads(sx.call("vm_show", name="LAB1"))["boot"] == "SMD.0.0", "vm_show")
        with open(path, "rb") as f:
            before = f.read()
        why = refused(sx.call, "vm_start", name="LAB1")
        check(why == NO_ENGINE, f"vm_start refused: {why}")
        why = refused(sx.call, "vm_stop", name="LAB1")
        check(why == NO_ENGINE, f"vm_stop refused: {why}")
        with open(path, "rb") as f:
            check(f.read() == before, "start and stop changed nothing")
        why = refused(sx.call, "vm_edit", name="LAB1", text='{"name":"LAB1","kind":"VAX"}')
        check(why is not None and 'kind: a bad value "VAX"' in why, f"a bad edit is refused: {why}")
        sx.call("vm_edit", name="LAB1", text='{"name":"LAB1","kind":"NDIX-ND500"}')
        check(json.loads(sx.call("vm_show", name="LAB1"))["kind"] == "NDIX-ND500", "vm_edit")

        opened = sx.menu_open("Virtual machines")
        check("opened" in opened, f"menu row for SYSTEM: {opened}")
        windows = wait_window(sx, "Virtual machines")
        check("Virtual machines" in windows, f"the window is shown: {windows!r}")
        shot = os.path.join(root, "vm.png")
        made = sx.screenshot(shot, "Virtual machines")
        check(os.path.getsize(shot) > 0, f"a picture of the window: {made}")
        if os.environ.get("SX_VM_SHOT"):
            shutil.copy(shot, os.environ["SX_VM_SHOT"])

        check("LAB1 deleted" in sx.call("vm_delete", name="LAB1"), "vm_delete")
        check(not os.path.exists(path), "the file is gone")
        sx.quit()
        proc.wait(timeout=30)
    finally:
        if proc is not None and proc.poll() is None:
            proc.kill()
            proc.wait()
        shutil.rmtree(root, True)
    if FAILED:
        print(f"{len(FAILED)} failed")
        sys.exit(1)
    print("all passed")


main()
