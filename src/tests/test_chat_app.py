#!/usr/bin/env python3
# test_chat_app.py - the ndchat chat between two sintranx linked over TCP on 127.0.0.1 (ctest entry
# chat_app; PLAN.md Phase 2): a line typed in CHAT on one system shows on the other, both ways.
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
# Usage: test_chat_app.py <path of sintranx> <path of tools/sintranx_mcp.py's folder>
# Needs files that are not in this repository; without any of them the test says NOT RUN, code 77:
#   SX_CHAT_DOMS  folder with CHATSV.DOM, CHAT-MON.DOM and CHAT.DOM, built for the ND-500 from the
#                 ndchat repository (src/build/build-all.sh and link-500.sh)
#   SX_ND_SYSTEM  the SYSTEM folder of an ND-500 root holding the Norsk Data VTM tables
#                 DDBTABLES-D.VTM and DDBTABLES-E.VTM, copied into each root's SYSTEM
#
# Systems D100 (number 100, listens) and D901 (number 901, connects); CHATSV sends its trunk letter to
# CHAT-TRUNK on system D<number> (ndchat CHATSV.PLNC), so the names are D<number>. On each: terminal 1
# runs CHATSV:DOM, terminal 2 runs CHAT-MON:DOM (D100 types START-TRUNK 901 there, then EXIT) and then CHAT.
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

DOMS = os.environ.get("SX_CHAT_DOMS", "")
NDSYS = os.environ.get("SX_ND_SYSTEM", "")
NEEDED = [os.path.join(DOMS, n) for n in ("CHATSV.DOM", "CHAT-MON.DOM", "CHAT.DOM")] + \
         [os.path.join(NDSYS, n) for n in ("DDBTABLES-D.VTM", "DDBTABLES-E.VTM")]
if not DOMS or not NDSYS or not all(os.path.isfile(p) for p in NEEDED):
    print("NOT RUN: set SX_CHAT_DOMS (CHATSV/CHAT-MON/CHAT .DOM) and SX_ND_SYSTEM (DDBTABLES-D/E.VTM)")
    sys.exit(77)

ENV = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_RENDER_DRIVER="software")
CR = chr(13)
LU = 752  # START-LINK,1360 on lane 2 (1360B), as test_link_app.py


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
    root = tempfile.mkdtemp(prefix="sxchat")
    atexit.register(shutil.rmtree, root, True)
    system = {"name": "SYSTEM", "directory_index": 0, "user_index": 0, "ndfs.password": 0,
              "ndfs.last_entered": 3138388347, "ndfs.enter_count": 17, "ndfs.user_date_created": 3251425861,
              "ndfs.pages_reserved": 24750, "ndfs.pages_used": 0, "ndfs.default_file_access": 1271}
    with open(os.path.join(root, "USERS.JSON"), "w", encoding="ascii") as f:
        json.dump({"users": [system]}, f)
    # The terminal type is read from the root's DEVICES.JSON (sintranx 5c874e0, owner 2026-12-12); with none it
    # is 0 and the program asks "What is your terminal type?", as SINTRAN III does. 93: TDV 2200/9S ND-NOTIS,
    # the type make run gives a fresh root.
    with open(os.path.join(root, "DEVICES.JSON"), "w", encoding="ascii") as f:
        json.dump({"terminal_type": 93}, f)
    for folder in ("SYSTEM", "SCRATCH", os.path.join("SINTRANX", "settings")):
        os.makedirs(os.path.join(root, folder))
    with open(os.path.join(root, "SINTRANX", "settings", "XMSG.json"), "w", encoding="ascii") as f:
        json.dump({"system_number": number, "system_name": name, "link": link}, f)
    for path in NEEDED:
        shutil.copyfile(path, os.path.join(root, "SYSTEM", os.path.basename(path)))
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
        self.t1 = self.sx.terminals()[0]
        self.sx.settle(self.t1, 1000, 30000)
        self.t2 = None

    def end(self):
        try:
            self.sx.quit()
            self.proc.wait(timeout=30)
        except Exception:  # noqa: BLE001 - the handle below ends it in any case
            pass
        self.proc.kill()
        self.proc.wait()


def step(side, t, text, want, bad, seconds=60):
    """Type text on terminal t and wait until want is on its screen; the screen, or None (noted in bad)."""
    side.sx.send(t, text)
    end = time.monotonic() + seconds
    screen = text_of(side.sx.settle(t, 1500, 60000))
    while want is not None and want not in screen and "[STOP]" not in screen and time.monotonic() < end:
        screen = text_of(side.sx.settle(t, 1500, 60000))
    if "[STOP]" in screen:
        bad.append(f"{side.name} terminal {t} stopped after {text!r}:\n{screen}")
        return None
    if want is not None and want not in screen:
        bad.append(f"{side.name} terminal {t}: {want!r} not on the screen after {text!r}:\n{screen}")
        return None
    return screen


def start_chat(side, trunk_to, bad):
    """CHATSV on terminal 1; CHAT-MON on terminal 2 (START-TRUNK when trunk_to), then CHAT there."""
    side.sx.send(side.t1, "CHATSV:DOM" + CR)
    side.sx.settle(side.t1, 2000, 60000)
    side.t2 = side.sx.open_terminal()
    side.sx.settle(side.t2, 1000, 30000)
    if step(side, side.t2, "CHAT-MON:DOM" + CR, "C-M:", bad) is None:
        return False
    if trunk_to is not None and step(side, side.t2, f"START-TRUNK {trunk_to}" + CR, "C-M:", bad) is None:
        return False
    if step(side, side.t2, "EXIT" + CR, "@", bad) is None:
        return False
    return step(side, side.t2, "CHAT:DOM" + CR, None, bad) is not None


def main():
    port = free_port()
    exe = sys.argv[1]
    sides = []
    bad = []
    try:
        a = Side(exe, 100, "D100", {"mode": "listen", "address": "127.0.0.1", "port": port, "logical_unit": LU,
                                     "remote_number": 901, "remote_name": "D901"})
        sides.append(a)
        b = Side(exe, 901, "D901", {"mode": "connect", "address": "127.0.0.1", "port": port, "logical_unit": LU,
                                     "remote_number": 100, "remote_name": "D100"})
        sides.append(b)
        if start_chat(b, None, bad) and start_chat(a, 901, bad):
            # the trunk is up when the join of D100's user shows on D901
            b_screen = text_of(b.sx.settle(b.t2, 1500, 60000))
            end = time.monotonic() + 60
            while "SYSTEM@D100 has joined" not in b_screen and time.monotonic() < end:
                b_screen = text_of(b.sx.settle(b.t2, 1500, 60000))
            if "SYSTEM@D100 has joined" not in b_screen:
                bad.append(f"D901: 'SYSTEM@D100 has joined' not on the CHAT screen:\n{b_screen}")
        if not bad:
            step(a, a.t2, "HELLO FROM D100" + CR, None, bad)
            step(b, b.t2, "", "HELLO FROM D100", bad)
        if not bad:
            step(b, b.t2, "HELLO FROM D901" + CR, None, bad)
            step(a, a.t2, "", "HELLO FROM D901", bad)
        for s in sides:
            print(f"{s.name} terminal 1:\n{text_of(s.sx.screen(s.t1))}")
            if s.t2 is not None:
                print(f"{s.name} CHAT screen:\n{text_of(s.sx.screen(s.t2))}")
    finally:
        for s in sides:
            s.end()
    for s in sides:
        for line in s.log:
            if "XMSG link" in line:
                print(f"{s.name}: {line}")
    for what in bad:
        print("chat: " + what)
    print("chat: " + ("passed" if not bad else f"{len(bad)} failed"))
    return 1 if bad else 0


sys.exit(main())
