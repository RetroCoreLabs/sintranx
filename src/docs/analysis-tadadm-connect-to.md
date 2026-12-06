# TADADM and CONNECT-TO: analysis (2026-12-06)

Step 1 of the PLAN section "TADADM and CONNECT-TO". This is from the real programs and the carve.
Anything not measured is marked NOT VALIDATED.

## The main finding

**TADADM is part of SINTRAN, not an ordinary program.** Besides its monitor calls it:

- writes straight into the registers of interrupt level 10, then raises that level to start the TAD
  driver (`COS-TADADM.BPUN` 110263-110277B; NPL `20-COS-TAD-POF-CODE.NPL` lines 1126-1200: INIBDR and
  INISND are "called from TADADM");
- reads and writes other memory through the alternative page table (110023-110143B);
- changes its own page-table register (110216-110246B).

So filling in missing monitor calls in ndmonlib will not make the real binary run. How TADADM is to
run in sintranx is a question for the owner.

## The SINTRAN commands START-TADADM, STOP-TADADM and TADADM

L07 carve `003-S3CP.dis` lines 27613-27666.

- A is 1, 2 or 3 (start, stop or list).
- MON 200B XFDUM checks that XMSG is up.
- Then MON 122B, a call to the resident routine ABADM (014750B) with X = 1/2/3, and MON 123B.
- The device MON 122B and 123B use is the word at 115770B = 4504B. What that device is: NOT VALIDATED.

## TADADM's calls

From disassembling NDInsight `SINTRAN/XMSG/COS-TADADM.BPUN`; it loads at 110000B. The lane-2 pack
has a different build (7214B words); the addresses below are from the NDInsight copy.

- **Start-up, in order:**
  1. XFPRV (with A = -1);
  2. XFOPN, XFP2M, XFGET;
  3. XFWRI of the letter `00 42 00 08 FF 07 "*TADADM"`: XROUT service XSNAM;
  4. XFSND with XFROU, then XFRRH with XFWTF (waits for XROUT's answer);
  5. XFREL, XFDUM, MON 123B.
- **Then, through one MON 200B helper at 113372B (45 call sites):**
  - XFCLS, XFRCV (with XFWAK, and with XFWTF), XFMST, XFWRI (also with XFRES);
  - XFSND in four forms: plain, XFROU+XFSEC, XFSEC+XFHIP+XFWTF, XFROU+XFHIP;
  - XFP2M, XFM2P, XFGET, XFSCM, XFWHD, XFREL, XFOPN, XFREA.
- **Other monitor calls:** 122B, 123B, 124B, 100B, 105B, 2B, 64B, 104B, 152B. What A holds for each
  in the block at 113244-113253B: NOT VALIDATED.

## What TADADM needs from the system

- **RT description TADAD:** `0;1040;0;0;0;0;110000;5BADM` (`S3VS-6.SYMB` line 2252). It starts at
  110000B, in segment 5BADM = 36B "S3TAD" (110000-133777B).
- **XMSG:** a privileged task (XFPRV), with one port named `*TADADM`.
- **TADs:** numbers 768-863 (1400B-1537B). Each TAD takes a background program from the terminals'
  pool (Supervisor manual lines 7928-7930). The TAD datafield holds PORTNO, DFOPP, NOBUFF, FBSIZ,
  BUFFID and more (NPL lines 1175-1200).
- **How a TAD gets its log-in session:** through the level-10 TAD driver. How the background program
  is attached: NOT VALIDATED.

## CONNECT-TO

`COS-CONN-TO-E02.PROG`, 1987. **Its call list is NOT VALIDATED:** its MON 200B sites take the
function from a variable, so it has to be measured on lane 2.

What its strings show:

- it sends a letter to `*TADADM`;
- message types CONN_REQ 6, CONN_RESP 7, DISCONN 9 and TAD_TYPE 28;
- "Range for TAD logical unit numbers is 768-863";
- "(REMOTE AND LOCAL SYSTEMS ARE THE SAME)", so connecting to the local machine is a real case.

## What ndmonlib lacks (at 6f4f10e)

- **XMSG functions:**
  - XFPRV, XFRRH and XFWHD are not handled at all;
  - the XFSND forms XFSEC+XFHIP+XFWTF and XFROU+XFSEC are not built;
  - XFRCV with XFWTF has no wait.
- **Monitor calls:** 105B, 124B and 152B are stubs; 104B, 123B and 2B are only partly built.
- **Not monitor calls at all:** the TAD driver, TAD datafields and a TAD with its own background
  program. ndmonlib BUGS stops by name on 66B and 313B of a TAD today.

## Order

1. Measure on lane 2, with the guest XMSG trace:
   - CONNECT-TO's calls (it has to be put on the lane-2 pack first);
   - the TADADM command's device 4504B.
2. Build the XMSG functions TADADM uses: XFPRV, XFRRH, XFWHD, then the missing XFSND forms and the
   XFRCV wait.
3. Build MON 105B, 124B and 152B.
4. The TAD side and the `*TADADM` answer: waits for the owner's decision on how TADADM runs.

## Measured on lane 2 (2026-12-06)

The setup: a copy of the lane-2 pack with `COS-CONN-TO-E02:PROG` added, the nd100x guest MON/XMSG
trace (nd100x 906f4a7) and the SYSTEM user.

**The pack defines no XMSG system name.** The local name LANE2 = 100 was added in memory only, with
XMSG-COMMAND DEFINE-LOCAL-SYSTEM and DEFINE-REMOTE-NAME.

### Commands and console

- `TADADM` before the start prints "TADADM has not been started".
- After START-TADADM it lists 10 TADs (768-777), all disconnected, version "L, Revision: 00".
- `CONNECT-TO LANE2` prints "CONNECTION ESTABLISHED (REMOTE AND LOCAL SYSTEMS ARE THE SAME) TAD
  LOGICAL UNIT NO: 768". The next two connections got 769 and 770.
- ESCAPE on the TAD gave "SYSTEM UNAVAILABLE", then "DISCONNECTED", and CONNECT-TO ended.
  - **Log-in through a TAD is NOT MEASURED.**
  - Why it said "SYSTEM UNAVAILABLE": NOT MEASURED. One guess, not validated, is that no background
    program was free for TADs.
- STOP-TADADM returns to @, but TADADM goes on looping (XFDUM and MON 104B) and never ends.

### The command's MON 122B

The word at 115770B is the address of a parameter list, not a device number. The list reserves
**logical device 600B, "BADMIN semaphores", input part, with a return status** (manual ND-860228-2
p.594). START-TADADM, TADADM and STOP-TADADM each do XFDUM, then 122B and 123B on that list.

### TADADM, in order

1. XFPRV with A = -1.
2. XFOPN (port 11B), then XFP2M.
3. The XROUT service 45B letter `00 45 00 06 01 04 00 64 00 00` (parameter 100), sent
   XFSND+XFSEC+XFROU. It reads the answer: system 100, `*XM-FIDO`.
4. XSNAM `*TADADM`, sent XFSND+XFROU, then **XFRRH+XFWTF**.
5. MON 123B, then an idle loop of XFRCV+XFWAK and MON 104B.

**For each connection:**

- It reads CONNECT-TO's forwarded letter and answers it with XFWRI+XFRES.
- It reads CONN_REQ, makes the TAD's port (XFP2M), and sends a 28-byte type-7 answer.
- On disconnect: XFM2P, XFSCM, **XFWHD**, and **XFSND+XFSEC+XFHIP+XFWTF**.

### CONNECT-TO, in order

1. **Start:** MON 143B, 263B, 262B, 16B, 214B, 44B, 303B, then XFOPN. The XROUT service 45B
   letter gets the local name (LANE2).
2. **The connect:**
   - XSLET `00 41 00 11 FF 07 "*TADADM" 00 FE 05 "LANE2"`, sent XFSND+XFSEC+XFROU. XROUT passes it on
     with an XFSND option bit 11 (4000B) that ndmonlib does not name.
   - CONN_REQ `00 00 00 09 06 00 1B 00 1C 01 00 FF 00` to TADADM.
3. **The session:** the TAD port sends the first letter `00 00 00 02 18 00`, from no level-1 program.
   One guess, not validated, is the level-10 TAD driver. The main loop is XFPST+XFWAK with MON 313B.
4. **Leaving:** on ESCAPE it exchanges type bytes 08, 20, 16, 17 and 18, then DISCONN (09), XFDCT,
   and MON 0B.
5. **Its XMSG functions:** XFOPN, XFGET, XFWRI, XFSND (XFSEC+XFROU, XFSEC, XFSEC+XFHIP), XFRCV
   (plain and +XFWAK), XFPST+XFWAK, XFMST, XFREA, XFREL, XFSCM, XFALM, XFDCT.

### Still open

- the log-in through a TAD;
- the type bytes other than 6, 7, 9 and 28;
- the name of XFSND option bit 11;
- the contents of TADADM's own 122B/123B/124B/100B/105B parameter lists.
