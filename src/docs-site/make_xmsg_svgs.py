#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
"""make_xmsg_svgs.py - draw the XMSG pictures of the docs site.

    python3 src/docs-site/make_xmsg_svgs.py <output folder>

Writes xmsg-architecture.svg, xmsg-message-life.svg, xmsg-ping-echo.svg and xmsg-chat-start.svg.
Every box and arrow states something the pages cite a source for; the sources are named in the
comments next to each drawing below. Colours: the RetroCore Labs diagram palette (Material 500
fills, 700 strokes, white text; amber with black text). Solid lines are built, dashed lines are
not built.
"""
import sys
from pathlib import Path
from xml.sax.saxutils import escape

FONT = "Lato, 'Segoe UI', 'Helvetica Neue', Arial, sans-serif"
MONO = "'DejaVu Sans Mono', Consolas, 'Courier New', monospace"

# name: (fill, stroke, text)
PAL = {
    "blue": ("#2196F3", "#1565C0", "#ffffff"),
    "teal": ("#009688", "#00695C", "#ffffff"),
    "green": ("#4CAF50", "#2E7D32", "#ffffff"),
    "amber": ("#FFA726", "#F57C00", "#000000"),
    "red": ("#F44336", "#C62828", "#ffffff"),
    "indigo": ("#3F51B5", "#283593", "#ffffff"),
    "purple": ("#9C27B0", "#7B1FA2", "#ffffff"),
    "magenta": ("#E91E63", "#AD1457", "#ffffff"),
    "grey": ("#607D8B", "#37474F", "#ffffff"),
}
INK = "#0f172a"
MUTED = "#475569"


def wrap(text, width):
    lines = []
    for para in text.split("\n"):
        line = ""
        for word in para.split(" "):
            if line and len(line) + 1 + len(word) > width:
                lines.append(line)
                line = word
            else:
                line = word if not line else line + " " + word
        lines.append(line)
    return lines


class Svg:
    def __init__(self, w, h):
        self.w, self.h = w, h
        self.items = []

    def text(self, x, y, s, size=14, weight=400, fill=INK, anchor="start", mono=False, italic=False, halo=False):
        style = (' font-style="italic"' if italic else "") + (' paint-order="stroke" stroke="#ffffff" stroke-width="5" stroke-linejoin="round"' if halo else "")
        self.items.append('<text x="%g" y="%g" font-family="%s" font-size="%g" font-weight="%d" fill="%s" '
                          'text-anchor="%s"%s>%s</text>' % (x, y, MONO if mono else FONT, size, weight, fill,
                                                            anchor, style, escape(s)))

    def lines(self, x, y, s, width, size=13, gap=17, **kw):
        for i, line in enumerate(wrap(s, width)):
            self.text(x, y + i * gap, line, size=size, **kw)
        return y + len(wrap(s, width)) * gap

    def rect(self, x, y, w, h, fill, stroke, rx=12, sw=2, dash=False, opacity=1.0):
        d = ' stroke-dasharray="8 6"' if dash else ""
        self.items.append('<rect x="%g" y="%g" width="%g" height="%g" rx="%g" fill="%s" stroke="%s" '
                          'stroke-width="%g" fill-opacity="%g"%s/>' % (x, y, w, h, rx, fill, stroke, sw, opacity, d))

    def box(self, x, y, w, h, colour, title, body="", dash=False, width_chars=None, tag=None):
        """A card: coloured title bar, white body with dark text."""
        fill, stroke, txt = PAL[colour]
        self.rect(x, y, w, h, "#ffffff", stroke, rx=10, sw=2, dash=dash)
        self.rect(x, y, w, 30, fill, stroke, rx=10, sw=0, opacity=0.35 if dash else 1.0)
        self.rect(x, y + 20, w, 10, fill, stroke, rx=0, sw=0, opacity=0.35 if dash else 1.0)
        self.text(x + 12, y + 21, title, size=14.5, weight=800, fill=INK if dash else txt)
        if tag:
            tf, ts, tt = PAL[tag[1]]
            tw = 9 + 7.2 * len(tag[0])
            self.rect(x + w - tw - 8, y + 6, tw, 18, tf, ts, rx=9, sw=1)
            self.text(x + w - 8 - tw / 2, y + 19, tag[0], size=11, weight=800, fill=tt, anchor="middle")
        if body:
            self.lines(x + 12, y + 50, body, width_chars or int((w - 24) / 7.0), size=13)

    def arrow(self, x1, y1, x2, y2, colour="grey", dash=False, label=None, lx=None, ly=None, both=False,
              anchor="middle"):
        stroke = PAL[colour][1]
        d = ' stroke-dasharray="8 6"' if dash else ""
        start = ' marker-start="url(#a_%s)"' % colour if both else ""
        self.items.append('<line x1="%g" y1="%g" x2="%g" y2="%g" stroke="%s" stroke-width="2.4"%s '
                          'marker-end="url(#a_%s)"%s/>' % (x1, y1, x2, y2, stroke, d, colour, start))
        if label:
            self.text(lx if lx is not None else (x1 + x2) / 2, ly if ly is not None else (y1 + y2) / 2 - 6,
                      label, size=12.5, weight=700, fill=stroke, anchor=anchor, halo=True)

    def save(self, path, title, subtitle):
        defs = "".join(
            '<marker id="a_%s" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" '
            'orient="auto-start-reverse"><path d="M0 0 L10 5 L0 10 z" fill="%s"/></marker>' % (k, v[1])
            for k, v in PAL.items())
        head = ['<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" viewBox="0 0 %d %d" '
                'role="img" aria-label="%s">' % (self.w, self.h, self.w, self.h, escape(title)),
                "<title>%s</title>" % escape(title), "<defs>%s</defs>" % defs,
                '<rect x="2" y="2" width="%d" height="%d" rx="22" fill="#ffffff" stroke="#cbd5e1" '
                'stroke-width="2"/>' % (self.w - 4, self.h - 4)]
        head.append('<text x="36" y="52" font-family="%s" font-size="27" font-weight="800" fill="%s">%s</text>'
                    % (FONT, INK, escape(title)))
        head.append('<text x="36" y="80" font-family="%s" font-size="15" fill="%s">%s</text>'
                    % (FONT, MUTED, escape(subtitle)))
        Path(path).write_text("\n".join(head + self.items + ["</svg>"]) + "\n", encoding="utf-8")


def legend(s, x, y):
    s.rect(x, y, 14, 14, "#ffffff", PAL["grey"][1], rx=3)
    s.text(x + 22, y + 12, "solid: built and run in sintranx", size=12.5, fill=MUTED)
    s.rect(x + 250, y, 14, 14, "#ffffff", PAL["grey"][1], rx=3, dash=True)
    s.text(x + 272, y + 12, "dashed: not built (or not connected) yet", size=12.5, fill=MUTED)


def architecture(out):
    # Sources: src/docs/plan-xmsg.md sections 1, 3, 3a, 5a, 7 (doors, XROUT task, kernel thread);
    # ndmonlib include/ndmon/mon_xmsg.h (128 ports, 256 messages, 2500 bytes);
    # ndmonlib src/support/mon_xrout.c (XSLET to an unknown name built); commit 25cd6f8
    # (system number setting, default 900, hashed magic carved from MFRCV);
    # src/docs/analysis-snx-door.md (the .snx door is a call record);
    # RetroIO src/RetroIO.Protocols.Xmsg.* (kernel, XROUT, HDLC framing, Ethernet ND link layer).
    s = Svg(1440, 1060)
    # Row 1: programs
    s.text(36, 122, "PROGRAMS", size=13, weight=800, fill=MUTED)
    cols = [(36, "ND-100 program", ":PROG / :BPUN on the nd100x CPU, one CPU per run. NOTIS-DS, CHAT, CHAT-MON, the XMSG probes"),
            (386, "ND-500 program", ":DOM on the nd500x CPU, one machine per run. The ND-500 chat builds (OCHAT, OCHATSV ...)"),
            (736, ".snx program", "WebAssembly with the .snx sections, run by libwasmvm inside sintranx"),
            (1086, "Native tool", "C code inside sintranx itself (subsys/native), e.g. a future chat window")]
    for x, t, b in cols:
        s.box(x, 134, 318, 110, "blue", t, b)
    # Row 2: doors
    s.text(36, 282, "DOORS", size=13, weight=800, fill=MUTED)
    doors = [(36, "MON 200B", "T = function + option bits, A D X parameters, status back in T. Answers the cases measured on lane 2; any other case stops the program by name", False, ("BUILT", "green")),
             (386, "MON 512B / 513B", "The ND-500 calls that re-issue 200B for its shadow task. Today they stop by name: being routed to the same core", True, ("IN WORK", "amber")),
             (736, ".snx call record", "One address: a record with the call number and its arguments. Monitor calls go through it; XMSG through it is not built", True, ("NOT BUILT", "red")),
             (1086, "Kernel-thread call", "Native code reaches the same tables through the same door, on the kernel thread (plan-native-apps)", True, ("PLANNED", "grey"))]
    for x, t, b, dash, tag in doors:
        s.box(x, 294, 318, 128, "amber", t, b, dash=dash, tag=tag)
        s.arrow(x + 290, 246, x + 290, 292, "blue", dash=dash)
        s.arrow(x + 290, 424, x + 290, 468, "amber", dash=dash)
    # Row 3: the kernel thread
    fill, stroke, _ = PAL["teal"]
    s.rect(24, 470, 1392, 330, "#e0f2f1", stroke, rx=18, sw=2.5)
    s.text(44, 500, "sintranx kernel thread - every monitor call runs here (sx_kernel_call), one at a time",
           size=18, weight=800, fill="#004d40")
    s.text(44, 524, "ndmonlib's records (MonSystem, MonSession, MonProgram) belong to this one thread. A call that "
           "must wait (XFRCV with XFWTF) waits on the program's own thread, never here.", size=13.5, fill=INK)
    s.box(44, 546, 540, 236, "teal", "XMSG core - ndmonlib mon_xmsg.c",
          "Tasks: one per program (its session's background program today); an RT program will need its own.\n"
          "Ports: up to 128 (XFOPN, XFCLS).\n"
          "Messages: up to 256 buffers, the largest 2500 bytes (XFGET, XFWRI, XFREA, XFREL).\n"
          "Queues: XFSND puts a message on a port, XFRCV takes it off. A task is disconnected when its "
          "program is back at the @ prompt.", width_chars=74)
    s.box(644, 546, 360, 236, "teal", "XROUT - its own task (mon_xrout.c)",
          "The name and routing service. Programs reach it only by letters: XFSND with XFROU.\n"
          "Built: XSLET to a name nobody holds is answered XRUNN, as lane 2 answers.\n"
          "Not built: XSNAM (give a port a name), so the name table is empty.", width_chars=50)
    s.box(1024, 546, 372, 236, "amber", "Magic numbers - a port's address",
          "32 bits: A = the system number, D = port << 7 | a random part 1..126.\n"
          "System number: 900, a named setting in SINTRANX/settings/XMSG.json (lane 2 is 100).\n"
          "XFRCV gives the sender as 16 bits: (system << 11) XOR the low word - carved from the "
          "XMSG kernel L03.", width_chars=49)
    s.arrow(586, 640, 642, 640, "teal", both=True)
    s.text(614, 628, "letters", size=11.5, weight=700, fill=stroke, anchor="middle")
    # Row 4: network
    s.text(36, 838, "NETWORK - XMSG between machines", size=13, weight=800, fill=MUTED)
    s.box(36, 850, 400, 150, "indigo", "ndmonlib network layer",
          "XMSG frames to and from other machines over serial, HDLC and TCP. ndmonlib's plan steps 7 and 8: "
          "one machine first.", dash=True, tag=("NOT BUILT", "red"))
    s.arrow(400, 802, 400, 848, "indigo", dash=True)
    s.box(486, 850, 440, 150, "teal", "RetroIO - the C# XMSG",
          "RetroIO.Protocols.Xmsg.*: a kernel with the 48 functions accounted for, XROUT, HDLC framing "
          "(FCS-16), the Ethernet ND link layer over TCP or UDP, servers and chat. Runs today; not "
          "connected to sintranx.", tag=("SEPARATE", "grey"))
    s.box(976, 850, 420, 150, "magenta", "Real ND machines and lane 2",
          "SINTRAN III with the XMSG kernel and XROUT on an ND-100 HDLC line or COSMOS Ethernet. Lane 2 "
          "is SINTRAN III VSX/500 L on nd100x, the reference every answer is measured on.")
    s.arrow(438, 925, 484, 925, "indigo", dash=True, both=True)
    s.arrow(928, 925, 974, 925, "purple", both=True)
    s.text(951, 948, "HDLC,", size=11.5, weight=700, fill=PAL["purple"][1], anchor="middle")
    s.text(951, 963, "Ethernet", size=11.5, weight=700, fill=PAL["purple"][1], anchor="middle")
    legend(s, 36, 1024)
    s.save(Path(out) / "xmsg-architecture.svg", "XMSG in sintranx - who talks to whom",
           "Four kinds of programs, their doors, one XMSG core on the kernel thread, and where the network will attach.")


def lifeline_sheet(w, h, title, subtitle, actors, top=120):
    s = Svg(w, h)
    xs = []
    for i, (name, sub, colour) in enumerate(actors):
        x = 150 + i * ((w - 300) / (len(actors) - 1)) if len(actors) > 1 else w / 2
        xs.append(x)
        fill, stroke, txt = PAL[colour]
        s.rect(x - 105, top, 210, 54, fill, stroke, rx=10)
        s.text(x, top + 23, name, size=15, weight=800, fill=txt, anchor="middle")
        s.text(x, top + 42, sub, size=11.5, fill=txt, anchor="middle")
        s.items.append('<line x1="%g" y1="%g" x2="%g" y2="%g" stroke="%s" stroke-width="2" stroke-dasharray="3 5"/>'
                       % (x, top + 56, x, h - 60, stroke))
    return s, xs


def step(s, xs, y, a, b, label, colour="grey", dash=False, note=None):
    x1, x2 = xs[a], xs[b]
    if a == b:
        # the loop opens towards the middle of the sheet, so the label never runs off the edge
        left = x1 > s.w / 2
        sign = -1 if left else 1
        s.items.append('<path d="M%g %g h%g v22 h%g" fill="none" stroke="%s" stroke-width="2.2"%s '
                       'marker-end="url(#a_%s)"/>' % (x1 + 4 * sign, y, 40 * sign, -36 * sign, PAL[colour][1],
                                                       ' stroke-dasharray="8 6"' if dash else "", colour))
        s.text(x1 + 52 * sign, y + 15, label, size=12.5, weight=700, fill=PAL[colour][1],
               anchor="end" if left else "start", halo=True)
    else:
        off = 6 if x2 > x1 else -6
        s.arrow(x1 + off, y, x2 - off, y, colour, dash=dash, label=label, lx=(x1 + x2) / 2, ly=y - 7)
    if note:
        s.text(min(x1, x2) + abs(x2 - x1) / 2, y + 17, note, size=11.5, fill=MUTED, anchor="middle", mono=True)


def message_life(out):
    # Sources: plan-xmsg.md sections 1-2 and 3a; the measured answers in ndmonlib's 200B YAML
    # (XFGET 161610B, XFSND T 1, XFRCV T 1 A hashed D id X length, XFREL T 1).
    s, xs = lifeline_sheet(1300, 760, "The life of one message",
                           "Two programs on one sintranx, every step a MON 200B function the door answers today.",
                           [("Sender", "a program", "blue"), ("XMSG core", "kernel thread", "teal"),
                            ("Receiver", "a program", "blue")])
    y = 220
    rows = [(2, 1, "XFOPN - open a port", "T 12B  ->  T 1, A = port number", "green"),
            (2, 1, "XFRCV - anything for me?", "T 15B, A port  ->  T 0: nothing yet", "green"),
            (0, 1, "XFOPN - open a port", "T 12B  ->  T 1, A = port", "green"),
            (0, 1, "XFGET - take a buffer", "T 2, A bytes  ->  T 1, A = message id", "green"),
            (0, 1, "XFWRI - write bytes into it", "T 7, A buffer, D bytes, X offset  ->  T 1", "green"),
            (0, 1, "XFSND - send to the receiver's magic number", "T 14B, AD magic, X own port  ->  T 1", "green"),
            (1, 1, "queued on the receiver's port", None, "teal"),
            (2, 1, "XFRCV - take it off the port", "T 15B  ->  T 1, A sender (hashed), D id, X length", "green"),
            (2, 1, "XFREA - read the bytes", "T 6, A buffer, D bytes, X offset  ->  T 1", "green"),
            (2, 1, "XFREL - give the buffer back", "T 3, A id  ->  T 1", "green")]
    for a, b, label, note, colour in rows:
        step(s, xs, y, a, b, label, colour, note=note)
        y += 52
    s.text(36, 735, "The receiver may also send the same buffer back instead of releasing it. Registers in octal "
           "with a B suffix, as the ND tools print them.", size=12.5, fill=MUTED)
    s.save(Path(out) / "xmsg-message-life.svg", "The life of one message",
           "Two programs on one sintranx, every step a MON 200B function the door answers today.")


def ping_echo(out):
    # Sources: ndchat src/tests/README.md (the agreed spec) and src/tests/XECHO.PLNC, XPING.PLNC;
    # plan-xmsg.md section 5 (XMPOPNM = open + XROUT XSNAM; XMPBLET makes no call) and 3a (XSNAM
    # not built). This is the design; it has not run end to end in sintranx yet.
    s, xs = lifeline_sheet(1400, 900, "Ping and echo - XPING and XECHO",
                           "The smallest client and server. The first ping finds the server by name through XROUT; "
                           "the later ones go straight to its magic number.",
                           [("XPING", "client", "blue"), ("XMSG core", "kernel thread", "teal"),
                            ("XROUT", "name service", "teal"), ("XECHO", "server", "blue")])
    y = 222
    rows = [(3, 1, "XMPOPNM: open a port ...", None, "grey", False),
            (1, 2, "... and name it XECHO (letter XSNAM)", "not built: XSNAM", "red", True),
            (3, 1, "XMPFRCV - wait for a message", None, "grey", False),
            (0, 1, "XMPFOPN - open a port", None, "grey", False),
            (0, 1, "XMPFGET + XMPFWRI - letter 'PING 1' to the name XECHO", "XMPBLET builds the letter, no call", "grey", False),
            (0, 2, "XMPROUT - the letter goes to XROUT", None, "grey", False),
            (2, 3, "XROUT finds XECHO and forwards it (type XMROU)", "needs the name table", "red", True),
            (3, 3, "XMPFREA, XMPFMST: read it, note the sender", None, "grey", False),
            (3, 0, "XMPSEND 'PONG 1' to the sender's magic number", None, "grey", False),
            (0, 0, "XMPFRCV, XMPFREA, XMPFMST: now it knows XECHO's magic", None, "grey", False),
            (0, 3, "XMPSEND 'PING 2', 'PING 3' straight to XECHO", None, "grey", False),
            (3, 0, "'PONG 2', 'PONG 3' back the same way", None, "grey", False),
            (0, 1, "XMPFCLS - close the port; XPING DONE", None, "grey", False)]
    for a, b, label, note, colour, dash in rows:
        step(s, xs, y, a, b, label, colour, dash=dash, note=note)
        y += 48 if a != b else 56
    s.text(36, 872, "Routine names are the XMP library's (the PLANC programs use it). Red dashed: the part sintranx "
           "does not do yet, so this exchange does not run end to end today.", size=12.5, fill=MUTED)
    s.save(Path(out) / "xmsg-ping-echo.svg", "Ping and echo - XPING and XECHO",
           "The smallest client and server. The first ping finds the server by name through XROUT; "
           "the later ones go straight to its magic number.")


def chat_start(out):
    # Source: ndchat src/docs/XMP-ROUTINE-CALLS.md, the MON-LOG of the real CHAT:PROG (ND-100,
    # real PLANC-100 build) in sintranx, 2026-12-05: calls 1, 59, 60, 61, 62 with their registers.
    s, xs = lifeline_sheet(1300, 640, "Chat client start-up - measured",
                           "The real CHAT:PROG run in sintranx with --mon-log: its first five XMSG calls, registers "
                           "as logged (octal).",
                           [("CHAT:PROG", "ND-100 client", "blue"), ("MON 200B door", "ndmonlib", "amber"),
                            ("XMSG core", "kernel thread", "teal")])
    y = 222
    rows = [("1  XFOPN  T 12B", "A out 1: port 1, T 1"),
            ("59  XFGET  A 310B (200 bytes)", "A out 161610B: the message id, T 1"),
            ("60  XFWRI  D 14B at X 0", "12 bytes: the letter header, name *CHAT"),
            ("61  XFWRI  D 30B at X 14B", "24 bytes: the letter text"),
            ("62  XFSCM  A 161610B, D 1", "set current message - the run stopped here on 2026-12-05")]
    for label, note in rows:
        step(s, xs, y, 0, 1, label, "green", note=None)
        step(s, xs, y + 4, 1, 2, "", "teal")
        s.text(xs[2] - 12, y + 24, note, size=12, fill=MUTED, anchor="end", mono=True)
        y += 70
    s.text(36, 612, "What comes after XFSCM is not measured yet. "
           "Numbers before each call are the MON-LOG call numbers.", size=12.5, fill=MUTED)
    s.save(Path(out) / "xmsg-chat-start.svg", "Chat client start-up - measured",
           "The real CHAT:PROG run in sintranx with --mon-log: its first five XMSG calls, registers as logged (octal).")


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    architecture(out)
    message_life(out)
    ping_echo(out)
    chat_start(out)
    print("make_xmsg_svgs: 4 pictures -> %s" % out)


if __name__ == "__main__":
    main()
