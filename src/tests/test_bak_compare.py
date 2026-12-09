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

# An expected NN.out's "#= " header: taken off before the compare, its "#= lane 2: " lines kept.
check(bak_compare.body(b"#= why\n#= lane 2: A\nX\n#= Y\n") == b"X\n#= Y\n", "body")
check(bak_compare.lane2_text(b"#= why\n#= lane 2: A\n#= lane 2: \nX\n") == b"A\n\n", "lane2_text")
check(bak_compare.body(b"X\n") == b"X\n" and bak_compare.lane2_text(b"X\n") == b"", "no header")

# LIST-SERVERS (fourth.expected/09.out): sintranx prints its own, empty server table in lane 2's
# layout (owner's decision 2026-12-09, ndmonlib BUGS M106). The layout against the lane-2 text in
# the file's header: the typed line and the heading byte for byte, the same end (a blank line and
# @), and every lane-2 entry under the heading's columns - INDEX's value ends one column before
# INDEX ends,
# PROGRAM and VERSION start where their headings start, START-CODE's value ends in column 17 on
# every line (measured: "      0B       2B         NKSERV     C02 ...").
ls_path = os.path.join(sys.argv[1], "..", "tests", "bak-corpus", "fourth.expected", "09.out")
with open(ls_path, "rb") as f:
    ls_data = f.read()
ours = bak_compare.body(ls_data).split(b"\n")
lane = bak_compare.lane2_text(ls_data).split(b"\n")
check(len(lane) > 4 and ours[:2] == lane[:2], f"LIST-SERVERS heading {ours[:2]} {lane[:2]}")
check(ours[2:] == lane[-3:], f"LIST-SERVERS end {ours[2:]} {lane[-3:]}")
head = lane[1]
c_index_end = head.find(b"INDEX") + len(b"INDEX")
c_program = head.find(b"PROGRAM")
c_version = head.find(b"VERSION")
entries = lane[2:-3]
check(len(entries) == 6, f"LIST-SERVERS lane-2 entries {len(entries)}")
for e in entries:
    check(e[:c_index_end].rstrip().endswith(b"B") and len(e[:c_index_end].rstrip()) == c_index_end - 1,
          f"INDEX column {e}")
    check(e[15:17].endswith(b"B") and e[17:18] == b" " and e[14:15] == b" ", f"START-CODE column {e}")
    check(e[c_program - 1:c_program] == b" " and e[c_program:c_program + 1] != b" ", f"PROGRAM column {e}")
    check(e[c_version - 1:c_version] == b" " and e[c_version:c_version + 1] != b" ", f"VERSION column {e}")

# LIST-RT-PROGRAMS (fourth.expected/03.out, fifth.expected/03.out): sintranx prints its own RT
# descriptions, BAK01-BAK99, in lane 2's layout (owner's decision 2026-12-09, ndmonlib BUGS M106).
# Against the lane-2 text in the header: the typed line, the heading and the blank line byte for
# byte, the same end (a blank line and @), every BAKnn lane 2 lists also listed here with the same
# RT-DESC and every field ending in the same column, BAK02-BAK34 (passive on both) byte for byte,
# and every line here with the columns of lane 2's BAK02.
def field_ends(line):
    ends, i = [], 0
    while i < len(line):
        if line[i:i + 1] != b" " and (i + 1 == len(line) or line[i + 1:i + 2] == b" "):
            ends.append(i)
        i += 1
    return ends


for corpus in ("fourth", "fifth"):
    rt_path = os.path.join(sys.argv[1], "..", "tests", "bak-corpus", corpus + ".expected", "03.out")
    with open(rt_path, "rb") as f:
        rt_data = f.read()
    ours = bak_compare.body(rt_data).split(b"\n")
    lane = bak_compare.lane2_text(rt_data).split(b"\n")
    check(len(lane) > 6 and ours[:3] == lane[:3], f"{corpus} LIST-RT-PROGRAMS heading {ours[:3]} {lane[:3]}")
    check(ours[-3:] == lane[-3:], f"{corpus} LIST-RT-PROGRAMS end {ours[-3:]} {lane[-3:]}")
    ours_rows = {r.split()[0]: r for r in ours[3:-3]}
    lane_rows = {r.split()[0]: r for r in lane[3:-3]}
    check(sorted(ours_rows) == [b"BAK%02d" % n for n in range(1, 100)], f"{corpus} BAK01-BAK99")
    lane_bak = [n for n in lane_rows if n.startswith(b"BAK")]
    check(len(lane_bak) == 34, f"{corpus} lane-2 BAKnn {len(lane_bak)}")
    for n in lane_bak:
        o, l = ours_rows.get(n, b""), lane_rows[n]
        check(o.split()[:2] == l.split()[:2], f"{corpus} {n} name and RT-DESC")
        check(field_ends(o) == field_ends(l), f"{corpus} {n} columns {o} {l}")
        if n != b"BAK01":
            check(o == l, f"{corpus} {n} byte for byte")
    for n, o in ours_rows.items():
        if n == b"BAK01":
            continue  # READY, its own columns: checked against lane 2's BAK01 above
        check(field_ends(o) == field_ends(lane_rows[b"BAK02"]), f"{corpus} {n} columns of lane 2's BAK02")

for what in bad:
    print("test_bak_compare: " + what)
print(f"test_bak_compare: {len(bad)} failed")
sys.exit(1 if bad else 0)
