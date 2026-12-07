#!/usr/bin/env python3
# scene.py - play a scene file (src/tools/scenes/*.json) on a running sintranx over its MCP
# server and check every window before the picture is taken. Called by docs_tour.py.
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
# A scene file is JSON:
#   {"picture": "<file name>", "folder": "docs" or "guide", "windows": [ ... ], "after": [ ... ]}
# Each window, in the order it is opened (the last one is in front):
#   "name"    a name the scene uses for it (in "after")
#   "open"    "first terminal" (the terminal the log-in opened), "terminal" (a new one) or
#             "menu" (a start menu row, "row", whose window is called "title")
#   "needs"   files that must be in the root's SYSTEM folder; without them the window is left out
#             and the script prints "missing: <what>, because <why>"
#   "why"     what to say when a needed file is not there
#   "steps"   for a terminal: [{"send": text, "wait": text}, ...]; wait is the text that must be
#             on the screen before the next step
#   "window"  for a terminal whose program opens a window of its own (MON 175B): that window's
#             title, and "window_place" its x, y, w, h
#   "proves"  text that must be on the terminal's screen when the picture is taken
#   "place"   x, y, w, h of the frame on the desktop (MCP tool window_place)
# "after" holds steps run once every window is open: [{"to": name, "send": text, "wait": text}].
# "missing" names windows the owner asked for that cannot be shown yet, each with "what" and
# "why"; they are printed as "missing: ..." every time the scene is played.

import re
import time

from sintranx_mcp import SintranxError

# Text that shows something did not work. A screen holding any of these fails its check
# (compared without regard to case).
BAD = ("[stop]", "not done", "no file", "terminated", "refused", "no such", "trap no",
       "not in sintranx yet", "ambiguous command")
# "error" as a word of its own: a file name such as UE-ERRORS-ENG-A:ERR in a file list is not.
BAD_WORD = re.compile(r"\berror\b", re.IGNORECASE)


class CheckFailed(Exception):
    """A window does not show what proves it works, or shows an error."""


def check_screen(sx, terminal, what, proves):
    """The terminal's screen must hold proves (each of them, a text or a list) and none of BAD.
    Raises CheckFailed naming what and the line that failed."""
    screen = sx.screen(terminal)
    for line in screen.splitlines():
        low = line.lower()
        for bad in BAD:
            if bad in low:
                raise CheckFailed(f"{what}: the screen shows {line.strip()!r}")
        if BAD_WORD.search(line):
            raise CheckFailed(f"{what}: the screen shows {line.strip()!r}")
    for text in ([proves] if isinstance(proves, str) else proves):
        if text not in screen:
            shown = "\n".join(line for line in screen.splitlines() if line.strip())
            raise CheckFailed(f"{what}: {text!r} is not on the screen; the screen:\n{shown}")


def wait_window(sx, title, seconds=15):
    """Wait for a window of that title in the window list. Raises CheckFailed when it does not
    come."""
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        if any(line.split(" ", 1)[1:] == [title] for line in sx.windows().splitlines()):
            return
        time.sleep(0.05)
    raise CheckFailed(f"no window called {title} after {seconds} s:\n{sx.windows()}")


def wait_text(sx, terminal, what, text, timeout_ms=30000):
    """Wait for text on the terminal's screen, then until the screen has been quiet for a second:
    a full-screen program (LED, PED, the chat) draws over several writes, and a key sent before
    it reads the keyboard is not seen the same way."""
    try:
        sx.waitfor(terminal, text, timeout_ms)
        sx.settle(terminal, 1000, timeout_ms)
    except SintranxError as e:
        screen = "\n".join(line for line in sx.screen(terminal).splitlines() if line.strip())
        raise CheckFailed(f"{what}: {text!r} did not come ({e}); the screen:\n{screen}") from e


def play(sx, scene, has):
    """Open, fill and place the scene's windows, run its "after" steps and check every window.
    has(name) says whether the root's SYSTEM folder holds a file. Returns the list of
    "missing: ..." lines. Raises CheckFailed when a window that is shown fails its check."""
    missing = [f"missing: {m['what']}, because {m['why']}" for m in scene.get("missing", [])]
    terminals = {}
    checks = []
    for w in scene["windows"]:
        what = w.get("name", w.get("title", "?"))
        lacking = [n for n in w.get("needs", []) if not has(n)]
        if lacking:
            missing.append(f"missing: {what}, because {', '.join(lacking)} is not in the root "
                           f"({w.get('why', 'not found')})")
            continue
        if w["open"] == "menu":
            sx.menu_open(w["row"])
            wait_window(sx, w["title"])
            sx.place(w["title"], *w["place"])
            continue
        n = 1 if w["open"] == "first terminal" else sx.open_terminal()
        terminals[w.get("name", f"TERM {n}")] = n
        wait_text(sx, n, what, "@", 20000)
        sx.place(f"TERM {n}", *w["place"])
        for step in w.get("steps", []):
            sx.send(n, step["send"])
            if step.get("wait"):
                wait_text(sx, n, what, step["wait"], step.get("timeout_ms", 30000))
        if w.get("window"):
            wait_window(sx, w["window"])
            sx.place(w["window"], *w["window_place"])
        checks.append((n, what, w.get("proves", [])))
    for step in scene.get("after", []):
        if step["to"] not in terminals:
            continue  # its window is missing, already named
        n = terminals[step["to"]]
        if step.get("send"):
            sx.send(n, step["send"])
        if step.get("wait"):
            wait_text(sx, n, step["to"], step["wait"], step.get("timeout_ms", 30000))
    for n, what, proves in checks:
        check_screen(sx, n, what, proves)
    return missing
