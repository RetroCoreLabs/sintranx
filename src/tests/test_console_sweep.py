#!/usr/bin/env python3
# test_console_sweep.py - sintranx used the way its owner uses it, at the console: log in,
# type at the @ prompt, read the screen (ctest entries console_*, label "console_sweep").
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
# Usage: test_console_sweep.py <sintranx> <tools folder> <root> <part> [--jobs N] [--json FILE]
#   root: a SINTRAN root holding real ND programs (USERS.JSON, SYSTEM/...). It is never changed:
#         every sintranx this test starts runs on its own copy in a temporary folder.
#   part: programs | commands | everyday | mode | desktop
#
# Every check is a row: what was typed, what came back, and "ok" or a fault text. A fault
# makes the entry fail (exit 1) and stay red until the fault is fixed (sintranx BUGS names it).
# The entries are registered only when CMake is given SX_CONSOLE_ROOT (the programs come from a
# root that is not in git), and CI does not set it, so CI never runs them.

import atexit
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, sys.argv[2])
from sintranx_mcp import Sintranx, SintranxError  # noqa: E402

SINTRANX, ROOT, PART = sys.argv[1], sys.argv[3], sys.argv[4]
ENV = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_RENDER_DRIVER="software")
OPTS = sys.argv[5:]
JOBS = int(OPTS[OPTS.index("--jobs") + 1]) if "--jobs" in OPTS else 1
JSON_OUT = OPTS[OPTS.index("--json") + 1] if "--json" in OPTS else None
ONLY = OPTS[OPTS.index("--only") + 1] if "--only" in OPTS else None

# How long a program may sit with no screen change before it is called hung (seconds).
HANG_S = 20
# A program still running after this many seconds with text on the screen waits for input.
START_S = 6


def copy_root():
    """A private copy of the root; removed when the test ends."""
    tmp = tempfile.mkdtemp(prefix="sxsweep")
    atexit.register(shutil.rmtree, tmp, True)
    dst = os.path.join(tmp, "root")
    shutil.copytree(ROOT, dst, symlinks=True,
                    ignore=shutil.ignore_patterns("MON-LOG", "SCRATCH"))
    return dst


class Machine:
    """One sintranx on its own root copy and its own MCP port, logged in as SYSTEM."""

    def __init__(self):
        self.root = copy_root()
        self.proc = None
        self.sx = None
        self.start()

    def start(self):
        self.proc = subprocess.Popen([SINTRANX, "--root", self.root, "--mcp-port", "0",
                                      "--user", "SYSTEM"], env=ENV, text=True,
                                     stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
        port = None
        for line in self.proc.stderr:
            if "MCP server on port " in line:
                port = int(line.rsplit(" ", 1)[1])
                break
        if port is None:
            raise RuntimeError(f"sintranx ended early, code {self.proc.wait()}")
        threading.Thread(target=lambda p=self.proc: [None for _ in p.stderr],
                         daemon=True).start()
        self.sx = Sintranx(port)
        self.term = self.sx.terminals()[0]
        self.sx.waitfor(self.term, "@", 20000)
        self.sx.mon_log(self.term, on=True)

    def stop(self):
        """Ends this test's own child, by its handle."""
        if self.proc is not None:
            self.proc.kill()
            self.proc.wait()
            self.proc = None

    def restart(self):
        self.stop()
        self.start()

    def new_terminal(self):
        """Closes the terminal (its program is stopped) and opens a fresh one at @."""
        try:
            self.sx.close_terminal(self.term)
        except SintranxError:
            pass
        self.term = self.sx.open_terminal()
        self.sx.waitfor(self.term, "@", 20000)
        self.sx.mon_log(self.term, on=True)

    def run(self, line, timeout_ms=HANG_S * 1000):
        """(how, text): how is command / program ended / program stopped: ... / busy; text is
        what the terminal was sent after the typed line (screen codes left out)."""
        try:
            start = self.sx.output(self.term)[0]
        except SintranxError:
            start = 0
        try:
            text = self.sx.call("run", terminal=self.term, line=line, timeout_ms=timeout_ms)
        except SintranxError as e:
            text = str(e)
        how, _, screen = text.partition("\n")
        if how.startswith("program stopped:") and not how[len("program stopped:"):].strip():
            # An older sintranx put the reason on the next line: take the first line with text.
            rest = [l for l in screen.replace("\r", "").split("\n") if l.strip()]
            how = "program stopped: " + (rest[0].strip() if rest else "")
        return how, self.since(start, line) or ""

    def since(self, start, line=""):
        try:
            raw = self.sx.output(self.term, start)[1]
        except SintranxError:
            return ""
        t = bytes(b & 0x7F for b in raw).decode("latin-1")
        t = re.sub(r"\x1b.|[\x00-\x09\x0b\x0c\x0e-\x1f]", "", t).replace("\r", "")
        lines = [l.rstrip() for l in t.split("\n")]
        if line and lines and lines[0].strip().endswith(line.strip()):
            lines = lines[1:]
        return "\n".join(l for l in lines if l.strip() and l.strip() != "@")

    def alive(self):
        return self.proc is not None and self.proc.poll() is None


def screen_lines(screen):
    return [l.rstrip() for l in screen.split("\n") if l.strip()]


def stop_text_from_log(m):
    """The full [STOP] / stop lines of the terminal's last MON log."""
    try:
        log = m.sx.mon_log(m.term, read=True, max_bytes=4000)
    except SintranxError:
        return ""
    lines = [l.strip() for l in log.splitlines() if l.strip().startswith("[STOP]")
             and not l.strip().startswith("[STOP] at P=")]
    return lines[-1] if lines else ""


# ---------------------------------------------------------------------------------- programs

def program_names():
    names = []
    sysdir = os.path.join(ROOT, "SYSTEM")
    for f in sorted(os.listdir(sysdir)):
        base, _, kind = f.rpartition(".")
        if kind == "PROG":
            names.append(base)            # the name a user types
        elif kind in ("DOM", "BPUN"):
            names.append(f"{base}:{kind}")
    if ONLY:
        names = [n for n in names if re.search(ONLY, n)]
    return names


def get_out(m):
    """ESC, then the usual exit words, then a fresh terminal, then a restart."""
    for keys, text in ((["ESCAPE"], ""), ([], "EXIT\r"), ([], "\x03"), ([], "QUIT\r")):
        try:
            m.sx.send(m.term, text, keys)
        except SintranxError:
            break
        how, _ = m.run("", timeout_ms=3000)
        if how.startswith(("the terminal closed", "no such terminal", "no session")):
            break  # the key closed the terminal: a fresh one below
        if not how.startswith("the terminal is still busy") and not how.startswith("not fin"):
            return "out by " + (keys[0] if keys else text.strip() or "^C")
    try:
        m.new_terminal()
        return "out by closing the terminal"
    except (SintranxError, OSError):
        m.restart()
        return "out by restarting sintranx"


def sweep_program(m, name):
    row = {"typed": name}
    if not m.alive():
        m.restart()
    try:
        m.sx.output(m.term)  # check the server answers
    except (SintranxError, OSError):
        m.restart()
    start = m.sx.output(m.term)[0]
    how, screen = m.run(name, timeout_ms=START_S * 1000)
    if how.startswith("not finished"):
        first = screen_lines(screen)
        if first:
            row["result"] = "needs input"
            row["screen"] = " / ".join(first[-4:])[:300]
        else:
            # No text yet: give it the rest of the hang time.
            try:
                scr = m.sx.call("terminal_settle", terminal=m.term, quiet_ms=1000,
                                timeout_ms=(HANG_S - START_S) * 1000)
            except SintranxError as e:
                scr = str(e)
            del scr
            more = screen_lines(m.since(start, name))
            row["result"] = "needs input" if more else "hang (no output)"
            row["screen"] = " / ".join(more[-4:])[:300]
        row["exit"] = get_out(m)
        row["stop"] = stop_text_from_log(m)
    elif how.startswith("program stopped"):
        row["result"] = "stopped"
        row["run_says"] = how[len("program stopped: "):]
        row["stop"] = stop_text_from_log(m) or [l for l in screen_lines(screen)
                                                if l.startswith("[STOP]")][:1]
        row["screen"] = " / ".join(screen_lines(screen)[-4:])[:300]
    elif how in ("program ended", "command"):
        row["result"] = how
        row["screen"] = " / ".join(screen_lines(screen)[-4:])[:300]
    else:
        row["result"] = "error: " + how
        row["screen"] = screen[:300]
        if not m.alive():
            row["result"] = "crash (sintranx died)"
            m.restart()
        else:
            row["exit"] = get_out(m)
    return row


ERRTEXT = re.compile(r"ERROR|NOT OPEN|ILLEGAL|NO SUCH|NOT FOUND|CANNOT|\*\*\*|FATAL", re.I)


def part_programs():
    names = program_names()
    chunks = [names[i::JOBS] for i in range(JOBS)]
    rows = []

    def worker(chunk):
        m = Machine()
        out = []
        try:
            for n in chunk:
                try:
                    out.append(sweep_program(m, n))
                except Exception as e:  # noqa: BLE001 - recorded, then a fresh sintranx
                    out.append({"typed": n, "result": f"crash ({type(e).__name__}: {e})"[:300]})
                    m.restart()
                print(json.dumps(out[-1]), flush=True)
        finally:
            m.stop()
        return out

    with ThreadPoolExecutor(JOBS) as ex:
        for r in ex.map(worker, chunks):
            rows.extend(r)
    for r in rows:
        if r["result"] == "program ended" and ERRTEXT.search(r.get("screen", "")):
            r["result"] = "ended with an error text"
        r["fault"] = r["result"] not in ("program ended", "needs input")
    return rows


# ---------------------------------------------------------------------------------- commands

NOT_YET = re.compile(r"not in sintranx yet|not done|NOT_IMPLEMENTED|not implemented", re.I)
NO_CMD = re.compile(r"NO SUCH COMMAND|NOT A COMMAND|AMBIGUOUS|NOT FOUND", re.I)


def command_names():
    # ndmonlib's list of the 252 commands HELP,,, printed on lane 2 (its own header says how).
    here = os.path.dirname(os.path.abspath(__file__))
    path = os.path.join(here, "..", "external", "ndmonlib", "metadata", "sintran_commands.txt")
    names = []
    with open(path, encoding="ascii", errors="replace") as f:
        for line in f:
            w = line.strip()
            if w and not w.startswith("#"):
                names.append(w.split()[0])
    return names


def abbrev(name):
    return "-".join(p[:2] for p in name.split("-"))


def classify(how, screen, typed):
    text = screen
    if how.startswith("not finished") or how.startswith("the terminal is still"):
        return "needs input"
    if how.startswith("program stopped"):
        return "stopped: " + how[len("program stopped: "):]
    m = NOT_YET.search(text)
    if m:
        line = [l for l in text.split("\n") if m.group(0) in l]
        return "not yet: " + (line[-1].strip() if line else m.group(0))
    m = NO_CMD.search(text)
    if m:
        line = [l for l in text.split("\n") if m.group(0).upper() in l.upper()]
        return "refused: " + (line[-1].strip() if line else m.group(0))
    return "works"


def part_commands():
    names = command_names()
    if ONLY:
        names = [n for n in names if re.search(ONLY, n)]
    if "--slice" in OPTS:  # --slice FROM:TO, list positions, to run parts side by side
        a, b = OPTS[OPTS.index("--slice") + 1].split(":")
        names = names[int(a):int(b)]
    m = Machine()
    rows = []
    try:
        for n in names:
            forms = [n, abbrev(n)]
            # The remote file form SINTRAN uses: SYSTEM.(USER)NAME (lane 2,
            # nd-lang docs/measurements/d100-copy-cosmos-fa-2026-12-09.md). No other system is
            # linked here, so the right answer is a SINTRAN error text, not a stop.
            if n.upper() == "LIST-FILES":
                forms.append("LIST-FILES D100.(SYSTEM)")
            if n.upper() == "COPY-FILE":
                forms.append("COPY-FILE \"SWEEPR:SYMB\",D100.(SYSTEM)X:SYMB")
            for form in forms:
                if not m.alive():
                    m.restart()
                how, screen = m.run(form, timeout_ms=8000)
                closed = how.startswith(("the terminal closed", "no session",
                                         "no such terminal"))
                if closed:
                    # The command ended the session or closed its terminal (LOGOUT and the
                    # like): recorded as that, then a fresh sintranx logged in again.
                    m.restart()
                result = "closed the terminal: " + how if closed else classify(how, screen, form)
                if form != n and result.startswith("refused") and "AMBIG" in result.upper():
                    result = "ambiguous abbreviation"
                row = {"typed": form, "result": result,
                       "screen": " / ".join(screen_lines(screen)[-3:])[:240]}
                if closed:
                    pass
                elif result == "needs input" or how.startswith("not finished"):
                    row["exit"] = get_out(m)
                elif not m.sx.at_prompt(m.term):
                    # A subsystem with its own prompt (RT-LOADER's *): leave it before the next.
                    # The screen answer ends with its cursor line (sintranx_mcp.screen_at_prompt):
                    # a test of the text's last character never saw the @, typed EXIT at the
                    # prompt and closed the terminal, and every later command answered
                    # "no such terminal".
                    m.sx.send(m.term, "EXIT\r")
                    if not m.sx.at_prompt(m.term):
                        row["exit"] = get_out(m)
                row["fault"] = not (result.startswith("works") or result == "needs input"
                                    or result == "ambiguous abbreviation")
                rows.append(row)
                print(json.dumps(row), flush=True)
    finally:
        m.stop()
    return rows


# ---------------------------------------------------------------------------------- everyday

def part_everyday():
    m = Machine()
    rows = []

    def check(typed, ok, screen, want):
        rows.append({"typed": typed, "result": "ok" if ok else f"wrong: wanted {want}",
                     "screen": " / ".join(screen_lines(screen)[-4:])[:300], "fault": not ok})
        print(json.dumps(rows[-1]), flush=True)

    def ask(line, timeout_ms=10000):
        """Type a line; a question it asks (a line ending in ':', as SINTRAN asks for a missing
        parameter) gets an empty answer, as a user pressing RETURN, up to three times."""
        start = m.sx.output(m.term)[0]
        how, _ = Machine.run(m, line, timeout_ms=timeout_ms)
        for _ in range(3):
            if not how.startswith("not finished"):
                break
            m.sx.send(m.term, "\r")
            how, _ = Machine.run(m, "", timeout_ms=timeout_ms)
            if how.startswith("the terminal is still busy"):
                how = "not finished"
        return how, m.since(start, line)

    m.run = ask
    try:
        sx = m.sx
        t = m.term
        how, s = m.run("WHO-IS-ON")
        check("WHO-IS-ON", "SYSTEM" in s, s, "SYSTEM listed")
        how, s = m.run("LIST-FILES")
        check("LIST-FILES, RETURN at FILE NAME:, RETURN at OUTPUT FILE:", re.search(r"FILE +\d+ :", s) is not None, s, "the user's files listed")
        how, s = m.run("CREATE-FILE SWEEPA:SYMB,0")
        how, s = m.run("LIST-FILES SWEEPA")
        check("CREATE-FILE SWEEPA:SYMB,0 then LIST-FILES SWEEPA", "SWEEPA" in s, s,
              "SWEEPA:SYMB listed")
        how, s = m.run("COPY-FILE \"SWEEPB:SYMB\",SWEEPA:SYMB")
        how, s2 = m.run("LIST-FILES SWEEPB")
        check("COPY-FILE \"SWEEPB:SYMB\",SWEEPA:SYMB", "SWEEPB" in s2, s + s2, "SWEEPB listed")
        how, s = m.run("RENAME-FILE SWEEPB:SYMB,SWEEPC:SYMB")
        how, s2 = m.run("LIST-FILES SWEEPC")
        check("RENAME-FILE SWEEPB:SYMB,SWEEPC:SYMB", "SWEEPC" in s2, s + s2, "SWEEPC listed")
        how, s = m.run("DELETE-FILE SWEEPC:SYMB")
        how, s2 = m.run("LIST-FILES SWEEPC")
        check("DELETE-FILE SWEEPC:SYMB", "SWEEPC" not in s2.replace("LIST-FILES SWEEPC", ""),
              s + s2, "SWEEPC gone")
        # An empty output parameter on the line is the terminal, an empty file name all the user's
        # files (lane 2, nd-lang docs/measurements/command-params-lane2-2026-12-09.md: li-fi a,,
        # lists the files that start A, li-fi ,, every file). Both lines once gave "not done" and
        # NO SUCH FILE NAME here.
        how, s = m.run("CREATE-FILE VTPSWEEP:SYMB,0")
        how, s = m.run("LIST-FILES VTP,,")
        bad = "NOT DONE" in s.upper() or "NO SUCH" in s.upper()
        check("LIST-FILES VTP,,", "VTPSWEEP:SYMB" in s and "SWEEPA" not in s and not bad, s,
              "the files that start VTP on the terminal (VTPSWEEP:SYMB, not SWEEPA)")
        how, s = m.run("LIST-FILES ,,", timeout_ms=30000)
        bad = "NOT DONE" in s.upper() or "NO SUCH" in s.upper()
        check("LIST-FILES ,,", "VTPSWEEP:SYMB" in s and "SWEEPA:SYMB" in s and not bad, s,
              "every file of the user on the terminal")
        how, s = m.run("li-fi")
        check("li-fi (abbreviation)", how == "command" and "NO SUCH" not in s.upper(), s,
              "a file list")
        how, s = m.run("li")
        check("li (ambiguous)", "AMBIG" in s.upper() or "MORE THAN ONE" in s.upper(), s,
              "an ambiguous-command answer")
        how, s = m.run("XYZZY-NONSENSE")
        check("XYZZY-NONSENSE (wrong command)", "NO SUCH" in s.upper() or "NOT" in s.upper(), s,
              "a no-such-command answer")
        # A long listing: all of SYSTEM's 800 files; a real SINTRAN terminal pages only when
        # the terminal type asks for it, so the check is that the prompt comes back.
        how, s = m.run("LIST-FILES (SYSTEM),TERMINAL", timeout_ms=30000)
        check("LIST-FILES (SYSTEM),TERMINAL - 800 files", how == "command", s, "prompt back")
        # ESC during output.
        sx.send(t, "LIST-FILES (SYSTEM),TERMINAL\r")
        sx.send(t, "", ["ESCAPE"])
        how, s = m.run("WHO-IS-ON", timeout_ms=30000)
        check("ESC during LIST-FILES (SYSTEM),TERMINAL, then WHO-IS-ON", "SYSTEM" in s, s,
              "the next command works")
        # Type-ahead: two lines sent at once.
        sx.send(t, "WHO-IS-ON\rLIST-FILES SWEEPA,TERMINAL\r")
        try:
            s = sx.waitfor(t, "SWEEPA:SYMB", 15000)
            ok = True
        except SintranxError as e:
            s, ok = str(e), False
        check("type-ahead WHO-IS-ON + LIST-FILES SWEEPA,TERMINAL", ok, s, "both lines run")
        m.run("", timeout_ms=5000)
        # Two terminals.
        t2 = sx.open_terminal()
        sx.waitfor(t2, "@", 20000)
        out = sx.call("run", terminal=t2, line="WHO-IS-ON", timeout_ms=10000)
        check("second terminal WHO-IS-ON", "SYSTEM" in out, out, "SYSTEM listed")
        out = sx.call("run", terminal=t2, line="LIST-FILES SWEEPA,TERMINAL", timeout_ms=10000)
        check("second terminal sees the first one's file", "SWEEPA" in out, out, "SWEEPA")
        sx.close_terminal(t2)
        # Log out at the @ prompt and in again.
        how, s = m.run("LOGOUT", timeout_ms=10000)
        # What LOGOUT at the @ prompt of a desktop terminal should do is not measured: the row
        # records what happened and is no fault either way.
        rows.append({"typed": "LOGOUT at the @ prompt (recorded only)", "result": "recorded",
                     "screen": (s + f" sessions {sx.sessions()}")[:300], "fault": False})
        print(json.dumps(rows[-1]), flush=True)
    finally:
        m.stop()
    return rows


# ---------------------------------------------------------------------------------- mode

def part_mode():
    sysdir = os.path.join(ROOT, "SYSTEM")
    files = sorted(f for f in os.listdir(sysdir) if f.endswith(".MODE"))
    rows = []
    for f in files:
        m = Machine()
        try:
            name = f.rsplit(".", 1)[0]
            typed = f"MODE {name}:MODE,,"  # the form lane 2 runs (ada-install-2026-12-01.md)
            how, screen = m.run(typed, timeout_ms=30000)
            out_bytes = m.sx.output(m.term)[1].decode("latin-1", "replace")
            lines = [l for l in out_bytes.replace("\r", "").split("\n") if l.strip()]
            bad = [l for l in lines if NOT_YET.search(l) or NO_CMD.search(l) or "[STOP]" in l
                   or "ABORTED" in l or "ILLEGAL" in l]
            row = {"typed": typed, "result": how if not bad else "fault",
                   "lines": len(lines), "bad": bad,
                   "screen": " / ".join(screen_lines(screen)[-4:])[:300]}
            row["fault"] = bool(bad) or not how.startswith(("command", "program ended"))
            rows.append(row)
            print(json.dumps(row), flush=True)
        finally:
            m.stop()
    return rows


# ---------------------------------------------------------------------------------- desktop

# The start menu's rows that open a window (app/main.c MENU). Change password shows a page
# (page_show_password), not a window; Lock, Logout and Shutdown end the test's session.
MENU_ROWS = ("New terminal", "File browser", "Text editor", "Window demo", "Drawing demo",
             "Task manager", "Services", "Users", "Virtual machines", "Keyboard keys",
             "Key list", "Desktop settings")


def part_desktop():
    m = Machine()
    rows = []

    def check(typed, ok, said):
        rows.append({"typed": typed, "result": "ok" if ok else "wrong", "screen": said[:300],
                     "fault": not ok})
        print(json.dumps(rows[-1]), flush=True)

    try:
        sx = m.sx
        for row in MENU_ROWS:
            before = sx.windows().count("\n")
            try:
                said = sx.menu_open(row)
                ok = True
            except SintranxError as e:
                said, ok = str(e), False
            # The window is made on the desktop's next frame: wait up to 5 s for it.
            end = time.monotonic() + 5
            after = sx.windows()
            while after.count("\n") <= before and time.monotonic() < end:
                time.sleep(0.1)
                after = sx.windows()
            check(f"start menu: {row}", ok and after.count("\n") > before,
                  said + " | windows: " + after.replace("\n", "; "))
        # Several terminal windows, each with its own @ prompt and command.
        terms = sx.terminals()
        check("several terminals open", len(terms) >= 2, f"terminals {terms}")
        for t in terms:
            out = sx.call("run", terminal=t, line="WHO-IS-ON", timeout_ms=10000)
            check(f"terminal {t}: WHO-IS-ON", "SYSTEM" in out, out.replace("\n", " / "))
        tasks = sx.tasks()
        check("task manager list names the terminals", "TERM 1" in tasks,
              tasks.replace("\n", "; "))
        services = sx.call("service_list")
        check("services list", bool(services.strip()), services.replace("\n", "; "))
    finally:
        m.stop()
    return rows


def main():
    rows = {"programs": part_programs, "commands": part_commands, "desktop": part_desktop,
            "everyday": part_everyday, "mode": part_mode}[PART]()
    if JSON_OUT:
        with open(JSON_OUT, "w", encoding="utf-8") as f:
            json.dump(rows, f, indent=1)
    faults = [r for r in rows if r.get("fault")]
    print(f"{PART}: {len(rows)} checks, {len(faults)} faults")
    return 1 if faults else 0


if __name__ == "__main__":
    sys.exit(main())
