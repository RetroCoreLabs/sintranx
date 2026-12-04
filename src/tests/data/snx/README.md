# .snx test data

Used by `tests/test_snx.c` (suite `snx`), found through `SX_TEST_SRC`.

| File | What |
|---|---|
| `HELLO`, `RETURNS`, `TRAPS`, `UNKNOWN`, `OUTSIDE`, `NOTBUILT` (`.wat`, `.snx`) | hand-made modules, made by `make-test-snx.sh` from the `.wat` source; each says in its test what it checks |
| `T0201.snx`, `T0501.snx`, `T0701.snx` | nd-lang tutorial programs built as .snx (nd-lang `tools/snx/build-snx.sh`, nd-lang commit 13e61a3a, REAL = nd), with a `snx.version` section (version 1) put after the header by hand: nd-lang's builds do not write it yet |
| `T0201.out`, `T0501.out`, `T0701.out` | what nd-lang's node runner (`tools/snx/run-snx.cjs`) printed for each: the bytes of monitor call 2B to device 1, nothing added |
| `NOVERSION.snx` | `T0201` as nd-lang built it, without `snx.version`: must be refused |
