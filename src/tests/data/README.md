# Test data

## TRAP2.DOM

An ND-500 domain file: the PLANC-500 program `tests/oracle/traps/TRAP2.PLNC` of the nd-lang
repository, compiled by the real PLANC-500 G compiler and linked by nd-lang's `ndlink` (nd-lang
commit 8408e0d6) against the real PLANC-LIB, in the compressed layout:

    ndlink --compress -o TRAP2-COMPRESSED.DOM tests/bytes/golden/TRAP2.NRF -l <SINTRAN root>/SYSTEM/PLANC-LIB.NRF

md5 `2a426c5c2826a5c60107059933cb9f66`, 12288 bytes (6 pages of 2048): the 2-page header, debug
and link information at 1000H, program at 1800H, data at 2000H, each area on its own page.
nd-lang reports it byte-equal to what the ND Linker B01's COMPRESS makes, except the 4-byte
LINKLOCK (0 here).

Run on nd500x it prints the three lines of nd-lang's `tests/oracle/traps/TRAP2.out`, which
the test `run_nd500_program` checks in the window.

## WINDOW.DOM

The ND-500 program `WINDOW.s` of this folder, which uses the window call (MON 175B): assembled
with `nd500-as` and linked by nd-lang's `ndlink` (nd-lang commit 8408e0d6), no library:

    nd500-as -o WINDOW.o WINDOW.s
    ndlink --compress -o WINDOW.DOM WINDOW.o

The tests `nd500_window` and `machine_wait` run it.
