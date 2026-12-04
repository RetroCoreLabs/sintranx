(module
 (import "snx" "mon_call" (func $m (param i32 i32) (result i32)))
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
 (func $be (param $a i32) (result i32)
  (i32.or (i32.or (i32.shl (i32.load8_u (local.get $a)) (i32.const 24))
                  (i32.shl (i32.load8_u offset=1 (local.get $a)) (i32.const 16)))
          (i32.or (i32.shl (i32.load8_u offset=2 (local.get $a)) (i32.const 8))
                  (i32.load8_u offset=3 (local.get $a)))))
 (func (export "_start") (local $r i32) (local $c i32) (i32.store8 (i32.const 279) (i32.const 0x3C))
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
 (drop (call $m (i32.const 256) (i32.const 32)))))
