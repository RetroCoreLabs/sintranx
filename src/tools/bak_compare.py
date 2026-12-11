#!/usr/bin/env python3
# bak_compare.py - run one command-line corpus (tests/bak-corpus/*.corpus) on lane 2 and on
# sintranx and compare the console bytes after each line and the user's files, byte for byte.
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
#   bak_compare.py lane2 CORPUS OUT      run on lane 2 (calls nd-lang tools/image/lane2-commands.sh,
#                                        found through ND_LANG, which must be set); writes
#                                        OUT/expected/NN.out (console bytes after line NN) and
#                                        OUT/expected/files/ (the user's files at the end)
#   bak_compare.py sintranx SINTRANX CORPUS OUT
#                                        run on a headless sintranx (the program SINTRANX) with
#                                        a root of its own and a free MCP port; writes the same
#                                        layout into OUT (NN.out and files/)
#   bak_compare.py compare EXPECTED GOT  compare two such folders; exit 1 on any difference
#   bak_compare.py test SINTRANX CORPUS EXPECTED
#                                        sintranx into a temporary folder, then compare with
#                                        EXPECTED (the ctest entry); exit 77 when EXPECTED is
#                                        missing (not run, never passed)
#
# What one NN.out holds, on both sides: what lane 2's nd-session.sh "show" gives after the line
# is typed - every byte the console got since the typing (the echo of the line included), with
# NUL and BEL taken out, the screen control ESC [ digits/; letter taken out and every CR taken
# out - and then one LF (lane2-lib.sh keep() adds it). The wait after typing is lane 2's too:
# up to 20 s for a line starting with @ or ending in ':' and blanks, then until the console has
# been quiet (lane 2: 2 s; here QUIET_S, as sintranx runs on this host with no emulator). A wait
# that runs out puts lane 2's own note line first.
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time

WAIT_RX = re.compile(rb"^@|: *$", re.M)  # lane 2: grep -E '^@|: *$'
WAIT_S = 20
QUIET_S = 1.0
ESCAPES = {"r": "\r", "n": "\n", "\\": "\\"}


def unescape(text):
    """A FILE text of a corpus: \\r, \\n and \\\\ become CR, LF and one backslash."""
    return re.sub(r"\\(.)", lambda m: ESCAPES.get(m.group(1), m.group(0)), text)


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
                files.append((name, unescape(text)))
            elif key == "LINE":
                lines.append(rest)
            else:
                raise SystemExit(f"{path}: unknown line: {raw}")
    if user is None:
        raise SystemExit(f"{path}: no USER")
    return user, files, lines


def clean(raw):
    """lane 2's nd-session.sh clean(): tr -d NUL BEL, sed ESC[digits;letter, tr -d CR."""
    raw = raw.replace(b"\0", b"").replace(b"\a", b"")
    raw = re.sub(rb"\x1b\[[0-9;]*[A-Za-z]", b"", raw)
    return raw.replace(b"\r", b"")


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
            f.write(f"^@|: *$\t{WAIT_S}\t{line}\n")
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


# The initial commands of the lane-2 pack (ND5000.IMG), in its order.
LANE2_INITIAL_COMMANDS = (
    "ENTER-DIRECTORY PACK-ONE DISC-75MB-1 0",
    "SET-ERROR-DEVICE 1",
    "BATCH",
    "APPEND-BATCH 1 (SYSTEM)LOAD-MODE:BATC SYSTEM-OUTPUT-1",
)


def make_root(user, files):
    """A SINTRAN root of its own: USERS.JSON with SYSTEM and the corpus user, the start files."""
    root = tempfile.mkdtemp(prefix="bakcmp")
    users = [{"name": "SYSTEM", "directory_index": 0, "user_index": 0}]
    if user != "SYSTEM":
        users.append({"name": user, "directory_index": 0, "user_index": 1})
    with open(os.path.join(root, "USERS.JSON"), "w", encoding="ascii") as f:
        json.dump({"users": users}, f)
    for entry in users:
        os.mkdir(os.path.join(root, entry["name"]))
    # The lane-2 pack's initial commands, as LIST-INITIAL-COMMANDS prints them there (nd-lang
    # docs/measurements/batch-and-initial-commands-lane2-2026-12-09.md); sintranx carries them out
    # as SYSTEM at boot (src/services/initial_commands.h).
    os.mkdir(os.path.join(root, "SINTRANX"))
    with open(os.path.join(root, "SINTRANX", "initial-commands.txt"), "w", encoding="ascii") as f:
        f.write("".join(line + "\n" for line in LANE2_INITIAL_COMMANDS))
    for name, text in files:
        owner, _, rest = name.partition("/")
        host = os.path.join(root, owner, rest.replace(":", "."))
        with open(host, "wb") as f:
            f.write(text.encode("ascii"))
    return root


def copy_log(source, sink):
    for line in source:
        sink.write(line)


def start_sintranx(program, root, user, log):
    """sintranx with no window, its MCP server on a free port: (process, port)."""
    env = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_RENDER_DRIVER="software")
    proc = subprocess.Popen([program, "--root", root, "--user", user, "--exit-after", "600000",
                             "--mcp-port", "0"], env=env, text=True,
                            stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                            stderr=subprocess.PIPE)
    for line in proc.stderr:
        log.write(line)
        if "MCP server on port " in line:
            # The rest of the log is taken by a thread, so the pipe never fills.
            threading.Thread(target=copy_log, args=(proc.stderr, log), daemon=True).start()
            return proc, int(line.rsplit(" ", 1)[1])
    raise SystemExit(f"sintranx ended early, code {proc.wait()}")


def wait_answer(sx, term, mark):
    """lane 2's expect then quiet: the bytes since mark, and False when the wait ran out."""
    end = time.monotonic() + WAIT_S
    total, got = sx.output(term, mark)
    while not WAIT_RX.search(clean(got)) and time.monotonic() < end:
        time.sleep(0.02)
        total, got = sx.output(term, mark)
    found = WAIT_RX.search(clean(got)) is not None
    quiet_since = time.monotonic()
    end = quiet_since + 30  # lane 2: quiet 2 s, at most 30 s
    while time.monotonic() - quiet_since < QUIET_S and time.monotonic() < end:
        time.sleep(0.05)
        now, more = sx.output(term, mark)
        if now != total:
            total, got = now, more
            quiet_since = time.monotonic()
    return got, found


def run_sintranx(program, corpus, out):
    user, files, lines = parse(corpus)
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from sintranx_mcp import Sintranx  # noqa: E402

    root = make_root(user, files)
    os.makedirs(os.path.join(out, "files"), exist_ok=True)
    log = open(os.path.join(out, "sintranx.log"), "w", encoding="utf-8")
    proc = None
    try:
        proc, port = start_sintranx(program, root, user, log)
        sx = Sintranx(port)
        # lane 2's corpora were typed on terminal 1, the console: log in there as on lane 2.
        # The desktop's own terminal window (44B) was not there on lane 2 (WHO-IS-ON lists it).
        for other in sx.terminals():
            sx.close_terminal(other)
        term = sx.console_log_in(user)
        for n, line in enumerate(lines, 1):
            # lane 2 marks the console at the typing: what came before it belongs to no line.
            mark, _ = sx.output(term, 1 << 62)
            sx.send(term, line + "\r")
            got, found = wait_answer(sx, term, mark)
            body = b"" if found else f"[no '^@|: *$' within {WAIT_S} s after: {line}]\n".encode()
            with open(os.path.join(out, f"{n:02d}.out"), "wb") as f:
                f.write(body + clean(got) + b"\n")
        sx.quit()
        proc.wait(timeout=30)
        home = os.path.join(root, user)
        for name in sorted(os.listdir(home)):
            # NAME.TYPE.xat is ndmonlib's record of a file's SINTRAN directory entry (rights,
            # dates, pages; src/support/mon_xat.c), not a file of the user: lane 2's files/ is
            # what ndtool takes off the pack, the file contents only.
            if os.path.isfile(os.path.join(home, name)) and not name.endswith(".xat"):
                shutil.copyfile(os.path.join(home, name), os.path.join(out, "files", name))
    finally:
        if proc is not None and proc.poll() is None:
            proc.kill()  # this run's own child, by its handle
            proc.wait()
        log.close()
        shutil.rmtree(root, True)


def show(data):
    return repr(data)[2:-1]


# An expected NN.out may start with a header of lines that begin with "#= ". The header is not
# console output: it says why that file holds sintranx's own correct output instead of lane 2's
# bytes (a command whose contents are this system's own by the owner's decision, such as
# LIST-SERVERS: lane 2's layout, sintranx's own table), and it may keep lane 2's text in lines
# "#= lane 2: ..." for a layout test (tests/test_bak_compare.py). Console output never starts
# with "#= " here: every NN.out starts with the echo of the typed line.
HEADER = b"#= "
LANE2 = b"#= lane 2: "


def body(data):
    """The console bytes of an expected NN.out: the "#= " header lines taken off."""
    while data.startswith(HEADER):
        end = data.find(b"\n")
        data = b"" if end < 0 else data[end + 1:]
    return data


def lane2_text(data):
    """Lane 2's console text kept in an expected NN.out's header ("#= lane 2: " lines)."""
    out = []
    for line in data.split(b"\n"):
        if not line.startswith(HEADER):
            break
        if line.startswith(LANE2):
            out.append(line[len(LANE2):])
    return b"\n".join(out) + b"\n" if out else b""


def compare(a, b):
    bad = 0
    for root, _, names in os.walk(a):
        for name in sorted(names):
            pa = os.path.join(root, name)
            rel = os.path.relpath(pa, a)
            pb = os.path.join(b, rel)
            if not os.path.exists(pb):
                print(f"missing: {rel}")
                bad += 1
                continue
            with open(pa, "rb") as fa, open(pb, "rb") as fb:
                da, db = body(fa.read()), fb.read()
            if da != db:
                print(f"differs: {rel}\n  lane 2:   {show(da)}\n  sintranx: {show(db)}")
                bad += 1
    for root, _, names in os.walk(b):
        for name in sorted(names):
            pb = os.path.join(root, name)
            rel = os.path.relpath(pb, b)
            if name != "sintranx.log" and not os.path.exists(os.path.join(a, rel)):
                print(f"extra: {rel}")
                bad += 1
    print(f"{bad} difference(s)")
    return 1 if bad else 0


def test(program, corpus, expected):
    if not os.path.isdir(expected):
        print(f"{expected}: no lane-2 expected files, not run")
        return 77
    out = tempfile.mkdtemp(prefix="bakgot")
    try:
        run_sintranx(program, corpus, out)
        return compare(expected, out)
    finally:
        shutil.rmtree(out, True)


if __name__ == "__main__":
    if len(sys.argv) == 4 and sys.argv[1] == "lane2":
        lane2(sys.argv[2], sys.argv[3])
    elif len(sys.argv) == 5 and sys.argv[1] == "sintranx":
        run_sintranx(sys.argv[2], sys.argv[3], sys.argv[4])
    elif len(sys.argv) == 4 and sys.argv[1] == "compare":
        sys.exit(compare(sys.argv[2], sys.argv[3]))
    elif len(sys.argv) == 5 and sys.argv[1] == "test":
        sys.exit(test(sys.argv[2], sys.argv[3], sys.argv[4]))
    else:
        raise SystemExit("usage: bak_compare.py lane2|sintranx|compare|test ... (see the top of the file)")
