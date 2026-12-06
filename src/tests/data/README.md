# Test data

Every ND-500 program here is made by our own tools, with no Norsk Data code in it: nd-lang's
`planc` and `ndlink` (nd-lang repository) and `nd500-as` (pcc-nd500 repository). One script
makes all three again, each beside its source:

    src/tests/data/build-doms.sh <planc> <ndlink>

## TRAP2.DOM

The PLANC program `TRAP2.PLNC` (a copy of nd-lang's `tests/oracle/traps/TRAP2.PLNC`), compiled
to ND-500 assembly by nd-lang's `planc` (nd-lang commit 3725ad9d), assembled with `nd500-as`
and linked by nd-lang's `ndlink --compress` together with `PLANCRT.s` of this folder:

    planc TRAP2.PLNC -o TRAP2.s
    nd500-as -o TRAP2.o TRAP2.s
    nd500-as -o PLANCRT.o PLANCRT.s
    ndlink --compress -o TRAP2.DOM TRAP2.o PLANCRT.o

`PLANCRT.s` takes the place of Norsk Data's PLANC-LIB: it holds only the two routines TRAP2's
OUTPUT statements call (`ndlib_UTBY`, `ndlib_UTI4`), written for this repository; what it does
not do is listed at its top. md5 `a33a40f27632bf84ecdc3d1ad8e169e2`, 12288 bytes.

Run on nd500x it prints the three lines of nd-lang's `tests/oracle/traps/TRAP2.out` (what the
real PLANC-500 G compiler's program printed), which the test `run_nd500_program` checks in the
window; the ssh tests run it too.

## WINDOW.DOM

The ND-500 program `WINDOW.s` of this folder, which uses the window call (MON 175B): assembled
with `nd500-as` and linked by nd-lang's `ndlink`, no library:

    nd500-as -o WINDOW.o WINDOW.s
    ndlink --compress -o WINDOW.DOM WINDOW.o

md5 `231e8e803db9e062203b0aae31b39ff1`. The tests `nd500_window` and `nd500_two_at_once` run it.

## KEY.DOM

The ND-500 program `KEY.s` of this folder, made the same way (md5 `8754dce3a25ba4b7197e6fb84ee80a4b`):
prints `?`, reads one byte, and prints it, faults or loops as the byte says. The tests of several
programs at once run it (`nd500_two_at_once`, `nd500_same_dom`, `nd500_endless`, `nd500_fault`,
`nd500_limit`).

## REGSA.BRF, DEV1A.BRF, DEV1B.BRF

ND-100 RT programs: nd-lang's probe sources `tools/image/nd100-probes/REGSA.MAC`, `DEV1A.MAC` and
`DEV1B.MAC` (written for nd-lang, no Norsk Data code in them), assembled on lane 2 (SINTRAN III VSX/500 L
on nd100x) by the real FMAC-1408D, each with `000000 DIAGNOSTICS`, on 2026-12-06, and taken off the pack
with ndtool. The files hold only the probes' own words in the BRF format. md5: REGSA
`0ba3c118f453a25a1aa3ccd886dfa80d`, DEV1A `ecf2ffe41eea08e1251871adeae452a7`, DEV1B
`077e25977985810159d58d12437aab3e`. The test `rt_programs` RT-loads them as lane 2 did and checks
what they print against lane 2 (nd-lang `docs/measurements/rt-start-lane2-2026-12-06.md` section 2,
`rt-loading-lane2-2026-12-05.md` section 4).

## LOOPA.BRF

ND-100 RT program: nd-lang's probe source `tools/image/nd100-probes/LOOPA.MAC` (written for nd-lang, no
Norsk Data code in it): prints `L` on device 1, then loops for ever (`JMP LOOP`). Assembled on lane 2 by
the real FMAC-1408D (`000000 DIAGNOSTICS`) on 2026-12-06 with nd-lang `tools/image/lane2-nd100.sh` and
taken off the pack with ndtool; linked and run there as a :PROG it looped until ESCAPE
(`USER BREAK AT 4B`, the LOOP word). md5 `c70589c97163762b78c7b87ad1199ae9`. The test `rt_programs`
RT-starts it and checks that ABORT returns only once it has ended (BUGS S58).
