# Floating point on the ND-100 and ND-500, and numbers in drawing records

**Question (owner, 2026-12-02):** the ND-100 has 32-bit and 48-bit floating point that are not
alike, and the ND-500's is unknown: how exact must numbers in MON 175B drawing records be, and
how are they written? Small test programs drawing in all three variants (ND-100, ND-500, native).

Manuals are in the NDInsight repository, `Reference-Manuals/`: RM100 = `ND-06.014.2A EN ND-100
Reference Manual.md`, RM500 = `ND-05.009.4 EN ND-500 Reference Manual.md` (cited by line).

## The formats

**ND-100, 48-bit (the standard floating point unit):** held in T, A and D. T = sign and a 15-bit
exponent, bias 16384; A and D = the 32-bit mantissa, every bit stored, normalised 0.5 <= m < 1
(RM100 lines 3877-3891).

**ND-100, 32-bit:** an optional microprogram that REPLACES the 48-bit one (RM100 3928); the same
opcodes. Held in A and D only: a 9-bit exponent, bias 256, 22 mantissa bits stored plus one
hidden; T is not touched (RM100 3939-3952). A program built for one unit gets wrong answers on
the other.

**ND-100 conversion:** DNZ (float to integer) truncates (RM100 4741).

**ND-100 languages:** FORTRAN REAL is 6 or 4 bytes depending on the unit; REAL*8 is done in
software, "identical on all machines" (FORTRAN manual, lines 14698-14792). PLANC REAL8 is 64-bit
(PLANC manual, line 11847).

**ND-500:** not IEEE. Single: a 9-bit exponent, bias 256, 22 + 1 mantissa bits. Double: 54 + 1 =
55 mantissa bits, which does NOT fit a host double (53 bits) (RM500 2514-2536).

## The test programs

The same picture in all three: a square, a diagonal line, and a circle of 36 line segments (sin
and cos, so floating point is used). Each program computes in its own floating point, converts
to the fixed-point forms proposed in `../gks-in-the-window-call.md` (16-bit with 1.0 = 16384, and
32-bit 16.16), and prints the numbers as text and as Tektronix 4010 graph-mode bytes.

| File | What |
|---|---|
| `TEKDRAW.PLNC` | one PLANC source for both ND machines |
| `tekdraw.c` | the native C version (`-DUSE_FLOAT` computes in float instead of double) |
| `output-nd100-48bit.txt` | the real PLANC-100 F compiler in SINTRAN III on nd100x, 48-bit unit |
| `output-nd500-32bit.txt` | the real PLANC-500 G compiler, run in nd500x |
| `output-host-double.txt`, `output-host-float.txt` | gcc in WSL |

How they were built (nd-lang's oracle scripts, run from the nd-lang repository):

```
ORACLE_LIBS="MON-CALL-1B-A00" tools/oracle/planc100-oracle.sh TEKDRAW.PLNC <out-dir> </dev/null
tools/oracle/planc500-oracle.sh TEKDRAW.PLNC <out-dir> </dev/null
gcc -O2 -o tekdraw tekdraw.c -lm        # and once with -DUSE_FLOAT
```

Without the `MON-CALL-1B-A00` library the ND-100 load fails on the undefined entry `5MON_P`.

**Result (checked 2026-12-02):** all four outputs are the same numbers, line for line, once CR
line ends and the trailing blank line are set aside (the ND outputs have one blank line more at
the end). PLANC's CONVERT truncates toward zero on both machines (2.7 -> 2, -2.7 -> -2).

**Not run:** the ND-100 32-bit unit (nd100x runs the 48-bit one); anything inside sintranx.

## Precision (arithmetic, not measured)

- 1/16384 is 0.25 pixel on a 4096-pixel-wide screen.
- 16.16 moves a point at most 0.06 pixel after a rotate or scale.
- Every one of these float types holds a 16.16 value under 128 exactly.

## Recommendation (research agent's judgement)

Records carry fixed point only, never floats: the meaning is then the same on every CPU, and no
ND float format ever passes through a host type. Each machine gets one library routine that
converts its own float to fixed, rounding half up (the hardware and PLANC truncate, so this is
a stated choice, not what the machine does by itself).
