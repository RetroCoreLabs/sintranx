#!/usr/bin/env bash
# build-doms.sh - make the ND-500 test programs of this folder again, with no Norsk Data code:
# TRAP2.DOM (TRAP2.PLNC compiled by nd-lang's planc, with PLANCRT.s in place of PLANC-LIB),
# WINDOW.DOM and KEY.DOM (assembly of this folder). Each .DOM is written beside its source.
#
#   src/tests/data/build-doms.sh <planc> <ndlink>
#
#   <planc>   nd-lang's PLANC compiler (built from the nd-lang repository: target planc_driver)
#   <ndlink>  nd-lang's linker (target ndlink)
#   nd500-as  the ND-500 assembler of the pcc-nd500 repository, found on PATH
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
set -eu
if [ $# -ne 2 ]; then
    echo "usage: $0 <planc> <ndlink>" >&2
    exit 2
fi
planc="$1"
ndlink="$2"
here="$(cd "$(dirname "$0")" && pwd)"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

# nd500-as waits on standard input in some builds: give it none
"$planc" "$here/TRAP2.PLNC" -o "$work/TRAP2.s"
nd500-as -o "$work/TRAP2.o" "$work/TRAP2.s" < /dev/null
nd500-as -o "$work/PLANCRT.o" "$here/PLANCRT.s" < /dev/null
"$ndlink" --compress -o "$here/TRAP2.DOM" "$work/TRAP2.o" "$work/PLANCRT.o"

for f in WINDOW KEY; do
    nd500-as -o "$work/$f.o" "$here/$f.s" < /dev/null
    "$ndlink" --compress -o "$here/$f.DOM" "$work/$f.o"
done
md5sum "$here/TRAP2.DOM" "$here/WINDOW.DOM" "$here/KEY.DOM"
