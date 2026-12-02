#!/usr/bin/env bash
# build.sh - build the ND libraries and the shared test with the real compilers, and run the test.
#
#   src/gfx/nd/build.sh <nd-lang checkout> <work folder>
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
# Uses nd-lang's tools/oracle scripts (their READMEs name what they need): the real PLANC-100 F,
# BRF-LINKER C01 and PLANC-1BANK in SINTRAN III booted on nd100x, and the real PLANC-500 G, ND
# Linker B01 and PLANC-LIB in the nd500x shell. Results in the work folder: 100/SXGFX.BRF,
# 500/SXGFX.NRF, nd100.txt and nd500.txt (what GFXTEST printed).
set -eu
ndlang="$(cd "$1" && pwd)"
here="$(cd "$(dirname "$0")" && pwd)"
mkdir -p "$2"
work="$(cd "$2" && pwd)"
mkdir -p "$work/src"
oracle="$ndlang/tools/oracle"
ND500X="${ND500X:-$HOME/repos/nd500x/build/bin/nd500x}"
prog="${GFX_PROGRAM:-GFXTEST}"
for f in SXGFX "$prog"; do
    # the import file in the place of its $INCLUDE: the ND-500 script takes one source only
    sed -e "/^\$INCLUDE SXGFX:IMPT/{r $here/SXGFX.IMPT" -e 'd}' "$here/$f.PLNC" > "$work/src/$f.PLNC"
done

# ND-100: two modules, each its own BRF, linked and run
ORACLE_NO_RUN="${GFX_NO_RUN:-0}" "$oracle/planc100-oracle.sh" \
    "$work/src/$prog.PLNC+$work/src/SXGFX.PLNC" "$work/100" < /dev/null || true
# every object must come from a compile with no message at all
clean() {
    cat "$1/diagnostics.txt"
    if grep -q -F '***' "$1/diagnostics.txt" || ! grep -q ' 0 DIAGNOSTICS' "$1/diagnostics.txt"; then
        echo "build: $1: the compile was not clean" >&2
        exit 1
    fi
}
clean "$work/100"

# ND-500: each its own NRF (a module alone does not link: only the object is wanted), then both
# to one domain with the real linker
for f in SXGFX "$prog"; do
    "$oracle/planc500-oracle.sh" "$work/src/$f.PLNC" "$work/500-$f" < /dev/null || true
    clean "$work/500-$f"
done
mkdir -p "$work/500"
cp "$work/500-SXGFX/SXGFX.NRF" "$work/500/"
"$oracle/link-nrf.sh" "$work/500/$prog.DOM" "$work/500-$prog/$prog.NRF" "$work/500/SXGFX.NRF" \
    < /dev/null
if [ "${GFX_NO_RUN:-0}" = 1 ]; then
    exit 0
fi
root="$work/root500"
mkdir -p "$root/GUEST" "$root/SYSTEM"
cp "$ndlang/tools/sintran-users.json" "$root/USERS.JSON"
cp "$work/500/$prog.DOM" "$root/GUEST/"
printf '%s\n' "$prog" | timeout 120 "$ND500X" --monitor --user GUEST --sintran-root "$root" \
    2> "$work/500/run.err" | tr -d '\r' > "$work/500/run.log"
awk -v name="$prog" '$0 ~ "^-- " name " placed" { on = 1; next }
    /^-- program exited/ { on = 0 } on' "$work/500/run.log" | sed '/^ *$/d' > "$work/nd500.txt"
tr -d '\r' < "$work/100/output.txt" | sed '/^ *$/d' > "$work/nd100.txt"
wc -l "$work/nd100.txt" "$work/nd500.txt"
cmp "$work/nd100.txt" "$work/nd500.txt"
