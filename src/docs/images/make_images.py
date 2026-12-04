#!/usr/bin/env python3
"""Draws the architecture pictures of the sintranx README as SVG and renders each to PNG at 2x.

Regenerate (from src/docs/images):  python3 make_images.py
Needs Inkscape 1.x on the PATH and the Lato and DejaVu Sans Mono fonts installed.

Every box comes from the code and documents named next to it:
src/app (main.c, console.h), src/desktop/wm.h, src/shell, src/run/run.h, src/subsys (subsys.h,
program.h, nd100, nd500, snx, native), src/kernel/kernel.h, src/core/core.h, src/proc/proc.h,
src/session/session.h, src/services/services.h, src/system/tasks.h, src/mcp/mcp.h, src/net/ssh.h,
src/docs/os-design.md, src/docs/plan-virtual-machines.md, src/docs/analysis-ndix-in-sintranx.md,
src/docs/analysis-debugger-dap.md and src/docs/analysis-snx-door.md.
The pictures hold no counts or dates that change; the one port shown (5800) is a constant
in mcp.h; the ssh port is a service setting, so it is not drawn.
"""
import os
import subprocess
from xml.sax.saxutils import escape

HERE = os.path.dirname(os.path.abspath(__file__))

SANS = "Lato, 'Segoe UI', 'Helvetica Neue', Arial, sans-serif"
MONO = "'DejaVu Sans Mono', Consolas, 'Courier New', monospace"

# Colour groups: (fill, stroke/heading, dark text)
INK = "#0f172a"
SUB = "#475569"
C = {
    "desk": ("#dbeafe", "#2563eb", "#1e3a8a"),
    "shell": ("#ede9fe", "#7c3aed", "#4c1d95"),
    "nd100": ("#ffedd5", "#ea580c", "#7c2d12"),
    "nd500": ("#fef9c3", "#ca8a04", "#713f12"),
    "snx": ("#fce7f3", "#db2777", "#831843"),
    "native": ("#ccfbf1", "#0d9488", "#134e4a"),
    "kern": ("#1e293b", "#0f172a", "#ffffff"),
    "mon": ("#dcfce7", "#16a34a", "#14532d"),
    "disk": ("#f1f5f9", "#64748b", "#334155"),
    "door": ("#e0e7ff", "#4f46e5", "#312e81"),
    "plan": ("#ffffff", "#94a3b8", "#475569"),
}


class Svg:
    markers = set()

    def __init__(self, w, h):
        self.w, self.h, self.parts = w, h, []

    def add(self, s):
        self.parts.append(s)

    def rect(self, x, y, w, h, fill, stroke=None, r=12, sw=1.5, dash=None, op=1.0):
        st = f' stroke="{stroke}" stroke-width="{sw}"' if stroke else ""
        if dash:
            st += f' stroke-dasharray="{dash}"'
        self.add(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{r}" fill="{fill}"{st} fill-opacity="{op}"/>')

    def text(self, x, y, s, size=16, color=INK, weight=400, anchor="start", mono=False, italic=False):
        fam = MONO if mono else SANS
        it = ' font-style="italic"' if italic else ""
        self.add(f'<text x="{x}" y="{y}" font-family="{fam}" font-size="{size}" font-weight="{weight}" '
                 f'fill="{color}" text-anchor="{anchor}"{it}>{escape(s)}</text>')

    def lines(self, x, y, items, size=16, color=INK, gap=None, **kw):
        gap = gap or size * 1.38
        for i, s in enumerate(items):
            self.text(x, y + i * gap, s, size, color, **kw)

    def arrow(self, pts, color="#475569", sw=2.2, label=None, lx=None, ly=None, lsize=13,
              lanchor="middle", dash=None, head=True, both=False):
        d = "M " + " L ".join(f"{a} {b}" for a, b in pts)
        mk = f' marker-end="url(#ah{color[1:]})"' if head else ""
        if both:
            mk += f' marker-start="url(#ah{color[1:]})"'
        da = f' stroke-dasharray="{dash}"' if dash else ""
        self.add(f'<path d="{d}" fill="none" stroke="{color}" stroke-width="{sw}" '
                 f'stroke-linejoin="round"{da}{mk}/>')
        Svg.markers.add(color)
        if label:
            self.pill(lx, ly, label, lsize, color, lanchor)

    def pill(self, x, y, s, size, color, anchor="middle", fill="#ffffff"):
        w = len(s) * size * 0.56 + 18
        x0 = x - w / 2 if anchor == "middle" else (x if anchor == "start" else x - w)
        self.rect(x0, y - size * 0.95, w, size * 1.45, fill, color, r=size * 0.72, sw=1.2)
        self.text(x0 + w / 2, y + size * 0.05, s, size, color, 700, "middle")

    def card(self, title, caption):
        self.rect(4, 4, self.w - 8, self.h - 8, "#ffffff", "#cbd5e1", r=26, sw=2)
        self.text(48, 62, title, 30, INK, 800)
        self.text(48, 94, caption, 17, SUB)

    def save(self, name):
        defs = "".join(
            f'<marker id="ah{c[1:]}" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" '
            f'markerHeight="7" orient="auto-start-reverse"><path d="M0 0 L10 5 L0 10 z" fill="{c}"/></marker>'
            for c in sorted(Svg.markers))
        svg = (f'<svg xmlns="http://www.w3.org/2000/svg" width="{self.w}" height="{self.h}" '
               f'viewBox="0 0 {self.w} {self.h}"><defs>{defs}</defs>' + "\n".join(self.parts) + "</svg>\n")
        path = os.path.join(HERE, name + ".svg")
        with open(path, "w", encoding="utf-8") as f:
            f.write(svg)
        subprocess.run(["inkscape", path, "--export-type=png", "--export-dpi=192",
                        f"--export-filename={os.path.join(HERE, name + '.png')}"],
                       check=True, stderr=subprocess.DEVNULL)
        Svg.markers = set()


def box(s, x, y, w, h, key, title, body, files=None, tsize=20, bsize=14.5, dash=None, gap=20):
    fill, stroke, dark = C[key]
    s.rect(x, y, w, h, fill, stroke, r=16, sw=2, dash=dash)
    s.text(x + 18, y + 32, title, tsize, dark, 800)
    s.lines(x + 18, y + 58, body, bsize, INK if key != "kern" else "#e2e8f0", gap=gap)
    if files:
        s.text(x + w - 16, y + 31, files, 12.5, stroke if key != "kern" else "#94a3b8", 400, "end", mono=True)


# ---------------------------------------------------------------------------------------------
# Picture 1: the whole system, top to bottom
# ---------------------------------------------------------------------------------------------
def system():
    s = Svg(1360, 1270)
    s.card("sintranx — the whole system, top to bottom",
           "One host program that is a SINTRAN III: windows on top, one SINTRAN core in the middle, "
           "ND programs on emulated CPUs, files on the host disk. MCP reaches all of it.")

    # Desktop row
    y = 130
    fill, stroke, dark = C["desk"]
    s.rect(40, y, 800, 170, fill, stroke, r=16, sw=2)
    s.text(58, y + 32, "Desktop", 21, dark, 800)
    s.text(824, y + 31, "src/app  src/desktop  src/apps  SDL3", 12.5, stroke, 400, "end", mono=True)
    s.text(58, y + 56, "One SDL3 host window. The window manager keeps where each window is; main.c draws it.", 14.5, INK)
    wins = [("Terminal", ["TDV 2200, 80 x 25,", "or VT100", "(RetroTermWeb C)"]),
            ("Terminal", ["one per console,", "each a SINTRAN", "terminal of its own"]),
            ("Tool windows", ["Files, Users, Keys,", "Services, task list,", "editor"]),
            ("Program windows", ["drawn by a program", "through the window", "monitor call"])]
    for i, (t, b) in enumerate(wins):
        wx = 58 + i * 192
        s.rect(wx, y + 72, 178, 84, "#ffffff", stroke, r=8, sw=1.4)
        s.rect(wx, y + 72, 178, 20, stroke, None, r=8)
        s.rect(wx, y + 82, 178, 10, stroke, None, r=0)
        s.text(wx + 10, y + 87, t, 12.5, "#ffffff", 800)
        s.lines(wx + 10, y + 108, b, 12.5, INK, gap=16)

    # Shell row
    y2 = 340
    box(s, 40, y2, 800, 112, "shell", "Shell — the @ prompt, one per terminal",
        ["Reads SINTRAN commands; ndmonlib carries most of them out. To run a program it picks",
         "the machine from the file type. Each terminal belongs to a log-in: the desktop's or an ssh one."],
        "src/shell  src/run  src/session")
    s.arrow([(440, y + 172), (440, y2 - 4)], C["desk"][1], label="keys in, text out", lx=440, ly=y2 - 18)

    # Side doors
    dx, dw = 870, 290
    box(s, dx, y, dw, 170, "disk", "Users, services, settings",
        ["The log-ins, the task list,", "the service manager (SYSTEM", "starts and stops services;", "ssh is one), keyboard and", "ssh settings."],
        None, tsize=19, bsize=14, gap=19)
    s.text(dx + dw - 16, y + 31, "", 12.5)
    box(s, dx, y2, dw, 112, "door", "ssh service (sshd)",
        ["Started and stopped in the", "Services window; off on a fresh", "root; port set in its settings."],
        None, tsize=19, bsize=14, gap=19)
    s.text(dx + dw - 16, y2 + 31, "src/net", 12.5, C["door"][1], 400, "end", mono=True)
    s.arrow([(dx - 2, y2 + 60), (842, y2 + 60)], C["door"][1])
    s.text(dx, y - 10, "SYSTEM PARTS AND SSH", 13, SUB, 800)

    # Program kinds
    y3 = 520
    s.text(40, y3 - 14, "PROGRAMS — each on a thread of its own; the shell of its terminal waits", 13, SUB, 800)
    kinds = [("nd100", "ND-100 programs", ":PROG  :BPUN", ["Run on an emulated", "ND-100 CPU: the", "nd100x library", "(nd100_run)."], "subsys/nd100"),
             ("nd500", "ND-500 programs", ":DOM", ["Run on an emulated", "ND-500 CPU: the", "nd500x library", "(nd500_run)."], "subsys/nd500"),
             ("snx", ".snx programs", ":SNX", ["WebAssembly, run by", "the libwasmvm engine.", "One door out:", "snx.mon_call."], "subsys/snx"),
             ("native", "Built-in programs", "no file", ["Programs compiled into", "sintranx itself. They", "need no machine and", "never wait for one."], "subsys/native")]
    kw, kg = 266, 18
    for i, (k, t, ft, b, f) in enumerate(kinds):
        kx = 40 + i * (kw + kg)
        fill, stroke, dark = C[k]
        s.rect(kx, y3, kw, 196, fill, stroke, r=16, sw=2)
        s.text(kx + 16, y3 + 32, t, 19, dark, 800)
        s.pill(kx + 16, y3 + 60, ft, 13, stroke, "start")
        s.lines(kx + 16, y3 + 96, b, 14.5, INK, gap=20)
        s.text(kx + 16, y3 + 182, f, 12.5, dark, 400, mono=True)
    s.arrow([(440, y2 + 112), (440, y3 - 32)], C["shell"][1], label="run a program: picked by file type", lx=440, ly=y2 + 135)

    # Kernel thread
    y4 = 790
    fill, stroke, dark = C["kern"]
    s.rect(40, y4, 1120, 322, fill, None, r=16)
    s.text(60, y4 + 34, "Kernel thread — the one SINTRAN core runs here", 21, "#fbbf24", 800)
    s.text(1140, y4 + 33, "src/kernel  src/core", 12.5, "#94a3b8", 400, "end", mono=True)
    s.text(60, y4 + 62, "Every call into SINTRAN goes into ONE queue; this thread runs them one at a time and hands each answer back.",
           14.5, "#e2e8f0")
    for i in range(4):
        cx = 40 + i * (kw + kg) + kw / 2
        s.arrow([(cx, y3 + 198), (cx, y4 - 4)], C[kinds[i][0]][1], both=True,
                label="monitor call" if i < 3 else "same core", lx=cx, ly=y3 + 238)

    # ndmonlib, inside the kernel thread
    y5 = y4 + 82
    box(s, 60, y5, 1080, 124, "mon", "ndmonlib — SINTRAN III's monitor calls and records",
        ["MonSystem: users, program table, terminals, clock, reservations.  MonSession: one terminal.  MonProgram: one program.",
         "One shared file layer for every call: open files, SINTRAN path names, USERS.JSON, .xat rights checked on every open.",
         "A library shared with nd100x and nd500x; linked once into sintranx and used only on this thread."],
        "src/external/ndmonlib", gap=21, bsize=14)
    s.text(60, y4 + 236, "ALSO RUN ON THIS THREAD — each is handed over with sx_kernel_call", 12.5, "#94a3b8", 800)
    chips = [("SINTRAN core", "start, stop (core.c)"), ("shell commands", "and program start (run.c)"),
             ("monitor calls", "nd100, nd500, snx"), ("Users tool, log-in", "admin.c, password.c"),
             ("settings", "keyboard, ssh")]
    for i, (a1, b1) in enumerate(chips):
        cx0 = 60 + i * 218
        s.rect(cx0, y4 + 250, 208, 52, "#334155", "#64748b", r=8, sw=1.2)
        s.text(cx0 + 12, y4 + 272, a1, 14, "#ffffff", 800)
        s.text(cx0 + 12, y4 + 292, b1, 12.5, "#cbd5e1")
    # Disk
    y6 = 1150
    fill, stroke, dark = C["disk"]
    s.rect(40, y6, 1120, 86, fill, stroke, r=16, sw=2, dash="7 5")
    s.text(60, y6 + 32, "The SINTRAN root — a plain host folder, the main directory", 19, dark, 800)
    s.pill(1144, y6 + 28, "+ mounted .IMG directories: PLANNED", 12.5, "#dc2626", "end", fill="#fef2f2")
    items = ["USERS.JSON", "SYSTEM/", "GUEST/  and one folder per user", "SCRATCH/", "NAME.TYPE.xat (rights)"]
    xx = 60
    for it in items:
        w = len(it) * 12.5 * 0.62 + 20
        s.rect(xx, y6 + 46, w, 26, "#ffffff", stroke, r=6, sw=1.2)
        s.text(xx + 10, y6 + 64, it, 12.5, dark, 700, mono=True)
        xx += w + 12
    s.arrow([(600, y4 + 324), (600, y6 - 4)], C["mon"][1])

    # MCP: one door into every layer
    bx, bw = 1190, 130
    fill, stroke, dark = C["door"]
    s.rect(bx, y, bw, y6 + 86 - y, fill, stroke, r=16, sw=2.4)
    s.text(bx + bw / 2, y + 34, "MCP", 26, dark, 800, "middle")
    s.lines(bx + bw / 2, y + 58, ["server inside", "the app,", "127.0.0.1:5800"], 12.5, INK, gap=17, anchor="middle")
    s.text(bx + bw / 2, y + 128, "src/mcp", 12, stroke, 400, "middle", mono=True)
    reach = [(y + 150, "users, services,", "settings", 1162),
             (y2 + 60, "terminals", "and shells", 842),
             (y3 + 98, "programs", "of every kind", 1162),
             (y4 + 56, "the kernel's", "state", 1162),
             (y5 + 60, "users, files,", "records", 1162),
             (y6 + 43, "files", "", 1162)]
    for yy, a, b2, tx in reach:
        if tx == 842:
            continue
        s.arrow([(bx - 2, yy), (tx + 2, yy)], stroke, sw=2)
        s.text(bx + bw / 2, yy - 2, a, 13, dark, 700, "middle")
        if b2:
            s.text(bx + bw / 2, yy + 15, b2, 13, dark, 700, "middle")
    # desktop row: MCP passes behind the side column to the windows
    s.arrow([(bx - 2, y2 - 20), (855, y2 - 20), (855, y + 100), (844, y + 100)], stroke, sw=2)
    s.text(bx + bw / 2, y + 156 - 70 + 0, "", 1)
    s.text(bx + bw / 2, y2 - 30, "desktop and", 13, dark, 700, "middle")
    s.text(bx + bw / 2, y2 - 13, "windows", 13, dark, 700, "middle")
    s.arrow([(bx - 2, y2 + 60 + 0), (dx + dw + 2, y2 + 60)], stroke, sw=2)
    s.text(bx + bw / 2, y2 + 58, "terminals,", 13, dark, 700, "middle")
    s.text(bx + bw / 2, y2 + 75, "shells", 13, dark, 700, "middle")
    s.lines(bx + bw / 2, y6 + 0 - 60, ["every function", "the UI has, plus", "the debugger", "(planned)"], 12.5, SUB, gap=16, anchor="middle", italic=True)
    s.save("sintranx-system")


# ---------------------------------------------------------------------------------------------
# Picture 2: threads, and how one monitor call travels
# ---------------------------------------------------------------------------------------------
def moncall():
    s = Svg(1200, 1010)
    s.card("How one monitor call travels",
           "A program never runs a monitor call itself. Its thread queues the call and waits; "
           "the one kernel thread runs it and wakes it.")

    # Left: many threads feeding one queue
    y0 = 140
    s.text(40, y0, "THREADS", 13, SUB, 800)
    thr = [("nd100", "ND-100 program", "its own thread"), ("nd500", "ND-500 program", "its own thread"),
           ("snx", ".snx program", "its own thread"), ("desk", "UI thread", "SDL3: draws, takes keys"),
           ("door", "ssh, MCP", "one thread a connection"), ("shell", "shells", "one per terminal")]
    for i, (k, t, d) in enumerate(thr):
        ty = y0 + 18 + i * 64
        fill, stroke, dark = C[k]
        s.rect(40, ty, 230, 52, fill, stroke, r=10, sw=1.6)
        s.text(56, ty + 22, t, 15.5, dark, 800)
        s.text(56, ty + 41, d, 13, INK)
    # queue
    qx, qy = 330, 230
    s.text(qx, qy - 16, "one queue", 14, C["kern"][1], 800)
    for j in range(5):
        s.rect(qx + j * 34, qy, 28, 60, "#ffffff", "#334155", r=4, sw=1.4)
    s.text(qx + 85, qy + 86, "first in, first out", 12.5, SUB, 400, "middle", italic=True)
    for i in (0, 1, 2, 5):
        ty = y0 + 18 + i * 64 + 26
        s.arrow([(272, ty), (300, ty), (300, qy + 30), (qx - 4, qy + 30)], C[thr[i][0]][1], sw=1.6)
    s.text(285, y0 + 18 + 3 * 64 + 26 + 5, "", 1)
    # kernel
    kx = 560
    s.rect(kx, qy - 30, 200, 120, C["kern"][0], None, r=14)
    s.text(kx + 100, qy + 4, "Kernel thread", 18, "#fbbf24", 800, "middle")
    s.lines(kx + 100, qy + 30, ["one call at a time,", "against the one", "SINTRAN core"], 13.5, "#e2e8f0", gap=18, anchor="middle")
    s.arrow([(qx + 172, qy + 30), (kx - 4, qy + 30)], "#334155")
    s.text(40, y0 + 18 + 6 * 64 + 16, "The UI, ssh and MCP threads reach SINTRAN only through the same queue.", 13, SUB, 400, italic=True)

    # Why panel
    px, pw = 800, 360
    s.rect(px, 124, pw, 326, "#f8fafc", "#cbd5e1", r=16, sw=1.5)
    s.text(px + 20, 156, "Why one kernel thread", 19, INK, 800)
    why = [("One owner", ["Only this thread touches ndmonlib's", "records and files, so the monitor", "call code needs no locks of its own."]),
           ("One order", ["Calls run in the order queued, as", "one SINTRAN would run them."]),
           ("One SINTRAN", ["ND-100, ND-500 and .snx programs", "see the same users, files, clock", "and reservations."])]
    yy = 190
    for t, b in why:
        s.add(f'<circle cx="{px + 28}" cy="{yy - 5}" r="5" fill="{C["mon"][1]}"/>')
        s.text(px + 42, yy, t, 15.5, C["mon"][2], 800)
        s.lines(px + 42, yy + 22, b, 14, INK, gap=19)
        yy += 22 + 19 * len(b) + 14

    # Sequence
    sy = 630
    s.text(40, sy - 20, "ONE CALL, STEP BY STEP", 13, SUB, 800)
    lanes = [("Program thread", "nd100x / nd500x CPU, or libwasmvm", 150, "nd100"),
             ("Kernel thread", "src/kernel", 450, "kern"),
             ("ndmonlib", "runs ON the kernel thread", 750, "mon"),
             ("SINTRAN root", "files on the host disk", 1040, "disk")]
    for t, d, x, k in lanes:
        fill, stroke, dark = C[k]
        s.rect(x - 120, sy, 240, 52, fill, stroke if k != "kern" else None, r=10, sw=1.6)
        s.text(x, sy + 22, t, 16, dark if k != "kern" else "#fbbf24", 800, "middle")
        s.text(x, sy + 41, d, 12.5, INK if k != "kern" else "#e2e8f0", 400, "middle")
        s.add(f'<line x1="{x}" y1="{sy + 54}" x2="{x}" y2="{sy + 365}" stroke="#cbd5e1" stroke-width="2" stroke-dasharray="5 5"/>')

    def num(x, y, n, col):
        s.add(f'<circle cx="{x}" cy="{y}" r="12" fill="{col}"/>')
        s.text(x, y + 5, str(n), 13, "#ffffff", 800, "middle")

    def msg(a, b, y, label, col, n, back=False):
        s.arrow([(a, y), (b + (6 if b < a else -6), y)], col, dash="6 4" if back else None)
        mid = (a + b) / 2
        s.pill(mid, y - 12, label, 13, col)
        num(min(a, b) + 22, y + 18, n, col)

    y = sy + 100
    msg(150, 450, y, "guest code does MON: the call is queued", C["nd100"][1], 1)
    s.rect(132, y + 6, 36, 214, "#fed7aa", C["nd100"][1], r=6, sw=1.2)
    s.text(178, y + 120, "waits", 13, C["nd100"][2], 700, italic=True)
    y += 70
    msg(450, 750, y, "next in queue: run the call", "#334155", 2)
    y += 60
    msg(750, 1040, y, "read or write the file", C["mon"][1], 3)
    y += 20
    s.text(750 + 16, y + 26, "checks the user and the file rights first", 12.5, SUB, 400, italic=True)
    y += 48
    msg(750, 450, y, "answer", C["mon"][1], 4, back=True)
    y += 36
    msg(450, 150, y, "registers set, thread woken", "#334155", 5, back=True)
    s.save("sintranx-monitor-call")


# ---------------------------------------------------------------------------------------------
# Picture 3: the SINTRAN root on disk
# ---------------------------------------------------------------------------------------------
def disk():
    s = Svg(1200, 1150)
    s.card("What lives where on disk",
           "The SINTRAN root is a plain host folder. ndmonlib maps SINTRAN users, files and rights onto it.")
    fill, stroke, dark = C["disk"]
    tx = 70
    y = 160
    s.add(f'<path d="M {tx + 12} {y + 10} L {tx + 12} {y + 418}" stroke="{stroke}" stroke-width="2" fill="none"/>')
    s.rect(tx - 22, y - 26, 200, 38, "#ffffff", stroke, r=8, sw=1.6)
    s.text(tx - 8, y - 1, "<SINTRAN root>/", 16, dark, 800, mono=True)
    rows = [("USERS.JSON", "mon", "The user list: every user, its directory and user slots, and the slot of",
             "each of its files, as on a real SINTRAN pack."),
            ("SYSTEM/", "nd100", "User SYSTEM's files: the programs (:PROG and :BPUN for the ND-100, :DOM for",
             "the ND-500) and the service records (:SRVC). .snx programs are files too."),
            ("GUEST/  ...", "shell", "One folder per user. A SINTRAN file NAME:TYPE is the host file NAME.TYPE",
             "in its owner's folder."),
            ("SCRATCH/", "desk", "The terminal scratch files: SINTRAN's scratch file of each terminal,", "kept as host files."),
            ("NAME.TYPE.xat", "snx", "A small side file next to a file: its SINTRAN rights and owner",
             "(JSON). ndmonlib checks them on every open.")]
    for i, (n, k, a, b) in enumerate(rows):
        ry = y + 40 + i * 86
        f2, st2, dk2 = C[k]
        s.add(f'<path d="M {tx + 12} {ry} L {tx + 42} {ry}" stroke="{stroke}" stroke-width="2" fill="none"/>')
        s.rect(tx + 44, ry - 22, 230, 44, f2, st2, r=10, sw=1.8)
        s.text(tx + 60, ry + 6, n, 16, dk2, 800, mono=True)
        s.text(tx + 300, ry - 2, a, 15, INK)
        if b:
            s.text(tx + 300, ry + 20, b, 15, INK)
    s.text(48, 640, "Built today. Only the kernel thread opens these files, through ndmonlib's file layer. "
           "make run makes a fresh root in build/root.", 14, SUB, 400, italic=True)

    # Planned: several SINTRAN directories (src/docs/plan-directories.md)
    py = 690
    s.rect(40, py, 1120, 420, "#ffffff", C["plan"][1], r=16, sw=2, dash="8 6")
    s.text(60, py + 34, "Several SINTRAN directories", 21, INK, 800)
    s.pill(1140, py + 30, "PLANNED", 12, "#dc2626", "end", fill="#fef2f2")
    s.text(60, py + 60, "A SINTRAN directory is one named disc with its users and files. Nothing here is built; "
           "today there is only the host folder.", 14.5, INK)
    # router
    s.rect(60, py + 80, 1080, 60, C["mon"][0], C["mon"][1], r=12, sw=1.8, dash="6 4")
    s.text(80, py + 106, "(DIRECTORY:USER)NAME:TYPE", 15, C["mon"][2], 800, mono=True)
    s.text(80, py + 128, "ndmonlib routes each file name to its directory; a name with no directory goes to the main one.",
           13.5, INK)
    dirs = [("PACK-ONE", "main directory", "nd100", None,
             ["The host folder above. Its name", "is a setting; PACK-ONE by default.", "The folder works today;", "the name does not yet."]),
            ("FLOPPY", "alias, chosen when mounting", "snx", "6 4",
             ["A floppy .IMG (NDFS), mounted", "through the norskdata-ndfs", "C library, read and write."]),
            ("BIGDISC", "alias, chosen when mounting", "snx", "6 4",
             ["A hard disc .IMG (NDFS). The", "alias is used, not the name", "stored in the image. Zero or", "more images can be mounted."])]
    for i, (n, sub, k, dash, body) in enumerate(dirs):
        fill, stroke, dark = C[k]
        bx = 60 + i * 370
        s.rect(bx, py + 180, 340, 170, fill, stroke, r=12, sw=1.8, dash=dash)
        s.text(bx + 16, py + 208, n, 17, dark, 800, mono=True)
        s.text(bx + 324, py + 207, sub, 12.5, stroke, 700, "end")
        s.lines(bx + 16, py + 236, body, 14, INK, gap=20)
        s.arrow([(bx + 170, py + 142), (bx + 170, py + 176)], C["mon"][1], dash="5 4")
    s.lines(60, py + 380, ["Users are matched by NAME across directories, never by user number.",
                           "The file manager will be able to switch directory."], 14.5, INK, gap=20)
    s.save("sintranx-disk")


# ---------------------------------------------------------------------------------------------
# Picture 4: what is planned (nothing of this is built)
# ---------------------------------------------------------------------------------------------
def planned():
    s = Svg(1200, 900)
    s.card("Planned: virtual machines and one debugger",
           "Nothing in the dashed boxes is built. Solid boxes exist today. "
           "Plans: plan-virtual-machines.md, analysis-debugger-dap.md.")

    def tag(x, y):
        s.pill(x, y, "PLANNED", 12, "#dc2626", "end", fill="#fef2f2")

    # Today strip
    y = 136
    s.text(40, y, "TODAY", 13, SUB, 800)
    s.rect(40, y + 12, 1120, 166, "#f8fafc", "#cbd5e1", r=14, sw=1.5)
    for i, (k, t) in enumerate([("nd100", "ND-100 programs"), ("nd500", "ND-500 programs"),
                                ("snx", ".snx programs"), ("kern", "sintranx app + kernel")]):
        fill, stroke, dark = C[k]
        bx = 58 + i * 274
        s.rect(bx, y + 24, 256, 42, fill, stroke if k != "kern" else None, r=10, sw=1.6)
        s.text(bx + 128, y + 51, t, 15.5, dark if k != "kern" else "#fbbf24", 800, "middle")

    # MCP: part of sintranx today, under the app
    fill, stroke, dark = C["door"]
    s.rect(740, y + 100, 402, 64, fill, stroke, r=10, sw=1.8)
    s.text(758, y + 126, "MCP server — part of sintranx, built", 15.5, dark, 800)
    s.text(758, y + 149, "every function the UI has; 127.0.0.1:5800", 13, INK)
    s.arrow([(1010, y + 98), (1010, y + 68)], stroke, both=True)
    s.pill(1000, y + 85, "controls all of sintranx", 12.5, stroke, "end")

    # VMs
    vy = 340
    s.rect(40, vy, 650, 520, "#ffffff", C["plan"][1], r=16, sw=2, dash="8 6")
    s.text(60, vy + 34, "Virtual ND machines", 21, INK, 800)
    tag(672, vy + 30)
    s.lines(60, vy + 62, ["Whole machines booted inside sintranx, each a machine object in the",
                          "same process, with a console window and terminal windows."], 14.5, INK, gap=20)
    vms = [("SINTRAN VM", "nd100", ["a full SINTRAN III", "booted on nd100x"]),
           ("SINTRAN VM", "nd100", ["another machine,", "its own CPU number"]),
           ("NDIX VM", "nd500", ["ND's Unix on nd500x;", "today it boots to login", "on plain nd500x"])]
    for i, (t, k, b) in enumerate(vms):
        fill, stroke, dark = C[k]
        bx = 60 + i * 206
        s.rect(bx, vy + 110, 192, 128, fill, stroke, r=12, sw=1.8, dash="6 4")
        s.text(bx + 14, vy + 138, t, 16.5, dark, 800)
        s.lines(bx + 14, vy + 164, b, 13.5, INK, gap=19)
    # cables and switch
    cy = vy + 300
    s.rect(60, cy, 300, 70, C["door"][0], C["door"][1], r=12, sw=1.8, dash="6 4")
    s.text(76, cy + 28, "Virtual cables", 16, C["door"][2], 800)
    s.text(76, cy + 52, "HDLC lines between VMs, for XMSG", 13.5, INK)
    s.rect(380, cy, 290, 70, C["door"][0], C["door"][1], r=12, sw=1.8, dash="6 4")
    s.text(396, cy + 28, "Virtual switches", 16, C["door"][2], 800)
    s.text(396, cy + 52, "ethernet, like Hyper-V switches", 13.5, INK)
    for bx in (156, 330, 548):
        s.arrow([(bx, vy + 240), (bx, cy - 4)], C["door"][1], sw=1.6, dash="5 4", head=False)
    s.rect(60, cy + 96, 610, 90, C["plan"][0], C["plan"][1], r=12, sw=1.8, dash="6 4")
    s.text(76, cy + 124, "VM manager window", 16, INK, 800)
    s.lines(76, cy + 148, ["One text file per VM defines it; the manager starts, stops", "and lists the machines."], 13.5, INK, gap=19)

    # Debugger
    dx = 720
    s.rect(dx, vy, 440, 520, "#ffffff", C["plan"][1], r=16, sw=2, dash="8 6")
    s.text(dx + 20, vy + 34, "One debugger", 21, INK, 800)
    tag(dx + 300, vy + 30)
    s.lines(dx + 20, vy + 62, ["One debug core in sintranx. Each running", "program is a thread in one DAP session;",
                               "stopping one leaves the rest running."], 14.5, INK, gap=20)
    fy = vy + 140
    s.rect(dx + 20, fy, 260, 62, C["desk"][0], C["desk"][1], r=10, sw=1.8, dash="6 4")
    s.text(dx + 150, fy + 26, "DAP", 16, C["desk"][2], 800, "middle")
    s.text(dx + 150, fy + 47, "VS Code, debug GUIs", 13, INK, 400, "middle")
    cy2 = fy + 110
    s.rect(dx + 20, cy2, 400, 70, C["kern"][0], None, r=12)
    s.text(dx + 220, cy2 + 30, "Debug core", 17, "#fbbf24", 800, "middle")
    s.text(dx + 220, cy2 + 53, "DAP first; MCP calls the same functions", 13, "#e2e8f0", 400, "middle")
    s.arrow([(dx + 150, fy + 64), (dx + 150, cy2 - 4)], C["desk"][1], dash="5 4")
    s.arrow([(dx + 400, y + 166), (dx + 400, cy2 - 4)], C["door"][1], dash="5 4", label="+ debug tools", lx=dx + 430, ly=fy + 36, lsize=12, lanchor="end")
    ty = cy2 + 120
    tg = [("nd100", "ND-100"), ("nd500", "ND-500"), (".snx" and "snx", ".snx"), ("mon", "kernel")]
    for i, (k, t) in enumerate(tg):
        fill, stroke, dark = C[k]
        bx = dx + 20 + i * 102
        s.rect(bx, ty, 94, 48, fill, stroke, r=10, sw=1.6, dash="6 4")
        s.text(bx + 47, ty + 29, t, 14.5, dark, 800, "middle")
        s.arrow([(dx + 220, cy2 + 72), (bx + 47, ty - 4)], "#64748b", sw=1.4, dash="4 4")
    s.lines(dx + 20, ty + 84, ["The kernel thread is only looked at,", "never paused."], 13.5, SUB, gap=19, italic=True)
    s.save("sintranx-planned")


if __name__ == "__main__":
    system()
    moncall()
    disk()
    planned()
