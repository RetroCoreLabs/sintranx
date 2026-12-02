#!/usr/bin/env python3
# test_mcp_app.py - the real program driven through its MCP server (ctest entry mcp_app).
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
# Usage: test_mcp_app.py <path of sintranx> <path of tools/sintranx_mcp.py's folder>
# Starts sintranx with SDL's dummy video driver (no window), waits for its MCP server to
# answer, then types at terminal 1 and reads what the shell answers. The program is this
# test's own child and is ended by its handle at the end.

import atexit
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


def wait_for_port(proc):
    """The port from the line the program logs once its server listens."""
    for line in proc.stderr:
        if "MCP server on port " in line:
            port = int(line.rsplit(" ", 1)[1])
            # The rest of its log is taken by a thread, so the pipe never fills.
            threading.Thread(target=proc.stderr.read, daemon=True).start()
            return port
    raise RuntimeError(f"sintranx ended early, code {proc.wait()}")


def start(root, *options):
    """sintranx on a root with its own MCP port: the process and the client."""
    env = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_RENDER_DRIVER="software")
    proc = subprocess.Popen([sys.argv[1], "--root", root, "--exit-after", "60000",
                             "--mcp-port", "0", *options], env=env, text=True,
                            stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    return proc, Sintranx(wait_for_port(proc))


def refused(call, *args):
    """What the tool says when it refuses; None when it does not refuse."""
    try:
        call(*args)
        return None
    except SintranxError as e:
        return str(e)


def make_root():
    root = tempfile.mkdtemp(prefix="sxmcp")
    atexit.register(shutil.rmtree, root, True)
    with open(os.path.join(root, "USERS.JSON"), "w", encoding="ascii") as f:
        json.dump({"users": [{"name": "SYSTEM", "directory_index": 0, "user_index": 0},
                             {"name": "GUEST", "directory_index": 0, "user_index": 9}]}, f)
    for user in ("SYSTEM", "GUEST"):
        os.mkdir(os.path.join(root, user))
    return root


def wait_sessions(sx, want, check):
    """The sessions become the wanted ones within 20 seconds."""
    end = time.monotonic() + 20
    while sx.sessions() != want and time.monotonic() < end:
        time.sleep(0.02)
    check(sx.sessions() == want, f"sessions {sx.sessions()}, not {want}")


def logout_asks():
    """Log out with an editor open: cancel keeps all, an unchanged text closes by itself."""
    bad = []

    def check(ok, what):
        if not ok:
            bad.append(what)

    proc, sx = start(make_root(), "--user", "SYSTEM", "--open", "Text editor")
    try:
        check("asking: " in sx.logout(), "logout with an editor open did not ask")
        wait_sessions(sx, [], check)
        sx.login("SYSTEM")
        check(refused(sx.logout, "cancel"), "cancel with no log-out waiting")
        check(sx.logout("anyway") == "logged out", "logout anyway")
        sx.quit()
        check(proc.wait(timeout=30) == 0, "exit code")
    finally:
        proc.kill()
        proc.wait()
    for what in bad:
        print("logout_asks: " + what)
    return len(bad)


def login_lock_login():
    """The log-in page: log in, lock, log in as another user, and the first one back."""
    bad = []

    def check(ok, what):
        if not ok:
            bad.append(what)

    proc, sx = start(make_root(), "--login")
    try:
        check(sx.sessions() == [] and sx.terminals() == [], "somebody is logged in at --login")
        check(refused(sx.open_terminal), "a terminal opened on the log-in page")
        check("NOBODY" in (refused(sx.login, "NOBODY") or "").upper(), "NOBODY may log in")
        check(refused(sx.lock), "lock with nobody logged in")
        sx.login("system")
        check(sx.sessions() == [(1, "SYSTEM", "desktop", "active")], f"1: {sx.sessions()}")
        check(refused(sx.login, "GUEST"), "a second user on a desktop that is not locked")
        sx.waitfor(1, "@", 10000)
        sx.lock()
        check(sx.sessions() == [(1, "SYSTEM", "desktop", "locked")], f"2: {sx.sessions()}")
        check(refused(sx.open_terminal), "a terminal opened while locked")
        sx.login("GUEST")
        check(sx.sessions() == [(1, "SYSTEM", "desktop", "locked"),
                                (2, "GUEST", "desktop", "active")], f"3: {sx.sessions()}")
        check(sx.terminals() == [1, 2], f"terminals {sx.terminals()}")
        sx.waitfor(2, "@", 10000)
        # The locked session's terminal still runs.
        out = sx.call("run", terminal=1, line="who-is-on", timeout_ms=10000)
        check("WHO-IS-ON" in out, "the locked session's terminal does not answer")
        sx.lock()
        sx.login("SYSTEM")
        check(sx.sessions() == [(1, "SYSTEM", "desktop", "active"),
                                (2, "GUEST", "desktop", "locked")], f"4: {sx.sessions()}")
        check(sx.terminals() == [1, 2], "SYSTEM got a new terminal when it came back")
        # Log out SYSTEM; GUEST's locked session is not touched.
        check(sx.logout() == "logged out", "logout with nothing running")
        wait_sessions(sx, [(2, "GUEST", "desktop", "locked")], check)
        check(sx.terminals() == [2], f"after logout: {sx.terminals()}")
        sx.login("SYSTEM")
        check(sx.sessions()[-1] == (3, "SYSTEM", "desktop", "active"), f"5: {sx.sessions()}")
        sx.logout()
        wait_sessions(sx, [(2, "GUEST", "desktop", "locked")], check)
        sx.login("GUEST")
        check(sx.terminals() == [2], "GUEST's terminal is gone")
        sx.quit()
        check(proc.wait(timeout=30) == 0, "exit code")
    finally:
        proc.kill()
        proc.wait()
    for what in bad:
        print("login_lock_login: " + what)
    return len(bad)


def main():
    env = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_RENDER_DRIVER="software")
    # A root of its own: ndmonlib makes the terminal's scratch file there, and without --root
    # that would be the folder ctest runs in.
    root = tempfile.mkdtemp(prefix="sxmcp")
    atexit.register(shutil.rmtree, root, True)
    proc = subprocess.Popen([sys.argv[1], "--root", root, "--exit-after", "60000",
                             "--mcp-port", "0"], env=env, text=True,
                            stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    failures = 0
    try:
        sx = Sintranx(wait_for_port(proc))
        for tool in ("terminal_list", "terminal_send", "terminal_waitfor",
                     "terminal_readscreen", "tasks_list"):
            if tool not in sx.tools():
                print(f"tool {tool} missing")
                failures += 1
        if sx.terminals() != [1]:
            print(f"terminals: {sx.terminals()}")
            failures += 1
        sx.waitfor(1, "@", 10000)
        sx.send(1, "who-is-on\r")
        screen = sx.waitfor(1, "WHO-IS-ON: not in sintranx yet", 10000)
        if "@who-is-on" not in screen:
            print("typed line not echoed:\n" + screen)
            failures += 1
        if "MCP server" not in sx.tasks():
            print("tasks_list has no MCP server entry")
            failures += 1
        try:
            sx.waitfor(1, "NEVER ON SCREEN", 100)
            print("waitfor found text that is not there")
            failures += 1
        except SintranxError:
            pass
        # run: one call types the line and returns when the shell has finished it.
        out = sx.call("run", terminal=1, line="who-is-on", timeout_ms=10000)
        if not out.startswith("command\n") or out.count("WHO-IS-ON: not in sintranx yet") < 2:
            print("run gave:\n" + out)
            failures += 1
        # A second window, opened and closed from here; then the program is told to end and
        # must end by itself, with exit code 0.
        n = sx.open_terminal()
        if n != 2 or sx.terminals() != [1, 2]:
            print(f"open_terminal gave {n}, terminals {sx.terminals()}")
            failures += 1
        sx.waitfor(2, "@", 10000)
        sx.close_terminal(2)
        if sx.terminals() != [1]:
            print(f"after close: terminals {sx.terminals()}")
            failures += 1
        sx.quit()
        try:
            code = proc.wait(timeout=30)
            if code != 0:
                print(f"sintranx ended with code {code}")
                failures += 1
        except subprocess.TimeoutExpired:
            print("sintranx did not end after quit")
            failures += 1
    finally:
        proc.kill()
        proc.wait()
    failures += login_lock_login()
    failures += logout_asks()
    print("mcp_app: " + ("passed" if failures == 0 else f"{failures} failed"))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
