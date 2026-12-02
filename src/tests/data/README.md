# Test data

## TRAP2.DOM.tar.xz

`TRAP2.DOM`, an ND-500 domain file: the PLANC-500 program `tests/oracle/traps/TRAP2.PLNC` of
the nd-lang repository, compiled by the real PLANC-500 G compiler and linked by nd-lang's
`ndlink` (nd-lang commit 71a3ae35) against the real PLANC-LIB:

    ndlink -o TRAP2.DOM tests/ndlink/TRAP2.NRF -l <SINTRAN root>/SYSTEM/PLANC-LIB.NRF

md5 `0785f74ce39e9dfe4c85be9a45e23b79`, 6301868 bytes long. It is the ND Linker's B01 layout,
with each area at a fixed place in the file (program at 402000H, data at 602000H) and nothing
between, so it is a file with holes: 16 KB on a Linux disk. It is packed with
`tar --sparse -cJ`, which keeps the holes (1.6 KB); CMake unpacks it into the build folder.

Run on nd500x it prints the three lines of nd-lang's `tests/oracle/traps/TRAP2.out`, which
the test `run_nd500_program` checks in the window.
