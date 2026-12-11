#!/usr/bin/env python3
# test_commands_console.py - every SINTRAN III command of ndmonlib's data file
# (test/commands/commands.json in the ndmonlib the build uses; README.md beside it) typed at the console
# of the real program, as the owner types them (ctest entry commands_console).
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
# Usage: test_commands_console.py <path of sintranx> <path of tools/sintranx_mcp.py's folder> <commands.json>
# Starts sintranx with SDL's dummy video driver (no window) on a root of its own, logged in as LANE2 (the user of
# the lane-2 measurements), and for each enabled command types each case of the data at terminal 1:
#   - a case with no answers that ends at the prompt goes through the MCP tool "run";
#   - a case with "escape" (a HOLD wait an ESCAPE ends) is typed, then ESCAPE a second later;
#   - a case with answers, or one that ends at a question, is typed key by key (terminal_send), and a question
#     left open is ended by closing the window (a new one is opened for the next case).
# What the console printed must be the line, CR LF, then the case's text (the questions, the answers echoed and
# what the command printed, as ndmonlib's own test compares it), then CR and the @ prompt when the case is done.
# A case as another user than LANE2, or one that names the own terminal by number when this console has another,
# is listed as skipped with the reason. Exit 77 (ctest: NOT RUN) when the data file is not in this ndmonlib.

import json
import os
import shutil
import subprocess
import sys
import tempfile
import threading

sys.path.insert(0, sys.argv[2])
from sintranx_mcp import Sintranx, SintranxError  # noqa: E402

ENV = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_RENDER_DRIVER="software")
NL = "\r\n"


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
    root = tempfile.mkdtemp(prefix="sxcmds")
    with open(os.path.join(root, "USERS.JSON"), "w", encoding="ascii") as f:
        json.dump({"users": [{"name": "LANE2", "directory_index": 0, "user_index": 9,
                              "ndfs.pages_reserved": 100, "ndfs.pages_used": 0},
                             {"name": "SYSTEM", "directory_index": 0, "user_index": 0},
                             {"name": "RT", "directory_index": 0, "user_index": 1}]}, f)
    for user in ("LANE2", "SYSTEM", "RT"):
        os.mkdir(os.path.join(root, user))
    return root


def own_terminal(sx, term):
    """The own terminal's number, from the ===> row of WHO-IS-ON."""
    start, _ = sx.output(term)
    sx.call("run", terminal=term, line="WHO-IS-ON", timeout_ms=15000)
    _, b = sx.output(term, start)
    for row in b.decode("latin-1").split(NL):
        if row.startswith("===>"):
            return int(row.split()[1])
    return None


def visible(b):
    return b.replace("\r", "\\r").replace("\n", "\\n")


def main():
    data = sys.argv[3]
    if not os.path.exists(data):
        print(f"NOT RUN: {data} is not there (the ndmonlib this build uses has no command data yet)")
        return 77
    commands = json.load(open(data, encoding="utf-8"))["commands"]
    root = make_root()
    log = os.path.join(root, "sintranx.log")
    proc = subprocess.Popen([sys.argv[1], "--root", root, "--user", "LANE2", "--mcp-port", "0",
                             "--exit-after", "600000"], env=ENV, text=True,
                            stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    passed = failed = skipped = 0
    try:
        sx = Sintranx(wait_for_port(proc, log))
        # lane 2's answers were taken on terminal 1, the console: log in there as on lane 2.
        # The desktop's own terminal window (44B) was not there on lane 2.
        for other in sx.terminals():
            sx.close_terminal(other)
        term = sx.console_log_in("LANE2")
        sx.settle(term, quiet_ms=500)
        own = own_terminal(sx, term)
        listed = enabled = 0
        for e in commands:
            if not e["help_list"]["listed"]:
                continue
            listed += 1
            if not e["enabled"]:
                continue
            enabled += 1
            for c in e["cases"]:
                why = None
                if c.get("user", "LANE2") != "LANE2":
                    why = f"typed as {c['user']}; this console is LANE2"
                elif "own_terminal" in c and c["own_terminal"] != own:
                    why = f"names terminal {c['own_terminal']} as the own one; this console is terminal {own}"
                if why:
                    print(f"SKIP: {e['name']}: {c['line']}: {why}")
                    skipped += 1
                    continue
                start, _ = sx.output(term)
                answers = c.get("answers", [])
                if c.get("escape"):
                    # a wait (HOLD) that an ESCAPE ends: the line, a second for the wait to begin, then ESCAPE
                    sx.send(term, c["line"], ["RETURN"])
                    sx.settle(term, quiet_ms=1000)
                    sx.send(term, "", ["ESCAPE"])
                    sx.settle(term, quiet_ms=500)
                elif not answers and c["result"] == "done":
                    try:
                        sx.call("run", terminal=term, line=c["line"], timeout_ms=15000)
                    except SintranxError as err:
                        print(f"  run: {str(err).splitlines()[0]}")
                else:
                    sx.send(term, c["line"], ["RETURN"])
                    sx.settle(term, quiet_ms=500)
                    for a in answers:
                        sx.send(term, a, ["RETURN"])
                        sx.settle(term, quiet_ms=500)
                _, got = sx.output(term, start)
                got = got.decode("latin-1")
                want_head = c["line"] + NL
                ok = got.startswith(want_head)
                if "output" in c:
                    # SINTRAN III writes the @ with no CR before it (lane 2's raw console: "@START-TADADM",
                    # CR LF CR LF, "@"; nd-lang docs/measurements/moned-keys-lane2-2026-12-09.md section 1)
                    want = want_head + c["output"] + ("@" if c["result"] == "done" else "")
                    ok = got == want
                else:
                    want = want_head + "(the rest not checked)"
                if c["result"] == "asked":
                    # what SINTRAN III does with ESCAPE at a question is not measured; the window is closed
                    # instead (its question ends with it) and the console logged in again
                    sx.close_terminal(term)
                    term = sx.console_log_in("LANE2")
                    sx.settle(term, quiet_ms=500)
                    own = own_terminal(sx, term)
                if ok:
                    passed += 1
                    print(f"PASS: {e['name']}: {c['line']}")
                else:
                    failed += 1
                    print(f"FAIL: {e['name']}: {c['line']}\n  printed  [{visible(got)}]\n  expected [{visible(want)}]")
        print(f"{enabled} of {listed} enabled")
        print(f"{passed} passed, {failed} failed, {skipped} skipped")
    finally:
        proc.kill()
        proc.wait()
        shutil.rmtree(root, True)
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
