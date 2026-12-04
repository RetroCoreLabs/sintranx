# .snx test data

Used by `tests/test_snx.c` (suite `snx`), found through `SX_TEST_SRC`.

| File | What |
|---|---|
| `HELLO`, `RETURNS`, `TRAPS`, `UNKNOWN`, `OUTSIDE`, `NOTBUILT`, `SHORTHDR`, `LONGHDR`, `KFLAG`, `READ0` (`.wat`, `.snx`) | hand-made modules, made by `make-test-snx.sh` from the `.wat` source; each says in its test what it checks |
| `T0201.snx`, `T0501.snx`, `T0701.snx` | nd-lang tutorial programs built as .snx with the call-record door, `snx.version` and `snx.name` (nd-lang `tools/snx/build-snx.sh`, nd-lang commit dfbdeb4c); copied unchanged |
| `T0201.out`, `T0501.out`, `T0701.out` | what nd-lang's node runner (`tools/snx/run-snx.cjs`) printed for each: the bytes of monitor call 2B to device 1, nothing added |
| `NOVERSION.snx` | `T0201` as nd-lang built it at commit 13e61a3a (first door form), without `snx.version`: must be refused for the missing section |
