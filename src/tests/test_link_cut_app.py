#!/usr/bin/env python3
# test_link_cut_app.py - two sintranx linked over TCP through a relay of this test's own that cuts the
# line and gives it back (ctest entry link_cut_app; PLAN.md G2), checked against nd-lang
# docs/measurements/xmsg-link-drop-lane2-2026-12-12.md:
#   section 1: CONNECT-TO during the cut prints "UNSUCCESSFUL CONNECT:" / "Remote system <name> not
#              available" and C-T: again;
#   section 2: when the line is back the link starts again with no START-LINK typed;
#   section 3: a CONNECT-TO after the return goes through (=== CONNECTION ESTABLISHED ===).
# Not checked: the "** XROUT: Link restarted, LUN 1360B **" console line (what makes it and when is not
# known from that run).
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
# Usage: test_link_cut_app.py <path of sintranx> <path of tools/sintranx_mcp.py's folder>
# The program COS-CONN-TO-E02:PROG is a Norsk Data file that is not in this repository: its path is
# taken from SX_COS_CONN_TO_PROG. Without it the test says NOT RUN and ends with code 77.
#
# System SXA (100) listens; system SXB (901) connects to the relay, which connects on to SXA. A cut
# closes both sockets and the relay's listener (SXB's new connects are refused, as the lane-2 relay
# refused A's); giving the line back opens the listener again. Both programs are this test's own
# children and are ended by their handles.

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

PROG = os.environ.get("SX_COS_CONN_TO_PROG", "")
if not PROG or not os.path.isfile(PROG):
    print("NOT RUN: set SX_COS_CONN_TO_PROG to the path of COS-CONN-TO-E02:PROG")
    sys.exit(77)

ENV = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_RENDER_DRIVER="software")
CR = chr(13)
LU = 752  # START-LINK,1360 on lane 2 (1360B)


def free_port():
    """A TCP port nobody listens on now, never 5800 or 5811 (in use by other sessions)."""
    while True:
        s = socket.socket()
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
        s.close()
        if port not in (5800, 5811):
            return port


class Relay:
    """Passes bytes between the connecting side and the listening one; cut() closes everything."""

    def __init__(self, port, target):
        self.port = port
        self.target = target
        self.lock = threading.Lock()
        self.socks = []
        self.listener = None
        self.open = False
        self.give_back()

    def give_back(self):
        lst = socket.socket()
        lst.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        lst.bind(("127.0.0.1", self.port))
        lst.listen(1)
        self.listener = lst
        self.open = True
        threading.Thread(target=self._accept, args=(lst,), daemon=True).start()

    def _accept(self, lst):
        while True:
            try:
                a, _ = lst.accept()
            except OSError:
                return
            if not self.open:
                a.close()
                return
            try:
                b = socket.create_connection(("127.0.0.1", self.target))
            except OSError:
                a.close()
                continue
            with self.lock:
                self.socks += [a, b]
            threading.Thread(target=self._pump, args=(a, b), daemon=True).start()
            threading.Thread(target=self._pump, args=(b, a), daemon=True).start()

    @staticmethod
    def _pump(src, dst):
        try:
            while True:
                data = src.recv(4096)
                if not data:
                    break
                dst.sendall(data)
        except OSError:
            pass
        for s in (src, dst):
            try:
                s.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass

    def cut(self):
        with self.lock:
            socks, self.socks = self.socks, []
            self.open = False
        try:
            self.listener.shutdown(socket.SHUT_RDWR)  # wakes the accept thread on Linux
        except OSError:
            pass
        self.listener.close()
        for s in socks:
            try:
                s.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass
            s.close()


def make_root(number, name, link):
    root = tempfile.mkdtemp(prefix="sxcut")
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
        json.dump({"system_number": number, "system_name": name, "link": link}, f)
    shutil.copyfile(PROG, os.path.join(root, "SYSTEM", "COS-CONN-TO-E02.PROG"))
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
        self.t = self.sx.terminals()[0]
        self.sx.settle(self.t, 1000, 30000)

    def end(self):
        try:
            self.sx.quit()
            self.proc.wait(timeout=30)
        except Exception:  # noqa: BLE001 - the handle below ends it in any case
            pass
        self.proc.kill()
        self.proc.wait()


def run_steps(side, steps, bad):
    screen = ""
    for text, keys, want in steps:
        side.sx.send(side.t, text, keys)
        end = time.monotonic() + 60
        screen = text_of(side.sx.settle(side.t, 1500, 60000))
        while want is not None and want not in screen and "[STOP]" not in screen and time.monotonic() < end:
            screen = text_of(side.sx.settle(side.t, 1500, 60000))
        if "[STOP]" in screen:
            bad.append(f"{side.name} stopped after {text or keys!r}:\n{screen}")
            return None
        if want is not None and want not in screen:
            bad.append(f"{side.name}: {want!r} not on the screen after {text or keys!r}:\n{screen}")
            return None
    return screen


def connect(src, dst, bad):
    """The real CONNECT-TO from src to dst, logged in, out, and back with the local character."""
    if run_steps(dst, [("START-TADADM" + CR, None, None)], bad) is None:
        return
    steps = [("COS-CONN-TO-E02 " + dst.name + CR, None, "TAD LOGICAL UNIT NO:"),
             ("", ["ESCAPE"], "ENTER"),
             ("SYSTEM" + CR, None, "PASSWORD:"),
             (CR, None, "OK"),
             ("LOGOUT" + CR, None, "--EXIT--"),
             ("", ["NUL"], "Returning to: " + src.name)]
    screen = run_steps(src, steps, bad)
    if screen is not None and "=== CONNECTION ESTABLISHED ===" not in screen:
        bad.append(f"{src.name} -> {dst.name}: '=== CONNECTION ESTABLISHED ===' not on the screen")


def main():
    port_a = free_port()
    port_relay = free_port()
    exe = sys.argv[1]
    sides = []
    bad = []
    relay = Relay(port_relay, port_a)
    try:
        a = Side(exe, 100, "SXA", {"mode": "listen", "address": "127.0.0.1", "port": port_a, "logical_unit": LU,
                                    "remote_number": 901, "remote_name": "SXB"})
        sides.append(a)
        b = Side(exe, 901, "SXB", {"mode": "connect", "address": "127.0.0.1", "port": port_relay,
                                    "logical_unit": LU, "remote_number": 100, "remote_name": "SXA"})
        sides.append(b)
        connect(a, b, bad)  # the link works before the cut
        if not bad:
            relay.cut()
            time.sleep(3)
            # Section 1: CONNECT-TO during the cut, typed at C-T: as on lane 2.
            screen = run_steps(a, [("COS-CONN-TO-E02" + CR, None, "C-T:"),
                                   ("CONNECT-TO " + b.name + CR, None, "not available")], bad)
            if screen is not None:
                want = "\n\nUNSUCCESSFUL CONNECT:\nRemote system SXB not available\nC-T:"
                if want not in screen:
                    bad.append("cut: the lane-2 text not on SXA's screen:\n" + screen)
                run_steps(a, [("EXIT" + CR, None, "@")], bad)
        if not bad:
            relay.give_back()
            time.sleep(5)
            # Sections 2 and 3: the link starts again by itself; CONNECT-TO from SXB goes through.
            connect(b, a, bad)
    finally:
        for s in sides:
            s.end()
        relay.cut()
    for s in sides:
        for line in s.log:
            if "XMSG link" in line:
                print(f"{s.name}: {line}")
    for what in bad:
        print("link_cut: " + what)
    print("link_cut: " + ("passed" if not bad else f"{len(bad)} failed"))
    return 1 if bad else 0


sys.exit(main())
