# KEY.s - an ND-500 program for the tests of several programs at once: prints ?, reads one byte
# from the terminal, then: F reads an address of a segment it does not have (a fault), L loops
# without end, any other byte is printed and the program leaves. A typed byte has even parity in
# bit 7, so F is 198 and L is 204.
        .data
d_STACK:
        .space 1024
        .align 2
d_DEV:
        .long 1
d_ASK:
        .long 63
d_KEY:
        .long 0
        .text
        .globl planc_start
planc_start:
        init d_STACK,$20:w,$1024:h
        call 0xf8000002,$2,d_DEV,d_ASK
        call 0xf8000001,$2,d_DEV,d_KEY
        w comp2 d_KEY,$198
        if >< go L1:b
        w move 0x70000000,d_KEY
L1:
        w comp2 d_KEY,$204
        if >< go L2:b
L3:
        go L3:b
L2:
        call 0xf8000002,$2,d_DEV,d_KEY
        call 0xf8000000,$0
