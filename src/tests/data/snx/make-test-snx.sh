#!/bin/bash
# make-test-snx.sh - makes the hand-made .snx test modules of this folder from their .wat source
# (written here too): wat2wasm of wabt, then the snx.version section (format version 1) put right
# after the 8-byte header (libwasmvm src/docs/snx-format.md B.1, B.2).
#   WAT2WASM=<path of wat2wasm> bash make-test-snx.sh
#
# The door (snx-format.md B.3, owner 2026-12-04): snx.mon_call (i32 base, i32 record) -> i32.
# A call record is 32-bit big-endian words: 0 header size, 1 call number, 2 W1 (in before the
# call, written after it), 3 flags (bit 0 = K, written after); the ND-500 CALL block follows at
# record + header size.
set -e
W=${WAT2WASM:-wat2wasm}
D=$(cd "$(dirname "$0")" && pwd)
# $1 name, $2 body of _start
mk() {
cat > $D/$1.wat <<EOF
(module
 (import "snx" "mon_call" (func \$m (param i32 i32) (result i32)))
 (memory (export "memory") 1)
 ;; Program address 0 is at byte 256 (base); program address a is at byte 256 + a.
 ;; Operands: device 1 at 16, byte at 20, device 0 at 24.
 ;; Call records (header 16, number, W1, flags, then the CALL block):
 ;;  32 OUTBT 2B (block at 48: count 2, 16, 20)     64 exit 0B (block at 80: count 0)
 ;;  96 InString 161B (block at 112: count 0)       128 777B (block at 144: count 0)
 ;; 160 INBT 1B (block at 176: count 2, 24, 20)     192 OUTBT with header size 8 (refused)
 ;; 224 OUTBT with header size 24: two newer words (FFFFFFFF) to skip, block at 248
 (data (i32.const 272) "\00\00\00\01\00\00\00\48\00\00\00\00")
 (data (i32.const 288) "\00\00\00\10\00\00\00\02\00\00\00\00\00\00\00\00\00\00\00\02\00\00\00\10\00\00\00\14")
 (data (i32.const 320) "\00\00\00\10\00\00\00\00\00\00\00\00\00\00\00\00\00\00\00\00")
 (data (i32.const 352) "\00\00\00\10\00\00\00\71\00\00\00\00\00\00\00\00\00\00\00\00")
 (data (i32.const 384) "\00\00\00\10\00\00\01\ff\00\00\00\00\00\00\00\00\00\00\00\00")
 (data (i32.const 416) "\00\00\00\10\00\00\00\01\00\00\00\00\00\00\00\00\00\00\00\02\00\00\00\18\00\00\00\14")
 (data (i32.const 448) "\00\00\00\08\00\00\00\02\00\00\00\00\00\00\00\00\00\00\00\02\00\00\00\10\00\00\00\14")
 (data (i32.const 480) "\00\00\00\18\00\00\00\02\00\00\00\00\00\00\00\00\ff\ff\ff\ff\ff\ff\ff\ff\00\00\00\02\00\00\00\10\00\00\00\14")
 ;; A big-endian word at byte address a.
 (func \$be (param \$a i32) (result i32)
  (i32.or (i32.or (i32.shl (i32.load8_u (local.get \$a)) (i32.const 24))
                  (i32.shl (i32.load8_u offset=1 (local.get \$a)) (i32.const 16)))
          (i32.or (i32.shl (i32.load8_u offset=2 (local.get \$a)) (i32.const 8))
                  (i32.load8_u offset=3 (local.get \$a)))))
 (func (export "_start") (local \$r i32) (local \$c i32) $2))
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
mk HELLO '(drop (call $m (i32.const 256) (i32.const 32)))
 (i32.store8 (i32.const 279) (i32.const 0x49))
 (drop (call $m (i32.const 256) (i32.const 32)))
 (i32.store8 (i32.const 275) (i32.const 99))
 (if (call $m (i32.const 256) (i32.const 32))
   (then (i32.store8 (i32.const 275) (i32.const 1)) (i32.store8 (i32.const 279) (i32.const 0x45))
         (drop (call $m (i32.const 256) (i32.const 32)))))
 (drop (call $m (i32.const 256) (i32.const 64)))
 unreachable'
# _start returns: the program ends as with MON 0B.
mk RETURNS '(drop (call $m (i32.const 256) (i32.const 32)))'
# A trap: unreachable.
mk TRAPS 'unreachable'
# Unknown call 777B.
mk UNKNOWN '(drop (call $m (i32.const 256) (i32.const 128)))'
# A call record outside memory.
mk OUTSIDE '(drop (call $m (i32.const 256) (i32.const 0x7FFFFF00)))'
# InString (161B): known to ndmonlib, not built.
mk NOTBUILT '(drop (call $m (i32.const 256) (i32.const 96)))'
# A header size below 16: refused (-2).
mk SHORTHDR '(drop (call $m (i32.const 256) (i32.const 192)))'
# A header size of 24: the two newer words are skipped, the CALL block is at record + 24: H.
mk LONGHDR '(drop (call $m (i32.const 256) (i32.const 224)))'
# K and W1 written back: OUTBT to device 99 answers an error code above 0, the flags word has
# bit 0 set and W1 holds the same code: K. Then a good OUTBT: flags word 0 again: k.
mk KFLAG '(i32.store8 (i32.const 275) (i32.const 99))
 (local.set $r (call $m (i32.const 256) (i32.const 32)))
 (i32.store8 (i32.const 275) (i32.const 1))
 (i32.store8 (i32.const 279) (i32.const 0x58))
 (if (i32.and (i32.gt_s (local.get $r) (i32.const 0))
              (i32.and (i32.eq (call $be (i32.const 300)) (i32.const 1))
                       (i32.eq (call $be (i32.const 296)) (local.get $r))))
   (then (i32.store8 (i32.const 279) (i32.const 0x4B))))
 (drop (call $m (i32.const 256) (i32.const 32)))
 (i32.store8 (i32.const 279) (i32.const 0x58))
 (if (i32.eqz (call $be (i32.const 300))) (then (i32.store8 (i32.const 279) (i32.const 0x6B))))
 (drop (call $m (i32.const 256) (i32.const 32)))'
# Device 0 through INBT (1B, byte in W1 and in its second operand; bit 7 is even parity, so the
# CR is 215B and is compared without bit 7): the first read is the CR of
# the empty command line, then one typed line. Writes <, each byte of the typed line before its
# CR, then >. A byte whose W1 differs from the operand is written as !.
mk READ0 '(i32.store8 (i32.const 279) (i32.const 0x3C))
 (drop (call $m (i32.const 256) (i32.const 32)))
 (drop (call $m (i32.const 256) (i32.const 160)))
 (if (i32.ne (i32.and (call $be (i32.const 276)) (i32.const 0x7F)) (i32.const 13)) (then (i32.store8 (i32.const 279) (i32.const 0x21)) (drop (call $m (i32.const 256) (i32.const 32)))))
 (block $done
  (loop $next
   (br_if $done (call $m (i32.const 256) (i32.const 160)))
   (local.set $c (call $be (i32.const 276)))
   ;; device-0 bytes carry even parity in bit 7 (ndmonlib mon_1B_InByte.c: CR is 215B)
   (br_if $done (i32.eq (i32.and (local.get $c) (i32.const 0x7F)) (i32.const 13)))
   (if (i32.ne (call $be (i32.const 424)) (local.get $c)) (then (i32.store8 (i32.const 279) (i32.const 0x21))))
   (drop (call $m (i32.const 256) (i32.const 32)))
   (br $next)))
 (i32.store8 (i32.const 279) (i32.const 0x3E))
 (drop (call $m (i32.const 256) (i32.const 32)))'
