# The graphics library for ND programs

`SXGFX.PLNC` (with its import file `SXGFX.IMPT`) is the graphics library for PLANC programs on the
ND-100 and the ND-500; `GFXTEST.PLNC` and `GFXSEND.PLNC` are its test programs
(`docs/graphics-library.md`). `output-nd100.txt` and `output-nd500.txt` are what GFXTEST printed
on each machine; the test `gfx_nd_bytes` compares them.

No built file is kept here. The library objects and the test programs (`SXGFX.BRF`, `SXGFX.NRF`,
`GFXSEND.PROG`, `GFXSEND.DOM`) are made with Norsk Data's compilers, linkers and libraries (PLANC-100 F,
BRF-LINKER, PLANC-1BANK, PLANC-500 G, ND Linker B01, PLANC-LIB), so they stay out of the repository.
`build.sh` makes them where those tools are at hand:

    src/gfx/nd/build.sh <nd-lang checkout> <work folder>

nd-lang's own `planc` cannot build them yet; BUGS S55, S56 and S57 say what is missing. The tests
that run GFXSEND in sintranx are out of the build until it can.
