#!/usr/bin/env python3
# sintranx_mcp.py - drive a running sintranx from Python through its MCP server
# (127.0.0.1:5800, MCP over HTTP POST /mcp; src/mcp/mcp.h, src/docs/plan-scripting.md).
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
# Standard library only. Waiting is the server's job (terminal_waitfor waits on the screen's
# own change signal), so nothing here sleeps.
#
#     sx = Sintranx()                      # connects and says hello (initialize)
#     sx.waitfor(1, "@")                   # terminal 1 shows the prompt
#     sx.send(1, "li-fi\r")
#     print(sx.screen(1))

import json
import time
import urllib.request

PORT = 5800


def screen_at_prompt(text):
    """True when a terminal_readscreen answer shows the @ prompt where the cursor is.

    The answer is the screen's rows, then a line "cursor row R column C" (rows and columns from
    0; src/mcp/mcp.c tool_readscreen), so the text itself never ends with "@". The prompt is
    there when the row the cursor is on reads "@" up to the cursor. An answer without the
    cursor line (an older sintranx) is judged by its last row with text."""
    rows = text.split(chr(10))
    while rows and not rows[-1].strip():
        rows.pop()
    last = rows[-1] if rows else ""
    if last.startswith("cursor row "):
        words = last.split()
        row, col = int(words[2]), int(words[4])
        rows = rows[:-1]
        line = rows[row] if 0 <= row < len(rows) else ""
        return line[:col].rstrip().endswith("@")
    return last.rstrip().endswith("@")


class SintranxError(Exception):
    """A tool answered with an error (isError), or the server answered with a JSON-RPC error."""


class Sintranx:
    def __init__(self, port=PORT, host="127.0.0.1"):
        self.url = f"http://{host}:{port}/mcp"
        self._id = 0
        self._session = None  # the Mcp-Session-Id the answer to initialize gives
        self._rpc("initialize", {"protocolVersion": "2025-06-18", "capabilities": {},
                                 "clientInfo": {"name": "sintranx_mcp.py", "version": "0.1"}})
        self._post({"jsonrpc": "2.0", "method": "notifications/initialized"})

    def _post(self, message, timeout=120):
        data = json.dumps(message).encode()
        headers = {"Content-Type": "application/json"}
        if self._session:
            headers["Mcp-Session-Id"] = self._session
        req = urllib.request.Request(self.url, data=data, headers=headers)
        with urllib.request.urlopen(req, timeout=timeout) as r:
            body = r.read()
            self._session = r.headers.get("Mcp-Session-Id") or self._session
        return json.loads(body) if body else None

    def _rpc(self, method, params=None):
        self._id += 1
        answer = self._post({"jsonrpc": "2.0", "id": self._id, "method": method,
                             "params": params or {}})
        if "error" in answer:
            raise SintranxError(answer["error"]["message"])
        return answer["result"]

    def call(self, tool, **arguments):
        """Call a tool; returns its text. Raises SintranxError when the tool says it failed."""
        result = self._rpc("tools/call", {"name": tool, "arguments": arguments})
        text = "".join(c.get("text", "") for c in result.get("content", []))
        if result.get("isError"):
            raise SintranxError(text)
        return text

    def tools(self):
        return [t["name"] for t in self._rpc("tools/list")["tools"]]

    def terminals(self):
        return [int(n) for n in self.call("terminal_list").split()]

    def send(self, terminal, text="", keys=None, data=None):
        # data: bytes (or a list of numbers 0-255) typed after the text and before the keys; the
        # only way to type a byte 0 inside a sequence (a "\0" in text is refused by the server).
        args = {"terminal": terminal, "text": text, "keys": keys or []}
        if data is not None:
            args["bytes"] = list(data)
        self.call("terminal_send", **args)

    def waitfor(self, terminal, text, timeout_ms=30000):
        """Wait until text is on the screen; returns the screen. Raises SintranxError (with the
        screen it saw) when the time runs out."""
        return self.call("terminal_waitfor", terminal=terminal, text=text,
                         timeout_ms=timeout_ms).split("\n", 1)[1]

    def settle(self, terminal, quiet_ms=500, timeout_ms=30000):
        """Wait until the screen has had no change for quiet_ms; returns the screen. Raises
        SintranxError (with the screen) when it does not settle in time. Take a program's picture
        after this, not after a fixed delay."""
        return self.call("terminal_settle", terminal=terminal, quiet_ms=quiet_ms,
                         timeout_ms=timeout_ms).split("\n", 1)[1]

    def screen(self, terminal):
        return self.call("terminal_readscreen", terminal=terminal)

    def at_prompt(self, terminal):
        """The terminal shows the @ prompt at its cursor (screen_at_prompt)."""
        return screen_at_prompt(self.screen(terminal))

    def output(self, terminal, start=0):
        """The bytes written to the terminal since the byte count start, exactly as written:
        (new count, bytes). Pass the new count as start next time."""
        head, _, hexed = self.call("terminal_output", terminal=terminal, **{"from": start}) \
            .partition("\n")
        return int(head), bytes.fromhex(hexed)

    def read_new(self, terminal):
        """All text written to the terminal since this client's previous read_new, also what
        rolled off the screen (the first call: all still kept). Parity bit off, CR left out,
        other control bytes as a backslash and three octal digits. When the terminal no longer
        kept some of it, the first line says how many bytes were dropped."""
        return self.call("terminal_read_new", terminal=terminal)

    def key_wait(self, terminal):
        """True while a program on the terminal waits for a key now (terminal_keywait). For
        typing the next line when the program reads, not after a fixed delay."""
        return self.call("terminal_keywait", terminal=terminal).strip() == "waiting"

    def mon_log(self, terminal, on=None, read=False, max_bytes=None):
        """Switch the terminal's monitor-call log on/off (on=True/False) and/or read its last
        file (read=True: its path on the first line, then the text)."""
        args = {"terminal": terminal, "read": read}
        if on is not None:
            args["on"] = on
        if max_bytes is not None:
            args["max_bytes"] = max_bytes
        return self.call("mon_log", **args)

    def tasks(self):
        return self.call("tasks_list")

    def open_terminal(self):
        """Open a terminal window; returns its number."""
        return int(self.call("terminal_open"))

    def close_terminal(self, terminal):
        self.call("terminal_close", terminal=terminal)

    def sessions(self):
        """The log-in sessions: a list of (number, user, kind, state)."""
        rows = [line.split() for line in self.call("session_list").splitlines()]
        return [(int(r[0]), r[1], r[2], r[3]) for r in rows]

    def lock(self):
        """Lock the desktop: the log-in page is shown."""
        return self.call("lock")

    def login(self, user, password=""):
        """Log in on the log-in page. Raises SintranxError when refused."""
        return self.call("login", user=user, password=password)

    def logout(self, answer=None):
        """Log out: "logged out", or "asking: " and the programs left. answer: anyway, cancel."""
        return self.call("logout", **({"answer": answer} if answer else {}))

    def shutdown(self, answer=None, user=None, password=None):
        """Shut down: "shutting down", or "asking: " and what is left. answer: anyway, cancel.
        With nobody logged in on the desktop: the name and password of an admin."""
        given = {"answer": answer, "user": user, "password": password}
        return self.call("shutdown", **{k: v for k, v in given.items() if v is not None})

    def screenshot(self, path, window=None):
        """Write the desktop as it is drawn, or one window of it (by its title), to a PNG file at
        path (a path on the machine sintranx runs on). Returns "WIDTHxHEIGHT path"."""
        return self.call("screenshot", path=path, **({"window": window} if window else {}))

    def menu_open(self, row):
        """Run a start menu row by its label ("File browser", "Task manager", ...), with the
        start menu's rules: rows for SYSTEM only are refused for other users."""
        return self.call("menu_open", row=row)

    def console_login(self, terminal):
        """"Log in on console" in the console window's Terminal menu: the window becomes terminal 1,
        silent until ESCAPE, then SINTRAN's log-in."""
        return self.call("console_login", terminal=terminal)

    def console_log_in(self, user, password="", timeout_s=30):
        """Open the Console window (start menu, System tools), choose "Log in on console", press
        ESCAPE and log user in on terminal 1, as a person at the console does. Returns the window's
        terminal number once the @ prompt has come. Raises SintranxError when it does not come."""
        self.menu_open("Console")
        term = max(self.terminals())
        self.console_login(term)
        mark, _ = self.output(term, 1 << 62)
        self.send(term, "", ["ESCAPE"])
        steps = [(b"ENTER ", user + "\r"), (b"PASSWORD: ", password + "\r"), (b"@", None)]
        end = time.monotonic() + timeout_s
        for want, typed in steps:
            while want not in self.output(term, mark)[1]:
                if time.monotonic() > end:
                    raise SintranxError(f"console log-in of {user}: no {want!r} in "
                                        f"{self.output(term, mark)[1]!r}")
                time.sleep(0.02)
            mark, _ = self.output(term, 1 << 62)
            if typed is not None:
                self.send(term, typed)
        return term

    def windows(self):
        """The desktop's windows, one a line: id, then the title; the window in front last."""
        return self.call("window_list")

    def place(self, window, x, y, w, h):
        """Move a window (by its title) to x, y and size its frame to w x h desktop pixels, title
        bar and border included. A terminal keeps its 80 x 25 grid and is scaled to fit, so its
        frame may come out smaller on one side. Returns the frame it got: "x y w h"."""
        return self.call("window_place", window=window, x=x, y=y, w=w, h=h)

    def window_rows(self):
        """The shown windows as (id, kind, state, title) tuples, front last; while the log-in or
        change-password page covers the desktop it comes first, (0, "page", "focus", heading)."""
        rows = []
        for line in self.call("windows").splitlines():
            wid, kind, state, title = line.split(" ", 3)
            rows.append((int(wid), kind, state, title))
        return rows

    def raise_window(self, window):
        """Bring a window (id or title) to the front."""
        return self.call("window_raise", window=str(window))

    def close_window(self, window):
        """Close a window as its close box does; "page" cancels the change-password page."""
        return self.call("window_close", window=str(window))

    def type_into(self, window=None, text="", keys=None):
        """Type text, then key names ("Return", "CTRL+S", ...), into a window (id, title or
        "page"; None: the window with the keyboard)."""
        args = {"text": text, "keys": keys or []}
        if window is not None:
            args["window"] = str(window)
        return self.call("window_type", **args)

    def click(self, window, x, y, clicks=1, button=1):
        """Click at x, y of a window's content (desktop pixels for "page")."""
        return self.call("window_click", window=str(window), x=x, y=y, clicks=clicks,
                         button=button)

    def read_window(self, window):
        """What a window shows, as text (see the tool window_read)."""
        return self.call("window_read", window=str(window))

    def quit(self):
        """End sintranx at once."""
        self.call("quit")
