# XMSG on lane 2 from the ND-500: MON 513B with fewer parameters (2026-12-05)

Lane 2: SINTRAN III VSX/500 L with XMSG M00 on nd100x and its emulated ND-5000, a private copy of
`ND5000.IMG`, through nd-lang's `tools/image/lane2-probes.sh` (the real PLANC-500 G and ND Linker
B01). Run by Claude for the owner. Probe G513B (below), linked with

```
LANE2_LINK_ALL=1 LANE2_LINK_PRE='DEFINE-ENTRY XMB 37000000513B P|DEFINE-ENTRY XMC 37000000513B P|DEFINE-ENTRY XMD 37000000513B P'
```

so XMB (six INTEGER READ WRITE parameters), XMC (three) and XMD (two) are all direct monitor
calls 513B. Compile, link and run were clean.

Why: nd-lang's ND-500 chat client OCHAT, run in sintranx, stopped at its 52nd call, XFGET through
513B with three parameters (310B, a result cell), fewer than SINTRAN's A5XMSG reads (MP-P2-N500.NPL:
X from p4). [plan-xmsg.md](plan-xmsg.md) 5a, C6.

## The probe

Each case presets p3 to 111 (157B) and prints the case, N (normal return) or R (error exit),
ERRCODE, the function value, then p1 p2 p3 (octal).

```
ND G513B
  1 N            0            1           12           11          157     XFOPN, six parameters
  2 N            0            1            2          310       161616     XFGET 310B, three (OCHAT's call)
  3 N            0            1            2           20       161621     XFGET 20B, three
  4 N            0            1            3       161616          157     XFREL of case 2's message, three
  5 N            0            1           27           11     31002341     XFP2M of the port, three
  6 N            0            1            2           20       161616     XFGET 20B, two
  7 N            0            1            1            0          157     XFDCT, six
END
```

## Results

- With three parameters XFGET, XFREL and XFP2M answer as with six (nd-lang probe G513A): value 1,
  XFGET writes the message id into p3, XFREL writes nothing, XFP2M writes the magic number (system
  144B in the high half) into p3. None of the three uses X.
- With two parameters (case 6) the call answered 1, and the routine's local p3, which was NOT
  passed, came back as 161616B, the id of the message. Not settled: why. One reading is that
  SINTRAN writes through the third slot of the argument list whatever the count, and that slot
  still held p3's address from case 5's three-parameter call. That is not proved, so ndmonlib
  stops a call with fewer parameters than the function reads, except the three-parameter cases
  above.
- Not measured: the other functions with three parameters, or any function with two.
