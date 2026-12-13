#!/usr/bin/env python3
"""test_ssh_client.py - the OpenSSH client against sintranx's ssh server.

SPDX-License-Identifier: GPL-2.0-only
Copyright (C) 2026 RetroCore Labs

Started by tests/test_ssh.c (the server runs in the test program) with the port and an empty
folder. Users: LANE1 (secret1), LANE2 (secret2), NOPASS (no password). Nothing of the caller's
own ssh settings or known hosts is used. Every wait is for a text or an end, with no time limit of
its own: ctest's ends a run that hangs.
"""
import fcntl
import os
import pty
import re
import select
import shutil
import signal
import socket
import struct
import subprocess
import sys
import termios
import threading
import time

PORT = 0
DIR = ""
FAILED = []


def check(ok, what):
    if not ok:
        FAILED.append(what)
        print("FAILED:", what, flush=True)


def options(user, extra=()):
    return ["ssh", "-F", "/dev/null", "-p", str(PORT), "-o", "UserKnownHostsFile=" + DIR + "/known",
            "-o", "GlobalKnownHostsFile=/dev/null", "-o", "StrictHostKeyChecking=accept-new",
            "-o", "PubkeyAuthentication=no", "-o", "IdentityAgent=none",
            "-o", "NumberOfPasswordPrompts=1", "-e", "none", *extra, user + "@127.0.0.1"]


def environment(password):
    """The password comes from an askpass program, so no terminal is asked for it."""
    ask = os.path.join(DIR, "askpass")
    if not os.path.exists(ask):
        with open(ask, "w", encoding="ascii") as f:
            f.write('#!/bin/sh\nprintf "%s\\n" "$SX_TEST_PASSWORD"\n')
        os.chmod(ask, 0o700)
    return dict(os.environ, SSH_ASKPASS=ask, SSH_ASKPASS_REQUIRE="force",
                SX_TEST_PASSWORD=password, TERM="xterm-256color", DISPLAY=":none")


class Session:
    """An ssh client in a pseudo terminal."""

    def __init__(self, user, password, size=None):
        self.pid, self.fd = pty.fork()
        if self.pid == 0:
            if size is not None:
                fcntl.ioctl(0, termios.TIOCSWINSZ, struct.pack("HHHH", *size, 0, 0))
            os.execvpe("ssh", options(user), environment(password))
        self.text = ""
        self.at = 0
        self.code = None

    def read_some(self):
        """Wait for text; False: the client has ended."""
        try:
            data = os.read(self.fd, 65536)
        except OSError:
            return False
        self.text += data.decode("latin-1")
        return bool(data)

    def wait(self, pattern):
        """The match of pattern in what came since the last wait; None: the client ended first."""
        more = True
        while True:
            m = re.compile(pattern).search(self.text, self.at)
            if m:
                self.at = m.end()
                return m
            if not more:
                print("waited for", pattern, "got", repr(self.text[self.at:][-600:]), flush=True)
                return None
            more = self.read_some()

    def send(self, text):
        os.write(self.fd, text.encode("latin-1"))

    def ended(self):
        """Wait for its end. Its exit code."""
        while self.read_some():
            pass
        self.code = os.waitstatus_to_exitcode(os.waitpid(self.pid, 0)[1])
        os.close(self.fd)
        return self.code

    def drop(self):
        """The line drops: the client dies without a word (its PID is our child's)."""
        os.kill(self.pid, signal.SIGKILL)
        os.waitpid(self.pid, 0)
        os.close(self.fd)

    def size(self, rows, cols):
        fcntl.ioctl(self.fd, termios.TIOCSWINSZ, struct.pack("HHHH", rows, cols, 0, 0))


def logged_in(user, password):
    s = Session(user, password)
    check(s.wait("@") is not None, "a prompt for " + user)
    return s


def log_out(s):
    s.send("LOGOUT\r")
    check(s.wait(r" \d\d\.\d\d\.\d\d     [ \d]\d [A-Z]+   \d{4}\r\n--EXIT--\r\n") is not None,
          "the log-out text")
    code = s.ended()
    check(code == 0, f"the client ends with code 0 at LOGOUT, not {code}")


def refused(user, password, extra=(), command=()):
    r = subprocess.run(options(user, extra) + list(command), env=environment(password), text=True,
                       stdin=subprocess.DEVNULL, capture_output=True, check=False)
    return r.returncode, r.stdout, r.stderr


def test_refusals():
    texts = set()
    for user, password in (("LANE1", "wrong"), ("NOBODY", "secret1"), ("NOPASS", ""),
                           ("NOPASS", "x"), ("X" * 200, "y"), ("LANE1", "z" * 2000)):
        code, out, err = refused(user, password)
        check(code == 255 and out == "", "refused: " + user[:8])
        texts.add(re.sub("[A-Z0-9]+@", "USER@", "\n".join(
            l for l in err.splitlines() if "Permanently added" not in l)))
    check(len(texts) == 1 and "Permission denied" in "".join(texts),
          "one text for every refusal: " + repr(texts))


def test_only_a_shell():
    for extra, command, what in ((("-T",), ("ls",), "a command"),
                                 (("-s",), ("sftp",), "sftp"),
                                 (("-W", "127.0.0.1:%d" % PORT), (), "a forwarded connection")):
        code, out, _ = refused("lane1", "secret1", extra, command)
        check(code != 0 and out == "", what + " is refused")
    # An address of the server's side cannot be listened on.
    code, _, _ = refused("lane1", "secret1", ("-N", "-o", "ExitOnForwardFailure=yes", "-R",
                                              "0:127.0.0.1:%d" % PORT))
    check(code != 0, "remote forwarding is refused")


def test_session():
    s = logged_in("lane1", "secret1")
    s.send("WHO-IS-ON\r")
    check(s.wait(r"===> +1  LANE1\r\n") is not None, "a command")
    s.send("LIST-FILES ,TERMINAL\r")
    check(s.wait("OWN:DATA") is not None, "the user's own files")
    s.send("XX\x7f\x7fOK:BPUN\r")  # an xterm's BACKSPACE
    check(s.wait("OK\r\n") is not None, "an ND-100 program")
    s.send("TRAP2:DOM\r")
    check(s.wait("@$|\n@") is not None, "an ND-500 program came back to the prompt")
    s.send("WINDOW:DOM\r")
    # nd500x 021744b: a stop line is at most 80 columns, each starting [STOP], broken at a space;
    # this reason breaks before "desktop".
    check(s.wait(r"only run on the\s+(\[STOP\] )?desktop") is not None, "a window program is refused by name")
    # ESCAPE ends a program that waits for a key; the arrow key is not ESCAPE.
    s.send("ECHO:BPUN\r")
    check(s.wait(r"\?") is not None, "the program asks")
    s.send("\x1b[A")
    s.send("\x1b")
    check(s.wait("aborted|@") is not None, "ESCAPE ends it")
    s.size(50, 132)
    s.send("ECHO:BPUN\r")
    check(s.wait(r"\?") is not None, "after a change of the window's size")
    s.send("q")
    check(s.wait("q") is not None, "the key came back")
    log_out(s)


def test_characters():
    """The windows' rule (app/main.c, SDL_EVENT_TEXT_INPUT): a character that is not ASCII gives no
    key; what a program writes is 7-bit, whatever its parity."""
    s = logged_in("LANE1", "secret1")
    s.send("W\xc3\xa5HO-IS\xe2\x82\xac-ON\xf0\x9f\x98\x80\r")  # a-ring, euro sign, a face
    check(s.wait(r"===> +1  LANE1\r\n") is not None, "a line with such characters")
    s.send("ECHO:BPUN\r")
    check(s.wait(r"\?") is not None, "the program asks")
    s.send("\xc3")  # one character in two pieces
    s.send("\xb8q")
    check(s.wait("q") is not None, "the program reads the key after it")
    s.send("TEXT:BPUN\r")
    check(s.wait(r"TEXT:BPUN\r\n\[\\\]\{\|\}\[") is not None, "the bytes of national characters")
    log_out(s)
    check(s.text.isascii(), "7-bit text only, which is UTF-8 too")


def test_size():
    """The shell's rows are 80 characters wide whatever the client's window is."""
    lists = []
    s = Session("LANE1", "secret1", (24, 40))
    for rows, cols in ((24, 40), (60, 200)):
        s.size(rows, cols)
        check(s.wait("@") is not None, "a prompt")
        s.send("LIST\t\t")
        m = s.wait(r"\r\n(LIST[^@]*LIST-ALL-OPEN-FILES\r\n)")
        lists.append(m.group(1) if m else None)
        s.send("\x7f" * 4 + "\r")
    check(lists[0] is not None and lists[0] == lists[1], "the same list: " + repr(lists))
    s.send("LOGOUT\r")
    check(s.wait("--EXIT--") is not None and s.ended() == 0, "log out")


def test_two():
    a = logged_in("LANE1", "secret1")
    b = logged_in("LANE1", "secret1")
    c = logged_in("LANE2", "secret2")
    a.send("ECHO:BPUN\r")
    check(a.wait(r"\?") is not None, "a program in the first session")
    a.drop()  # with the program running
    b.send("LIST-FILES ,TERMINAL\r")
    check(b.wait("OWN:DATA") is not None, "the same user's other session goes on")
    c.send("OK:BPUN\r")  # the machine is free again
    check(c.wait("OK\r\n") is not None, "another user runs a program")
    log_out(b)
    log_out(c)


def test_slow_reader():
    a = logged_in("LANE1", "secret1")
    b = logged_in("LANE2", "secret2")
    a.send("FLOOD:BPUN\r")
    check(a.wait("XXXXXXXX") is not None, "the flood starts")
    # a is not read from here: its buffers fill up, and nobody else notices.
    for i in range(20):
        b.send("LIST-FILES ,TERMINAL\r")
        check(b.wait("OWN:DATA") is not None, "answer %d while another does not read" % i)
        b.wait("@")
    a.text = ""
    a.at = 0
    check(a.wait("XXXXXXXX") is not None, "the flood goes on when it is read")
    a.send("\x1b")
    check(a.wait("@") is not None, "ESCAPE ends the flood")
    a.drop()
    log_out(b)


def test_many_connections():
    s = logged_in("LANE2", "secret2")
    quiet = [socket.create_connection(("127.0.0.1", PORT)) for _ in range(12)]
    served = 0
    for q in quiet:
        try:
            served += q.recv(64).startswith(b"SSH-2.0-")
        except OSError:
            pass
    check(0 < served <= 4, "of 12 half-open connections, %d were served" % served)
    s.send("LIST-FILES ,TERMINAL\r")
    check(s.wait("OWN:DATA") is not None, "answer with half-open connections there")
    for q in quiet:
        q.close()
    for junk in (b"\0" * 70000, b"GET / HTTP/1.0\r\n\r\n", b"SSH-2.0-x\r\n" + os.urandom(5000),
                 b"SSH-2.0-" + b"A" * 60000):
        try:
            with socket.create_connection(("127.0.0.1", PORT)) as q:
                q.sendall(junk)
                q.recv(64)
        except OSError:
            pass  # thrown out: as it should be
    s.send("OK:BPUN\r")
    check(s.wait("OK\r\n") is not None, "answer after the junk")
    log_out(s)


def proxy(near, far, early, holding):
    """Pass bytes on between the client (near) and the server (far). When holding is set, what the
    server sends is kept until it has sent nothing for a second: a server that ends without
    waiting for the client does so while its bytes are kept, and early is set."""
    kept = b""
    sources = [near, far]
    while True:
        ready = select.select(sources, [], [], 1.0 if kept else None)[0]
        if near in ready:
            data = near.recv(65536)
            if data:
                far.sendall(data)
            else:
                sources.remove(near)
                far.shutdown(socket.SHUT_WR)
        if far in ready:
            data = far.recv(65536)
            if not data:
                if kept:
                    early.set()
                    near.sendall(kept)
                near.close()
                return
            kept += data
        if kept and (not ready or not holding.is_set()):
            near.sendall(kept)
            kept = b""


def test_client_ends_first():
    """After LOGOUT the server waits for the client's own end of the connection: ended from its
    side, what the client still sends resets the connection, and the client can lose the exit
    status (it then ended with code 255)."""
    global PORT
    with socket.create_server(("127.0.0.1", 0)) as door:
        real, PORT = PORT, door.getsockname()[1]
        s = Session("LANE1", "secret1")
        PORT = real
        near = door.accept()[0]
    far = socket.create_connection(("127.0.0.1", PORT))
    early = threading.Event()
    holding = threading.Event()
    t = threading.Thread(target=proxy, args=(near, far, early, holding), daemon=True)
    t.start()
    check(s.wait("@") is not None, "a prompt")
    holding.set()
    log_out(s)
    t.join()
    far.close()
    check(not early.is_set(), "the server waits for the client's end")


def test_no_terminal():
    """ssh -T with the lines on standard input, the end of it ends the session."""
    r = subprocess.run(options("LANE1", ("-T",)), env=environment("secret1"), text=True,
                       input="LIST-FILES ,TERMINAL\nLOGOUT\n", capture_output=True, check=False)
    check(r.returncode == 0 and "OWN:DATA" in r.stdout and "--EXIT--" in r.stdout,
          "lines on standard input: " + repr(r.stdout[-300:]))


def drain(pipe):
    """Read pipe to its end on a thread; the answer gives all of it, after the end."""
    lines = []
    t = threading.Thread(target=lambda: lines.extend(pipe))
    t.start()

    def all_of_it():
        t.join()
        return "".join(lines)
    return all_of_it


def main():
    global PORT, DIR
    PORT = int(sys.argv[1])
    DIR = sys.argv[2]
    # Every test runs the OpenSSH client; without it each one would end in a Python traceback.
    if shutil.which("ssh") is None:
        print("FAILED: the ssh program (OpenSSH client) is not on PATH; install it (apt install "
              "openssh-client) to run this test", flush=True)
        return 1
    for t in (test_refusals, test_session, test_characters, test_size, test_only_a_shell, test_two, test_slow_reader,
              test_many_connections, test_client_ends_first, test_no_terminal):
        start = time.monotonic()
        t()
        print("%s: %.1f s" % (t.__name__, time.monotonic() - start), flush=True)
    return 1 if FAILED else 0


if __name__ == "__main__":
    sys.exit(main())
