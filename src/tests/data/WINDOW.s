# WINDOW.s - the window call from an ND-500 program: opens a window with one button, waits for a
# click, closes the window and prints K; prints F when a call is refused. Block offsets are those
# of src/docs/window-call-design.md section 17; 32-bit fields hold two 16-bit ones where needed.
        .data
d_STACK:
        .space 1024
        .align 2
d_OPEN:
        .long 0x00400001, 36, 0, 0      # 0100B, version 1, size 36
        .long 0x00C80064, 0, d_TITLE, 0x00040000, 0   # 200 by 100; title, 4 bytes; handle
d_MAKE:
        .long 0x00800001, 44, 0, 0      # 0200B
        .long 0x00020000, 0, 0x000A000A, 0   # button, parent, at 10,10, natural size
        .long d_TITLE, 0x00040000, 0    # text, 4 bytes; handle
d_WAIT:
        .long 0x00C00001, 56, 0, 0      # 0300B
        .long 0xFFFFFFFF, 2             # no limit, clicks only
        .long 0, 0, 0, 0, 0, 0, 0, 0    # the event
d_CLOSE:
        .long 0x00410001, 20, 0, 0, 0   # 0101B
d_TITLE:
        .byte 78, 53, 48, 48            # N500
d_DEV:
        .long 1
d_OK:
        .long 75
d_BAD:
        .long 70
        .text
        .globl planc_start
planc_start:
        init d_STACK,$20:w,$1024:h
        call 0xf800007d,$1,d_OPEN
        h comp2 d_OPEN+8,$0
        if >< go L9:b
        w move d_OPEN+32,d_MAKE+20
        w move d_OPEN+32,d_CLOSE+16
        call 0xf800007d,$1,d_MAKE
        h comp2 d_MAKE+8,$0
        if >< go L9:b
        call 0xf800007d,$1,d_WAIT
        h comp2 d_WAIT+8,$0
        if >< go L9:b
        call 0xf800007d,$1,d_CLOSE
        h comp2 d_CLOSE+8,$0
        if >< go L9:b
        call 0xf8000002,$2,d_DEV,d_OK
        go L8:b
L9:
        call 0xf8000002,$2,d_DEV,d_BAD
L8:
        call 0xf8000000,$0
