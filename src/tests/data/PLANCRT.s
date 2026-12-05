# PLANCRT.s - the two OUTPUT routines TRAP2 calls, written for this repository (not Norsk
# Data's PLANC-LIB): ndlib_UTBY (OUTPUT of bytes) and ndlib_UTI4 (OUTPUT of an INTEGER).
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
# The call, as nd-lang's planc writes it for OUTPUT(dev, format, value): the caller puts the
# arguments in the frame it is about to give the routine (r := b.8), so after ents they are
#   b.20  the device number (INTEGER)
#   b.24  the format: a byte descriptor of 12 bytes - address, 0, last index
#   b.36  UTBY: the bytes, a descriptor of the same form; UTI4: the INTEGER itself
# and the caller tests K after the call (if k ret), so both leave with K clear.
# Each byte goes out with monitor call 2 (OUTBT) to the device, as KEY.s does.
#
# What is NOT done, on purpose (TRAP2 needs none of it, and nothing else links this file):
#   - UTBY does not read its format: it writes the bytes as they are. TRAP2's A formats all
#     have the width of their text (AL6 'START ', AL2 crlf, ...).
#   - UTI4 reads only the width after the I (I12); a format of any other kind is not read.
#   - no star field when the number is wider than the width: it is written whole (TRAP2's
#     numbers all fit in I12).
        .data
d_CH:
        .long 0
d_I:
        .long 0
d_W:
        .long 0
d_N:
        .long 0
d_Q:
        .long 0
d_K:
        .long 0
d_NEG:
        .long 0
d_DIG:
        .space 16
        .text

# ndlib_UTBY: the bytes of the descriptor at b.36, index 0 to its last index, one by one.
        .globl ndlib_UTBY
ndlib_UTBY:
        ents $48:w
        w stz d_I
        w comp2 d_I,b.44
        if > go U2:b
U1:
        w stz d_CH
        w2 := d_I
        by1 := ind(b.36)(r2)
        by1 =: d_CH+3
        call 0xf8000002,$2,b.20,d_CH
        w loopi d_I,b.44,U1:b
U2:
        clrk
        ret

# ndlib_UTI4: the INTEGER at b.36 in decimal, right-justified in the width of the format.
        .globl ndlib_UTI4
ndlib_UTI4:
        ents $40:w
# the width: the digits of the format from index 1 to its last index
        w stz d_W
        w set1 d_I
        w comp2 d_I,b.32
        if > go W2:b
W1:
        w stz d_CH
        w2 := d_I
        by1 := ind(b.24)(r2)
        by1 =: d_CH+3
        w1 := d_W
        w1 * $10
        w1 + d_CH
        w1 - $48
        w1 =: d_W
        w loopi d_I,b.32,W1:b
W2:
# -2147483648: the real #UTI4 writes its 11 characters with no field, whatever the width (as
# measured by nd-lang, runtime/planc_io.c planc_uti4); a width of 0 gives that here
        w comp2 b.36,$-2147483648
        if >< go W3:b
        w stz d_W
W3:
# the number, kept negative so that -2147483648 needs no special case; digits lowest first
        w stz d_NEG
        w move b.36,d_N
        w comp2 d_N,$0
        if < go N1:b
        w1 := $0
        w1 - d_N
        w1 =: d_N
        go N2:b
N1:
        w set1 d_NEG
N2:
        w stz d_K
N3:
        w1 := d_N
        w1 / $10
        w1 =: d_Q
        w1 * $10
        w1 - d_N
        w1 + $48
        w2 := d_K
        by1 =: d_DIG(r2)
        w2 + $1
        w2 =: d_K
        w move d_Q,d_N
        w comp2 d_N,$0
        if >< go N3:b
# blanks: width minus the digits minus the sign
        w1 := d_W
        w1 - d_K
        w1 - d_NEG
        w1 =: d_I
        w move $32,d_CH
B1:
        w comp2 d_I,$0
        if <= go B2:b
        call 0xf8000002,$2,b.20,d_CH
        w1 := d_I
        w1 - $1
        w1 =: d_I
        go B1:b
B2:
        w comp2 d_NEG,$0
        if = go D1:b
        w move $45,d_CH
        call 0xf8000002,$2,b.20,d_CH
D1:
# the digits, highest first
        w stz d_CH
        w2 := d_K
        w2 - $1
        by1 := d_DIG(r2)
        by1 =: d_CH+3
        w2 =: d_K
        call 0xf8000002,$2,b.20,d_CH
        w comp2 d_K,$0
        if > go D1:b
        clrk
        ret
