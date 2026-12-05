#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
"""gen_xmsg_api.py - write the XMSG API reference page from ndmonlib, never by hand.

    python3 src/docs-site/gen_xmsg_api.py <ndmonlib folder> <output .md>

Reads, from the ndmonlib checkout sintranx pins (src/external/ndmonlib):

  - metadata/calls/200B_XMSGFunction.yaml, 512B_XMSGCallA.yaml, 513B_XMSGCallB.yaml:
    the calling form (registers in and out), the return form, every measured case with its
    evidence, the verified and unverified claims, the sources and the change log;
  - src/handlers/mon_200B_XMSGFunction.c: the 48 function names (xf_names) and which function
    numbers the ND-100 door answers (every `fn == <n>u` test in it);
  - include/ndmon/mon_xmsg.h: option bits, message types and error codes with their comments.

Nothing in the page is typed here: a fact that is not in those files is not on the page.
"""
import re
import subprocess
import sys
from pathlib import Path

import yaml

REPO_URL = "https://github.com/RetroCoreLabs/ndmonlib"


def octal16(value):
    """A 16-bit value the way ND tools print it: octal with a B suffix."""
    return "%06oB" % (value & 0xFFFF)


def cell(text):
    """Text that is safe inside one Markdown table cell."""
    return str(text).replace("|", "\\|").replace("\n", " ").strip()


def pinned_commit(ndmonlib):
    try:
        out = subprocess.run(["git", "-C", str(ndmonlib), "rev-parse", "HEAD"],
                             capture_output=True, text=True, check=True)
        return out.stdout.strip()
    except (OSError, subprocess.CalledProcessError):
        return ""


def function_names(handler_text):
    m = re.search(r"xf_names\[\d+\]\s*=\s*\{(.*?)\};", handler_text, re.S)
    if not m:
        sys.exit("gen_xmsg_api: xf_names not found in the 200B handler")
    return re.findall(r'"(XF[A-Z0-9]+)"', m.group(1))


def door_numbers(handler_text):
    return sorted({int(n) for n in re.findall(r"\bfn == (\d+)u", handler_text)})


def header_tables(header_text):
    options = []
    for m in re.finditer(r"#define MON_XF_OPT_\w+\s+\(1u << (\d+)\)\s*/\*\s*(.*?)\s*\*/", header_text):
        options.append((int(m.group(1)), m.group(2)))
    types = []
    m = re.search(r"enum \{ (MON_XM_[^}]*)\}", header_text)
    if m:
        for name, value in re.findall(r"MON_XM_(\w+) = (\d+)", m.group(1)):
            types.append(("XM" + name, int(value)))
    errors = []
    for m in re.finditer(r"MON_XE_(\w+) = (-\d+),?\s*/\*\s*(.*?)\s*\*/", header_text):
        errors.append(("XE" + m.group(1), int(m.group(2)), m.group(3)))
    return options, types, errors


def mentions(name, texts):
    pattern = re.compile(r"\b" + re.escape(name) + r"\b")
    return [t for t in texts if pattern.search(t)]


def write_calling(out, call, title):
    calling = (call.get("calling") or {}).get("nd100") or (call.get("calling") or {}).get("nd500")
    out.append("### " + title + "\n")
    if not calling:
        out.append("The YAML holds no calling form for this call.\n")
        return
    params = calling.get("params") or []
    if params:
        out.append("| In | Where | Kind | Source |")
        out.append("|---|---|---|---|")
        for p in params:
            where = p.get("loc", "")
            if p.get("regs"):
                where += " " + " ".join(p["regs"])
            src = p.get("source") or {}
            out.append("| %s | %s | %s | %s |" % (cell(p.get("name", "")), cell(where), cell(p.get("kind", "")),
                                                  cell(src.get("note", src.get("doc", "")))))
        out.append("")
    results = calling.get("result") or []
    if results:
        out.append("| Out | Register | Source |")
        out.append("|---|---|---|")
        for r in results:
            src = r.get("source") or {}
            out.append("| %s | %s | %s |" % (cell(r.get("name", "")), cell(r.get("reg", "")),
                                             cell(src.get("note", ""))))
        out.append("")
    ret = calling.get("return") or {}
    if ret:
        src = ret.get("source") or {}
        out.append("**Return:** `%s`. %s\n" % (ret.get("form", ""), cell(src.get("note", ""))))


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    ndmonlib = Path(sys.argv[1])
    target = Path(sys.argv[2])
    handler_path = "src/handlers/mon_200B_XMSGFunction.c"
    header_path = "include/ndmon/mon_xmsg.h"
    handler = (ndmonlib / handler_path).read_text(encoding="utf-8")
    header = (ndmonlib / header_path).read_text(encoding="utf-8")
    call = yaml.safe_load((ndmonlib / "metadata/calls/200B_XMSGFunction.yaml").read_text(encoding="utf-8"))
    names = function_names(handler)
    door = door_numbers(handler)
    options, types, errors = header_tables(header)
    commit = pinned_commit(ndmonlib)
    ref = commit if commit else "main"

    def src_link(path):
        return "[`%s`](%s/blob/%s/%s)" % (path, REPO_URL, ref, path)

    nd100 = (call.get("calling") or {}).get("nd100") or {}
    measured = nd100.get("measured") or []
    emulation = call.get("emulation") or {}
    verified = emulation.get("verified") or []
    unverified = emulation.get("unverified") or []
    measured_texts = [m.get("what", "") for m in measured]
    verified_texts = [v.get("claim", "") for v in verified]

    out = []
    out.append("<!-- nav: 5 -->")
    out.append("<!-- generated by src/docs-site/gen_xmsg_api.py from ndmonlib; edit the YAML or the "
               "handler there and rebuild the site -->")
    out.append("# MON 200B - the XMSG API reference\n")
    out.append("Every page section below is read from ndmonlib, the C library that answers SINTRAN III "
               "monitor calls for sintranx" + (" (pinned commit `%s`)" % commit[:7] if commit else "") + ":\n")
    out.append("- the call description %s (the same file as NDInsight's `Developer/MON/calls/` copy);"
               % src_link("metadata/calls/200B_XMSGFunction.yaml"))
    out.append("- the ND-100 door %s - the function names and which ones it answers;" % src_link(handler_path))
    out.append("- the constants %s.\n" % src_link(header_path))
    out.append("**How to read the state column.** *Answered* means the door has code for that function "
               "number; the exact cases it answers are the measured ones listed with it, each measured on "
               "lane 2 (the real SINTRAN III VSX/500 L with XMSG, run on the nd100x emulator). Any other case "
               "of that function, and every function marked *stops by name*, halts the program with a message "
               "that names the function: ndmonlib never returns an answer it has not measured.\n")
    out.append("## How a program calls it\n")
    out.append(str(call.get("description", "")).strip() + "\n")
    out.append("On the ND-100: `MON 200` with the function number in the low byte of T and option bits in "
               "its high byte; parameters in A, D and X. The status comes back in T: above 0 done, 0 not "
               "finished, below 0 an XE error. ND-500 programs reach the same functions through MON 512B and "
               "513B (below).\n")
    write_calling(out, call, "Registers (ND-100)")

    out.append("## Every function\n")
    out.append("| No. (dec) | T (octal) | Function | State in the ND-100 door | Measured cases | Verified claims |")
    out.append("|---|---|---|---|---|---|")
    for number, name in enumerate(names):
        state = "answered" if number in door else "stops by name"
        nm = len(mentions(name, measured_texts))
        nv = len(mentions(name, verified_texts))
        anchor = name.lower()
        link = "[%s](#%s)" % (name, anchor) if (nm or nv) else name
        out.append("| %d | %oB | %s | %s | %s | %s |" % (number, number, link, state, nm or "", nv or ""))
    out.append("")

    out.append("## Option bits\n")
    out.append("The high byte of T. One bit can have several names; the function decides which one it is.\n")
    out.append("| Bit | Mask (octal) | Meaning |")
    out.append("|---|---|---|")
    for bit, text in options:
        out.append("| %d | %s | %s |" % (bit, octal16(1 << bit), cell(text)))
    out.append("")
    out.append("## Message types\n")
    out.append("What XFRCV gives in T for a received message.\n")
    out.append("| Type | Value |")
    out.append("|---|---|")
    for name, value in types:
        out.append("| %s | %d |" % (name, value))
    out.append("")
    out.append("## Error codes\n")
    out.append("Returned in T as a negative number; the octal column is the 16-bit word a program sees.\n")
    out.append("| Code | Decimal | T (octal) | Meaning |")
    out.append("|---|---|---|---|")
    for name, value, text in errors:
        out.append("| %s | %d | %s | %s |" % (name, value, octal16(value), cell(text)))
    out.append("")

    out.append("## Function by function\n")
    out.append("Only functions with at least one measured case or verified claim are listed here.\n")
    for number, name in enumerate(names):
        m_hits = [m for m in measured if re.search(r"\b" + name + r"\b", m.get("what", ""))]
        v_hits = [v for v in verified if re.search(r"\b" + name + r"\b", v.get("claim", ""))]
        if not m_hits and not v_hits:
            continue
        out.append("### %s\n" % name)
        out.append("Function %d (T %oB). Door: %s.\n" % (number, number,
                                                         "answered" if number in door else "stops by name"))
        for m in m_hits:
            out.append("- **Measured:** %s  " % cell(m.get("what", "")))
            out.append("  *Evidence:* %s" % cell(m.get("evidence", "")))
        for v in v_hits:
            out.append("- **Verified:** %s  " % cell(v.get("claim", "")))
            out.append("  *Evidence:* %s" % cell(v.get("evidence", "")))
        out.append("")

    out.append("## What the door does today, in ndmonlib's words\n")
    out.append("> " + cell(emulation.get("note", "")) + "\n")
    if unverified:
        out.append("## Not measured yet\n")
        for u in unverified:
            out.append("- " + cell(u))
        out.append("")

    for yaml_name, title in (("512B_XMSGCallA.yaml", "MON 512B - the ND-500 door (A)"),
                             ("513B_XMSGCallB.yaml", "MON 513B - the ND-500 door (B)")):
        path = ndmonlib / "metadata/calls" / yaml_name
        if not path.exists():
            print("gen_xmsg_api: %s not in this ndmonlib, section left out" % yaml_name, file=sys.stderr)
            continue
        other = yaml.safe_load(path.read_text(encoding="utf-8"))
        out.append("## " + title + "\n")
        out.append(cell(other.get("description", "")) + "\n")
        out.append("Source: %s.\n" % src_link("metadata/calls/" + yaml_name))
        write_calling(out, other, "Calling form")
        emu = other.get("emulation") or {}
        if emu.get("status"):
            out.append("**Emulation:** %s. %s\n" % (emu.get("status"), cell(emu.get("note", ""))))
        else:
            out.append("**Emulation:** the YAML records no emulation state; ndmonlib has no handler "
                       "that routes this call to the XMSG core yet.\n")

    sources = emulation.get("sources") or []
    if sources:
        out.append("## Sources the YAML cites\n")
        for s in sources:
            out.append("- %s - %s" % (cell(s.get("doc", "")), cell(s.get("note", ""))))
        out.append("")
    changes = call.get("changes") or []
    if changes:
        out.append("## Change log of the call description\n")
        out.append("| Date | What changed | Why |")
        out.append("|---|---|---|")
        for c in changes:
            out.append("| %s | %s | %s |" % (cell(c.get("date", "")), cell(c.get("new", "")), cell(c.get("why", ""))))
        out.append("")

    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text("\n".join(out) + "\n", encoding="utf-8")
    print("gen_xmsg_api: %d functions, %d answered, %d measured cases, %d verified claims -> %s"
          % (len(names), len(door), len(measured), len(verified), target))


if __name__ == "__main__":
    main()
