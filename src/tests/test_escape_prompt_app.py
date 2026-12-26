#!/usr/bin/env python3
# test_escape_prompt_app.py - ESCAPE typed at the @ prompt of the real program (ctest entry escape_prompt_app).
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
# Usage: test_escape_prompt_app.py <path of sintranx> <path of tools/sintranx_mcp.py's folder>
# Lane 2 (SINTRAN III VSX/500 L on nd100x, terminal 1, nd-lang docs/measurements/lane-c-round10-2026-12-14.md
# section 2): ESCAPE at an empty @ printed CR LF and @; after LIST-FI was typed, ESCAPE printed CR LF and @ and the
# line was thrown away (the next line, WHO, then ESCAPE, then LIST-FILES ran LIST-FILES alone).

import json
import os
import shutil
import subprocess
import sys
import tempfile
import threading

sys.path.insert(0, sys.argv[2])
from sintranx_mcp import Sintranx  # noqa: E402

ENV = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_RENDER_DRIVER="software")


def wait_for_port(proc, log):
    sink = open(log, "w", encoding="utf-8")
    for line in proc.stderr:
        sink.write(line)
        if "MCP server on port " in line:
            port = int(line.rsplit(" ", 1)[1])
            threading.Thread(target=lambda: [sink.write(x) for x in proc.stderr], daemon=True).start()
            return port
    raise RuntimeError(f"sintranx ended early, code {proc.wait()}")


def make_root():
    root = tempfile.mkdtemp(prefix="sxescp")
    with open(os.path.join(root, "USERS.JSON"), "w", encoding="ascii") as f:
        json.dump({"users": [{"name": "LANE2", "directory_index": 0, "user_index": 9,
                              "ndfs.pages_reserved": 100, "ndfs.pages_used": 0},
                             {"name": "SYSTEM", "directory_index": 0, "user_index": 0},
                             {"name": "RT", "directory_index": 0, "user_index": 1}]}, f)
    for user in ("LANE2", "SYSTEM", "RT"):
        os.mkdir(os.path.join(root, user))
    return root


def keys(sx, term, text, named):
    start, _ = sx.output(term)
    sx.send(term, text, named)
    sx.settle(term, quiet_ms=500)
    _, got = sx.output(term, start)
    return got


def main():
    root = make_root()
    log = os.path.join(root, "sintranx.log")
    proc = subprocess.Popen([sys.argv[1], "--root", root, "--user", "LANE2", "--mcp-port", "0",
                             "--exit-after", "120000"], env=ENV, text=True,
                            stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    failed = 0
    try:
        sx = Sintranx(wait_for_port(proc, log))
        for other in sx.terminals():
            sx.close_terminal(other)
        term = sx.console_log_in("LANE2")
        sx.settle(term, quiet_ms=500)
        checks = [
            ("ESCAPE at an empty @", "", ["ESCAPE"], b"\r\n@"),
            ("LIST-FI typed", "LIST-FI", [], b"LIST-FI"),
            ("ESCAPE after LIST-FI", "", ["ESCAPE"], b"\r\n@"),
        ]
        for name, text, named, want in checks:
            got = keys(sx, term, text, named)
            if got == want:
                print(f"PASS: {name}")
            else:
                failed += 1
                print(f"FAIL: {name}: printed {got!r}, expected {want!r}")
        # the line typed before the ESCAPE is gone: RETURN now gives the empty line's answer, not LIST-FI's
        got = keys(sx, term, "", ["RETURN"])
        if b"LIST" in got or b"FILE" in got:
            failed += 1
            print(f"FAIL: the line before the ESCAPE was carried out: {got!r}")
        else:
            print("PASS: the line before the ESCAPE was thrown away")
        # TERMINAL-STATUS with an interval lists, waits, lists again until ESCAPE (ndmonlib
        # mon_command_wait_end gives the wait again; MON lane high, lane 2 boots 129 and 185).
        # A shell that waits only once printed one list and went back to @.
        start, _ = sx.output(term)
        sx.send(term, "TERMINAL-STATUS ,1\r", [])
        lists = 0
        for _ in range(40):
            sx.settle(term, quiet_ms=300)
            _, got = sx.output(term, start)
            lists = got.count(b"LANE2")
            if lists >= 3:
                break
        if lists >= 3:
            print(f"PASS: TERMINAL-STATUS ,1 listed again ({lists} lists)")
        else:
            failed += 1
            print(f"FAIL: TERMINAL-STATUS ,1 listed {lists} times, expected 3 or more: {got!r}")
        got = keys(sx, term, "", ["ESCAPE"])
        if got.endswith(b"@"):
            print("PASS: ESCAPE ended TERMINAL-STATUS ,1")
        else:
            failed += 1
            print(f"FAIL: ESCAPE during TERMINAL-STATUS ,1 printed {got!r}, expected it to end at @")
    finally:
        proc.kill()
        proc.wait()
        shutil.rmtree(root, ignore_errors=True)
    print("failed" if failed else "all passed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
