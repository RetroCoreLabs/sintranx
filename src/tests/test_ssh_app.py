#!/usr/bin/env python3
"""test_ssh_app.py - the real program with --ssh: log in with a password of USERS.JSON, list files,
run an ND-100 and an ND-500 program, log out.

SPDX-License-Identifier: GPL-2.0-only
Copyright (C) 2026 RetroCore Labs

Usage: test_ssh_app.py <sintranx> <TRAP2.DOM>. No ssh client: said by name, code 77 (not run).
"""
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

import test_ssh_client as client

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools"))
from sintranx_mcp import Sintranx, SintranxError  # noqa: E402

NOT_RUN = 77
PASSWORD = "Remote-9"


def password_value(text):
    """USERS.JSON's "password" (ndmonlib mon_password.h): letters count as capitals."""
    salt = os.urandom(16)
    count = 600000
    h = hashlib.pbkdf2_hmac("sha256", text.upper().encode("ascii"), salt, count)
    return "pbkdf2-sha256:%d:%s:%s" % (count, salt.hex(), h.hex())


def bpun(words):
    """A :BPUN that starts at 1000B, its start given after 125001B in the preamble as LOAD-BINARY
    reads it (test_ssh.c write_bpun; without 125001B the file gives END OF FILE, sintranx BUGS S98)."""
    data = b"".join(w.to_bytes(2, "big") for w in words)
    return (b"\r\n001000/\r\n000000\r\n125001\r\n001000\r\n001000!" + (0o1000).to_bytes(2, "big")
            + len(words).to_bytes(2, "big") + data + (sum(words) & 0xFFFF).to_bytes(2, "big")
            + b"\0\0")


def fill(root, dom):
    users = [{"name": "SYSTEM", "directory_index": 0, "user_index": 0},
             {"name": "LANE1", "directory_index": 0, "user_index": 1,
              "password": password_value(PASSWORD)},
             {"name": "NOPASS", "directory_index": 0, "user_index": 2}]
    with open(os.path.join(root, "USERS.JSON"), "w", encoding="ascii") as f:
        json.dump({"users": users}, f)
    for user in ("SYSTEM", "LANE1", "NOPASS"):
        os.mkdir(os.path.join(root, user))
    with open(os.path.join(root, "LANE1", "OWN.DATA"), "w", encoding="ascii") as f:
        f.write("x")
    with open(os.path.join(root, "SYSTEM", "OK.BPUN"), "wb") as f:
        f.write(bpun([0o171001, 0o170400 | ord("O"), 0o153002, 0o170400, 0o170400 | ord("K"),
                      0o153002, 0o170400, 0o153000]))
    with open(os.path.join(root, "SYSTEM", "ECHO.BPUN"), "wb") as f:
        f.write(bpun([0o171001, 0o170400 | ord("?"), 0o153002, 0o170400, 0o171001, 0o153001,
                      0o170400, 0o171001, 0o153002, 0o170400, 0o153000]))
    shutil.copy(dom, os.path.join(root, "SYSTEM", "TRAP2.DOM"))
    # The setting, not an option, switches ssh on.
    with open(os.path.join(root, "SYSTEM", "SSH.SXCF"), "w", encoding="ascii") as f:
        f.write("ON=YES\nPORT=%d\n" % free_port())


def free_port():
    with client.socket.create_server(("127.0.0.1", 0)) as s:
        return s.getsockname()[1]


def talk():
    for user, text in (("LANE1", "wrong"), ("NOPASS", ""), ("NOPASS", "x"), ("NOBODY", "x")):
        code, out, err = client.refused(user, text)
        client.check(code == 255 and out == "" and "Permission denied" in err, "refused " + user)
    s = client.logged_in("lane1", PASSWORD)
    s.send("LIST-FILES ,TERMINAL\r")
    client.check(s.wait("OWN:DATA") is not None, "LIST-FILES")
    s.send("OK:BPUN\r")
    client.check(s.wait("OK\r\n") is not None, "an ND-100 program")
    s.send("TRAP2:DOM\r")
    client.check(s.wait("START AFTER   2147483647") is not None, "an ND-500 program")
    client.log_out(s)
    print(s.text)


def desktop(root, env, *options):
    """sintranx with its MCP server: the process, the client, its log after it has ended."""
    app = subprocess.Popen([sys.argv[1], "--root", root, "--mcp-port", "0", *options], env=env,
                           stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                           stderr=subprocess.PIPE, text=True)
    for line in app.stderr:
        m = re.search(r"MCP server on port (\d+)", line)
        if m:
            return app, Sintranx(int(m.group(1))), client.drain(app.stderr)
        m = re.search(r"ssh: listening on 127\.0\.0\.1 port (\d+),", line)
        if m:
            client.PORT = int(m.group(1))
    raise RuntimeError("sintranx ended early")


def records(root, env):
    """The service record SINTRANX/services/SSH.json: made from SSH:SXCF ON=YES at the first boot, then the
    one place for the start mode; changed by service_set_mode and service_depends, which refuse
    an unknown name and a ring; MANUAL is kept over a restart, and SSH:SXCF ON=YES no longer
    starts it."""
    path = os.path.join(root, "SINTRANX", "services", "SSH.json")
    with open(path, encoding="ascii") as f:
        record = json.load(f)
    client.check(record["name"] == "SSH" and record["program"] == "SINTRANX:SSH" and
                 record["start"] == "boot" and record["after"] == [] and
                 record["parameters"]["address"] == "127.0.0.1" and
                 int(record["parameters"]["port"]) > 0, str(record))
    app, sx, log = desktop(root, env, "--user", "SYSTEM")
    try:
        said = sx.call("service_set_mode", name="SSH", mode="manual")
        client.check(said == "service SSH: saved", "set_mode: " + said)
        with open(path, encoding="ascii", newline="") as f:
            client.check(json.load(f)["start"] == "manual", "saved in the file")
        for after, word in (("NOPE", "NOPE"), ("SSH", "itself")):
            try:
                said = sx.call("service_depends", name="SSH", after=after)
            except SintranxError as e:
                said = str(e)
            client.check(word in said, "depends refused: " + said)
        listed = sx.call("service_list")
        client.check(listed.startswith("SSH running manual "), listed)
        # Settings and a comment over MCP, saved in the JSON record; service_show reads it back.
        with open(path, encoding="ascii") as f:
            port = json.load(f)["parameters"]["port"]
        said = sx.call("service_set_settings", name="SSH", settings="port=%s address=127.0.0.1" % port)
        client.check(said == "service SSH: saved", "set_settings: " + said)
        said = sx.call("service_set_comment", name="SSH", comment="lab only")
        client.check(said == "service SSH: saved", "set_comment: " + said)
        try:
            said = sx.call("service_set_settings", name="SSH", settings="port")
        except SintranxError as e:
            said = str(e)
        client.check("name=value" in said, "bad settings refused: " + said)
        shown = json.loads(sx.call("service_show", name="SSH"))
        client.check(shown["comment"] == "lab only" and shown["parameters"]["port"] == port,
                     "service_show: " + str(shown))
        with open(path, encoding="ascii") as f:
            client.check(json.load(f)["comment"] == "lab only", "comment in the file")
        sx.quit()
        app.wait(30)
    finally:
        if app.poll() is None:
            app.kill()
        app.wait()
    app, sx, log = desktop(root, env, "--user", "SYSTEM")
    try:
        listed = sx.call("service_list")
        client.check(listed == "SSH stopped manual\nFASERV stopped manual\n", "not at boot: " + listed)
        said = sx.call("service_set_mode", name="SSH", mode="automatic")
        client.check(said == "service SSH: saved", "set_mode: " + said)
        sx.quit()
        app.wait(30)
    finally:
        if app.poll() is None:
            app.kill()
        app.wait()


def shut_down(root, env):
    """A shutdown with two ssh users, one in a program, and a locked session: the question names
    them, their lines get a text and end in order, and nobody else gets in."""
    app, sx, log = desktop(root, env, "--user", "SYSTEM")
    try:
        a = client.logged_in("lane1", PASSWORD)
        b = client.logged_in("lane1", PASSWORD)
        b.send("ECHO:BPUN\r")
        client.check(b.wait(r"\?") is not None, "a program waits for a key")
        client.check(sx.shutdown() == "asking: LANE1 over ssh, LANE1 over ssh", "the remote users")
        client.check(sx.shutdown("cancel") == "not shut down", "cancelled")
        a.send("WHO-IS-ON\r")
        client.check(a.wait(r"===> +\d+  LANE1\r\n") is not None, "a line goes on")
        sx.lock()
        sx.login("NOPASS")
        client.check("NOPASS is not in the group ADMIN" in refusal(sx), "refused by name")
        sx.logout()
        said = sx.shutdown("anyway", user="SYSTEM")
        client.check(said == "shutting down", "shutdown: " + said)
        for s in (a, b):
            client.check(s.wait("\r\nsintranx is shutting down\\.\r\n") is not None, "the text")
            client.check(s.ended() == 0, "the line ends in order: %s" % s.code)
        app.wait(30)
        client.check(app.returncode == 0, "exit code %s" % app.returncode)
        text = log()
        client.check("not ended" not in text and "could not be ended" not in text, text)
        code, out, _ = client.refused("lane1", PASSWORD)
        client.check(code == 255 and out == "", "nobody gets in any more")
    finally:
        if app.poll() is None:
            app.kill()
        app.wait()


def shut_down_waits(root, env):
    """At a shutdown the server waits for the client's own end of the connection, as after
    LOGOUT (test_ssh_client.py test_client_ends_first). Ended from the server's side right after
    the channel close, the client can get the exit status, the close and the disconnect in one
    read, or lose them to a reset, and it then ends with code 255 (BUGS S52). The proxy keeps what
    the server sends until it has been quiet for a second, so a server that does not wait has
    ended while its bytes are still kept."""
    app, sx, log = desktop(root, env, "--user", "SYSTEM")
    try:
        with client.socket.create_server(("127.0.0.1", 0)) as door:
            real, client.PORT = client.PORT, door.getsockname()[1]
            s = client.Session("lane1", PASSWORD)
            client.PORT = real
            near = door.accept()[0]
        far = client.socket.create_connection(("127.0.0.1", client.PORT))
        early = client.threading.Event()
        holding = client.threading.Event()
        t = client.threading.Thread(target=client.proxy, args=(near, far, early, holding),
                                    daemon=True)
        t.start()
        client.check(s.wait("@") is not None, "a prompt")
        client.check(sx.shutdown() == "asking: LANE1 over ssh", "the remote user")
        holding.set()
        said = sx.shutdown("anyway", user="SYSTEM")
        client.check(said == "shutting down", "shutdown: " + said)
        client.check(s.wait("\r\nsintranx is shutting down\\.\r\n") is not None, "the text")
        client.check(s.ended() == 0, "the line ends in order: %s" % s.code)
        t.join()
        far.close()
        client.check(not early.is_set(), "at a shutdown the server waits for the client's end")
        app.wait(30)
        client.check(app.returncode == 0, "exit code %s" % app.returncode)
    finally:
        if app.poll() is None:
            app.kill()
        app.wait()


def service(root, env):
    """The ssh server as a service: started at boot by its setting, listed, stopped by SYSTEM
    with users connected (who is shown first, Cancel keeps them), then each user is told and
    logged out, and it starts again."""
    app, sx, log = desktop(root, env, "--user", "SYSTEM")
    try:
        listed = sx.call("service_list")
        client.check(listed.startswith("SSH running boot 127.0.0.1:%d\n" % client.PORT), listed)
        tasks = sx.tasks()
        client.check(re.search(r"Services\n  ssh server +running 127\.0\.0\.1:", tasks)
                     is not None, tasks)
        a = client.logged_in("lane1", PASSWORD)
        b = client.logged_in("lane1", PASSWORD)
        b.send("ECHO:BPUN\r")
        client.check(b.wait(r"\?") is not None, "a program waits for a key")
        said = sx.call("service_stop", name="SSH")
        client.check(said == "asking: LANE1 over ssh, LANE1 over ssh", "who: " + said)
        client.check(sx.call("service_stop", name="SSH", answer="cancel") == "not stopped",
                     "cancelled")
        a.send("WHO-IS-ON\r")
        client.check(a.wait(r"===> +\d+  LANE1\r\n") is not None, "a line goes on")
        said = sx.call("service_stop", name="SSH", answer="stop")
        client.check(said == "stopping", "stop: " + said)
        for s in (a, b):
            client.check(s.wait("\r\nThe ssh server is stopping\\.\r\n") is not None, "the text")
            client.check(s.ended() == 0, "the line ends in order: %s" % s.code)
        code, out, _ = client.refused("lane1", PASSWORD)
        client.check(code == 255 and out == "", "nobody gets in while it is stopped")
        listed = sx.call("service_list")
        client.check(listed == "SSH stopped boot\nFASERV stopped manual\n", listed)
        client.check(not any(k == "ssh" for _, _, k, _ in sx.sessions()), "logged out")
        said = sx.call("service_start", name="SSH")
        client.check(said == "started 127.0.0.1:%d" % client.PORT, "start: " + said)
        c = client.logged_in("lane1", PASSWORD)
        client.log_out(c)
        said = sx.call("service_stop", name="SSH")
        client.check(said == "stopping", "nobody connected: no question: " + said)
        sx.quit()
        app.wait(30)
        text = log()
        client.check("ssh: stopped" in text, text)
    finally:
        if app.poll() is None:
            app.kill()
        app.wait()


def refusal(sx):
    try:
        return sx.shutdown()
    except SintranxError as e:
        return str(e)


def main():
    if shutil.which("ssh") is None:
        print("NOT RUN: no ssh client")
        return NOT_RUN
    with tempfile.TemporaryDirectory(prefix="sxssha") as top:
        root = os.path.join(top, "root")
        os.mkdir(root)
        fill(root, sys.argv[2])
        env = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_RENDER_DRIVER="software",
                   XDG_CONFIG_HOME=top)
        app = subprocess.Popen([sys.argv[1], "--root", root, "--mcp-port", "0"], env=env,
                               stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                               stderr=subprocess.PIPE, text=True)
        try:
            port = None
            for line in app.stderr:
                m = re.search(r"ssh: listening on 127\.0\.0\.1 port (\d+), host key SHA256:", line)
                if m:
                    port = int(m.group(1))
                    break
            client.check(port is not None, "the program listens")
            if port is not None:
                client.PORT = port
                client.DIR = top
                # What it writes from here on is read, so that it never waits for a full pipe.
                rest = client.drain(app.stderr)
                talk()
                app.terminate()
                app.wait(30)
                text = rest()
                client.check(PASSWORD not in text and "wrong password" in text, "the log")
        finally:
            if app.poll() is None:
                app.kill()
            app.wait()
        service(root, env)
        records(root, env)
        shut_down(root, env)
        shut_down_waits(root, env)
    return 1 if client.FAILED else 0


if __name__ == "__main__":
    sys.exit(main())
