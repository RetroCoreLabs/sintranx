#!/bin/bash
# build-snx-apps.sh - builds the .snx programs of this folder (C, no C library) with wasi-sdk:
#
#   WASI_SDK=<wasi-sdk folder> src/snx-apps/build-snx-apps.sh OUT-DIR
#
# Each NAME.c becomes OUT-DIR/<PROGRAM>.SNX (xmsg-systems.c -> XMSG-SYSTEMS.SNX): a WebAssembly
# module that imports only snx.mon_call and exports _start and "memory", with the sintranx custom
# sections snx.version (format version 1) and snx.name (program, language C, compiler) right after
# the 8-byte header (libwasmvm src/docs/snx-format.md B.1, B.2; the same layout as nd-lang
# tools/snx/add-snx-sections.py writes). Without WASI_SDK the script says so and exits 77.
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
set -euo pipefail
OUT=${1:?usage: build-snx-apps.sh OUT-DIR}
if [ -z "${WASI_SDK:-}" ] || [ ! -x "$WASI_SDK/bin/clang" ]; then
    echo "build-snx-apps.sh: WASI_SDK must name the wasi-sdk folder (with bin/clang)" >&2
    exit 77
fi
HERE=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$OUT"
compiler="clang $("$WASI_SDK/bin/clang" --version | head -1 | sed 's/.*version \([0-9.]*\).*/\1/') (wasi-sdk)"
for src in "$HERE"/*.c; do
    base=$(basename "$src" .c)
    program=$(echo "$base" | tr 'a-z' 'A-Z')
    out="$OUT/$program.SNX"
    "$WASI_SDK/bin/clang" --target=wasm32 -O2 -nostdlib -ffreestanding -Wall -Wextra -Werror \
        -Wl,--no-entry -o "$out" "$src"
    python3 - "$out" "$program" C "$compiler" <<'PY'
import sys
def leb(v):
    out = bytearray()
    while True:
        b = v & 0x7F
        v >>= 7
        out.append(b | 0x80 if v else b)
        if not v:
            return bytes(out)
def name(t):
    r = t.encode("utf-8")
    return leb(len(r)) + r
def custom(n, payload):
    body = name(n) + payload
    return b"\0" + leb(len(body)) + body
path, program, language, compiler = sys.argv[1:5]
data = open(path, "rb").read()
assert data[:8] == b"\0asm\x01\0\0\0", "not a WebAssembly module"
sections = custom("snx.version", leb(1)) + custom("snx.name", name(program) + name(language) + name(compiler))
open(path, "wb").write(data[:8] + sections + data[8:])
PY
    echo "$out"
done
