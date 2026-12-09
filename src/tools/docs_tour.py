#!/usr/bin/env python3
# docs_tour.py - retake every picture of the screenshots page (src/docs-site/pages/screenshots.md):
# the user guide's pictures (src/docs/guide/images/), the pictures of real Norsk Data programs
# (src/docs/images/programs/) and the scene pictures (src/tools/scenes/*.json, into
# src/docs/images/), by driving a headless sintranx through its own MCP server
# (src/tools/sintranx_mcp.py). Run by `make docs-images`.
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
# Usage: docs_tour.py <path of sintranx> [<guide images folder> [<docs images folder>]]
#
# What it does, in order:
#  1. makes a fresh SINTRAN root in a temporary folder: USERS.JSON with SYSTEM, GUEST and DEMO,
#     a text file for DEMO, the repository's own test programs (TRAP2.DOM, WINDOW.DOM, HELLO.snx);
#  2. adds real Norsk Data programs with src/tools/fill-run-root.sh when src/local.mk names where
#     they are on this machine, and nd-lang's ND-500 chat (OCHATSV, OCHAT) from the folder
#     NDCHAT_DOMS names (none of them is ever copied into the repository);
#  3. starts sintranx with SDL's dummy video driver and software renderer (no window, never the
#     owner's desktop), its MCP server on a free port;
#  4. runs each chapter's steps over MCP; before each picture it CHECKS the screen: the text
#     that proves the program works must be there and no error text (scene.BAD) may be. A
#     window with no text to read over MCP (a desktop tool, the log-in page) is checked by its
#     place in the window list or the session list. A picture whose check fails is NOT written;
#  5. starts a second sintranx at each scene's size and plays the scene (scene.py);
#  6. prints which pictures were made, what is missing and why, and which checks failed.
# The pictures show the desktop without the mouse pointer. The temporary root is deleted at the
# end. Exit code: 0 every picture made, 1 a check or step failed, 2 the program did not start.

import glob
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.dirname(HERE)
sys.path.insert(0, HERE)
from sintranx_mcp import Sintranx, SintranxError  # noqa: E402
import scene  # noqa: E402
from scene import CheckFailed, check_screen, wait_text, wait_window  # noqa: E402

ENV = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_RENDER_DRIVER="software")
LETTER = """Welcome to sintranx.

This is a plain text file in the folder of user DEMO. The file browser
lists it, and the text editor opens it.
"""
SETTINGS = ("ND_ARCHIVE", "ND500_DOMS", "NDCHAT_DOMS")


def local_settings():
    """ND_ARCHIVE, ND500_DOMS and NDCHAT_DOMS from src/local.mk (this machine only, git ignores
    it)."""
    found = {}
    path = os.path.join(SRC, "local.mk")
    if os.path.exists(path):
        for line in open(path, encoding="utf-8"):
            m = re.match(r"\s*(" + "|".join(SETTINGS) + r")\s*[:?]?=\s*(\S+)", line)
            if m:
                found[m.group(1)] = m.group(2)
    return found


def make_root(base):
    root = tempfile.mkdtemp(prefix="root-", dir=base)
    # Page quotas: OCHATSV creates (SYSTEM)CHATH1:DATA with 200 pages, and ndmonlib refuses a
    # create with a page count for a user without them (src/docs/plan-xmsg.md, C8).
    users = [{"name": name, "directory_index": 0, "user_index": index,
              "ndfs.pages_reserved": 50000, "ndfs.pages_used": 0}
             for name, index in (("SYSTEM", 0), ("GUEST", 9), ("DEMO", 10))]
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
    settings = local_settings()
    env = dict(os.environ, **settings)
    fill = subprocess.run(["bash", os.path.join(HERE, "fill-run-root.sh"), root], env=env, text=True,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    said = fill.stdout
    chat = env.get("NDCHAT_DOMS", "")
    if chat:
        found = sorted(glob.glob(os.path.join(chat, "OCHAT*.DOM")))
        for path in found:
            shutil.copy(path, os.path.join(root, "SYSTEM"))
        said += f"docs_tour: {len(found)} chat programs from NDCHAT_DOMS\n"
    else:
        said += "docs_tour: NDCHAT_DOMS is not set (src/local.mk): no chat programs\n"
    return root, said


def start(program, root, log, *options):
    proc = subprocess.Popen([program, "--root", root, "--mcp-port", "0",
                             "--exit-after", "900000", *options], env=ENV, text=True,
                            stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    sink = open(log, "a", encoding="utf-8")
    for line in proc.stderr:
        sink.write(line)
        if "MCP server on port " in line:
            port = int(line.rsplit(" ", 1)[1])
            threading.Thread(target=lambda: [sink.write(x) for x in proc.stderr],
                             daemon=True).start()
            return proc, Sintranx(port)
    raise RuntimeError(f"sintranx ended early, code {proc.wait()}")


def stop(proc, sx):
    try:
        sx.quit()
        proc.wait(timeout=30)
    except (SintranxError, OSError, subprocess.TimeoutExpired):
        pass
    if proc.poll() is None:
        proc.kill()
        proc.wait()


class Tour:
    def __init__(self, sx, images, root):
        self.sx = sx
        self.images = images
        self.root = root
        self.made = []
        self.missing = []
        self.failed = []

    def shot(self, name, check, window=None, folder=None):
        """Run check (raises CheckFailed when the screen does not prove the program works),
        then write the picture. A failed check writes nothing."""
        check()
        path = os.path.join(folder or self.images, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        self.sx.screenshot(path, window=window)
        self.made.append(path)

    def has(self, name):
        return os.path.exists(os.path.join(self.root, "SYSTEM", name))

    def chapter(self, title, steps):
        try:
            steps()
        except (SintranxError, OSError, CheckFailed) as e:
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


def screen_has(sx, terminal, what, proves):
    return lambda: check_screen(sx, terminal, what, proves)


def window_shown(sx, title):
    return lambda: wait_window(sx, title, 1)


def session_state(sx, want, what):
    """A check on the session list: some session's state is want (e.g. "locked")."""
    def check():
        states = [s[3] for s in sx.sessions()]
        if want not in states:
            raise CheckFailed(f"{what}: no session is {want}: {sx.sessions()}")
    return check


def tour(t, docs_images):
    sx = t.sx

    def login_page():
        def nobody_in():
            if sx.sessions():
                raise CheckFailed(f"log-in page: a session is there already: {sx.sessions()}")
        t.shot("login-page.png", nobody_in)
        sx.login("SYSTEM")
        sx.waitfor(1, "@", 20000)
        t.shot("desktop.png", screen_has(sx, 1, "desktop", "@"))

    def commands():
        run(sx, 1, "CREATE-FILE NOTES:SYMB,0")
        list_files(sx, 1)
        sx.waitfor(1, "NOTES:SYMB;1", 10000)  # the listed file, not the typed command
        t.shot("terminal-commands.png", screen_has(sx, 1, "commands", "NOTES:SYMB;1"),
               window="TERM 1")

    def nd500():
        run(sx, 1, "TRAP2:DOM", timeout_ms=60000)
        t.shot("nd500-program.png", screen_has(sx, 1, "TRAP2:DOM", ["START", "ADD4", "ADD2"]),
               window="TERM 1")

    def snx():
        run(sx, 1, "HELLO:SNX", timeout_ms=60000)
        t.shot("snx-program.png", screen_has(sx, 1, "HELLO:SNX", "@HELLO:SNX\nHIE"),
               window="TERM 1")

    def nd100():
        if not t.has("QED-1644L.PROG"):
            t.missing.append("missing: nd100-program.png, because QED-1644L.PROG is not in the "
                             "root (src/local.mk ND_ARCHIVE and ndtool needed)")
            return
        n = sx.open_terminal()
        sx.waitfor(n, "@", 20000)
        sx.send(n, "QED-1644L\r")
        sx.waitfor(n, "QED 4.3", 30000)
        t.shot("nd100-program.png", screen_has(sx, n, "QED-1644L", "QED 4.3"),
               window=f"TERM {n}")
        sx.close_terminal(n)

    def window_program():
        n = sx.open_terminal()
        sx.waitfor(n, "@", 20000)
        sx.send(n, "WINDOW:DOM\r")
        wait_window(sx, "N500")  # the program's window comes up beside the terminal
        t.shot("window-call-program.png", screen_has(sx, n, "WINDOW:DOM", "WINDOW:DOM"))
        sx.close_terminal(n)

    def consoles():
        a = sx.open_terminal()
        b = sx.open_terminal()
        sx.waitfor(b, "@", 20000)
        list_files(sx, a)
        sx.waitfor(a, "NOTES:SYMB;1", 10000)
        t.shot("multiple-consoles.png", screen_has(sx, a, "several consoles", "NOTES:SYMB;1"))
        sx.close_terminal(a)
        sx.close_terminal(b)

    def menu_row(row, image, title):
        def steps():
            sx.menu_open(row)
            wait_window(sx, title)
            t.shot(image, window_shown(sx, title), window=title)
        return steps

    def real_program(command, image, wait, proves, needs):
        """A real Norsk Data program in a terminal of its own; the picture only when the
        screen proves it runs (src/docs/images/programs/)."""
        def steps():
            if not t.has(needs):
                t.missing.append(f"missing: programs/{image}, because {needs} is not in the "
                                 "root (src/local.mk)")
                return
            n = sx.open_terminal()
            sx.waitfor(n, "@", 20000)
            sx.send(n, command + "\r")
            try:
                wait_text(sx, n, command, wait)
            except CheckFailed:
                pass  # the check below says what the screen shows instead
            try:
                t.shot(image, screen_has(sx, n, command, proves), window=f"TERM {n}",
                       folder=os.path.join(docs_images, "programs"))
            finally:
                sx.close_terminal(n)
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
    def sintran_help():
        """The help window with EXPLAIN chosen: its text is sintranx's own. Most descriptions
        are ND-60.128.5's wording (nd100x docs/SINTRAN-Commands.md), which this repository does
        not hold, in a picture or otherwise."""
        sx.menu_open("SINTRAN help")
        wait_window(sx, "SINTRAN help")
        sx.call("window_type", window="SINTRAN help", text="explain")
        t.shot("sintran-help.png", window_shown(sx, "SINTRAN help"), window="SINTRAN help")

    t.chapter("SINTRAN help", sintran_help)
    t.chapter("users", menu_row("Users", "users-tool.png", "Users"))
    t.chapter("services", menu_row("Services", "services-tool.png", "Services"))
    # Real Norsk Data programs. S3-CONFIG-E01 and NOTIS-DS-NO-D04 have no picture: they do not
    # run yet (src/docs/BUGS.md S48 and S50; the screenshots page lists them as not working).
    t.chapter("LED-NEW", real_program("LED-NEW:DOM", "led-new.png", "Main", ["LED:", "Main"],
                                      "LED-NEW.DOM"))
    t.chapter("LED-FORTRAN-A01", real_program("LED-FORTRAN-A01:DOM", "led-fortran-a01.png",
                                              "Main", ["LED:", "Main"], "LED-FORTRAN-A01.DOM"))
    t.chapter("PED-ENG-J", real_program("PED-ENG-J", "ped-eng-j.png", "Region: MAIN",
                                        ["PED: - ND Program Editor", "Region: MAIN"],
                                        "PED-ENG-J.PROG"))

    def lock():
        sx.lock()
        t.shot("lock-page.png", session_state(sx, "locked", "lock page"))
        sx.login("SYSTEM")

    t.chapter("lock", lock)
    # Last: the password page is a form of its own that no MCP tool can fill or close yet
    # (plan-user-guide.md, "MCP tool needed: password_change"). Its check: SYSTEM is still
    # logged in, so the page belongs to a session.
    t.chapter("change password", lambda: (sx.menu_open("Change password"),
                                         t.shot("change-password.png",
                                                session_state(sx, "active", "change password"))))


def play_scenes(program, base, root, docs_images, made, missing, failed):
    """Each scene file in src/tools/scenes: a sintranx of its own at the scene's size."""
    for path in sorted(glob.glob(os.path.join(HERE, "scenes", "*.json"))):
        with open(path, encoding="utf-8") as f:
            sc = json.load(f)
        name = os.path.basename(path)
        try:
            proc, sx = start(program, root, os.path.join(base, "sintranx.log"), "--user",
                             "SYSTEM", "--size", sc.get("size", "1600x1000"))
        except RuntimeError as e:
            failed.append(f"scene {name}: {e}")
            continue
        try:
            missing.extend(scene.play(sx, sc, lambda n: os.path.exists(
                os.path.join(root, "SYSTEM", n))))
            out = os.path.join(docs_images, sc["picture"])
            sx.screenshot(out)
            made.append(out)
        except (SintranxError, OSError, CheckFailed) as e:
            failed.append(f"scene {name}: {e}")
        finally:
            stop(proc, sx)


def main():
    if len(sys.argv) < 2:
        print("usage: docs_tour.py <sintranx> [<guide images folder> [<docs images folder>]]")
        return 2
    program = os.path.abspath(sys.argv[1])
    images = os.path.abspath(sys.argv[2]) if len(sys.argv) > 2 else \
        os.path.join(SRC, "docs", "guide", "images")
    docs_images = os.path.abspath(sys.argv[3]) if len(sys.argv) > 3 else \
        os.path.join(SRC, "docs", "images")
    os.makedirs(images, exist_ok=True)
    base = tempfile.mkdtemp(prefix="sx-docs-tour-")
    try:
        root, fill_said = make_root(base)
        print(fill_said.rstrip())
        try:
            proc, sx = start(program, root, os.path.join(base, "sintranx.log"))
        except RuntimeError as e:
            print(f"docs_tour: {e}")
            return 2
        t = Tour(sx, images, root)
        try:
            tour(t, docs_images)
        finally:
            stop(proc, sx)
        play_scenes(program, base, root, docs_images, t.made, t.missing, t.failed)
        for path in t.made:
            print(f"made     {path}")
        for why in t.missing:
            print(why)
        for why in t.failed:
            print(f"FAILED   {why}")
        if t.failed:
            print(f"docs_tour: {len(t.failed)} picture(s) FAILED their check and were not written")
        return 1 if t.failed else 0
    finally:
        shutil.rmtree(base, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
