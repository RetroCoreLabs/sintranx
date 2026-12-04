#!/usr/bin/env python3
# test_vm_app.py - the VM manager in the real program, through its MCP server on a free port:
# the vm_* tools are SYSTEM's only and make, show, edit and delete definition files in
# SINTRANX/vms, and start and stop are refused because the VM engine is not built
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
        sx.logout("anyway")

        sx.login("SYSTEM")
        text = ("NAME=LAB1\nKIND=SINTRAN-ND100\nCPU-NUMBER=102\nMEMORY=1024\n"
                "DISK=SMD.0.0,lab1.img\nBOOT=SMD.0.0\nTERMINAL=0,TDV2200\nHDLC=0,VM:LAB2.0\n")
        check("LAB1 created" in sx.call("vm_create", text=text), "vm_create LAB1")
        path = os.path.join(root, "SINTRANX", "vms", "LAB1.VM")
        check(os.path.exists(path), "the file SINTRANX/vms/LAB1.VM is there")
        listed = sx.call("vm_list")
        check("LAB1" in listed and "off" in listed and "CPU 102" in listed, f"listed: {listed!r}")
        check("HDLC=0,VM:LAB2.0" in sx.call("vm_show", name="LAB1"), "vm_show")
        before = open(path, "rb").read()
        why = refused(sx.call, "vm_start", name="LAB1")
        check(why == NO_ENGINE, f"vm_start refused: {why}")
        why = refused(sx.call, "vm_stop", name="LAB1")
        check(why == NO_ENGINE, f"vm_stop refused: {why}")
        check(open(path, "rb").read() == before, "start and stop changed nothing")
        why = refused(sx.call, "vm_edit", name="LAB1", text="NAME=LAB1\nKIND=VAX\n")
        check(why is not None and "KIND=VAX" in why, f"a bad edit is refused: {why}")
        sx.call("vm_edit", name="LAB1", text="NAME=LAB1\nKIND=NDIX-ND500\n")
        check("KIND=NDIX-ND500" in sx.call("vm_show", name="LAB1"), "vm_edit")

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
