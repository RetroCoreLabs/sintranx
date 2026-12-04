(module
 (import "snx" "mon_call" (func $m (param i32 i32 i32) (result i32)))
 (memory (export "memory") 1)
 ;; program address 0 is at byte 256 (base). Operands: device at 16, byte at 20, result at 24.
 ;; CALL blocks: OUTBT at 32 (count 2, 16, 20); exit at 48 (count 0); InString at 64 (count 0).
 (data (i32.const 272) "\00\00\00\01\00\00\00\48")
 (data (i32.const 288) "\00\00\00\02\00\00\00\10\00\00\00\14")
 (data (i32.const 304) "\00\00\00\00")
 (data (i32.const 320) "\00\00\00\00")
 (func (export "_start") (drop (call $m (i32.const 2) (i32.const 256) (i32.const 32)))
 (i32.store8 (i32.const 279) (i32.const 0x49))
 (drop (call $m (i32.const 2) (i32.const 256) (i32.const 32)))
 (i32.store8 (i32.const 275) (i32.const 99))
 (if (call $m (i32.const 2) (i32.const 256) (i32.const 32))
   (then (i32.store8 (i32.const 275) (i32.const 1)) (i32.store8 (i32.const 279) (i32.const 0x45))
         (drop (call $m (i32.const 2) (i32.const 256) (i32.const 32)))))
 (drop (call $m (i32.const 0) (i32.const 256) (i32.const 48)))
 unreachable))
