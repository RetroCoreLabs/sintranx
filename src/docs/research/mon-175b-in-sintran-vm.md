# MON 175B inside a SINTRAN virtual machine - research notes (LATER)

**Status: stored for much later (owner, 2026-12-02).** Nothing here is built or tested. It is
the starting point for one future piece of work: making the sintranx window call (MON 175B,
`src/docs/plan-native-apps.md`) work from programs running inside a whole SINTRAN III booted in
nd100x inside sintranx (the "virtual machines" idea), not only from programs sintranx runs
itself.

## The problem

When sintranx runs a program itself, ndmonlib answers its monitor calls, so 175B is whatever
sintranx makes it. Inside a booted SINTRAN the real SINTRAN kernel answers. In K, L and M,
175B has no routine (MCTAB entry 0): SINTRAN refuses it. So the booted SINTRAN must be patched
to know 175B, and its routine must hand the call out to sintranx (the way out of the virtual
machine is still to be designed - an IOX device, a reserved memory area, or a trap nd100x
catches; none chosen).

## A patch for L07 (from another AI session, 2026-12-02, NOT run on any machine)

Checked by that session against the carved L07 image only; the assembled words were
disassembled back. It installs a test call that returns A + 1.

### 1. Check the pack first (change nothing)

Back up the pack, log in as SYSTEM, run @DMAC, compare:

| Segment | Address | Must show | Meaning |
|---|---|---|---|
| S3SAVE | 32 | 141265 | first free word in RPIT, the page table for resident code |
| S3SRPIT | 141265-141273 | all 000000 | room for the routine |
| S3SDPIT | 6015 | 000000 | MCTAB, 175B: no routine |
| S3SDPIT | 5516 | 000401 | TMCTAB, 174B and 175B |
| S3SDPIT | 6316 | 004010 | MPPTAB: both already RPIT |

If any word differs, stop: another build, or already patched.

### 2. The patch (type the values only; DMAC prints the old contents)

```
@DMAC
)CLEAR
)CLOAD S3SRPIT
141265/ 135005     % JPL I (GET0     get the caller's registers
141266/ 044412     % LDA ,B ZAREG    caller's A
141267/ 172401     % AAA 1           <- the call's own code goes here
141270/ 004412     % STA ,B ZAREG    A returned to caller
141271/ 125002     % JMP I (RET      leave the call
141272/ 000374     % address of GET0
141273/ 010341     % address of RET
)CLOAD S3SDPIT
6015/ 141265       % MCTAB: our routine
5516/ 000416       % TMCTAB: 174B stays 1, 175B becomes 16
)CLOAD S3SAVE
32/ 141274         % new first free word
)9EXIT
```

Then @COLD-START: these are the saved copies; the cold start copies them into use (ND's own
patch log for S3SDPIT, and ND's K example for all three segments).

- MPPTAB and GOTAB: no change; they already hold RPIT and MFELL.
- TMCTAB type 16: RT and background programs may call it. With type 1, background needs ring 2 or 3.

### 3. Test

A MAC program: `SAA 5`, then `MON 175`. A must be 6 afterwards.

### 4. Own code

The caller's registers are in the working field at B: X = 10, T = 11, A = 12, D = 13 (octal
offsets). Change those words to return values. The kernel's 170B code does `MIN ,B 7` (add 1
to the saved P) for a skip return. A longer routine: move the two address words, fix the two
offsets (135005, 125002), set S3SAVE word 32 to the first word after it, and stay at or below
141777 (end of the memory page the resident code already uses; later pages not checked).

### To undo

6015/ 0 and 5516/ 000401, zero 141265-141273, S3SAVE word 32 back to 141265 (only if nothing
was added after the routine), cold start.

## Not proven

- The DMAC segment names S3SAVE, S3SRPIT, S3SDPIT come from ND's patch log and the K example
  (where S3D9PIT is an OCR error for S3SDPIT). Not seen accepted by DMAC on an L pack.
- K and M use other addresses: the L07 ones are for L07 only. K's GOTAB was not confirmed.
- Calling 175B from an ND-500 program inside the VM was not looked at.

## Sources (NDInsight repository)

- `SINTRAN/Release-Documentation/ND-60230-5-EN SINTRAN III - Release Information - K-version.md`, line 6362 (the K example)
- `SINTRAN/OS/28-CPU-NUMBER-AND-TYPE-ON-DISK.md`, line 200 (ND's patch log)
- `Reference-Manuals/ND-820023-1-EN SINTRAN III-VSX System Documentation.md`, line 2422 (call types)
- `Developer/MON/calls/175B_UserDef5.yaml` (the call as sintranx uses it)
