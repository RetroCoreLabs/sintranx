#!/usr/bin/env python3
# test_fa_link_app.py - two sintranx linked over TCP on 127.0.0.1: SXA runs the COSMOS file server
# (service FASERV), SXB types LIST-FILES with a name on SXA at its console and reads the screen,
# then COPY-FILE from SXA and to SXA, and the bytes are compared; last, with SXA frozen, a second
# terminal on SXB is answered while a remote LIST-FILES waits (ndmonlib BUGS.md M119)
# (ndmonlib mon_fa_client.h, BUGS.md M91; the link as test_link_app.py makes it).
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
# Usage: test_fa_link_app.py <path of sintranx> <path of tools/sintranx_mcp.py's folder>
# Needs no Norsk Data file. Both programs are this test's own children and are ended by their handles.

import atexit
import json
import os
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import threading
import time

sys.path.insert(0, sys.argv[2])
from sintranx_mcp import Sintranx  # noqa: E402

ENV = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_RENDER_DRIVER="software")
CR = chr(13)
LU = 752
SXFILE = b"LINE ONE OF SXFILE\r\nLINE TWO\r\n"
# Over 2 KB: more than one 1032-byte data message, so the copy needs the link's send queue when the
# window is full (ndmonlib 908fa20). 100 numbered lines of 40 bytes, 4000 bytes.
BIGFILE = b"".join(b"BIG LINE %03d OF BIGFILE ABCDEFGHIJKLMN\r\n" % i for i in range(100))


def free_port():
    """A TCP port nobody listens on now, never one of the ports other sessions use."""
    while True:
        s = socket.socket()
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
        s.close()
        if port not in (5800, 5811, 5850, 5190):
            return port


def make_root(number, name, link, server):
    root = tempfile.mkdtemp(prefix="sxfa")
    atexit.register(shutil.rmtree, root, True)
    system = {"name": "SYSTEM", "directory_index": 0, "user_index": 0, "ndfs.password": 0,
              "ndfs.last_entered": 3138388347, "ndfs.enter_count": 17, "ndfs.user_date_created": 3251425861,
              "ndfs.pages_reserved": 24750, "ndfs.pages_used": 0, "ndfs.default_file_access": 1271}
    with open(os.path.join(root, "USERS.JSON"), "w", encoding="ascii") as f:
        json.dump({"users": [system]}, f)
    for folder in ("SYSTEM", "SCRATCH", os.path.join("SINTRANX", "settings"), os.path.join("SINTRANX", "services")):
        os.makedirs(os.path.join(root, folder))
    with open(os.path.join(root, "SINTRANX", "settings", "XMSG.json"), "w", encoding="ascii") as f:
        json.dump({"system_number": number, "system_name": name, "link": link}, f)
    if server:
        # The service as the D100-copy run started it (nd-lang d100-copy-cosmos-fa-2026-12-09.md)
        with open(os.path.join(root, "SINTRANX", "services", "FASERV.json"), "w", encoding="ascii") as f:
            json.dump({"name": "FASERV", "program": "SINTRANX:FASERV", "start": "boot",
                       "parameters": {"token": "90BB", "conversation": "42"}}, f)
        with open(os.path.join(root, "SYSTEM", "SXFILE.TXT"), "wb") as f:
            f.write(SXFILE)
        with open(os.path.join(root, "SYSTEM", "BIGFILE.TXT"), "wb") as f:
            f.write(BIGFILE)
    return root


def text_of(screen):
    return "\n".join(line.rstrip() for line in screen.splitlines())


class Side:
    def __init__(self, exe, number, name, link, server):
        self.name = name
        self.log = []
        self.root = make_root(number, name, link, server)
        self.proc = subprocess.Popen([exe, "--root", self.root, "--user", "SYSTEM", "--exit-after", "280000",
                                      "--mcp-port", "0"], env=ENV, text=True,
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


def type_and_wait(side, text, want, seconds=60):
    side.sx.send(side.t, text, None)
    end = time.monotonic() + seconds
    screen = text_of(side.sx.settle(side.t, 1500, 60000))
    while want not in screen and "[STOP]" not in screen and time.monotonic() < end:
        screen = text_of(side.sx.settle(side.t, 1500, 60000))
    return screen


def copy_and_check(side, params, path, bad, want=SXFILE):
    """COPY-FILE <params> at side's console; the file at path must then hold the bytes want."""
    side.sx.send(side.t, "copy-file " + params + CR, None)
    end = time.monotonic() + 90
    while time.monotonic() < end:
        screen = text_of(side.sx.settle(side.t, 1500, 60000))
        if "[STOP]" in screen:
            bad.append(f"{side.name} stopped at COPY-FILE {params}:\n{screen}")
            return
        if os.path.isfile(path):
            with open(path, "rb") as f:
                if f.read() == want:
                    print(f"COPY-FILE {params}: {path} holds the {len(want)} bytes\n{screen}")
                    return
    with open(path, "rb") if os.path.isfile(path) else open(os.devnull, "rb") as f:
        got = f.read()
    bad.append(f"COPY-FILE {params}: {path} holds {len(got)} bytes {got[:80]!r}..., not the {len(want)} "
               f"bytes wanted:\n{screen}")


def quiet_server(a, b, bad):
    """ndmonlib BUGS.md M119: SXA is frozen (SIGSTOP), so it answers nothing. SXB's terminal 1 types a
    remote LIST-FILES; while that waits, a second terminal's local LIST-FILES must be answered at once.
    Before the fix the remote command held SXB's kernel thread, and every other terminal waited."""
    t2 = b.sx.open_terminal()
    b.sx.settle(t2, 1000, 30000)
    os.kill(a.proc.pid, signal.SIGSTOP)
    try:
        b.sx.send(b.t, "li-fi sxa(system).,terminal" + CR, None)
        time.sleep(0.5)  # the remote command has begun its job (no screen change marks that moment)
        started = time.monotonic()
        b.sx.send(t2, "li-fi ,terminal" + CR, None)
        try:
            screen2 = text_of(b.sx.waitfor(t2, "GOT:TXT", 3000))
            took = time.monotonic() - started
            print(f"quiet server: terminal {t2} answered in {took:.2f} s while terminal {b.t} waits:\n{screen2}")
        except Exception as e:  # noqa: BLE001 - reported by name
            bad.append(f"quiet server: a second terminal's LIST-FILES was not answered in 3 s while a remote "
                       f"LIST-FILES waited: {e}")
        screen1 = text_of(b.sx.screen(b.t))
        if "not done" in screen1.split("li-fi sxa(system).,terminal")[-1]:
            print("quiet server: terminal 1 had already ended:\n" + screen1)
    finally:
        os.kill(a.proc.pid, signal.SIGCONT)
    # terminal 1 ends: the listing (SXA woke) or a stop by name, never a hang
    end = time.monotonic() + 120
    tail = ""
    while time.monotonic() < end:
        tail = text_of(b.sx.settle(b.t, 1500, 60000)).split("li-fi sxa(system).,terminal")[-1]
        if "SXFILE:TXT" in tail or "not done" in tail:
            break
    print("quiet server: terminal 1 after SXA woke:\n" + tail)
    if "SXFILE:TXT" not in tail and "not done" not in tail:
        bad.append("quiet server: the remote LIST-FILES never ended")


def main():
    port = free_port()
    exe = sys.argv[1]
    sides = []
    bad = []
    try:
        a = Side(exe, 100, "SXA", {"mode": "listen", "address": "127.0.0.1", "port": port, "logical_unit": LU,
                                    "remote_number": 901, "remote_name": "SXB"}, True)
        sides.append(a)
        b = Side(exe, 901, "SXB", {"mode": "connect", "address": "127.0.0.1", "port": port, "logical_unit": LU,
                                    "remote_number": 100, "remote_name": "SXA"}, False)
        sides.append(b)
        time.sleep(5)  # the link up and the reachability exchange made
        screen = type_and_wait(b, "li-fi sxa(sys)." + CR, "OUTPUT FILE:")
        screen = type_and_wait(b, CR, "SXFILE:TXT;1")
        print("SXB screen:\n" + screen)
        if "[STOP]" in screen:
            bad.append("SXB stopped")
        elif "FILE " not in screen or "SXA.(" not in screen or ":SYSTEM)SXFILE:TXT;1" not in screen:
            bad.append("the listing line of SXFILE:TXT is not on SXB's screen")
        # The copies run whatever the listing gave: they use other server jobs (open, read, write),
        # so each failure is reported by name.
        listed = len(bad)
        # COPY-FILE from SXA into a new file on SXB, then from SXB into a new file on SXA; the
        # bytes are compared on the two roots. Each copy back needs the copy before it.
        copy_and_check(b, '"GOT:TXT",sxa(system).sxfile:txt', os.path.join(b.root, "SYSTEM", "GOT.TXT"), bad)
        if len(bad) == listed:
            copy_and_check(b, 'sxa(system)."back:txt",got:txt', os.path.join(a.root, "SYSTEM", "BACK.TXT"), bad)
        copied = len(bad)
        # The same both ways with a file over 2 KB (several data messages).
        copy_and_check(b, '"GOTBIG:TXT",sxa(system).bigfile:txt', os.path.join(b.root, "SYSTEM", "GOTBIG.TXT"),
                       bad, BIGFILE)
        if len(bad) == copied:
            copy_and_check(b, 'sxa(system)."backbig:txt",gotbig:txt', os.path.join(a.root, "SYSTEM", "BACKBIG.TXT"),
                           bad, BIGFILE)
        quiet_server(a, b, bad)
        # A name XROUT does not know (no DEF-REMOTE for it): SINTRAN K printed UNKNOWN REMOTE SYSTEM
        # NAME and the @ (nd-lang docs/measurements/cosmos-file-access-errors-d100-copy-2026-12-10.md);
        # net/xlink.c fa_reach answers -2 for it (ndmonlib mon_fa_client.h).
        screen = type_and_wait(b, "li-fi nosuch(sys)." + CR, "OUTPUT FILE:", 15)
        shown = [line.rstrip() for line in screen.splitlines() if line.strip()]
        if shown and shown[-1] == "OUTPUT FILE:":
            screen = type_and_wait(b, CR, "UNKNOWN REMOTE SYSTEM NAME")
        lines = [line.rstrip() for line in screen.splitlines() if line.strip()]
        print("SXB unknown system:\n" + screen)
        if "[STOP]" in screen or "UNKNOWN REMOTE SYSTEM NAME" not in lines[-2:-1] or lines[-1] != "@":
            bad.append("an unknown system name: not UNKNOWN REMOTE SYSTEM NAME then @:\n" + screen)
    finally:
        for s in sides:
            s.end()
    for s in sides:
        for line in s.log:
            if "XMSG" in line or "file server" in line or "COSMOS" in line or "FA-SERVER" in line:
                print(f"{s.name}: {line}")
    for what in bad:
        print("fa_link: " + what)
    print("fa_link: " + ("passed" if not bad else f"{len(bad)} failed"))
    return 1 if bad else 0


sys.exit(main())
