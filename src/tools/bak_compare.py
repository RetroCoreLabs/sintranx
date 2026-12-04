#!/usr/bin/env python3
# bak_compare.py - run one command-line corpus (tests/bak-corpus/*.corpus) on lane 2 and on
# sintranx and compare the console bytes after each line and the user's files, byte for byte.
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
#   bak_compare.py lane2 CORPUS OUT     run on lane 2 (calls nd-lang tools/image/lane2-commands.sh,
#                                       found through ND_LANG, which must be set); writes
#                                       OUT/expected/NN.out (console bytes after line NN) and
#                                       OUT/expected/files/ (the user's files at the end)
#   bak_compare.py compare EXPECTED GOT  compare two such folders; exit 1 on any difference
#
# The sintranx side (same layout from a headless sintranx on a free MCP port) is not written yet.
import os
import subprocess
import sys


def parse(path):
    user, files, lines = None, [], []
    with open(path, encoding="ascii") as f:
        for raw in f:
            raw = raw.rstrip("\n")
            if raw.startswith("#") or not raw.strip():
                continue
            key, _, rest = raw.partition(" ")
            if key == "USER":
                user = rest
            elif key == "FILE":
                name, _, text = rest.partition(" ")
                files.append((name, text.replace("\r", "\r").replace("\n", "\n")))
            elif key == "LINE":
                lines.append(rest)
            else:
                raise SystemExit(f"{path}: unknown line: {raw}")
    if user is None:
        raise SystemExit(f"{path}: no USER")
    return user, files, lines


def lane2(corpus, out):
    user, files, lines = parse(corpus)
    nd_lang = os.environ.get("ND_LANG")
    if not nd_lang:
        raise SystemExit("ND_LANG must name the nd-lang checkout (tools/image/lane2-commands.sh)")
    script = os.path.join(nd_lang, "tools/image/lane2-commands.sh")
    os.makedirs(os.path.join(out, "start"), exist_ok=True)
    specs = []
    for i, (name, text) in enumerate(files):
        host = os.path.join(out, "start", f"f{i}")
        with open(host, "wb") as f:
            f.write(text.encode("ascii"))
        specs.append(f"{host}={name}")
    cmds = os.path.join(out, "commands.txt")
    with open(cmds, "w", encoding="ascii") as f:
        for line in lines:
            # Wait for the @ prompt, or a question (a line ending in ': ').
            f.write(f"^@|: *$\t20\t{line}\n")
    env = dict(os.environ, ND_WORK_USER=user, LANE2_FILES=" ".join(specs))
    rc = subprocess.call(["bash", script, os.path.join(out, "run"), cmds], env=env,
                         stdin=subprocess.DEVNULL)
    if rc != 0:
        raise SystemExit(f"lane2-commands.sh ended with {rc}")
    with open(os.path.join(out, "run", "transcript.txt"), "rb") as f:
        text = f.read()
    # The console text after each line sits between the "[typed: ...]" notes.
    parts = text.split(b"[typed: ")
    exp = os.path.join(out, "expected")
    os.makedirs(exp, exist_ok=True)
    for n, part in enumerate(parts[1:len(lines) + 1], 1):
        body = part.split(b"]\n", 1)[1] if b"]\n" in part else part
        body = body.split(b"\n==== stop ====")[0]
        with open(os.path.join(exp, f"{n:02d}.out"), "wb") as f:
            f.write(body)
    os.replace(os.path.join(out, "run", "back"), os.path.join(exp, "files"))


def compare(a, b):
    bad = 0
    for root, _, names in os.walk(a):
        for name in sorted(names):
            pa = os.path.join(root, name)
            pb = os.path.join(b, os.path.relpath(pa, a))
            if not os.path.exists(pb):
                print(f"missing: {pb}")
                bad += 1
            elif open(pa, "rb").read() != open(pb, "rb").read():
                print(f"differs: {os.path.relpath(pa, a)}")
                bad += 1
    for root, _, names in os.walk(b):
        for name in names:
            pb = os.path.join(root, name)
            if not os.path.exists(os.path.join(a, os.path.relpath(pb, b))):
                print(f"extra: {pb}")
                bad += 1
    print(f"{bad} difference(s)")
    return 1 if bad else 0


if __name__ == "__main__":
    if len(sys.argv) == 4 and sys.argv[1] == "lane2":
        lane2(sys.argv[2], sys.argv[3])
    elif len(sys.argv) == 4 and sys.argv[1] == "compare":
        sys.exit(compare(sys.argv[2], sys.argv[3]))
    else:
        raise SystemExit(__doc__ or "usage: bak_compare.py lane2|compare ...")
