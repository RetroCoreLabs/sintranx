#!/usr/bin/env python3
# test_bak_compare.py - the parts of tools/bak_compare.py that need no sintranx and no lane 2
# (ctest entry bak_compare_tool): the corpus file, the console cleaning and the wait rule, each
# as lane 2's nd-lang tools/image/nd-session.sh and lane2-commands.sh do them.
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
# Usage: test_bak_compare.py <folder of tools/bak_compare.py>
import os
import sys
import tempfile

sys.path.insert(0, sys.argv[1])
import bak_compare  # noqa: E402

BS = chr(92)
bad = []


def check(ok, what):
    if not ok:
        bad.append(what)


# FILE texts: backslash r, n and backslash become CR, LF and one backslash; others stay.
check(bak_compare.unescape("HELLO" + BS + "r" + BS + "n") == "HELLO\r\n", "unescape CR LF")
check(bak_compare.unescape(BS + BS + "r") == BS + "r", "unescape backslash")
check(bak_compare.unescape(BS + "x") == BS + "x", "unescape other")

# nd-session.sh clean(): NUL, BEL, ESC [ digits ; letter and CR go; the rest stays.
check(bak_compare.clean(b"A\r\n\0\a\x1b[2;5HB\x1b[KC\x1b(D\xc0") == b"A\nBC\x1b(D\xc0", "clean")

# The wait: a line starting with @, or a line ending in ':' and blanks.
check(bak_compare.WAIT_RX.search(b"LI-FI\n\n@") is not None, "wait @")
check(bak_compare.WAIT_RX.search(b"LI-FI\nFILE NAME: ") is not None, "wait question")
check(bak_compare.WAIT_RX.search(b"LI-FI\nA:B X") is None, "no wait")

# The corpus: USER, FILE with escapes, LINE kept as typed (a leading blank too).
with tempfile.NamedTemporaryFile("w", suffix=".corpus", delete=False) as f:
    f.write("# c\nUSER U1\nFILE U1/A:SYMB X" + BS + "r" + BS + "n\nLINE  LI-FI\nLINE\n")
try:
    user, files, lines = bak_compare.parse(f.name)
finally:
    os.unlink(f.name)
check(user == "U1" and files == [("U1/A:SYMB", "X\r\n")], "parse user, files")
check(lines == [" LI-FI", ""], f"parse lines {lines}")

for what in bad:
    print("test_bak_compare: " + what)
print(f"test_bak_compare: {len(bad)} failed")
sys.exit(1 if bad else 0)
