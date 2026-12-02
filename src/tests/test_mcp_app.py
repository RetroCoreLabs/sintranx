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
import os
import shutil
import socket
import subprocess
import sys
import tempfile

sys.path.insert(0, sys.argv[2])
from sintranx_mcp import PORT, Sintranx, SintranxError  # noqa: E402


def wait_for_port(proc, deadline_s=30.0):
    """Connect until the server accepts, at most deadline_s. Between tries it waits on the
    process itself (0.1 s), which also returns at once if sintranx ended."""
    import time
    end = time.monotonic() + deadline_s
    while time.monotonic() < end:
        if proc.poll() is not None:
            raise RuntimeError(f"sintranx ended early, code {proc.returncode}")
        try:
            socket.create_connection(("127.0.0.1", PORT), timeout=1.0).close()
            return
        except OSError:
            try:
                proc.wait(timeout=0.1)
            except subprocess.TimeoutExpired:
                pass
    raise RuntimeError("the MCP server did not answer")


def main():
    env = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_RENDER_DRIVER="software")
    # A root of its own: ndmonlib makes the terminal's scratch file there, and without --root
    # that would be the folder ctest runs in.
    root = tempfile.mkdtemp(prefix="sxmcp")
    atexit.register(shutil.rmtree, root, True)
    proc = subprocess.Popen([sys.argv[1], "--root", root, "--exit-after", "60000"], env=env,
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    failures = 0
    try:
        wait_for_port(proc)
        sx = Sintranx()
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
    print("mcp_app: " + ("passed" if failures == 0 else f"{failures} failed"))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
