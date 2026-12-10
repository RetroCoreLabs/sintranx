#!/usr/bin/env python3
# test_sintranx_mcp_client.py - the parts of tools/sintranx_mcp.py that need no running sintranx
# (ctest entry sintranx_mcp_client): reading the text terminal_readscreen answers.
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
# Usage: test_sintranx_mcp_client.py <folder of tools/sintranx_mcp.py>
import sys

sys.path.insert(0, sys.argv[1])
import sintranx_mcp  # noqa: E402

bad = []


def check(ok, what):
    if not ok:
        bad.append(what)


def screen(rows, row, col):
    """A terminal_readscreen answer as src/mcp/mcp.c writes it: 25 rows, then the cursor line."""
    rows = rows + [""] * (25 - len(rows))
    return "\n".join(rows) + "\n" + f"cursor row {row} column {col}\n"


# The answer ends with the cursor line, so the screen's text never ends with "@": the console
# sweep once tested screen.rstrip().endswith("@"), typed EXIT at the @ prompt and closed the
# terminal (every later command then answered "no such terminal").
at = screen(["@RECOVER", "RECOVER: not in sintranx yet", "@"], 2, 1)
check(sintranx_mcp.screen_at_prompt(at), "@ on the cursor's row is the prompt")
# A subsystem's own prompt (RT-LOADER's *) is not the @ prompt.
check(not sintranx_mcp.screen_at_prompt(screen(["@RT-LOADER", "*"], 1, 1)), "* is not @")
# An @ on an earlier row while the cursor sits on a row of program output is not the prompt.
check(not sintranx_mcp.screen_at_prompt(screen(["@LIST-FILES", "FILE 1 : A"], 2, 0)),
      "cursor below the @ line")
# Without a cursor line (an older sintranx): the last row with text decides.
check(sintranx_mcp.screen_at_prompt("@X\nX: not in sintranx yet\n@\n\n\n"), "no cursor line, @")
check(not sintranx_mcp.screen_at_prompt("@X\nWAITING:\n\n"), "no cursor line, question")

if bad:
    print("FAILED: " + "; ".join(bad))
    sys.exit(1)
print("sintranx_mcp client: all checks passed")
