#!/usr/bin/env python3
# docs_tour.py - retake the user guide's pictures (src/docs/guide/images/) by driving a headless
# sintranx through its own MCP server (src/tools/sintranx_mcp.py). Run by `make docs-images`.
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
# Usage: docs_tour.py <path of sintranx> [<images folder>]
#
# What it does, in order:
#  1. makes a fresh SINTRAN root in a temporary folder: USERS.JSON with SYSTEM, GUEST and DEMO,
#     a text file for DEMO, the repository's own test programs (TRAP2.DOM, WINDOW.DOM, HELLO.snx);
#  2. adds real Norsk Data programs with src/tools/fill-run-root.sh when src/local.mk names where
#     they are on this machine (they are never copied into the repository);
#  3. starts sintranx with SDL's dummy video driver and software renderer (no window, never the
#     owner's desktop), its MCP server on a free port;
#  4. runs each chapter's steps over MCP and writes each picture with the screenshot tool;
#  5. prints which pictures were made and which chapters were skipped, and why.
# The pictures show the desktop without the mouse pointer. The temporary root is deleted at the
# end. Exit code: 0 every picture made, 1 a step failed, 2 the program did not start.

import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.dirname(HERE)
sys.path.insert(0, HERE)
from sintranx_mcp import Sintranx, SintranxError  # noqa: E402

ENV = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_RENDER_DRIVER="software")
LETTER = """Welcome to sintranx.

This is a plain text file in the folder of user DEMO. The file browser
lists it, and the text editor opens it.
"""


def local_settings():
    """ND_ARCHIVE and ND500_DOMS from src/local.mk (this machine only, git ignores it)."""
    found = {}
    path = os.path.join(SRC, "local.mk")
    if os.path.exists(path):
        for line in open(path, encoding="utf-8"):
            m = re.match(r"\s*(ND_ARCHIVE|ND500_DOMS)\s*[:?]?=\s*(\S+)", line)
            if m:
                found[m.group(1)] = m.group(2)
    return found


def make_root(base):
    root = tempfile.mkdtemp(prefix="root-", dir=base)
    users = [{"name": "SYSTEM", "directory_index": 0, "user_index": 0},
             {"name": "GUEST", "directory_index": 0, "user_index": 9},
             {"name": "DEMO", "directory_index": 0, "user_index": 10}]
    with open(os.path.join(root, "USERS.JSON"), "w", encoding="ascii") as f:
        json.dump({"users": users}, f)
    for u in users:
        os.mkdir(os.path.join(root, u["name"]))
    with open(os.path.join(root, "DEMO", "LETTER.SYMB"), "w", encoding="ascii") as f:
        f.write(LETTER)
    data = os.path.join(SRC, "tests", "data")
    for name in ("TRAP2.DOM", "WINDOW.DOM"):
        shutil.copy(os.path.join(data, name), os.path.join(root, "SYSTEM", name))
    shutil.copy(os.path.join(data, "snx", "HELLO.snx"), os.path.join(root, "SYSTEM", "HELLO.SNX"))
    env = dict(os.environ, **local_settings())
    fill = subprocess.run(["bash", os.path.join(HERE, "fill-run-root.sh"), root], env=env, text=True,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    return root, fill.stdout


def start(program, root, log):
    proc = subprocess.Popen([program, "--root", root, "--mcp-port", "0",
                             "--exit-after", "600000"], env=ENV, text=True,
                            stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    sink = open(log, "w", encoding="utf-8")
    for line in proc.stderr:
        sink.write(line)
        if "MCP server on port " in line:
            port = int(line.rsplit(" ", 1)[1])
            threading.Thread(target=lambda: [sink.write(x) for x in proc.stderr],
                             daemon=True).start()
            return proc, Sintranx(port)
    raise RuntimeError(f"sintranx ended early, code {proc.wait()}")


class Tour:
    def __init__(self, sx, images, root):
        self.sx = sx
        self.images = images
        self.root = root
        self.made = []
        self.skipped = []
        self.failed = []

    def shot(self, name, window=None):
        path = os.path.join(self.images, name)
        self.sx.screenshot(path, window=window)
        self.made.append(name)

    def has(self, name):
        return os.path.exists(os.path.join(self.root, "SYSTEM", name))

    def chapter(self, title, steps):
        try:
            steps()
        except (SintranxError, OSError) as e:
            self.failed.append(f"{title}: {e}")


def run(sx, terminal, line, timeout_ms=30000):
    """Type a line at the @ prompt and wait until the shell has finished it (the run tool)."""
    return sx.call("run", terminal=terminal, line=line, timeout_ms=timeout_ms)


def list_files(sx, terminal):
    """LIST-FILES with its two questions answered empty: every file, on the terminal."""
    sx.send(terminal, "LIST-FILES\r")
    sx.waitfor(terminal, "FILE NAME:", 10000)
    sx.send(terminal, "\r")
    sx.waitfor(terminal, "OUTPUT FILE:", 10000)
    sx.send(terminal, "\r")


def wait_window(sx, title, seconds=15):
    """A program's window comes up after menu_open or the command returns: wait for its title in
    the window list. Raises SintranxError when it does not come."""
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        if any(line.split(" ", 1)[1:] == [title] for line in sx.windows().splitlines()):
            return
        time.sleep(0.05)
    raise SintranxError(f"no window called {title} after {seconds} s:\n{sx.windows()}")


def tour(t):
    sx = t.sx

    def login_page():
        t.shot("login-page.png")
        sx.login("SYSTEM")
        sx.waitfor(1, "@", 20000)
        t.shot("desktop.png")

    def commands():
        run(sx, 1, "CREATE-FILE NOTES:SYMB,0")
        list_files(sx, 1)
        sx.waitfor(1, "NOTES:SYMB;1", 10000)  # the listed file, not the typed command
        t.shot("terminal-commands.png", window="TERM 1")

    def nd500():
        run(sx, 1, "TRAP2:DOM", timeout_ms=60000)
        t.shot("nd500-program.png", window="TERM 1")

    def snx():
        run(sx, 1, "HELLO:SNX", timeout_ms=60000)
        t.shot("snx-program.png", window="TERM 1")

    def nd100():
        if not t.has("QED-1644L.PROG"):
            t.skipped.append("ND-100 programs: no QED-1644L.PROG in the root (src/local.mk "
                             "ND_ARCHIVE and ndtool needed)")
            return
        n = sx.open_terminal()
        sx.waitfor(n, "@", 20000)
        sx.send(n, "QED-1644L\r")
        sx.waitfor(n, "QED", 30000)
        t.shot("nd100-program.png", window=f"TERM {n}")
        sx.close_terminal(n)

    def window_program():
        n = sx.open_terminal()
        sx.waitfor(n, "@", 20000)
        sx.send(n, "WINDOW:DOM\r")
        # The program's window comes up beside the terminal; waiting is on the window list.
        end = time.monotonic() + 15
        while len(sx.windows().splitlines()) <= 2 and time.monotonic() < end:
            time.sleep(0.05)
        t.shot("window-call-program.png")
        sx.close_terminal(n)

    def consoles():
        a = sx.open_terminal()
        b = sx.open_terminal()
        sx.waitfor(b, "@", 20000)
        list_files(sx, a)
        t.shot("multiple-consoles.png")
        sx.close_terminal(a)
        sx.close_terminal(b)

    def menu_row(row, image, title):
        def steps():
            sx.menu_open(row)
            wait_window(sx, title)
            t.shot(image, window=title)
        return steps

    t.chapter("log in", login_page)
    t.chapter("commands", commands)
    t.chapter("ND-500 program", nd500)
    t.chapter(".snx program", snx)
    t.chapter("ND-100 program", nd100)
    t.chapter("window call program", window_program)
    t.chapter("several consoles", consoles)
    t.chapter("task manager", menu_row("Task manager", "task-manager.png", "Task manager"))
    t.chapter("file browser", menu_row("File browser", "file-browser.png", "Files - SYSTEM"))
    t.chapter("text editor", menu_row("Text editor", "text-editor.png", "Text editor"))
    t.chapter("window demo", menu_row("Window demo", "window-demo.png", "Window demo (MON 175B)"))
    t.chapter("drawing demo",
              menu_row("Drawing demo", "drawing-demo.png", "Drawing demo (MON 175B)"))
    t.chapter("keyboard keys", menu_row("Keyboard keys", "keyboard-keys.png", "Keyboard keys"))
    t.chapter("key list", menu_row("Key list", "key-list.png", "Key list"))
    t.chapter("users", menu_row("Users", "users-tool.png", "Users"))
    t.chapter("services", menu_row("Services", "services-tool.png", "Services"))

    def lock():
        sx.lock()
        t.shot("lock-page.png")
        sx.login("SYSTEM")

    t.chapter("lock", lock)
    # Last: the password page is a form of its own that no MCP tool can fill or close yet
    # (plan-user-guide.md, "MCP tool needed: password_change").
    t.chapter("change password", lambda: (sx.menu_open("Change password"),
                                         t.shot("change-password.png")))


def main():
    if len(sys.argv) < 2:
        print(__doc__ or "usage: docs_tour.py <sintranx> [<images folder>]")
        return 2
    program = os.path.abspath(sys.argv[1])
    images = os.path.abspath(sys.argv[2]) if len(sys.argv) > 2 else \
        os.path.join(SRC, "docs", "guide", "images")
    os.makedirs(images, exist_ok=True)
    base = tempfile.mkdtemp(prefix="sx-docs-tour-")
    proc = None
    try:
        root, fill_said = make_root(base)
        print(fill_said.rstrip())
        try:
            proc, sx = start(program, root, os.path.join(base, "sintranx.log"))
        except RuntimeError as e:
            print(f"docs_tour: {e}")
            return 2
        t = Tour(sx, images, root)
        tour(t)
        try:
            sx.quit()
            proc.wait(timeout=30)
        except (SintranxError, OSError, subprocess.TimeoutExpired):
            pass
        for name in t.made:
            print(f"made     {os.path.join(images, name)}")
        for why in t.skipped:
            print(f"skipped  {why}")
        for why in t.failed:
            print(f"FAILED   {why}")
        return 1 if t.failed else 0
    finally:
        if proc is not None and proc.poll() is None:
            proc.kill()
            proc.wait()
        shutil.rmtree(base, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
