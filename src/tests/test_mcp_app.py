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

import hashlib
import ctypes
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time

sys.path.insert(0, sys.argv[2])
from sintranx_mcp import Sintranx, SintranxError  # noqa: E402


def copy_log(source, sink):
    with sink:
        for line in source:
            sink.write(line)
            sink.flush()


def wait_for_port(proc, log):
    """The port from the line the program logs once its server listens; the log goes to a file."""
    sink = open(log, "w", encoding="utf-8")
    for line in proc.stderr:
        sink.write(line)
        if "MCP server on port " in line:
            port = int(line.rsplit(" ", 1)[1])
            # The rest of its log is taken by a thread, so the pipe never fills.
            threading.Thread(target=copy_log, args=(proc.stderr, sink), daemon=True).start()
            return port
    raise RuntimeError(f"sintranx ended early, code {proc.wait()}")


ENV = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_RENDER_DRIVER="software")


def start(root, *options, log=os.devnull):
    """sintranx on a root with its own MCP port: the process and the client."""
    proc = subprocess.Popen([sys.argv[1], "--root", root, "--exit-after", "60000",
                             "--mcp-port", "0", *options], env=ENV, text=True,
                            stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    return proc, Sintranx(wait_for_port(proc, log))


def refused(call, *args):
    """What the tool says when it refuses; None when it does not refuse."""
    try:
        call(*args)
        return None
    except SintranxError as e:
        return str(e)


# The remover: a small Python process in a session of its own, so a SIGKILL of this test (ctest's
# TIMEOUT) does not reach it. It reads folder names, one a line, from a pipe this test holds open;
# when the pipe ends - this test ended in any way - it removes them all, and once more two seconds
# later for files a sintranx still running wrote after the first pass.
REMOVER = """
import shutil, sys, time
names = [line.rstrip("\\n") for line in sys.stdin]
for _ in range(2):
    for name in names:
        shutil.rmtree(name, True)
    time.sleep(2)
"""
_remover = None


def remove_at_end(path):
    """path is removed when this test ends, also when it is killed."""
    global _remover
    if _remover is None:
        _remover = subprocess.Popen([sys.executable, "-c", REMOVER], stdin=subprocess.PIPE,
                                    text=True, start_new_session=True)
    _remover.stdin.write(path + "\n")
    _remover.stdin.flush()


def make_root():
    root = tempfile.mkdtemp(prefix="sxmcp")
    remove_at_end(root)
    # ndmonlib puts a faulted program's dump beside the root (<root>-DUMPS, ndmonlib 590a44b)
    remove_at_end(root + "-DUMPS")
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
        wait_sessions(sx, [], check)
        sx.login("GUEST")  # no notice: nothing runs but the shell
        check(sx.logout() == "logged out", "logout with nothing running")
        sx.quit()
        check(proc.wait(timeout=30) == 0, "exit code")
    finally:
        proc.kill()
        proc.wait()
    for what in bad:
        print("logout_asks: " + what)
    return len(bad)


def passwords():
    """A user with SINTRAN's word only and one with a hash, and no text in log or answers."""
    bad = []

    def check(ok, what):
        if not ok:
            bad.append(what)

    root = make_root()
    users = os.path.join(root, "USERS.JSON")
    with open(users, encoding="ascii") as f:
        data = json.load(f)
    salt = bytes(range(16))
    digest = hashlib.pbkdf2_hmac("sha256", b"TIGER42", salt, 1000)
    data["users"][0]["password"] = f"pbkdf2-sha256:1000:{salt.hex()}:{digest.hex()}"
    data["users"][1]["ndfs.password"] = 590  # the word of AF
    with open(users, "w", encoding="ascii") as f:
        json.dump(data, f)
    log = os.path.join(root, "LOG")
    answers = []
    for options in (("--user", "SYSTEM"), ("--user", "SYSTEM", "--password", "TIGER43")):
        code = subprocess.run([sys.argv[1], "--root", root, "--mcp-port", "0", "--exit-after",
                               "60000", *options], env=ENV, stdout=subprocess.DEVNULL,
                              stderr=subprocess.DEVNULL, timeout=60, check=False).returncode
        check(code == 1, f"{options}: code {code}")
    proc, sx = start(root, "--user", "system", "--password", "tiger42", log=log)
    try:
        check(sx.sessions() == [(1, "SYSTEM", "desktop", "active")], f"{sx.sessions()}")
        sx.lock()
        for user, text in (("SYSTEM", "TIGER43"), ("NOBODY", "TIGER43"), ("GUEST", "AG")):
            answers.append(refused(sx.login, user, text) or "logged in")
            check(answers[-1] == "Wrong user or password.", f"{user}: {answers[-1]}")
        answers.append(refused(sx.login, "GUEST", "AF") or "logged in")
        check("choose a password" in answers[-1], f"word only: {answers[-1]}")
        answers.append(sx.login("SYSTEM", "TIGER42"))
        check(sx.sessions() == [(1, "SYSTEM", "desktop", "active")], f"{sx.sessions()}")
        sx.quit()
        check(proc.wait(timeout=30) == 0, "exit code")
    finally:
        proc.kill()
        proc.wait()
    with open(log, encoding="utf-8", errors="replace") as f:
        said = (f.read() + "\n".join(answers)).upper()
    check("TIGER4" not in said, "a password is in the log or an answer")
    for what in bad:
        print("passwords: " + what)
    return len(bad)


def enter_counts():
    """A user's enter count through the real program (BUGS S124, the silent lane's lane-2 readings 2026-12-24,
    ~/silent-lane/ent and pc6.hits): the start sets every count to 0, a log-in adds 1, its log-out takes 1 off."""
    bad = []

    def check(ok, what):
        if not ok:
            bad.append(what)

    def count(root, user):
        with open(os.path.join(root, "USERS.JSON"), encoding="ascii") as f:
            for u in json.load(f)["users"]:
                if u["name"] == user:
                    return u.get("ndfs.enter_count")
        return None

    root = make_root()
    users = os.path.join(root, "USERS.JSON")
    with open(users, encoding="ascii") as f:
        data = json.load(f)
    for u in data["users"]:
        u["ndfs.enter_count"] = 1 if u["name"] == "SYSTEM" else 5
        u["ndfs.last_entered"] = 0
    with open(users, "w", encoding="ascii") as f:
        json.dump(data, f)
    proc, sx = start(root)
    try:
        # GUEST's 5 goes to 0. SYSTEM ends the start at 1, as on lane 2: sintranx's batch process logs in as
        # SYSTEM (shell/batch.c), as lane 2's batch processor's "@ENTER SYSTEM" does; that it is the same step
        # is NOT VALIDATED (BUGS S124).
        check(count(root, "SYSTEM") == 1 and count(root, "GUEST") == 0,
              f"after the start: SYSTEM {count(root, 'SYSTEM')}, GUEST {count(root, 'GUEST')}, not 1 and 0")
        sx.login("GUEST")
        sx.waitfor(1, "@", 10000)
        check(count(root, "GUEST") == 1, f"after GUEST's log-in: {count(root, 'GUEST')}, not 1")
        check(count(root, "SYSTEM") == 1, f"SYSTEM changed at GUEST's log-in: {count(root, 'SYSTEM')}")
        check(sx.logout() == "logged out", "logout")
        wait_sessions(sx, [], check)
        check(count(root, "GUEST") == 0, f"after GUEST's log-out: {count(root, 'GUEST')}, not 0")
        sx.quit()
        check(proc.wait(timeout=30) == 0, "exit code")
    finally:
        proc.kill()
        proc.wait()
    for what in bad:
        print("enter_counts: " + what)
    return len(bad)


def login_lock_login():
    """The log-in page: log in, lock, log in as another user, and the first one back."""
    bad = []

    def check(ok, what):
        if not ok:
            bad.append(what)

    root = make_root()
    proc, sx = start(root)
    try:
        check(sx.sessions() == [] and sx.terminals() == [], "somebody is logged in at the start")
        check(refused(sx.open_terminal), "a terminal opened on the log-in page")
        check(refused(sx.login, "NOBODY") == "Wrong user or password.", "NOBODY")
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
        # The line is shown as typed; ndmonlib's WHO-IS-ON answers with a "===>" line.
        check("===>" in out, "the locked session's terminal does not answer")
        sx.lock()
        sx.login("SYSTEM")
        check(sx.sessions() == [(1, "SYSTEM", "desktop", "active"),
                                (2, "GUEST", "desktop", "locked")], f"4: {sx.sessions()}")
        check(sx.terminals() == [1, 2], "SYSTEM got a new terminal when it came back")
        # Log out SYSTEM; GUEST's locked session is not touched.
        sx.logout()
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


def add_hash(root, user, text):
    """Give a user a password in USERS.JSON, with a hash of few rounds."""
    users = os.path.join(root, "USERS.JSON")
    with open(users, encoding="ascii") as f:
        data = json.load(f)
    salt = bytes(range(16))
    digest = hashlib.pbkdf2_hmac("sha256", text.upper().encode("ascii"), salt, 1000)
    for u in data["users"]:
        if u["name"] == user:
            u["password"] = f"pbkdf2-sha256:1000:{salt.hex()}:{digest.hex()}"
    with open(users, "w", encoding="ascii") as f:
        json.dump(data, f)


def ends(proc, seconds=30):
    """Its exit code; None: it runs on."""
    try:
        return proc.wait(timeout=seconds)
    except subprocess.TimeoutExpired:
        return None


def wait_question(sx, shown, check):
    """The shutdown's question is shown, or is gone, within 20 seconds."""
    end = time.monotonic() + 20
    while ("Shutdown question" in sx.tasks()) != shown and time.monotonic() < end:
        time.sleep(0.02)
    check(("Shutdown question" in sx.tasks()) == shown, f"the question shown: {not shown}")


class HeldThread:
    """One thread of a child process held still (Linux ptrace), so a monitor call queued to the kernel
    thread never returns, as with a host call that never does. PTRACE_SEIZE and PTRACE_INTERRUPT are
    from linux/ptrace.h, __WALL from linux/wait.h."""
    SEIZE, INTERRUPT, WALL = 0x4206, 0x4207, 0x40000000

    def __init__(self, pid, name, seconds=20):
        libc = ctypes.CDLL(None, use_errno=True)
        libc.ptrace.restype = ctypes.c_long
        self.tid = 0
        end = time.monotonic() + seconds
        while self.tid == 0 and time.monotonic() < end:
            for task in os.listdir(f"/proc/{pid}/task"):
                try:
                    with open(f"/proc/{pid}/task/{task}/comm", encoding="ascii") as f:
                        if f.read().strip() != name:
                            continue
                    with open(f"/proc/{pid}/task/{task}/wchan", encoding="ascii") as f:
                        if "futex" in f.read():  # it waits for work, and holds no lock
                            self.tid = int(task)
                except FileNotFoundError:
                    continue  # a thread that ended after listdir

            time.sleep(0.02)
        if self.tid == 0:
            raise RuntimeError(f"no thread {name} that waits")
        none = ctypes.c_void_p(0)
        for request in (self.SEIZE, self.INTERRUPT):
            if libc.ptrace(ctypes.c_long(request), ctypes.c_long(self.tid), none, none) != 0:
                raise OSError(ctypes.get_errno(), f"ptrace {request:#x}")
        os.waitpid(self.tid, self.WALL)  # it stands still now

    def gone(self, seconds=30):
        """Wait until it has ended with its process, which is not taken away before."""
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            if os.waitpid(self.tid, self.WALL | os.WNOHANG)[0] != 0:
                return
            time.sleep(0.02)


def shutdown_tests():
    """Who may shut down, the question, cancel, locked sessions, the log-in page, a signal."""
    bad = []
    procs = []

    def check(ok, what):
        if not ok:
            bad.append(what)

    def begin(root, *options, log=os.devnull):
        proc, sx = start(root, *options, log=log)
        procs.append(proc)
        return proc, sx

    try:
        # A user outside ADMIN is refused by name, and all goes on; so is he on the log-in page.
        root = make_root()
        add_hash(root, "SYSTEM", "TIGER42")
        add_hash(root, "GUEST", "LION42")
        proc, sx = begin(root, "--user", "GUEST", "--password", "LION42")
        check("GUEST is not in the group ADMIN" in (refused(sx.shutdown) or ""), "GUEST, refused")
        check("no shutdown" in (refused(sx.shutdown, "cancel") or ""), "nothing to cancel")
        sx.waitfor(1, "@", 10000)
        sx.lock()
        for user, text in (("SYSTEM", "X"), ("SYSTEM", ""), ("NOBODY", "X"), ("", "")):
            said = refused(sx.shutdown, None, user, text)
            check(said == "Wrong user or password.", f"shutdown by '{user}': {said}")
        check("GUEST is not in" in (refused(sx.shutdown, None, "GUEST", "LION42") or ""), "page")
        check(sx.sessions() == [(1, "GUEST", "desktop", "locked")], f"{sx.sessions()}")
        # SYSTEM's password on the page: GUEST's locked session, with a shell only, ends with it.
        check(sx.shutdown(user="system", password="tiger42") == "shutting down", "page, SYSTEM")
        check(ends(proc) == 0, f"exit code {proc.returncode}")
        # GUEST as a second member.
        with open(os.path.join(root, "SYSTEM", "GROUPS.SXGR"), "w", encoding="ascii") as f:
            f.write("ADMIN=SYSTEM,GUEST\n")
        proc, sx = begin(root, "--user", "GUEST", "--password", "LION42")
        check(sx.shutdown() == "shutting down", "GUEST in ADMIN")
        check(ends(proc) == 0, f"exit code {proc.returncode}")

        # The start menu's row, by both.
        # Nobody else is logged in, so it shuts down at once: no MCP client, which could still be
        # in its first request when the program ends (CI run 47442178155, BUGS S54).
        proc = subprocess.Popen([sys.argv[1], "--root", root, "--exit-after", "60000", "--mcp-port", "0",
                                 "--user", "SYSTEM", "--password", "TIGER42", "--open", "Shutdown"],
                                env=ENV, text=True, stdout=subprocess.DEVNULL,
                                stderr=subprocess.DEVNULL)
        procs.append(proc)
        check(ends(proc) == 0, f"menu, SYSTEM: exit code {proc.returncode}")
        os.unlink(os.path.join(root, "SYSTEM", "GROUPS.SXGR"))
        proc, sx = begin(root, "--user", "GUEST", "--password", "LION42", "--open", "Shutdown")
        end = time.monotonic() + 20
        while "Notice" not in sx.tasks() and time.monotonic() < end:
            time.sleep(0.02)
        check("Notice" in sx.tasks(), "menu, GUEST: no box")
        sx.quit()
        check(ends(proc) == 0, f"quit: exit code {proc.returncode}")

        # An editor with an unchanged text answers CLOSE by ending, and the shutdown goes on.
        proc, sx = begin(make_root(), "--user", "SYSTEM", "--open", "Text editor")
        check("asking: " in sx.shutdown(), "shutdown with an editor open did not ask")
        check(ends(proc) == 0, f"asked editor: exit code {proc.returncode}")

        # A program that cannot be asked: the question, cancel, all goes on; then anyway.
        root = make_root()
        with open(os.path.join(root, "SYSTEM", "ECHO.BPUN"), "wb") as f:
            f.write(WAITING_BPUN)
        proc, sx = begin(root, "--user", "SYSTEM")
        sx.waitfor(1, "@", 10000)
        sx.send(1, "ECHO:BPUN\r")
        sx.waitfor(1, "?", 20000)
        check(sx.shutdown() == "asking: ECHO.BPUN", "asking with a program")
        wait_question(sx, True, check)
        check(sx.shutdown("cancel") == "not shut down", "cancel")
        sx.send(1, "q")  # the program goes on
        sx.waitfor(1, "q", 10000)
        out = sx.call("run", terminal=1, line="who-is-on", timeout_ms=10000)
        check("===>" in out, "after cancel")
        wait_question(sx, False, check)
        # The same in a locked session, asked about on the log-in page.
        sx.send(1, "ECHO:BPUN\r")
        sx.waitfor(1, "?", 20000)
        sx.lock()
        said = sx.shutdown(user="SYSTEM")
        check(said == "asking: locked session of SYSTEM", f"locked: {said}")
        check(sx.shutdown("cancel") == "not shut down", "cancel on the page")
        said = sx.shutdown("anyway", user="SYSTEM")
        check(said == "shutting down", f"anyway: {said}")
        check(ends(proc) == 0, f"exit code {proc.returncode}")

        # A program that does not end is named, and sintranx ends all the same. Its monitor call is
        # never carried out: the kernel thread is held, after the question is asked, as nobody could
        # be asked who may shut down then.
        os.rename(os.path.join(root, "SYSTEM", "ECHO.BPUN"), os.path.join(root, "SYSTEM", "STUCK.BPUN"))
        log = os.path.join(root, "LOG")
        proc, sx = begin(root, "--user", "SYSTEM", log=log)
        sx.waitfor(1, "@", 10000)
        sx.send(1, "STUCK:BPUN\r")
        sx.waitfor(1, "?", 20000)
        said = sx.shutdown()
        check(said.startswith("asking: ") and "STUCK.BPUN" in said, f"a stuck program: {said}")
        kernel = HeldThread(proc.pid, "kernel")
        sx.send(1, "q")  # its monitor calls go on, to the held thread
        check(sx.shutdown("anyway") == "shutting down", "stuck, anyway")
        kernel.gone()
        check(ends(proc) == 1, f"stuck: exit code {proc.returncode}")
        with open(log, encoding="utf-8", errors="replace") as f:
            check("not ended: SYSTEM, log-in session 1: STUCK.BPUN" in f.read(), "not named")

        # A pipe named as a program is refused at once.
        root = make_root()
        os.mkfifo(os.path.join(root, "SYSTEM", "PIPE.BPUN"))
        proc, sx = begin(root, "--user", "SYSTEM")
        sx.waitfor(1, "@", 10000)
        out = refused(lambda: sx.call("run", terminal=1, line="PIPE:BPUN", timeout_ms=10000)) or ""
        check("not a plain file" in out, f"a pipe: {out}")
        sx.quit()
        check(ends(proc) == 0, f"after a pipe: exit code {proc.returncode}")

        # A signal of the host ends it at once, without a question.
        proc, sx = begin(make_root(), "--user", "SYSTEM", "--open", "Text editor")
        proc.terminate()
        check(ends(proc) == 0, f"SIGTERM: exit code {proc.returncode}")
    finally:
        for proc in procs:
            proc.kill()
            proc.wait()
    for what in bad:
        print("shutdown_tests: " + what)
    return len(bad)


# Asks with ? and echoes a key: test_run.c's ECHO_PROGRAM, as a :BPUN that starts at 1000B.
WAITING_WORDS = (0o171001, 0o170400 | ord("?"), 0o153002, 0o170400, 0o171001, 0o153001, 0o170400,
                 0o171001, 0o153002, 0o170400, 0o153000)


def teardown_signal():
    """A program whose monitor call never returns (the kernel thread held), then a signal of the
    host: the teardown after the loop would wait for the held thread without end; it gets the
    shutdown's time limit, then the process ends as it is with exit code 1 and a log line (BUGS
    S23). Before, SIGTERM never ended it. Its own ctest entry (teardown_app), so mcp_app stays
    inside its time limit under the sanitizers."""
    bad = []
    root = make_root()
    with open(os.path.join(root, "SYSTEM", "STUCK.BPUN"), "wb") as f:
        f.write(WAITING_BPUN)
    log = os.path.join(root, "LOG")
    proc, sx = start(root, "--user", "SYSTEM", log=log)
    try:
        sx.waitfor(1, "@", 10000)
        sx.send(1, "STUCK:BPUN\r")
        sx.waitfor(1, "?", 20000)
        kernel = HeldThread(proc.pid, "kernel")
        sx.send(1, "q")  # its monitor calls go on, to the held thread
        proc.terminate()
        kernel.gone()
        code = ends(proc)
        if code != 1:
            bad.append(f"stuck, SIGTERM: exit code {code}")
        with open(log, encoding="utf-8", errors="replace") as f:
            if "the teardown did not end" not in f.read():
                bad.append("SIGTERM: the teardown's end not in the log")
    finally:
        proc.kill()
        proc.wait()
    for what in bad:
        print("teardown_app: " + what)
    print("teardown_app: " + ("passed" if not bad else f"{len(bad)} failed"))
    return len(bad)


def bpun(words):
    # The start, 1000B, after 125001B in the preamble, as LOAD-BINARY reads it (test_ssh.c
    # write_bpun; without 125001B the file gives END OF FILE and does not start, sintranx BUGS S98).
    data = b"".join(w.to_bytes(2, "big") for w in words)
    return (b"\r\n001000/\r\n000000\r\n125001\r\n001000\r\n001000!" + (0o1000).to_bytes(2, "big")
            + len(words).to_bytes(2, "big") + data + (sum(words) & 0xFFFF).to_bytes(2, "big")
            + b"\0\0")


WAITING_BPUN = bpun(WAITING_WORDS)

# Prints OK and ends: test_run.c's PROGRAM (MON 2B twice, MON 0B).
OK_WORDS = (0o171001, 0o170400 | ord("O"), 0o153002, 0o170400, 0o170400 | ord("K"), 0o153002,
            0o170400, 0o153000)


# Stops at once: MON 377B, a monitor call no handler serves, then MON 0B.
STOP_WORDS = (0o153377, 0o153000)


# Prints Q, waits 5 seconds (MON 104B, 5 units of type 2, seconds), prints Z, ends: nd-lang's
# probe TAH (tools/image/nd100-probes/TAH.MAC) with 5 seconds in place of 24B and Q and Z in place of B and E
# (B is in the command line's echo, so a wait for it would not wait for the program). MON 2B and 104B may
# come back at P+2 (nd-lang probe MONQV), so a JMP *+1 follows each.
TAH_WORDS = (0o171001, 0o170400 | ord("Q"), 0o153002, 0o124001,   # 1000: T 1, A 'Q', MON 2B
             0o044010, 0o153104, 0o124001,                        # 1004: LDA KPAR, MON 104B
             0o171001, 0o170400 | ord("Z"), 0o153002, 0o124001,   # 1007: T 1, A 'Z', MON 2B
             0o153000,                                            # 1013: MON 0B
             0o001015,                                            # 1014 KPAR: the list
             0o001017, 0o001020,                                  # 1015 PAR: TIME, BASE
             5, 2)                                                # 1017 TIME, 1020 BASE


def type_ahead():
    """Bytes typed while a program runs (nd-lang docs/measurements/type-ahead-2026-12-09.md, BUGS.md
    P43). On SINTRAN III VSX/500 L (nd100x, terminal 1 and a telnet terminal): two command lines
    typed during the wait both ran after the program, in order, and GET-TERMINAL-TYPE gave 6; a line
    typed during the wait and then ESCAPE gave USER BREAK, and the line was never echoed or run."""
    bad = []

    def check(ok, what):
        if not ok:
            bad.append(what)

    root = make_root()
    with open(os.path.join(root, "SYSTEM", "TAHW.BPUN"), "wb") as f:
        f.write(bpun(TAH_WORDS))
    proc, sx = start(root, "--user", "SYSTEM")
    try:
        sx.waitfor(1, "@", 10000)
        sx.send(1, "TAHW:BPUN\r")
        sx.waitfor(1, "Q", 10000)
        sx.send(1, "SET-TERMINAL-TYPE,,6\rGET-TERMINAL-TYPE\r")
        try:
            screen = sx.waitfor(1, "TERMINAL NUMBER:", 20000)
            sx.send(1, "\r")
            screen = sx.waitfor(1, "TERMINAL TYPE:", 10000)
            check(re.search(r"TERMINAL TYPE: +6\b", screen) is not None,
                  "GET-TERMINAL-TYPE after SET-TERMINAL-TYPE,,6 typed ahead:\n" + screen)
        except SintranxError as e:
            check(False, "SET-TERMINAL-TYPE,,6 typed during a program: " + str(e) + "\n" + sx.screen(1))
        sx.waitfor(1, "@", 10000)
        sx.send(1, "TAHW:BPUN\r")
        t0 = time.monotonic()
        while sx.screen(1).count("Q") < 2 and time.monotonic() - t0 < 10:   # this run's Q
            time.sleep(0.05)
        sx.send(1, "WHO-IS-ON\r")
        sx.send(1, "", ["ESCAPE"])
        try:
            screen = sx.waitfor(1, "USER BREAK", 10000)
            time.sleep(1)   # the line, if it were kept, would be echoed at the next @
            screen = sx.screen(1)
            after = screen[screen.rindex("TAHW:BPUN"):]
            check("WHO-IS-ON" not in after, "the line typed before ESCAPE was kept:\n" + screen)
        except SintranxError as e:
            check(False, "ESCAPE behind typed-ahead text did not break: " + str(e) + "\n" + sx.screen(1))
    finally:
        proc.kill()
        proc.wait()
    for what in bad:
        print("type_ahead: " + what)
    return len(bad)


def silent_about_passwords(folder):
    """Nothing the screens and the network say may tell that a user has no password (owner). Every
    string in the code of the screens, ssh and MCP is looked at; the two exceptions are log lines."""
    log_only = ("the user has no password, which is not enough over the network",
                "sintranx has no password check yet")
    tells = re.compile(r"(no|without( a| any)?|lacks a|has(n't| not)( a| any)?|empty|blank|not set a?) "
                       r"password|password (is|was) (empty|blank|not set|missing)", re.I)
    bad = 0
    for part in ("app", "apps", "login", "net", "mcp", "session", "shell", "desktop", "ui"):
        for name in sorted(os.listdir(os.path.join(folder, part))):
            if not name.endswith((".c", ".h")):
                continue
            with open(os.path.join(folder, part, name), encoding="ascii") as f:
                code = re.sub(r"/\*.*?\*/", "", f.read(), flags=re.S)
            for m in re.finditer(r'"(?:[^"\\\n]|\\.)*"(?:\s*"(?:[^"\\\n]|\\.)*")*', code):
                text = re.sub(r'"\s*"', "", m.group(0))
                if tells.search(text) and not any(t in text for t in log_only):
                    print(f"silent_about_passwords: {part}/{name}: {text}")
                    bad += 1
    return bad


def users_tool():
    """The start menu row "Users" starts SYSTEM's Users tool; it runs until sintranx ends."""
    bad = 0
    proc, sx = start(make_root(), "--user", "SYSTEM", "--open", "Users")
    try:
        end = time.monotonic() + 20
        while "Users" not in sx.tasks() and time.monotonic() < end:
            time.sleep(0.02)
        if "Users" not in sx.tasks():
            print("users tool: not in the task list:\n" + sx.tasks())
            bad += 1
        sx.quit()
        if ends(proc) != 0:
            print(f"users tool: exit code {proc.returncode}")
            bad += 1
    finally:
        proc.kill()
        proc.wait()
    return bad


def png_size(path):
    """(width, height) from a PNG file's IHDR; None when the file is no PNG."""
    with open(path, "rb") as f:
        head = f.read(24)
    if len(head) < 24 or head[:8] != b"\x89PNG\r\n\x1a\n" or head[12:16] != b"IHDR":
        return None
    return int.from_bytes(head[16:20], "big"), int.from_bytes(head[20:24], "big")


def pictures():
    """menu_open, window_list and screenshot (the user guide's pictures, docs/plan-user-guide.md):
    a start menu row opened by name shows in the window list; the desktop and one window are
    written as PNG files of the size the tool says; an unknown row or window is refused."""
    bad = 0
    root = make_root()
    proc, sx = start(root, "--user", "SYSTEM")
    try:
        sx.menu_open("Task manager")
        if "Task manager" not in sx.windows():
            print("pictures: Task manager not in the window list:\n" + sx.windows())
            bad += 1
        whole = os.path.join(root, "whole.png")
        said = sx.screenshot(whole)
        size = png_size(whole)
        if size is None or said.split()[0] != f"{size[0]}x{size[1]}":
            print(f"pictures: desktop picture {size}, the tool said {said!r}")
            bad += 1
        one = os.path.join(root, "one.png")
        said = sx.screenshot(one, window="Task manager")
        part = png_size(one)
        if part is None or size is None or not (0 < part[0] < size[0] and 0 < part[1] < size[1]):
            print(f"pictures: window picture {part} against desktop {size} ({said!r})")
            bad += 1
        for call, arg in ((sx.menu_open, "No such row"),):
            if refused(call, arg) is None:
                print(f"pictures: {arg} was not refused")
                bad += 1
        if refused(sx.screenshot, os.path.join(root, "x.png"), "No such window") is None:
            print("pictures: an unknown window was not refused")
            bad += 1
        sx.quit()
        if ends(proc) != 0:
            print(f"pictures: exit code {proc.returncode}")
            bad += 1
    finally:
        proc.kill()
        proc.wait()
    return bad


def placing():
    """window_place: a window moved and sized by its title says the frame it got; the frame is
    where it was asked for, and the window's own picture has that size. An unknown window, a
    frame with no room for contents and a missing number are refused."""
    bad = 0
    root = make_root()
    proc, sx = start(root, "--user", "SYSTEM")
    try:
        sx.menu_open("Task manager")
        said = sx.place("Task manager", 300, 200, 700, 500)
        got = [int(v) for v in said.split()]
        if got[0:2] != [300, 200] or not (0 < got[2] <= 700 and 0 < got[3] <= 500):
            print(f"placing: asked 300 200 700 500, got {said!r}")
            bad += 1
        one = os.path.join(root, "placed.png")
        sx.screenshot(one, window="Task manager")
        if png_size(one) != (got[2], got[3]):
            print(f"placing: window picture {png_size(one)} against the frame {got[2:4]}")
            bad += 1
        term = sx.place("TERM 1", 10, 10, 1000, 2000)  # a terminal: the width decides
        t = [int(v) for v in term.split()]
        if t[0:3] != [10, 10, 1000] or not t[3] < 2000:
            print(f"placing: TERM 1 asked 10 10 1000 2000, got {term!r}")
            bad += 1
        for args in (("No such window", 0, 0, 500, 500), ("TERM 1", 0, 0, 2, 500)):
            if refused(sx.place, *args) is None:
                print(f"placing: {args} was not refused")
                bad += 1
        try:
            sx.call("window_place", window="TERM 1", x=1, y=1)
            print("placing: a call without w and h was not refused")
            bad += 1
        except SintranxError:
            pass
        sx.quit()
        if ends(proc) != 0:
            print(f"placing: exit code {proc.returncode}")
            bad += 1
    finally:
        proc.kill()
        proc.wait()
    return bad


def png_rows(path):
    """A PNG file SDL_SavePNG wrote (8-bit RGB or RGBA, not interlaced) as rows of (r, g, b)."""
    import struct
    import zlib
    with open(path, "rb") as f:
        data = f.read()
    at, idat, width, height, kind = 8, b"", 0, 0, 0
    while at < len(data):
        n, tag = struct.unpack(">I4s", data[at:at + 8])
        body = data[at + 8:at + 8 + n]
        if tag == b"IHDR":
            width, height, depth, kind = struct.unpack(">IIBB", body[:10])
            if depth != 8 or kind not in (2, 6):
                raise ValueError(f"PNG depth {depth} kind {kind}")
        elif tag == b"IDAT":
            idat += body
        at += 12 + n
    bpp = 3 if kind == 2 else 4
    raw = zlib.decompress(idat)
    stride = width * bpp
    rows, prev = [], bytearray(stride)
    for y in range(height):
        f, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            if f == 1:
                line[i] = (line[i] + a) & 255
            elif f == 2:
                line[i] = (line[i] + b) & 255
            elif f == 3:
                line[i] = (line[i] + ((a + b) >> 1)) & 255
            elif f == 4:
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        rows.append([tuple(line[x * bpp:x * bpp + 3]) for x in range(width)])
        prev = line
    return rows


def text_runs(rows, colour, top):
    """How many separate bands of scanlines (from row top down) hold a pixel of colour."""
    runs, inside = 0, False
    for row in rows[top:]:
        has = colour in row
        runs += 1 if has and not inside else 0
        inside = has
    return runs


def desktop_tools():
    """The window tools (windows, window_raise, window_close, window_type, window_click,
    window_scroll, window_read) and the one-window screenshot, used as a person uses the desktop:
    the change-password page is reachable and cancelled through them; window_place brings the
    window to the front; the task manager's rows have space between them; a covered window's own
    picture shows that window."""
    bad = []

    def check(ok, what):
        if not ok:
            bad.append(what)

    root = make_root()
    for i in range(40):
        open(os.path.join(root, "SYSTEM", f"F{i:02d}.DATA"), "wb").close()
    proc, sx = start(root, "--user", "SYSTEM")
    try:
        for tool in ("windows", "window_raise", "window_close", "window_type", "window_click",
                     "window_scroll", "window_read"):
            check(tool in sx.tools(), f"tool {tool} missing")
        sx.menu_open("Task manager")
        rows = sx.window_rows()
        kinds = {title: (kind, state) for _, kind, state, title in rows}
        check(kinds.get("TERM 1") == ("terminal", "back"), f"windows: {rows}")
        check(kinds.get("Task manager") == ("tasks", "focus"), f"windows: {rows}")
        # window_raise: TERM 1 to the front with the keyboard; typing goes there.
        check(sx.raise_window("TERM 1").endswith("focus"), "window_raise TERM 1")
        check(sx.window_rows()[-1][3] == "TERM 1", f"after raise: {sx.window_rows()}")
        sx.waitfor(1, "@", 10000)
        sx.type_into(None, "who-is-on", ["Return"])
        sx.waitfor(1, "===>", 10000)
        check("@who-is-on" in sx.read_window("TERM 1"), "typed line not on TERM 1")
        # window_place raises the window it places (it did not).
        sx.place("Task manager", 0, 0, 900, 500)
        check(sx.window_rows()[-1][3] == "Task manager", f"after place: {sx.window_rows()}")
        # A covered window's own picture is that window: TERM 1 over the task manager, the
        # task manager's picture still has its text colour, and it has no terminal green.
        sx.place("TERM 1", 0, 0, 1000, 700)
        shot = os.path.join(root, "tm.png")
        sx.screenshot(shot, window="Task manager")
        pic = png_rows(shot)
        check(any((210, 210, 210) in r for r in pic), "covered task manager drawn without its text")
        # The task manager's text rows have space between them: every row that has text is a
        # band of its own in the picture (8-pixel rows ran into each other).
        listed = [r for r in tasks_rows(sx) if r.strip()]
        bands = text_runs(pic, (210, 210, 210), 30)
        check(bands >= len(listed), f"task manager: {len(listed)} text rows drawn as {bands} bands")
        # The file browser: the wheel scrolls; a double click on a text file opens the editor.
        sx.menu_open("File browser")
        files = next(t for _, k, _, t in sx.window_rows() if k == "files")
        text = sx.read_window(files)
        check("> " in text and "list Users" in text, "file browser read:\n" + text)
        sx.call("window_scroll", window=files, x=434, y=100, steps=-100)
        last = [l for l in sx.read_window(files).split("\n") if "F39:DATA" in l]
        check(last and not last[0].strip().startswith("-"), "F39:DATA not in view after the wheel")
        # The change-password page: listed first, read, typed into, cancelled by window_close.
        sx.menu_open("Change password")
        rows = sx.window_rows()
        check(rows[0][:3] == (0, "page", "focus"), f"page not listed: {rows}")
        check(refused(sx.raise_window, "TERM 1") is not None, "a window raised under the page")
        sx.type_into("page", "OLDWORD")
        page = sx.read_window("page")
        check("Old: *******" in page and "Cancel" in page, "page read:\n" + page)
        check("OLDWORD" not in page, "a secret field shown in clear")
        check(sx.close_window("page") == "closed", "window_close page")
        check(sx.window_rows()[0][1] != "page", f"page still shown: {sx.window_rows()}")
        # window_close on the task manager closes it; an unknown window is refused.
        check(sx.close_window("Task manager") == "closed", "window_close Task manager")
        check(all(t != "Task manager" for _, _, _, t in sx.window_rows()), "task manager stays")
        check(refused(sx.read_window, "No such window") is not None, "unknown window read")
        check(refused(sx.type_into, None, "", ["NoSuchKey"]) is not None, "a bad key name taken")
        sx.quit()
        check(ends(proc) == 0, f"exit code {proc.returncode}")
    finally:
        proc.kill()
        proc.wait()
    for what in bad:
        print("desktop_tools: " + what)
    return len(bad)


def desktop_size():
    """--size WIDTHxHEIGHT: the desktop starts that size (the scene pictures are 1920 x 1080);
    a size that is not two numbers with an x between is refused before anything starts."""
    bad = 0
    root = make_root()
    proc, sx = start(root, "--user", "SYSTEM", "--size", "1920x1080")
    try:
        whole = os.path.join(root, "size.png")
        sx.screenshot(whole)
        if png_size(whole) != (1920, 1080):
            print(f"desktop_size: picture {png_size(whole)}, not 1920 x 1080")
            bad += 1
        sx.quit()
        if ends(proc) != 0:
            print(f"desktop_size: exit code {proc.returncode}")
            bad += 1
    finally:
        proc.kill()
        proc.wait()
    for size in ("1920", "x1080", "0x100", "1920x1080x", "big"):
        code = subprocess.run([sys.argv[1], "--root", root, "--mcp-port", "0",
                               "--exit-after", "5000", "--size", size], env=ENV,
                              stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                              timeout=60).returncode
        if code != 2:
            print(f"desktop_size: --size {size} gave code {code}, not 2")
            bad += 1
    return bad


def keys_tools():
    """The start menu rows "Keyboard keys" and "Key list" start for any user (GUEST here); each
    runs until sintranx ends."""
    bad = 0
    for row, task in (("Keyboard keys", "KeyboardKeys"), ("Key list", "KeyList")):
        proc, sx = start(make_root(), "--user", "GUEST", "--open", row)
        try:
            end = time.monotonic() + 20
            while task not in sx.tasks() and time.monotonic() < end:
                time.sleep(0.02)
            if task not in sx.tasks():
                print(f"{row}: not in the task list:\n" + sx.tasks())
                bad += 1
            sx.quit()
            if ends(proc) != 0:
                print(f"{row}: exit code {proc.returncode}")
                bad += 1
        finally:
            proc.kill()
            proc.wait()
    return bad


def keyboard_window():
    """PLAN J5: the start menu row Keyboard, for any user (GUEST here): the layouts listed; a
    click on "de German" and Set layout saves LANGUAGE= in the user's KEYBOARD:SXCF; Close."""
    bad = []

    def check(ok, what):
        if not ok:
            bad.append(what)

    root = make_root()
    proc, sx = start(root, "--user", "GUEST")
    try:
        sx.menu_open("Keyboard")
        check(wait_window(sx, "Keyboard"), "no Keyboard window")
        text = wait_read(sx, "Keyboard", "German") or ""
        lines = text.split("\n")
        lst = element(text, "list", "")
        at = next((i for i, l in enumerate(lines) if l.startswith("list ")), None)
        row = next((i for i, l in enumerate(lines[at + 1:] if at is not None else [])
                    if l.lstrip(" >").startswith("de ")), None)
        check(row is not None and lst is not None and "The system's layout" in text,
              "Keyboard: no layout rows:\n" + text)
        if row is not None and lst is not None:
            sx.click("Keyboard", lst[0] + 20, lst[1] + row * 22 + 11)
            check(click_element(sx, "Keyboard", "button", "Set layout"), "no Set layout button")
            check(wait_read(sx, "Keyboard", "Saved.") is not None,
                  "Keyboard: not saved:\n" + sx.read_window("Keyboard"))
            path = os.path.join(root, "GUEST", "KEYBOARD.SXCF")
            saved = open(path, "rb").read() if os.path.exists(path) else b""
            check(b"LANGUAGE=DE" in saved.upper(), f"KEYBOARD.SXCF: {saved!r}")
        sx.close_window("Keyboard")
        check(wait_window(sx, "Keyboard", there=False), "Keyboard not closed")
        sx.quit()
        check(ends(proc) == 0, f"exit code {proc.returncode}")
    finally:
        proc.kill()
        proc.wait()
    for what in bad:
        print("keyboard_window: " + what)
    return len(bad)


def admin_rows_refused():
    """--open Users and --open Services are SYSTEM's rows only: for GUEST they are refused with a
    box and a log line naming the row, and the tool does not start."""
    bad = []
    folder = tempfile.mkdtemp(prefix="sxadm")
    remove_at_end(folder)
    services_lines = None
    for row in ("Users", "Services"):
        log = os.path.join(folder, row + ".log")
        proc, sx = start(make_root(), "--user", "GUEST", "--open", row, log=log)
        try:
            end = time.monotonic() + 20
            while "Notice" not in sx.tasks() and time.monotonic() < end:
                time.sleep(0.02)
            tasks = sx.tasks()
            if "Notice" not in tasks:
                bad.append(f"{row}: no box:\n{tasks}")
            # "Services" is also the name of a group in the task list, so the count is compared
            # with the run that did not ask for Services.
            if row == "Users":
                services_lines = tasks.count("Services")
                if "Users" in tasks:
                    bad.append(f"Users: started for GUEST:\n{tasks}")
            elif tasks.count("Services") != services_lines:
                bad.append(f"Services: started for GUEST:\n{tasks}")
            sx.quit()
            if ends(proc) != 0:
                bad.append(f"{row}: exit code {proc.returncode}")
        finally:
            proc.kill()
            proc.wait()
        with open(log, encoding="utf-8", errors="replace") as f:
            said = f.read()
        want = f"--open {row}: only SYSTEM may open {row}; GUEST is logged in."
        if want not in said:
            bad.append(f"{row}: the log has no line '{want}'")
    for what in bad:
        print("admin_rows_refused: " + what)
    return len(bad)


def console_window():
    """Terminal 1, the console (owner decision 2026-12-11): a terminal window is never terminal 1
    (the first is 44B); the start menu row Console opens terminal 1's window as a log - the screen
    kept from boot, the initial commands' texts as lane 2 prints them (nd-lang
    docs/measurements/initial-command-fails-lane2-2026-12-10.md) - where typing does nothing;
    "Log in on console" (console_login) makes it terminal 1: silent until ESCAPE, then CR LF, the
    date line, the version line, CR LF and ENTER (nd-lang
    docs/measurements/error-device-report-terminal1-lane2-2026-12-11.md section 3); any user logs
    in there. A lock ends that log-in: the next desktop user (GUEST) opens Console and logs in on
    terminal 1 himself."""
    bad = []
    root = make_root()
    os.makedirs(os.path.join(root, "SINTRANX"), exist_ok=True)
    with open(os.path.join(root, "SINTRANX", "initial-commands.txt"), "wb") as f:
        f.write(b"XYZZY-NONE\r\nSET-ERROR-DEVICE 1\r\nRT XYZ\r\n")
    boot = b'"XYZZY-NONE"\r\nNO SUCH FILE NAME\r\n\r\nILLEGAL PARAMETER\r\n'
    proc, sx = start(root, "--user", "SYSTEM", log=os.environ.get("SX_CON_LOG", os.devnull))

    def screen_has(term, text):
        try:
            return text in sx.waitfor(term, text, 10000)
        except SintranxError as e:
            bad.append(f"TERM {term}: no '{text}':\n{e}")
            return False

    def log_in(con, user):
        """console_login, ESCAPE, the name and an empty password; WHO-IS-ON says terminal 1."""
        sx.console_login(con)
        start_at, _ = sx.output(con, 0)
        sx.send(con, "", ["ESCAPE"])
        # The screen may hold an older header (the console's screen is kept): read the bytes
        # written since ESCAPE once the screen is quiet.
        sx.settle(con, 300)
        _, header = sx.output(con, start_at)
        if not (header.startswith(b"\r\n ") and b"\r\n SINTRAN III - VSX/500 L\r\n" in header
                and header.endswith(b"\r\nENTER ")):
            bad.append(f"TERM {con}: the log-in header: {header!r}")
        sx.send(con, user + "\r\r")
        # The bytes since ESCAPE, not the screen: it may still show an earlier log-in's lines.
        want = [b"OK\r\n", b"@"]

        def wait_bytes():
            for _ in range(20):
                sx.settle(con, 300)
                if all(w in sx.output(con, start_at)[1] for w in want):
                    return

        wait_bytes()
        sx.send(con, "who-is-on\r")
        # The whole row: WHO-IS-ON's reply comes in several writes (CI run 48703953627).
        want.append(f"===>      1  {user}".encode())
        wait_bytes()
        got = sx.output(con, start_at)[1]
        if not all(w in got for w in want):
            bad.append(f"TERM {con}: {user} not logged in on terminal 1: {got!r}")

    try:
        sx.waitfor(1, "@", 10000)
        _, written = sx.output(1, 0)
        if boot in written:
            bad.append("the boot texts are on the first terminal window")
        sx.send(1, "who-is-on\r")
        screen_has(1, "===>     36  SYSTEM")  # WHO-IS-ON prints the number in decimal: 44B
        sx.menu_open("Console")
        con = max(sx.terminals())
        count, written = sx.output(con, 0)
        if con == 1 or not written.startswith(boot):
            bad.append(f"console {con}: {written[:120]!r}")
        # The log: typing does nothing (no prompt, no echo).
        sx.send(con, "who-is-on\r")
        sx.settle(con, 300)
        if sx.output(con, 0)[0] != count:
            bad.append(f"the console log answered typing: {sx.output(con, count)[1]!r}")
        numbers = sx.terminals()
        sx.menu_open("Console")
        if sx.terminals() != numbers:
            bad.append(f"Console opened another window: {sx.terminals()}")
        log_in(con, "GUEST")
        sx.lock()
        sx.login("GUEST")
        sx.menu_open("Console")
        con2 = max(sx.terminals())
        if con2 == con:
            bad.append("GUEST got SYSTEM's console window")
        log_in(con2, "GUEST")
        sx.quit()
        if ends(proc) != 0:
            bad.append(f"exit code {proc.returncode}")
    finally:
        proc.kill()
        proc.wait()
    for what in bad:
        print("console_window: " + what)
    return len(bad)


def emulation_tool():
    """terminal_emulation, what a terminal window's Terminal menu does: VT100 sets SINTRAN
    terminal type 6 (DDBTABLES-G06:VTM "DEC VT100 (80 columns)"), which GET-TERMINAL-TYPE
    then prints; TDV 2200 sets type 103; an unknown emulation or terminal is refused."""
    bad = 0
    proc, sx = start(make_root(), "--user", "SYSTEM")
    try:
        sx.waitfor(1, "@", 10000)
        out = sx.call("terminal_emulation", terminal=1)
        if out != "TERM 1: TDV 2200, terminal type 103":
            print("terminal_emulation at the start gave: " + out)
            bad += 1
        out = sx.call("terminal_emulation", terminal=1, emulation="VT100")
        if out != "TERM 1: VT100, terminal type 6":
            print("terminal_emulation VT100 gave: " + out)
            bad += 1
        sx.send(1, "GET-TERMINAL-TYPE\r")
        sx.waitfor(1, "TERMINAL NUMBER:", 10000)
        sx.send(1, "\r")  # this terminal
        # ndmonlib puts the line out one character at a time (mon_command.c mon_command_put_text),
        # so a wait for the label can return before the number (CI run 48960159214 read the
        # screen there): wait for the number itself; a timeout says what was there.
        try:
            sx.waitfor(1, "TERMINAL TYPE:       6", 10000)
        except SintranxError as e:
            print("GET-TERMINAL-TYPE after the switch gave:\n" + str(e))
            bad += 1
        if refused(lambda: sx.call("terminal_emulation", terminal=1, emulation="VT52")) is None:
            print("terminal_emulation VT52 was not refused")
            bad += 1
        if refused(lambda: sx.call("terminal_emulation", terminal=9, emulation="VT100")) is None:
            print("terminal_emulation on a terminal that is not there was not refused")
            bad += 1
        out = sx.call("terminal_emulation", terminal=1, emulation="TDV 2200")
        if out != "TERM 1: TDV 2200, terminal type 103":
            print("terminal_emulation TDV 2200 gave: " + out)
            bad += 1
        sx.quit()
        if ends(proc) != 0:
            print(f"emulation_tool: exit code {proc.returncode}")
            bad += 1
    finally:
        proc.kill()
        proc.wait()
    return bad


def disc_tool():
    """disc_mount, ENTER-DIRECTORY, disc_list, RELEASE-DIRECTORY and disc_unmount in the real program
    (host/sx_discs.h): a floppy image made here with norskdata-ndfs's Python port (never a real disc),
    put in FLOPPY-DISC-1 unit 0 and entered at the @ prompt as lane 2 did (nothing printed, nd-lang
    core-round29-2026-12-14.md section 4, FLE1 and FLE2)."""
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "external",
                                    "norskdata-ndfs", "ndfs-py", "src"))
    from ndfs.filesystem import NdfsFileSystem
    from ndfs.types import ImageCreationOptions, ImageTemplate
    bad = []
    root = make_root()
    image = os.path.join(root, "FLOPPY-A.IMG")
    fs = NdfsFileSystem.create_image(ImageCreationOptions(template=ImageTemplate.Floppy12MB,
                                                          directory_name="TESTFLOPPY"))
    with open(image, "wb") as f:
        f.write(fs.to_buffer())
    proc, sx = start(root, "--user", "SYSTEM")
    try:
        sx.waitfor(1, "@", 10000)
        out = sx.call("disc_mount", device="FLOPPY-DISC-1", unit=0, image=image)
        if out != f"FLOPPY-DISC-1 unit 0: {image} mounted":
            bad.append("disc_mount gave: " + out)
        if refused(lambda: sx.call("disc_mount", device="FLOPPY-DISC-1", unit=2, image=image)) is None:
            bad.append("disc_mount of unit 2 was not refused")
        sx.send(1, "ENTER-DIRECTORY ,FLOPPY-DISC-1,0\r")
        sx.send(1, "ENTER-DIRECTORY ,FLOPPY-DISC-1,0\r")
        try:
            sx.waitfor(1, "UNIT OCCUPIED", 10000)
        except SintranxError as e:
            bad.append("the second ENTER-DIRECTORY did not answer UNIT OCCUPIED:\n" + str(e))
        out = sx.call("disc_list")
        # A floppy's DIR INDEX counts from 40 (BUGS S110, lane 2 2026-12-24).
        if out != f"FLOPPY-DISC-1 UNIT 0 : {image} : TESTFLOPPY : ENTERED, DIR INDEX 40":
            bad.append("disc_list gave: " + out)
        if refused(lambda: sx.call("disc_unmount", device="FLOPPY-DISC-1", unit=0)) is None:
            bad.append("disc_unmount of an entered floppy was not refused")
        sx.send(1, "RELEASE-DIRECTORY TESTFLOPPY\r")
        sx.send(1, "RELEASE-DIRECTORY TESTFLOPPY\r")
        try:
            sx.waitfor(1, "DIRECTORY NOT ENTERED", 10000)
        except SintranxError as e:
            bad.append("the second RELEASE-DIRECTORY did not answer DIRECTORY NOT ENTERED:\n" + str(e))
        out = sx.call("disc_unmount", device="FLOPPY-DISC-1", unit=0)
        if out != "FLOPPY-DISC-1 unit 0: the image is taken out":
            bad.append("disc_unmount gave: " + out)
        if sx.call("disc_list") != "no disc images mounted":
            bad.append("disc_list after the unmount was not empty")
        sx.quit()
        if ends(proc) != 0:
            bad.append(f"exit code {proc.returncode}")
    finally:
        proc.kill()
        proc.wait()
    for what in bad:
        print("disc_tool: " + what)
    return len(bad)


def element(text, kind, label):
    """The line of window_read for an element of a kind and text: (x, y, w, h, the line);
    None when there is none."""
    for line in text.split("\n"):
        m = re.match(r'^(\w+) (-?\d+),(-?\d+),(\d+),(\d+)(.*?)"(.*)"$', line)
        if m and m.group(1) == kind and m.group(7) == label:
            return int(m.group(2)), int(m.group(3)), int(m.group(4)), int(m.group(5)), line
    return None


def click_element(sx, window, kind, label):
    """Click the middle of an element found by window_read; False when it is not there."""
    try:
        e = element(sx.read_window(window), kind, label)
        if e is None:
            return False
        sx.click(window, e[0] + e[2] // 2, e[1] + e[3] // 2)
    except SintranxError:
        return False
    return True


def wait_window(sx, title, there=True, seconds=20):
    """A window of the title comes (or goes) within the time; True when it did."""
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        if any(t == title for _, _, _, t in sx.window_rows()) == there:
            return True
        time.sleep(0.02)
    return False


def wait_read(sx, window, text, seconds=10):
    """window_read of the window holds the text within the time: the read, or None."""
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        try:
            got = sx.read_window(window)
        except SintranxError:
            return None  # the window is gone
        if text in got:
            return got
        time.sleep(0.02)
    return None


def tool_menus():
    """PLAN I3: the Services, Users, Keyboard keys and Virtual machines tools have a menu bar,
    worked with the mouse as a person does: a press on a menu's title opens it, a press on an item does what the button of the
    same name does, File, Close closes the window. Every press goes through window_click at the
    place window_read gives."""
    bad = []

    def check(ok, what):
        if not ok:
            bad.append(what)

    proc, sx = start(make_root(), "--user", "SYSTEM")
    try:
        for row, menu, item, says in (("Services", "Service", "Stop", "Choose a service in the list first."),
                                      ("Users", "User", "Delete", None),
                                      ("Keyboard keys", "Key", "None", None),
                                      ("Virtual machines", "Machine", "Start",
                                       "Choose a machine in the list first.")):
            sx.menu_open(row)
            check(wait_window(sx, row), f"{row}: no window")
            text = sx.read_window(row)
            for kind, label in (("menubar", ""), ("menu", "File"), ("menu", menu),
                                ("item", "Close"), ("item", item)):
                check(element(text, kind, label) is not None, f"{row}: no {kind} {label!r}:\n{text}")
            # Everything else lies below the bar.
            bar = element(text, "menubar", "")
            if bar is not None:
                for line in text.split("\n")[1:]:
                    m = re.match(r'^(label|list|button|field) \d+,(\d+),', line)
                    check(m is None or int(m.group(2)) >= bar[3], f"{row}: under the bar: {line}")
            note = [l for l in text.split("\n") if l.startswith("label")][-1]
            check(click_element(sx, row, "menu", menu), f"{row}: {menu} not clicked")
            check(wait_read(sx, row, ' open "' + menu + '"') is not None, f"{row}: {menu} not open")
            check(click_element(sx, row, "item", item), f"{row}: {item} not clicked")
            after = wait_read(sx, row, says) if says else None
            if says is None:
                end = time.monotonic() + 10
                while time.monotonic() < end:
                    after = sx.read_window(row)
                    if [l for l in after.split("\n") if l.startswith("label")][-1] != note:
                        break
                    time.sleep(0.02)
                check([l for l in after.split("\n") if l.startswith("label")][-1] != note,
                      f"{row}: {menu}, {item} did nothing:\n{after}")
            else:
                check(after is not None, f"{row}: {menu}, {item} did not say {says!r}")
            check(after is None or " open " not in after, f"{row}: the menu stayed open")
            # File, Close closes the window as the close box does.
            check(click_element(sx, row, "menu", "File"), f"{row}: File not clicked")
            check(wait_read(sx, row, ' open "File"') is not None, f"{row}: File not open")
            check(click_element(sx, row, "item", "Close"), f"{row}: Close not clicked")
            check(wait_window(sx, row, there=False), f"{row}: File, Close left the window")
        sx.quit()
        check(ends(proc) == 0, f"exit code {proc.returncode}")
    finally:
        proc.kill()
        proc.wait()
    for what in bad:
        print("tool_menus: " + what)
    return len(bad)


def tasks_rows(sx):
    """The task manager's rows as window_read gives them (blanks at the ends kept off), without
    the menu bar's lines that follow them."""
    text = sx.read_window("Task manager")
    text = text.split("\nmenubar ")[0]
    return [r.rstrip() for r in text.rstrip("\n").split("\n")]


def tasks_bar_h(sx):
    """The height of the task manager's menu bar: its rows' places start below it."""
    bar = element(sx.read_window("Task manager"), "menubar", "")
    return bar[3] if bar is not None else 0


def desk_menus():
    """PLAN I3: the task manager and the file browser have a menu bar, worked as a person does
    through window_click at the places window_read gives. The task manager's text scales with
    its window; its bar keeps its height and its titles their places at every size."""
    bad = []

    def check(ok, what):
        if not ok:
            bad.append(what)

    proc, sx = start(make_root(), "--user", "SYSTEM")
    try:
        sx.menu_open("Task manager")
        check(wait_window(sx, "Task manager"), "no task manager")
        text = sx.read_window("Task manager")
        for kind, label in (("menubar", ""), ("menu", "File"), ("menu", "Program"),
                            ("item", "Close"), ("item", "End")):
            check(element(text, kind, label) is not None, f"Task manager: no {kind} {label!r}:\n{text}")
        bar = element(text, "menubar", "")
        program = element(text, "menu", "Program")
        # A bigger window: the text scales, the bar does not.
        sx.place("Task manager", 0, 0, 1400, 900)
        text2 = sx.read_window("Task manager")
        bar2 = element(text2, "menubar", "")
        program2 = element(text2, "menu", "Program")
        check(bar is not None and bar2 is not None and bar2[1] == 0 and bar2[3] == bar[3],
              f"bar changed with the size: {bar} -> {bar2}")
        check(program is not None and program2 is not None and program2[:4] == program[:4],
              f"Program title moved: {program} -> {program2}")
        check(bar2 is not None and bar2[2] > bar[2], f"bar not as wide as the window: {bar2}")
        # Program, End with nothing chosen says so, as Delete does.
        check(click_element(sx, "Task manager", "menu", "Program"), "Program not clicked")
        check(wait_read(sx, "Task manager", ' open "Program"') is not None, "Program not open")
        check(click_element(sx, "Task manager", "item", "End"), "End not clicked")
        check("Choose a program first" in tasks_rows(sx)[-1], f"End: {tasks_rows(sx)[-1]}")
        check(" open " not in sx.read_window("Task manager"), "the menu stayed open")
        # File, Close closes it.
        check(click_element(sx, "Task manager", "menu", "File"), "File not clicked")
        check(click_element(sx, "Task manager", "item", "Close"), "Close not clicked")
        check(wait_window(sx, "Task manager", there=False), "File, Close left the task manager")
        # The file browser: File, Open opens the chosen text file in the editor; File, Close.
        sx.menu_open("File browser")
        files = next((t for _, k, _, t in sx.window_rows() if k == "files"), None)
        check(files is not None, "no file browser")
        if files is not None:
            text = sx.read_window(files)
            for kind, label in (("menubar", ""), ("menu", "File"), ("item", "Open"),
                                ("item", "Close")):
                check(element(text, kind, label) is not None, f"Files: no {kind} {label!r}:\n{text}")
            bar = element(text, "menubar", "")
            for line in text.split("\n"):
                m = re.match(r"^\s+(?:> |  )(\d+),(\d+) ", line)
                check(m is None or bar is None or int(m.group(2)) >= bar[3],
                      f"Files: a row under the bar: {line}")
            check(click_element(sx, files, "menu", "File"), "Files: File not clicked")
            check(click_element(sx, files, "item", "Close"), "Files: Close not clicked")
            check(wait_window(sx, files, there=False), "File, Close left the file browser")
        sx.quit()
        check(ends(proc) == 0, f"exit code {proc.returncode}")
    finally:
        proc.kill()
        proc.wait()
    for what in bad:
        print("desk_menus: " + what)
    return len(bad)


def task_manager():
    """PLAN O4 and BUGS S66: the task manager scrolls past 25 rows (wheel, Page Up) and ends a
    program: a click chooses its row, Delete ends it, as a person does it through the window
    tools. The program is a one-word loop (JMP * to itself, as in test_run.c), so only an end
    from outside stops it."""
    bad = []

    def check(ok, what):
        if not ok:
            bad.append(what)

    root = make_root()
    with open(os.path.join(root, "SYSTEM", "LOOP.BPUN"), "wb") as f:
        f.write(bpun((0o124000,)))
    proc, sx = start(root, "--user", "SYSTEM")
    try:
        # More rows than the window shows: twenty terminals, each a row of User programs.
        for _ in range(20):
            sx.open_terminal()
        sx.menu_open("Task manager")
        check(wait_window(sx, "Task manager"), "no task manager")
        rows = tasks_rows(sx)
        m = re.match(r"^Rows (\d+)-(\d+) of (\d+)\.", rows[-1]) if rows else None
        check(m is not None, f"last row: {rows[-1:]}")
        if m:
            check(m.group(1) == "1" and int(m.group(3)) > 25, f"last row: {rows[-1]}")
        # The wheel scrolls (window_scroll; negative steps go down the list).
        sx.call("window_scroll", window="Task manager", x=100, y=100, steps=-100)
        rows = tasks_rows(sx)
        m2 = re.match(r"^Rows (\d+)-(\d+) of (\d+)\.", rows[-1])
        check(m2 is not None and m is not None and m2.group(2) == m.group(3) and m2.group(1) != "1",
              f"after the wheel: {rows[-1]}")
        check(any("MCP server" in r for r in rows),
              "the last rows (System parts) not in view:\n" + "\n".join(rows))
        sx.type_into("Task manager", "", ["PageUp", "PageUp", "PageUp"])
        check(tasks_rows(sx)[-1].startswith("Rows 1-"), f"Page Up: {tasks_rows(sx)[-1]}")
        # A program that never ends by itself, ended from the task manager.
        sx.waitfor(1, "@", 10000)
        sx.send(1, "LOOP:BPUN\r")
        target = None
        end = time.monotonic() + 20
        while target is None and time.monotonic() < end:
            rows = tasks_rows(sx)
            target = next((i for i, r in enumerate(rows[:-1]) if "LOOP" in r), None)
            time.sleep(0.05)
        check(target is not None, "LOOP not in the task manager:\n" + "\n".join(tasks_rows(sx)))
        if target is not None:
            # Shown row `target`: its middle at margin 4 + target * 10 + 4, times the scale 2.
            sx.click("Task manager", 40, tasks_bar_h(sx) + (4 + target * 10 + 4) * 2)
            rows = tasks_rows(sx)
            check(rows[target].startswith(">"), f"row not chosen: {rows[target]!r}")
            sx.type_into("Task manager", "", ["Delete"])
            check("told to end" in tasks_rows(sx)[-1], f"after Delete: {tasks_rows(sx)[-1]}")
            end = time.monotonic() + 20
            while any("LOOP" in r for r in tasks_rows(sx)[:-1]) and time.monotonic() < end:
                time.sleep(0.05)
            check(not any("LOOP" in r for r in tasks_rows(sx)[:-1]),
                  "LOOP still listed:\n" + "\n".join(tasks_rows(sx)))
            out = sx.call("run", terminal=1, line="who-is-on", timeout_ms=10000)
            check(out.startswith("command\n"), "TERM 1 takes no command after the end:\n" + out)
        # Delete with nothing chosen (row 0 is a heading): said, nothing ended.
        sx.click("Task manager", 40, tasks_bar_h(sx) + (4 + 4) * 2)
        sx.type_into("Task manager", "", ["Delete"])
        check("Choose a program first" in tasks_rows(sx)[-1], f"no choice: {tasks_rows(sx)[-1]}")
        sx.quit()
        check(ends(proc) == 0, f"exit code {proc.returncode}")
    finally:
        proc.kill()
        proc.wait()
    for what in bad:
        print("task_manager: " + what)
    return len(bad)


def roots_removed_when_killed():
    """A root made by make_root is removed also when this test is killed (ctest's TIMEOUT ends a
    test with SIGKILL, so atexit never runs; 38 roots were found left in /tmp on 2026-12-11).
    A child copy of this script makes a root, says its path, and is killed with SIGKILL."""
    child = subprocess.Popen([sys.executable, os.path.abspath(__file__), sys.argv[1], sys.argv[2],
                              "make-root"], stdout=subprocess.PIPE, text=True)
    root = child.stdout.readline().strip()
    child.kill()
    child.wait()
    end = time.monotonic() + 10
    while root and os.path.exists(root) and time.monotonic() < end:
        time.sleep(0.05)
    left = (not root) or os.path.exists(root)
    if left:
        print(f"roots_removed_when_killed: {root!r} left after SIGKILL")
        if root:
            shutil.rmtree(root, True)
    return 1 if left else 0


def shot_size(sx, window, folder):
    """A window's drawn size, WIDTHxHEIGHT as the screenshot tool says it."""
    said = sx.screenshot(os.path.join(folder, "w.png"), window)
    m = re.search(r"(\d+)x(\d+)", said)
    return (int(m.group(1)), int(m.group(2))) if m else None


def drag_and_menu():
    """PLAN O2, O3: window_drag sizes a terminal by its right-bottom border as a mouse does (the
    80x25 screen scales with it), and moves a window by its title bar; menu_show opens the start
    menu and gives its rows, and a click on a row's point opens it."""
    bad = []

    def check(ok, what):
        if not ok:
            bad.append(what)

    root = make_root()
    folder = tempfile.mkdtemp(prefix="sxdrag")
    remove_at_end(folder)
    proc, sx = start(root, "--user", "SYSTEM")
    try:
        title = None
        end = time.monotonic() + 20
        while title is None and time.monotonic() < end:
            title = next((r.split(" ", 3)[3] for r in sx.call("windows").split("\n")
                          if " terminal " in r), None)
            time.sleep(0.05)
        check(title is not None, "no terminal window:\n" + sx.call("windows"))
        if title is not None:
            got = sx.place(title, 20, 20, 500, 330)
            x, y, w, h = (int(v) for v in re.findall(r"-?\d+", got)[-4:])
            before = shot_size(sx, title, folder)
            # The bottom right corner, one pixel inside the frame, pulled 300 right and 150 down.
            sx.call("window_drag", x=x + w - 2, y=y + h - 2, to_x=x + w - 2 + 300,
                    to_y=y + h - 2 + 150)
            after = shot_size(sx, title, folder)
            check(before is not None and after is not None and after[0] > before[0] + 100
                  and after[1] > before[1] + 50, f"border drag: {before} -> {after}")
            # The screen still shows its 25 rows.
            shown = sx.read_window(title)
            check(len(shown.split("\n")) in (25, 26), f"rows after the drag: {shown!r}")
            # The title bar moves it: the size stays.
            sx.call("window_drag", x=x + 60, y=y + 8, to_x=x + 160, to_y=y + 58)
            check(shot_size(sx, title, folder) == after, "a title bar drag changed the size")
        rows = sx.call("menu_show").rstrip("\n").split("\n")
        tm = next((r for r in rows if '"Task manager"' in r), None)
        check(tm is not None and any('"Users"' in r for r in rows),
              "menu_show rows:\n" + "\n".join(rows))
        if tm is not None:
            mx, my = (int(v) for v in tm.split(" ", 1)[0].split(","))
            sx.call("window_drag", x=mx, y=my, to_x=mx, to_y=my)  # a press and release: a click
            check(wait_window(sx, "Task manager"), "the Task manager row did not open it")
        sx.quit()
        check(ends(proc) == 0, f"exit code {proc.returncode}")
    finally:
        proc.kill()
        proc.wait()
    for what in bad:
        print("drag_and_menu: " + what)
    return len(bad)


CONTROL_PANEL_AREAS = (("Directories & images", "Disc drives"), ("Network", "Network"), ("Users", "Users"),
                       ("Services", "Services"), ("Terminals", "Terminals"), ("Printers", None),
                       ("Desktop", "Desktop settings"), ("Time & date", "Time & date"),
                       ("Keyboard", "Keyboard"),
                       ("Sound", None))


def control_panel():
    """PLAN J1: the Control Panel's buttons, each clicked as a person does. SYSTEM: Users,
    Services and Keyboard open their tools; the others say "not built yet". GUEST: Users and
    Services are refused by name, Keyboard opens."""
    bad = []

    def check(ok, what):
        if not ok:
            bad.append(what)

    for user in ("SYSTEM", "GUEST"):
        proc, sx = start(make_root(), "--user", user)
        try:
            sx.menu_open("Control Panel")
            check(wait_window(sx, "Control Panel"), f"{user}: no Control Panel window")
            # PLAN O4: a new part is in the task list by itself.
            check("Control Panel" in sx.tasks(), f"{user}: not in the task list:\n{sx.tasks()}")
            # PLAN J1: an icon (a picture element, 32 x 32) on every button.
            text = sx.read_window("Control Panel")
            pictures = [l for l in text.split("\n") if re.match(r"^picture \d+,\d+,32,32 ", l)]
            check(len(pictures) == len(CONTROL_PANEL_AREAS),
                  f"{user}: {len(pictures)} icons for {len(CONTROL_PANEL_AREAS)} areas:\n{text}")
            if user == "SYSTEM":
                shot = os.path.join(tempfile.gettempdir(), f"cp-{os.getpid()}.png")
                sx.screenshot(shot, window="Control Panel")
                pic = png_rows(shot)
                os.remove(shot)
                check(any((230, 180, 40) in r for r in pic), "the folder icon not drawn")
            for label, tool in CONTROL_PANEL_AREAS:
                check(click_element(sx, "Control Panel", "button", label),
                      f"{user}: no button {label!r}:\n{sx.read_window('Control Panel')}")
                if tool is None:
                    said = label + ": not built yet."
                elif user == "GUEST" and tool in ("Users", "Services"):
                    said = label + ": refused: only SYSTEM may open"
                else:
                    said = label + ": opened."
                check(wait_read(sx, "Control Panel", said) is not None,
                      f"{user}: {label} did not say {said!r}:\n{sx.read_window('Control Panel')}")
                if tool is not None and said.endswith("opened."):
                    check(wait_window(sx, tool), f"{user}: {label} opened no {tool} window")
                    sx.close_window(tool)
                    check(wait_window(sx, tool, there=False), f"{user}: {tool} not closed")
                if tool is not None and not said.endswith("opened."):
                    check(not wait_window(sx, tool, seconds=1), f"{user}: {tool} opened anyway")
            sx.quit()
            check(ends(proc) == 0, f"{user}: exit code {proc.returncode}")
        finally:
            proc.kill()
            proc.wait()
    for what in bad:
        print("control_panel: " + what)
    return len(bad)


def terminals_window():
    """PLAN J5: the Terminals window lists ndmonlib's terminals, read only. Terminal 1 is the
    console; a terminal window opened as SYSTEM shows its terminal as a window, used by SYSTEM, with the type of
    the logical-device database (the root's DEVICES.JSON, ndmonlib mon_device_records.h; here 93) and a
    background program. Opening the window does not set a type (owner, 2026-12-12)."""
    bad = []

    def check(ok, what):
        if not ok:
            bad.append(what)

    root = make_root()
    with open(os.path.join(root, "DEVICES.JSON"), "w", encoding="ascii") as f:
        json.dump({"terminal_type": 93}, f)
    proc, sx = start(root, "--user", "SYSTEM")
    try:
        sx.open_terminal()
        sx.menu_open("Terminals")
        check(wait_window(sx, "Terminals"), "no Terminals window")
        got = wait_read(sx, "Terminals", " window ")
        check(got is not None, "no terminal window row:\n" + sx.read_window("Terminals"))
        if got is not None:
            rows = got.split("\n")
            check(any(re.search(r"\b1B .*console", r) for r in rows), "no console row:\n" + got)
            check(any("SYSTEM" in r and " 93" in r and " window " in r and "BAK" in r
                      for r in rows), "no row for the window's terminal:\n" + got)
            check(any("1400B" in r and "TAD" in r for r in rows), "no TAD row:\n" + got)
        # SYSTEM sets a free terminal's type from the window: SET-TERMINAL-TYPE 37,53 through
        # ndmonlib (45B is 37 decimal), as lane 2 printed it: an empty line, GET gives it back
        # (nd-lang docs/measurements/set-terminal-type-other-2026-12-09.md).
        text = sx.read_window("Terminals")
        fields = [l for l in text.split("\n") if l.startswith("field ")]
        check(len(fields) == 2, "Terminals: not two fields:\n" + text)
        if len(fields) == 2:
            for f, typed in zip(fields, ("45B", "53")):
                fx, fy, fw, fh = (int(v) for v in f.split(" ")[1].split(","))
                sx.click("Terminals", fx + 4, fy + fh // 2)
                sx.type_into("Terminals", typed)
            check(click_element(sx, "Terminals", "button", "Set type"),
                  "Terminals: no Set type button")
            said = wait_read(sx, "Terminals", "Terminal 45B: type 53 set.")
            check(said is not None, "Terminals: not set:\n" + sx.read_window("Terminals"))
            if said is not None:
                check(any(re.search(r"\b45B .* 53\b", r) for r in said.split("\n")),
                      "Terminals: 45B does not show 53:\n" + said)
        sx.quit()
        check(ends(proc) == 0, f"exit code {proc.returncode}")
    finally:
        proc.kill()
        proc.wait()
    for what in bad:
        print("terminals_window: " + what)
    return len(bad)


def about_window():
    """PLAN J7 (owner 2026-12-13): the start menu row "About sintranx" opens the About window,
    which shows the version (system_info's text, the same as the window's); system_info names
    the submodules and the program's MD5, with the SINTRAN part filled in."""
    bad = []

    def check(ok, what):
        if not ok:
            bad.append(what)

    proc, sx = start(make_root(), "--user", "SYSTEM")
    try:
        info = sx.call("system_info")
        version = next((l.split(":", 1)[1].strip() for l in info.split("\n")
                        if l.startswith("  Version:")), None)
        check(version, "system_info: no Version line:\n" + info)
        check("Submodules (git commit)" in info and "src/external/ndmonlib" in info,
              "system_info: no submodules:\n" + info)
        check(re.search(r"  MD5: +[0-9a-f]{32}", info) is not None, "system_info: no MD5:\n" + info)
        check("SINTRAN root:" in info and "Terminals:" in info,
              "system_info: no SINTRAN part:\n" + info)
        sx.menu_open("About sintranx")
        check(wait_window(sx, "About sintranx"), "no About sintranx window")
        if version:
            got = wait_read(sx, "About sintranx", "Version:      " + version)
            check(got is not None, "About: no version:\n" + sx.read_window("About sintranx"))
        check(click_element(sx, "About sintranx", "button", "Copy"), "About: no Copy button")
        sx.quit()
        check(ends(proc) == 0, f"exit code {proc.returncode}")
    finally:
        proc.kill()
        proc.wait()
    for what in bad:
        print("about_window: " + what)
    return len(bad)


def inspector_window():
    """PLAN O10: the Inspector, SYSTEM's read-only window on ndmonlib's records. Its start menu
    row is SYSTEM's only; each group button shows that group's heading and rows; the MCP tool
    inspect gives the same rows."""
    bad = []

    def check(ok, what):
        if not ok:
            bad.append(what)

    proc, sx = start(make_root(), "--user", "GUEST")
    try:
        check(refused(sx.menu_open, "Inspector") is not None, "GUEST opened the Inspector")
        sx.quit()
        check(ends(proc) == 0, f"GUEST: exit code {proc.returncode}")
    finally:
        proc.kill()
        proc.wait()
    proc, sx = start(make_root(), "--user", "SYSTEM")
    try:
        sx.open_terminal()
        sx.menu_open("Inspector")
        check(wait_window(sx, "Inspector"), "no Inspector window")
        got = wait_read(sx, "Inspector", "Sessions:")
        check(got is not None and re.search(r"\b44B +SYSTEM +yes", got) is not None,
              "Sessions: no row for the window's terminal:\n" + str(got))
        # PLAN O10: under the list a drawing with a box a record (frame colour 60A0E0), the list
        # stays, so the text is still read from it
        check(got is not None and re.search(r"^drawing ", got, re.M) is not None,
              "no drawing of boxes:\n" + str(got))
        shot = os.path.join(tempfile.mkdtemp(prefix="sxinsp"), "inspector.png")
        try:
            frame = (0x60, 0xA0, 0xE0)
            pic, frames = [], 0
            end = time.monotonic() + 10
            while time.monotonic() < end and frames < 2:
                sx.screenshot(shot, window="Inspector")
                pic = png_rows(shot)
                frames = sum(1 for row in pic if row.count(frame) > 20)
                time.sleep(0.2)
            # a box is two long rows of frame colour (its top and bottom)
            check(frames >= 2, f"no box frames in the picture ({frames} rows of the frame colour)")
        finally:
            shutil.rmtree(os.path.dirname(shot), ignore_errors=True)
        for group, row in (("Terminals", r"\b1400B +\S+ +yes"), ("TADs", r"\b1400B "),
                           ("Programs", None), ("Open files", None), ("Reservations", None),
                           ("XMSG ports", None)):
            check(click_element(sx, "Inspector", "button", group), f"no button {group}")
            got = wait_read(sx, "Inspector", group + ":")
            check(got is not None, f"{group}: not shown:\n{sx.read_window('Inspector')}")
            if got is not None and row is not None:
                check(re.search(row, got) is not None, f"{group}: no row {row}:\n{got}")
        text = sx.call("inspect", group="sessions")
        check(text.startswith("Sessions\nTerminal") and re.search(r"\b44B +SYSTEM", text),
              "inspect sessions:\n" + text)
        # PLAN O10: sintranx's own records - the task list and the kernel thread
        why = refused(lambda: sx.call("inspect", group="Tasks"))
        text = sx.call("inspect", group="Tasks") if why is None else ""
        check(re.search(r"\bsystem +Kernel +MON call queue", text) is not None
              and re.search(r"\bsystem +MCP server\b", text) is not None,
              "inspect Tasks: no Kernel or MCP server row:\n" + str(why or text))
        why = refused(lambda: sx.call("inspect", group="Kernel"))
        text = sx.call("inspect", group="Kernel") if why is None else ""
        check(re.search(r"^Kernel\nCalls run +News\n\d+ +\d+", text) is not None,
              "inspect Kernel: no counters row:\n" + str(why or text))
        check(click_element(sx, "Inspector", "button", "Tasks"), "no button Tasks")
        got = wait_read(sx, "Inspector", "Tasks:")
        check(got is not None and "MON call queue" in got,
              "Tasks: not shown in the window:\n" + str(got))
        why = refused(lambda: sx.call("inspect", group="Nothing"))
        check(why is not None and "no group is called Nothing" in why,
              "inspect Nothing not refused: " + str(why))
        sx.close_window("Inspector")
        check(wait_window(sx, "Inspector", there=False), "Inspector not closed")
        sx.quit()
        check(ends(proc) == 0, f"exit code {proc.returncode}")
    finally:
        proc.kill()
        proc.wait()
    for what in bad:
        print("inspector_window: " + what)
    return len(bad)


def network_window():
    """PLAN J2: the Network window, read only: the XMSG system number (900 by default), the
    name, the link and XROUT's remote systems; the MCP tool network gives the same text."""
    bad = []

    def check(ok, what):
        if not ok:
            bad.append(what)

    proc, sx = start(make_root(), "--user", "GUEST")
    try:
        sx.menu_open("Network")
        check(wait_window(sx, "Network"), "no Network window")
        got = wait_read(sx, "Network", "System number: 900")
        check(got is not None, "no system number 900:\n" + sx.read_window("Network"))
        if got is not None:
            check("System name:   none" in got and "Link: none" in got and
                  "Remote systems (XROUT):" in got, "rows:\n" + got)
        text = sx.call("network")
        check(text.startswith("System number: 900\n"), "network tool:\n" + text)
        sx.close_window("Network")
        check(wait_window(sx, "Network", there=False), "Network not closed")
        sx.quit()
        check(ends(proc) == 0, f"exit code {proc.returncode}")
    finally:
        proc.kill()
        proc.wait()
    for what in bad:
        print("network_window: " + what)
    return len(bad)


def network_file_server():
    """PLAN J2: the Network window shows whether the COSMOS file server (the service FASERV, the
    same record as the Services window) runs; SYSTEM starts and stops it with two buttons there,
    through the service manager; GUEST sees the line and has no buttons."""
    bad = []

    def check(ok, what):
        if not ok:
            bad.append(what)

    proc, sx = start(make_root(), "--user", "GUEST")
    try:
        sx.menu_open("Network")
        check(wait_window(sx, "Network"), "GUEST: no Network window")
        got = wait_read(sx, "Network", "COSMOS file server: stopped")
        check(got is not None, "GUEST: no file server line:\n" + sx.read_window("Network"))
        check(got is None or "Start file server" not in got, "GUEST has the Start button")
        sx.quit()
        check(ends(proc) == 0, f"GUEST: exit code {proc.returncode}")
    finally:
        proc.kill()
        proc.wait()
    proc, sx = start(make_root(), "--user", "SYSTEM")
    try:
        # the file server needs its settings before it starts, as in the Services part of ui_tests
        sx.call("service_set_settings", name="FASERV", settings="token=90BB conversation=42")
        sx.menu_open("Network")
        check(wait_window(sx, "Network"), "SYSTEM: no Network window")
        check(wait_read(sx, "Network", "COSMOS file server: stopped") is not None,
              "SYSTEM: no stopped line:\n" + sx.read_window("Network"))
        check(click_element(sx, "Network", "button", "Start file server"), "no Start button")
        got = wait_read(sx, "Network", "COSMOS file server: running")
        check(got is not None, "not running after Start:\n" + sx.read_window("Network"))
        states = sx.call("service_list")
        check(re.search(r"^FASERV\s+running", states, re.M) is not None,
              "service_list:\n" + states)
        # SSH depends on FASERV and runs: Stop file server stops nothing, the note says why and
        # points at the Services window (network_tool.c file_server, SX_SVC_ASK), both still run.
        sx.call("service_depends", name="SSH", after="FASERV")
        import socket
        with socket.socket() as so:
            so.bind(("127.0.0.1", 0))
            free = so.getsockname()[1]
        sx.call("service_set_settings", name="SSH", settings=f"port={free} address=127.0.0.1")
        sx.call("service_start", name="SSH")
        states = sx.call("service_list")
        check(re.search(r"^SSH\s+running", states, re.M) is not None,
              "SSH not running:\n" + states)
        check(click_element(sx, "Network", "button", "Stop file server"), "no Stop button")
        got = wait_read(sx, "Network", "Not stopped:")
        check(got is not None and "Services window" in got,
              "dependant: no Not stopped note:\n" + sx.read_window("Network"))
        states = sx.call("service_list")
        check(re.search(r"^FASERV\s+running", states, re.M) is not None and
              re.search(r"^SSH\s+running", states, re.M) is not None,
              "dependant: a service was stopped:\n" + states)
        check("COSMOS file server: running" in sx.read_window("Network"),
              "dependant: line not running:\n" + sx.read_window("Network"))
        # SSH stopped first: now Stop file server stops it.
        sx.call("service_stop", name="SSH")
        check(click_element(sx, "Network", "button", "Stop file server"), "no Stop button")
        check(wait_read(sx, "Network", "COSMOS file server: stopped") is not None,
              "not stopped after Stop:\n" + sx.read_window("Network"))
        sx.quit()
        check(ends(proc) == 0, f"SYSTEM: exit code {proc.returncode}")
    finally:
        proc.kill()
        proc.wait()
    for what in bad:
        print("network_file_server: " + what)
    return len(bad)


def network_startup():
    """PLAN J2: SYSTEM's Network window adds a remote system and a route to the start-up job
    (SYSTEM/XMSG-STARTEX:MODE, run by a batch job from the initial commands); nothing changes
    while sintranx runs, and a fresh start on the same root runs the real XMSG-COMMAND and XROUT
    knows both. GUEST's window has no Add buttons. The fresh start needs the real XMSG-COMMAND
    (SINTRANX_XMSG_COMMAND, default ~/sintranx-test/root/SYSTEM/XMSG-COMMAND.PROG); without it
    that half prints NOT RUN."""
    bad = []

    def check(ok, what):
        if not ok:
            bad.append(what)

    def fill(sx, nth, text):
        fields = [l for l in sx.read_window("Network").split("\n") if l.startswith("field ")]
        if len(fields) <= nth:
            return False
        fx, fy, fw, fh = (int(v) for v in fields[nth].split(" ")[1].split(","))
        sx.click("Network", fx + 4, fy + fh // 2)
        sx.type_into("Network", text)
        return True

    proc, sx = start(make_root(), "--user", "GUEST")
    try:
        sx.menu_open("Network")
        check(wait_window(sx, "Network"), "GUEST: no Network window")
        got = wait_read(sx, "Network", "System number: 900")
        check(got is not None and '"Add system"' not in got, "GUEST: Add system shown:\n" + str(got))
        sx.quit()
        check(ends(proc) == 0, f"GUEST: exit code {proc.returncode}")
    finally:
        proc.kill()
        proc.wait()
    root = make_root()
    proc, sx = start(root, "--user", "SYSTEM")
    try:
        sx.menu_open("Network")
        check(wait_window(sx, "Network"), "no Network window")
        check(wait_read(sx, "Network", "System number: 900") is not None, "no rows")
        for name, other, button, line in (
                ("lane2", "100", "Add system", "DEFINE-REMOTE-NAME,,LANE2,100"),
                ("LANEB", "200", "Add system", "DEFINE-REMOTE-NAME,,LANEB,200"),
                ("LANEB", "LANE2", "Add route", "DEFINE-SYSTEM-ROUTE,,LANEB,LANE2")):
            check(fill(sx, 0, name) and fill(sx, 1, other), "no name or number field")
            check(click_element(sx, "Network", "button", button), "no button " + button)
            check(wait_read(sx, "Network", "Added to the start-up job: " + line) is not None,
                  button + ": no answer:\n" + sx.read_window("Network"))
        text = sx.call("network")
        check("LANE2" not in text, "the running system changed at once:\n" + text)
        sx.quit()
        check(ends(proc) == 0, f"exit code {proc.returncode}")
    finally:
        proc.kill()
        proc.wait()
    with open(os.path.join(root, "SYSTEM", "XMSG-STARTEX.MODE"), "rb") as f:
        mode = f.read()
    want = (b"@XMSG-COMMAND\r\nDEFINE-LOCAL-SYSTEM,900\r\nDEFINE-REMOTE-NAME,,LANE2,100\r\n"
            b"DEFINE-REMOTE-NAME,,LANEB,200\r\nDEFINE-SYSTEM-ROUTE,,LANEB,LANE2\r\nEXIT\r\n")
    check(mode == want, f"the mode file: {mode!r}")
    prog = os.environ.get("SINTRANX_XMSG_COMMAND",
                          os.path.expanduser("~/sintranx-test/root/SYSTEM/XMSG-COMMAND.PROG"))
    if not os.path.isfile(prog):
        print("network_startup: fresh start NOT RUN: no XMSG-COMMAND.PROG at", prog)
    else:
        shutil.copy(prog, os.path.join(root, "SYSTEM", "XMSG-COMMAND.PROG"))
        proc, sx = start(root, "--user", "SYSTEM")
        try:
            end = time.monotonic() + 60
            text = ""
            while time.monotonic() < end:
                text = sx.call("network")
                if "LANEB" in text and "via system 100" in text:
                    break
                time.sleep(0.2)
            check(re.search(r"LANE2 +number 100", text) is not None and
                  re.search(r"LANEB +number 200", text) is not None and
                  "system 200 via system 100" in text,
                  "fresh start: XROUT does not have the systems:\n" + text)
            sx.quit()
            check(ends(proc) == 0, f"fresh start: exit code {proc.returncode}")
        finally:
            proc.kill()
            proc.wait()
        # Remove route and Remove system take LANEB's lines out again; the next start has no LANEB
        proc, sx = start(root, "--user", "SYSTEM")
        try:
            sx.menu_open("Network")
            check(wait_window(sx, "Network"), "remove: no Network window")
            for button, line in (("Remove route", "DEFINE-SYSTEM-ROUTE,,LANEB,"),
                                 ("Remove system", "DEFINE-REMOTE-NAME,,LANEB,")):
                check(fill(sx, 0, "laneb"), "remove: no name field")
                check(click_element(sx, "Network", "button", button), "no button " + button)
                check(wait_read(sx, "Network", "Taken out of the start-up job: " + line)
                      is not None, button + ": no answer:\n" + sx.read_window("Network"))
            sx.quit()
            check(ends(proc) == 0, f"remove: exit code {proc.returncode}")
        finally:
            proc.kill()
            proc.wait()
        with open(os.path.join(root, "SYSTEM", "XMSG-STARTEX.MODE"), "rb") as f:
            mode = f.read()
        check(mode == b"@XMSG-COMMAND\r\nDEFINE-LOCAL-SYSTEM,900\r\n"
                      b"DEFINE-REMOTE-NAME,,LANE2,100\r\nEXIT\r\n",
              f"the mode file after Remove: {mode!r}")
        proc, sx = start(root, "--user", "SYSTEM")
        try:
            end = time.monotonic() + 60
            text = ""
            while time.monotonic() < end:
                text = sx.call("network")
                if "LANE2" in text:
                    break
                time.sleep(0.2)
            time.sleep(1.0)  # the job has run its last line once LANE2 is in
            text = sx.call("network")
            check(re.search(r"LANE2 +number 100", text) is not None and "LANEB" not in text,
                  "start after Remove: XROUT still has LANEB or lost LANE2:\n" + text)
            sx.quit()
            check(ends(proc) == 0, f"start after Remove: exit code {proc.returncode}")
        finally:
            proc.kill()
            proc.wait()
        if bad:
            with open(os.path.join(root, "SYSTEM", "SYSTEM-OUTPUT-1.SYMB"), "rb") as f:
                print("network_startup: the job's output:", f.read()[-2000:])
    for what in bad:
        print("network_startup: " + what)
    return len(bad)


def desktop_settings():
    """PLAN J5: GUEST's Desktop settings window sets who gets TAB and BACKSPACE at the @ prompt,
    kept in (GUEST)DESKTOP:SXCF; a word other than sintran or pc is refused in words. After
    sintranx is started anew on the same root, GUEST's @ prompt completes a command name on TAB
    (SINTRAN's meaning would fill with spaces); an empty field takes the file away."""
    bad = []

    def check(ok, what):
        if not ok:
            bad.append(what)

    def fill(sx, n, text):
        fields = [l for l in sx.read_window("Desktop settings").split("\n")
                  if l.startswith("field ")]
        if len(fields) <= n:
            return False
        fx, fy, fw, fh = (int(v) for v in fields[n].split(" ")[1].split(","))
        sx.click("Desktop settings", fx + fw - 4, fy + fh // 2)
        sx.type_into("Desktop settings", "", keys=["End"] + ["Backspace"] * 12)
        sx.type_into("Desktop settings", text)
        return True

    root = make_root()
    path = os.path.join(root, "GUEST", "DESKTOP.SXCF")
    proc, sx = start(root, "--user", "GUEST")
    try:
        sx.menu_open("Desktop settings")
        check(wait_window(sx, "Desktop settings"), "no Desktop settings window")
        check(wait_read(sx, "Desktop settings", "Keys at @:") is not None, "no keys field")
        check("Backdrop" not in sx.read_window("Desktop settings"), "a colour field is back")
        check(fill(sx, 0, "windows"), "no keys field")
        check(click_element(sx, "Desktop settings", "button", "Save"), "no Save button")
        check(wait_read(sx, "Desktop settings", "type sintran or pc") is not None,
              "a bad keys word is not refused:\n" + sx.read_window("Desktop settings"))
        check(fill(sx, 0, "pc"), "no keys field")
        check(click_element(sx, "Desktop settings", "button", "Save"), "no Save button")
        check(wait_read(sx, "Desktop settings", "Saved.") is not None,
              "not saved:\n" + sx.read_window("Desktop settings"))
        saved = open(path, "rb").read() if os.path.exists(path) else b""
        check(saved == b"keys = pc\r\n", f"DESKTOP.SXCF: {saved!r}")
        sx.quit()
        check(ends(proc) == 0, f"exit code {proc.returncode}")
    finally:
        proc.kill()
        proc.wait()
    proc, sx = start(root, "--user", "GUEST")
    try:
        term = sx.open_terminal()
        try:
            sx.waitfor(term, "@", 30000)
            sx.send(term, "WHO-I", ["TAB"])
            sx.waitfor(term, "WHO-IS-ON", 10000)
        except SintranxError as e:
            check(False, "TAB did not complete WHO-I after the restart: " + str(e))
        sx.close_terminal(term)
        sx.menu_open("Desktop settings")
        check(wait_window(sx, "Desktop settings") and
              wait_read(sx, "Desktop settings", "Keys at @:") is not None,
              "no window after the restart: " + str(sx.window_rows()))
        check(fill(sx, 0, ""), "no keys field")
        check(click_element(sx, "Desktop settings", "button", "Save"), "no Save button")
        check(wait_read(sx, "Desktop settings", "Saved.") is not None,
              "empty not saved:\n" + sx.read_window("Desktop settings"))
        check(not os.path.exists(path), "an empty keys field left DESKTOP.SXCF in place")
        sx.quit()
        check(ends(proc) == 0, f"exit code {proc.returncode}")
    finally:
        proc.kill()
        proc.wait()
    for what in bad:
        print("desktop_settings: " + what)
    return len(bad)


def time_set():
    """PLAN J5: SYSTEM's Time & date window sets SINTRAN's clock (ndmonlib mon_clock_set): the
    answer under the buttons, the SINTRAN date row shows the date set, a day above 28 is refused
    in plain words, Use host clock goes back. GUEST's window has no Set clock."""
    bad = []

    def check(ok, what):
        if not ok:
            bad.append(what)

    def fill(sx, text):
        fields = [l for l in sx.read_window("Time & date").split("\n") if l.startswith("field ")]
        if not fields:
            return False
        fx, fy, fw, fh = (int(v) for v in fields[0].split(" ")[1].split(","))
        sx.click("Time & date", fx + 4, fy + fh // 2)
        sx.type_into("Time & date", text)
        return True

    proc, sx = start(make_root(), "--user", "GUEST")
    try:
        sx.menu_open("Time & date")
        check(wait_window(sx, "Time & date"), "GUEST: no Time & date window")
        got = wait_read(sx, "Time & date", "SINTRAN date:")
        check(got is not None and '"Set clock"' not in got, "GUEST: Set clock shown:\n" + str(got))
        sx.quit()
        check(ends(proc) == 0, f"GUEST: exit code {proc.returncode}")
    finally:
        proc.kill()
        proc.wait()
    proc, sx = start(make_root(), "--user", "SYSTEM")
    try:
        sx.menu_open("Time & date")
        check(wait_window(sx, "Time & date"), "no Time & date window")
        for text, answer in (
                ("1990-05-01 12.30", "The clock is set to 1990-05-01 12.30.00."),
                ("1990-04-31 12.30", "SINTRAN can't take that: year 1982-2000, month 1-12, a day the month has")):
            check(fill(sx, text), "no date field")
            check(click_element(sx, "Time & date", "button", "Set clock"), "no button Set clock")
            check(wait_read(sx, "Time & date", answer) is not None,
                  text + ": no answer:\n" + sx.read_window("Time & date"))
        check(wait_read(sx, "Time & date", "SINTRAN date: 1990-05-01  time 12.3") is not None,
              "the date row does not show the clock set:\n" + sx.read_window("Time & date"))
        check(click_element(sx, "Time & date", "button", "Use host clock"), "no button Use host clock")
        check(wait_read(sx, "Time & date", "The clock is the host's again.") is not None,
              "Use host clock: no answer:\n" + sx.read_window("Time & date"))
        check(wait_read(sx, "Time & date", "Clock:        the host's clock") is not None,
              "Use host clock: the row:\n" + sx.read_window("Time & date"))
        sx.quit()
        check(ends(proc) == 0, f"exit code {proc.returncode}")
    finally:
        proc.kill()
        proc.wait()
    for what in bad:
        print("time_set: " + what)
    return len(bad)


def tools_refresh():
    """The read-only tools read their records again on their timer: a terminal window opened
    after the Terminals window shows up in it, and the Time & date window's time since the start
    goes on. (The timer's event names no window; a tool loop that let only its own window's
    events through never refreshed.)"""
    bad = []

    def check(ok, what):
        if not ok:
            bad.append(what)

    proc, sx = start(make_root(), "--user", "SYSTEM")
    try:
        sx.menu_open("Terminals")
        check(wait_window(sx, "Terminals"), "no Terminals window")
        before = sx.read_window("Terminals").count(" window ")
        sx.open_terminal()
        end = time.monotonic() + 10
        while time.monotonic() < end and sx.read_window("Terminals").count(" window ") <= before:
            time.sleep(0.2)
        check(sx.read_window("Terminals").count(" window ") > before,
              "the new terminal window never showed:\n" + sx.read_window("Terminals"))
        sx.menu_open("Time & date")
        check(wait_window(sx, "Time & date"), "no Time & date window")
        first = re.search(r"Up for: +(.*)", sx.read_window("Time & date"))
        end = time.monotonic() + 10
        moved = False
        while first is not None and time.monotonic() < end and not moved:
            now = re.search(r"Up for: +(.*)", sx.read_window("Time & date"))
            moved = now is not None and now.group(1) != first.group(1)
            time.sleep(0.2)
        check(moved, "Time & date did not go on:\n" + sx.read_window("Time & date"))
        sx.quit()
        check(ends(proc) == 0, f"exit code {proc.returncode}")
    finally:
        proc.kill()
        proc.wait()
    for what in bad:
        print("tools_refresh: " + what)
    return len(bad)


def onscreen_keyboard():
    """PLAN O6: the on-screen keyboard clicked as a person does. The terminal's keyboard box in
    its title bar (window_boxes) opens KEYBOARD TERM n; a click on the key that types 5 (its
    place from window_read) puts 5 on the terminal's @ line."""
    bad = []

    def check(ok, what):
        if not ok:
            bad.append(what)

    proc, sx = start(make_root(), "--user", "SYSTEM")
    try:
        number = sx.open_terminal()
        title = f"TERM {number}"
        check(wait_window(sx, title), "no terminal window:\n" + sx.call("windows"))
        box = next((l for l in sx.call("window_boxes", window=title).split("\n")
                    if l.startswith("keyboard ")), None)
        check(box is not None, "no keyboard box")
        if box is not None:
            x, y, w, h = (int(v) for v in box.split(" ", 1)[1].split(","))
            sx.call("window_drag", x=x + w // 2, y=y + h // 2, to_x=x + w // 2, to_y=y + h // 2)
            kb = f"KEYBOARD TERM {number}"
            check(wait_window(sx, kb), "the keyboard box opened no keyboard")
            key = None
            end = time.monotonic() + 10
            while key is None and time.monotonic() < end:
                key = element(sx.read_window(kb), "key", "5")
                time.sleep(0.02)
            check(key is not None, "no key 5:\n" + sx.read_window(kb))
            before = sx.read_window(title)
            if key is not None:
                sx.click(kb, key[0] + key[2] // 2, key[1] + key[3] // 2)
                end = time.monotonic() + 10
                got = before
                while time.monotonic() < end:
                    got = sx.read_window(title)
                    if got != before:
                        break
                    time.sleep(0.02)
                rows = [r.rstrip() for r in got.split("\n")]
                check(any(r.startswith("@") and r.endswith("5") for r in rows),
                      "5 not on the @ line:\n" + got)
        sx.quit()
        check(ends(proc) == 0, f"exit code {proc.returncode}")
    finally:
        proc.kill()
        proc.wait()
    for what in bad:
        print("onscreen_keyboard: " + what)
    return len(bad)


def question_title(sx, part):
    """The title of a shown window holding part (a question box), or None."""
    return next((t for _, _, _, t in sx.window_rows() if part in t), None)


def wait_question_box(sx, part, seconds=10):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        title = question_title(sx, part)
        if title is not None:
            return title
        time.sleep(0.02)
    return None


def question_boxes():
    """PLAN O11: the Users tool's and the Services tool's question boxes, clicked as a person
    does. Users: Delete GUEST asks; Cancel keeps GUEST, Delete deletes it. Services: a stop of
    a running service another one depends on asks; Cancel keeps both running, Stop stops both."""
    bad = []

    def check(ok, what):
        if not ok:
            bad.append(what)

    proc, sx = start(make_root(), "--user", "SYSTEM")
    try:
        sx.menu_open("Users")
        check(wait_window(sx, "Users"), "no Users window")
        for answer in ("Cancel", "Delete"):
            text = sx.read_window("Users")
            field = next((l for l in text.split("\n") if l.startswith("field ")), None)
            check(field is not None, "Users: no name field:\n" + text)
            if field is None:
                break
            fx, fy, fw, fh = (int(v) for v in field.split(" ")[1].split(","))
            sx.click("Users", fx + 4, fy + fh // 2)
            if "| GUEST" not in text:  # after Cancel the field still holds the name
                sx.type_into("Users", "GUEST")
            check(click_element(sx, "Users", "button", "Delete"), "Users: no Delete button")
            title = wait_question_box(sx, "Delete a user")
            check(title is not None, f"Users: no question box:\n{sx.window_rows()}")
            if title is None:
                break
            box = sx.read_window(title)
            check("GUEST" in box, "Users: the question does not name GUEST:\n" + box)
            check(click_element(sx, title, "button", answer), f"Users: no {answer} in the box")
            check(wait_question_box(sx, "Delete a user", 0) is None or
                  wait_window(sx, title, there=False), "Users: the box stayed")
            said = "User GUEST: not deleted." if answer == "Cancel" else None
            if said:
                check(wait_read(sx, "Users", said) is not None,
                      "Users: Cancel did not say so:\n" + sx.read_window("Users"))
            end = time.monotonic() + 10
            while True:
                rows = sx.read_window("Users")
                listed = any(l.startswith("    GUEST") for l in rows.split("\n"))
                if listed == (answer == "Cancel") or time.monotonic() > end:
                    break
                time.sleep(0.05)
            check(listed == (answer == "Cancel"), f"Users: after {answer}:\n{rows}")
        sx.close_window("Users")
        # Services: SSH depends on FASERV; both started; FASERV's stop asks.
        sx.call("service_depends", name="SSH", after="FASERV")
        import socket
        with socket.socket() as s:
            s.bind(("127.0.0.1", 0))
            free = s.getsockname()[1]
        sx.call("service_set_settings", name="SSH", settings=f"port={free} address=127.0.0.1")
        sx.call("service_set_settings", name="FASERV", settings="token=90BB conversation=42")
        for name in ("FASERV", "SSH"):
            sx.call("service_start", name=name)
        states = sx.call("service_list")
        running = all(re.search(rf"^{n}\s+running", states, re.M) for n in ("FASERV", "SSH"))
        check(running, "Services: FASERV and SSH not both running:\n" + states)
        sx.menu_open("Services")
        check(wait_window(sx, "Services"), "no Services window")
        for answer in ("Cancel", "Stop"):
            text = sx.read_window("Services")
            lines = text.split("\n")
            lst = element(text, "list", "")
            at = next((i for i, l in enumerate(lines) if l.startswith("list ")), None)
            row = next((i for i, l in enumerate(lines[at + 1:] if at is not None else [])
                        if l.lstrip(" >").startswith("FASERV")), None)
            check(row is not None and lst is not None, "Services: no FASERV row:\n" + text)
            if row is None or lst is None:
                break
            # A list row is one text row high (the tools' 22 pixels), from the list's top.
            sx.click("Services", lst[0] + 20, lst[1] + row * 22 + 11)
            check(click_element(sx, "Services", "button", "Stop"), "Services: no Stop button")
            title = wait_question_box(sx, "Stop a service")
            check(title is not None, "Services: no question box:\n" + sx.read_window("Services"))
            if title is None:
                break
            box = sx.read_window(title)
            check("SSH" in box, "Services: the question does not name SSH:\n" + box)
            check(click_element(sx, title, "button", answer), f"Services: no {answer} in the box")
            check(wait_window(sx, title, there=False), "Services: the box stayed")
            end = time.monotonic() + 10
            want = "running" if answer == "Cancel" else "stopped"
            while time.monotonic() < end and not re.search(
                    rf"^FASERV\s+{want}", sx.call("service_list"), re.M):
                time.sleep(0.05)
            states = sx.call("service_list")
            check(re.search(rf"^FASERV\s+{want}", states, re.M) and
                  re.search(rf"^SSH\s+{want}", states, re.M), f"Services after {answer}:\n{states}")
        sx.quit()
        check(ends(proc) == 0, f"exit code {proc.returncode}")
    finally:
        proc.kill()
        proc.wait()
    for what in bad:
        print("question_boxes: " + what)
    return len(bad)


def parts_in_task_list():
    """PLAN O4: every part a start menu row starts adds a row of its own to the task list. Rows
    that start nothing that runs (a heading, Console, Change password, Lock, Logout, Shutdown)
    are left out; the Task manager is the desktop's own window and shows the list itself."""
    bad = []
    skip = {"Console", "Change password", "Lock", "Logout", "Shutdown", "Task manager"}
    proc, sx = start(make_root(), "--user", "SYSTEM")
    try:
        rows = [re.match(r'^\S+ "(.*)"( heading)?$', r) for r in
                sx.call("menu_show").rstrip("\n").split("\n")]
        labels = [m.group(1) for m in rows if m and not m.group(2) and m.group(1) not in skip]
        if len(labels) < 10:
            bad.append(f"menu_show gave {labels}")
        for label in labels:
            before = sx.tasks().split("\n")
            sx.menu_open(label)
            end = time.monotonic() + 10
            after = before
            while len(after) <= len(before) and time.monotonic() < end:
                time.sleep(0.05)
                after = sx.tasks().split("\n")
            if len(after) <= len(before):
                bad.append(f"{label}: no new row in the task list:\n" + "\n".join(after))
        sx.quit()
        if ends(proc) != 0:
            bad.append(f"exit code {proc.returncode}")
    finally:
        proc.kill()
        proc.wait()
    for what in bad:
        print("parts_in_task_list: " + what)
    return len(bad)


STEP_TOOLS = ("password_change", "files_select", "files_open", "editor_open", "editor_save",
              "user_add", "user_remove", "user_set", "keys_set", "clipboard_get", "clipboard_paste")


def step_tools():
    """PLAN O2, BUGS S42: the tools made of a person's steps (src/mcp/mcp_steps.c). Each one
    clicks and types on the live window; what it did is checked on the window, the root's files
    or a log-in afterwards."""
    bad = []

    def check(ok, what):
        if not ok:
            bad.append(what)

    def call(tool, **a):
        try:
            return sx.call(tool, **a)
        except SintranxError as e:
            return "ERROR " + str(e)

    root = make_root()
    hello = os.path.join(root, "SYSTEM", "HELLO.SYMB")
    with open(hello, "w", encoding="ascii") as f:
        f.write("hello\n")
    with open(os.path.join(root, "SYSTEM", "OTHER.SYMB"), "w", encoding="ascii") as f:
        f.write("other\n")
    proc, sx = start(root, "--user", "SYSTEM")
    try:
        missing = [t for t in STEP_TOOLS if t not in sx.tools()]
        check(not missing, f"tools missing: {missing}")
        # Users: Create, Delete (asked; Cancel keeps, Delete deletes), Give space.
        out = call("user_add", name="PETER")
        check(out == "User PETER created.", "user_add: " + out)
        check(any(l.startswith("    PETER ") for l in sx.read_window("Users").split("\n")),
              "user_add: no PETER row:\n" + sx.read_window("Users"))
        out = call("user_remove", name="PETER")
        check(out.startswith("asking: Delete user PETER?"), "user_remove asks: " + out)
        out = call("user_remove", name="PETER", answer="cancel")
        check(out == "User PETER: not deleted.", "user_remove cancel: " + out)
        out = call("user_remove", name="PETER", answer="delete")
        check(out == "User PETER deleted.", "user_remove delete: " + out)
        check(not any(l.startswith("    PETER ") for l in sx.read_window("Users").split("\n")),
              "user_remove: PETER still listed")
        # This root's user list has no page counts, so SINTRAN's command says so by name.
        out = call("user_set", name="GUEST", pages="10")
        check("GIVE-USER-SPACE GUEST,10" in out, "user_set: " + out)
        # The file browser: a click chooses, a double click opens the text in the editor.
        out = call("files_select", user="SYSTEM", file="HELLO:SYMB")
        check("(SYSTEM)HELLO:SYMB" in out and "Bytes: 6" in out, "files_select: " + out)
        out = call("files_open", user="SYSTEM", file="HELLO:SYMB")
        check(out == "opened: Text editor - (SYSTEM)HELLO:SYMB", "files_open: " + out)
        # The clipboard and the editor: paste, save, the file on disk.
        out = call("clipboard_paste", window="Text editor - (SYSTEM)HELLO:SYMB", text="XYZ")
        check(out == "pasted with CTRL+V", "clipboard_paste: " + out)
        check(call("clipboard_get") == "XYZ", "clipboard_get: " + call("clipboard_get"))
        out = call("editor_save")
        check(out.startswith("saved: (SYSTEM)HELLO:SYMB"), "editor_save: " + out)
        with open(hello, encoding="ascii") as f:
            on_disk = f.read()
        check(on_disk == "XYZhello\n", f"editor_save wrote {on_disk!r}")
        out = call("editor_open", file="(SYSTEM)NONE:SYMB")
        check(out == "ERROR not opened: (SYSTEM)NONE:SYMB: NO SUCH FILE NAME", "editor_open: " + out)
        out = call("editor_open", file="(SYSTEM)OTHER:SYMB")
        check(out.startswith("opened: (SYSTEM)OTHER:SYMB"), "editor_open: " + out)
        # A paste into a terminal types the text.
        out = call("clipboard_paste", window="TERM 1", text="who-is-on\r")
        check(out == "pasted with CTRL+SHIFT+V", "clipboard_paste terminal: " + out)
        try:
            sx.waitfor(1, "===>", 10000)
        except SintranxError:
            bad.append("clipboard_paste terminal: no WHO-IS-ON answer:\n" + sx.screen(1))
        # Keyboard keys: Shift+F11 sends HJELP (G53).
        out = call("keys_set", key="Shift+F11", sends="G53")
        check(out.startswith("Shift+F11") and "G53" in out.split("\n")[0], "keys_set: " + out)
        # The password: a wrong old one is refused on the page; then changed, and the log-in
        # takes only the new one.
        out = call("password_change", old="WRONG", new="NEW1")
        check(out == "ERROR refused: Not changed: the old password is wrong.", "wrong old: " + out)
        check(call("password_change", cancel=True) == "cancelled", "password_change cancel")
        out = call("password_change", old="", new="NEW1")
        check(out == "changed", "password_change: " + out)
        sx.lock()
        check(refused(sx.login, "SYSTEM", "") == "Wrong user or password.", "old password taken")
        check(refused(sx.login, "SYSTEM", "NEW1") is None, "new password refused")
        sx.quit()
        check(ends(proc) == 0, f"exit code {proc.returncode}")
    finally:
        proc.kill()
        proc.wait()
    for what in bad:
        print("step_tools: " + what)
    return len(bad)


def ui_tests():
    """The desktop's own tests (ctest entry ui_app), apart from mcp_app's time limit."""
    failures = roots_removed_when_killed()
    failures += step_tools()
    failures += parts_in_task_list()
    failures += question_boxes()
    failures += control_panel()
    failures += terminals_window()
    failures += about_window()
    failures += inspector_window()
    failures += keyboard_window()
    print("ui_app: " + ("passed" if failures == 0 else f"{failures} failed"))
    return failures


def ui_tests_2():
    """The desktop's own tests, second half (ctest entry ui2_app). The two halves are apart because
    under the sanitizers the whole took 128 s of real work (each start ~2 s, each log-in's PBKDF2 of
    600,000 rounds ~2.6 s; the waits are on the screen, the task list or the process, BUGS S102)."""
    failures = network_window()
    failures += network_startup()
    failures += network_file_server()
    failures += desktop_settings()
    failures += time_set()
    failures += tools_refresh()
    failures += onscreen_keyboard()
    failures += drag_and_menu()
    failures += tool_menus()
    failures += task_manager()
    failures += desk_menus()
    print("ui2_app: " + ("passed" if failures == 0 else f"{failures} failed"))
    return failures


def main():
    # A root of its own: ndmonlib makes the terminal's scratch file there, and without --root
    # that would be the folder ctest runs in.
    root = make_root()
    with open(os.path.join(root, "SYSTEM", "OKPROG.BPUN"), "wb") as f:
        f.write(bpun(OK_WORDS))
    with open(os.path.join(root, "SYSTEM", "STOPPROG.BPUN"), "wb") as f:
        f.write(bpun(STOP_WORDS))
    proc, sx = start(root, "--user", "SYSTEM")
    failures = 0
    try:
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
        screen = sx.waitfor(1, "===>", 10000)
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
        if not out.startswith("command\n") or out.count("===>") < 2:
            print("run gave:\n" + out)
            failures += 1
        # terminal_settle: returns once the screen has had no change for quiet_ms, with the screen
        # (pictures of a program are taken when it has finished drawing, not after a fixed time).
        sx.send(1, "who-is-on\r")
        t0 = time.monotonic()
        try:
            out = sx.call("terminal_settle", terminal=1, quiet_ms=400, timeout_ms=10000)
        except SintranxError as e:
            out = "error: " + str(e)
        took = time.monotonic() - t0
        rows = [r for r in out.split("\n") if r.strip()]
        if not out.startswith("settled\n") or rows[-1].strip() != "@" or took < 0.4:
            print(f"terminal_settle after {took:.2f} s gave:\n" + out)
            failures += 1
        try:
            sx.call("terminal_settle", terminal=1, quiet_ms=2000, timeout_ms=100)
            print("terminal_settle with a time shorter than the quiet time gave no error")
            failures += 1
        except SintranxError:
            pass
        # mon_log: nothing to read before a logged run; on, a run writes <root>/MON-LOG/...,
        # read gives its path and the calls (2B twice, then 0B); off again.
        try:
            sx.call("mon_log", terminal=1, read=True)
            print("mon_log read before any logged run gave no error")
            failures += 1
        except SintranxError:
            pass
        if sx.call("mon_log", terminal=1, on=True) != "on":
            print("mon_log on did not say on")
            failures += 1
        sx.call("run", terminal=1, line="OKPROG:BPUN", timeout_ms=20000)
        log = sx.call("mon_log", terminal=1, on=False, read=True)
        first = log.split("\n", 1)[0]
        if (not first.startswith(os.path.join(root, "MON-LOG") + "/") or "#1 ND-100 MON 2B " not in log
                or "#3 ND-100 MON 0B " not in log):
            print("mon_log read gave:\n" + log)
            failures += 1
        # run on a program that stops at a monitor call: the reason is on the "program stopped:"
        # line itself (the run libraries' stop texts begin with a line end), and the full text
        # follows on the screen.
        out = refused(lambda: sx.call("run", terminal=1, line="STOPPROG:BPUN", timeout_ms=20000)) or ""
        first = out.split("\n", 1)[0]
        if not first.startswith("program stopped: [STOP] ") or "[STOP]" not in out.split("\n", 1)[-1]:
            print("run on a stopping program gave:\n" + out)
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
    failures += type_ahead()
    failures += login_lock_login()
    failures += logout_asks()
    failures += passwords()
    # shutdown_tests: its own ctest entry (shutdown_app), see __main__.
    failures += users_tool()
    failures += keys_tools()
    failures += emulation_tool()
    failures += pictures()
    failures += placing()
    failures += desktop_tools()
    failures += desktop_size()
    failures += admin_rows_refused()
    failures += silent_about_passwords(os.path.dirname(os.path.abspath(sys.argv[2])))
    print("mcp_app: " + ("passed" if failures == 0 else f"{failures} failed"))
    return 1 if failures else 0


if __name__ == "__main__":
    # A third argument "console": only console_window, its own ctest entry (console_app), so mcp_app
    # stays inside its time limit under the sanitizers.
    if len(sys.argv) > 3 and sys.argv[3] == "console":
        sys.exit(1 if console_window() else 0)
    # "teardown": only teardown_signal, its own ctest entry (teardown_app), for the same reason.
    if len(sys.argv) > 3 and sys.argv[3] == "teardown":
        sys.exit(1 if teardown_signal() else 0)
    # "ui": only the desktop's own tests (ui_tests), its own ctest entry (ui_app).
    if len(sys.argv) > 3 and sys.argv[3] == "ui":
        sys.exit(1 if ui_tests() else 0)
    # "ui2": the second half (ui_tests_2), its own ctest entry (ui2_app).
    if len(sys.argv) > 3 and sys.argv[3] == "ui2":
        sys.exit(1 if ui_tests_2() else 0)
    # "shutdown": only shutdown_tests, its own ctest entry (shutdown_app): 43 s under the sanitizers,
    # 16 s of it the shutdown's own 10 s limit for a program that does not end (BUGS S102).
    if len(sys.argv) > 3 and sys.argv[3] == "shutdown":
        bad = shutdown_tests()
        print("shutdown_app: " + ("passed" if bad == 0 else f"{bad} failed"))
        sys.exit(1 if bad else 0)
    # "make-root": a root as make_root makes it, its path on stdout, then wait to be killed
    # (roots_removed_when_killed).
    if len(sys.argv) > 3 and sys.argv[3] == "make-root":
        print(make_root(), flush=True)
        time.sleep(60)
        sys.exit(0)
    # "desk_menus": only desk_menus.
    if len(sys.argv) > 3 and sys.argv[3] == "desk_menus":
        sys.exit(desk_menus())
    # "drag": only drag_and_menu.
    if len(sys.argv) > 3 and sys.argv[3] == "drag":
        sys.exit(drag_and_menu())
    # "questions": only question_boxes.
    if len(sys.argv) > 3 and sys.argv[3] == "questions":
        sys.exit(question_boxes())
    # "parts": only parts_in_task_list.
    if len(sys.argv) > 3 and sys.argv[3] == "parts":
        sys.exit(parts_in_task_list())
    # "steps": only step_tools.
    if len(sys.argv) > 3 and sys.argv[3] == "steps":
        sys.exit(step_tools())
    # "keyboard": only onscreen_keyboard.
    if len(sys.argv) > 3 and sys.argv[3] == "keyboard":
        sys.exit(onscreen_keyboard())
    # "about": only about_window.
    if len(sys.argv) > 3 and sys.argv[3] == "about":
        sys.exit(about_window())
    # "terminals": only terminals_window.
    if len(sys.argv) > 3 and sys.argv[3] == "terminals":
        sys.exit(terminals_window())
    # "inspector": only inspector_window; "network": only network_window.
    if len(sys.argv) > 3 and sys.argv[3] == "keyboard_window":
        sys.exit(keyboard_window())
    if len(sys.argv) > 3 and sys.argv[3] == "inspector":
        sys.exit(inspector_window())
    if len(sys.argv) > 3 and sys.argv[3] == "network":
        sys.exit(network_window())
    if len(sys.argv) > 3 and sys.argv[3] == "network_file_server":
        sys.exit(network_file_server())
    if len(sys.argv) > 3 and sys.argv[3] == "network_startup":
        sys.exit(network_startup())
    if len(sys.argv) > 3 and sys.argv[3] == "desktop_settings":
        sys.exit(desktop_settings())
    if len(sys.argv) > 3 and sys.argv[3] == "time_set":
        sys.exit(time_set())
    # "refresh": only tools_refresh.
    if len(sys.argv) > 3 and sys.argv[3] == "refresh":
        sys.exit(tools_refresh())
    # "panel": only control_panel.
    if len(sys.argv) > 3 and sys.argv[3] == "panel":
        sys.exit(control_panel())
    # "enter_counts": only enter_counts.
    if len(sys.argv) > 3 and sys.argv[3] == "enter_counts":
        sys.exit(enter_counts())
    # "discs": only disc_tool.
    if len(sys.argv) > 3 and sys.argv[3] == "discs":
        sys.exit(disc_tool())
    # "roots": only roots_removed_when_killed.
    if len(sys.argv) > 3 and sys.argv[3] == "roots":
        sys.exit(roots_removed_when_killed())
    sys.exit(main())
