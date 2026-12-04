#!/bin/bash
# make-test-snx.sh - makes the hand-made .snx test modules of this folder from their .wat source
# (written here too): wat2wasm of wabt, then the snx.version section (format version 1) put right
# after the 8-byte header (snxwasm src/docs/snx-format.md B.1, B.2).
#   WAT2WASM=<path of wat2wasm> bash make-test-snx.sh
set -e
W=${WAT2WASM:-wat2wasm}
D=$(cd "$(dirname "$0")" && pwd)
# $1 name, $2 body of _start
mk() {
cat > $D/$1.wat <<EOF
(module
 (import "snx" "mon_call" (func \$m (param i32 i32 i32) (result i32)))
 (memory (export "memory") 1)
 ;; program address 0 is at byte 256 (base). Operands: device at 16, byte at 20, result at 24.
 ;; CALL blocks: OUTBT at 32 (count 2, 16, 20); exit at 48 (count 0); InString at 64 (count 0).
 (data (i32.const 272) "\00\00\00\01\00\00\00\48")
 (data (i32.const 288) "\00\00\00\02\00\00\00\10\00\00\00\14")
 (data (i32.const 304) "\00\00\00\00")
 (data (i32.const 320) "\00\00\00\00")
 (func (export "_start") $2))
EOF
raw=$(mktemp)
$W $D/$1.wat -o $raw
python3 - $raw $D/$1.snx <<'PY'
import sys
b = open(sys.argv[1], "rb").read()
sec = bytes([0, 13, 11]) + b"snx.version" + bytes([1])
open(sys.argv[2], "wb").write(b[:8] + sec + b[8:])
PY
rm -f $raw
}
# HI then exit; the second OUTBT to device 99 (no such device): K set, so 'E' is written.
mk HELLO '(drop (call $m (i32.const 2) (i32.const 256) (i32.const 32)))
 (i32.store8 (i32.const 279) (i32.const 0x49))
 (drop (call $m (i32.const 2) (i32.const 256) (i32.const 32)))
 (i32.store8 (i32.const 275) (i32.const 99))
 (if (call $m (i32.const 2) (i32.const 256) (i32.const 32))
   (then (i32.store8 (i32.const 275) (i32.const 1)) (i32.store8 (i32.const 279) (i32.const 0x45))
         (drop (call $m (i32.const 2) (i32.const 256) (i32.const 32)))))
 (drop (call $m (i32.const 0) (i32.const 256) (i32.const 48)))
 unreachable'
# _start returns: the program ends as with MON 0B.
mk RETURNS '(drop (call $m (i32.const 2) (i32.const 256) (i32.const 32)))'
# A trap: unreachable.
mk TRAPS 'unreachable'
# Unknown call 777B.
mk UNKNOWN '(drop (call $m (i32.const 511) (i32.const 256) (i32.const 48)))'
# A CALL block outside memory.
mk OUTSIDE '(drop (call $m (i32.const 2) (i32.const 256) (i32.const 0x7FFFFF00)))'
# InString (161B): known to ndmonlib, not built.
mk NOTBUILT '(drop (call $m (i32.const 113) (i32.const 256) (i32.const 64)))'
