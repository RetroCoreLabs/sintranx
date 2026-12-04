# Contributing to sintranx

Thanks for looking. This file says how to get a build running, what the code is expected to look
like, and what will get a change sent back.

## Getting a build

| # | Requirement | How to check |
|---|---|---|
| 1 | Linux or WSL, gcc | `gcc --version` |
| 2 | CMake 3.16 or newer, Ninja | `cmake --version`, `ninja --version` |
| 3 | python3 (the docs checker and the tests that drive the real program) | `python3 --version` |
| 4 | The submodules under `src/external` (nd100x, ndmonlib, SDL3, libssh, Mbed TLS, RetroTermWeb, libwasmvm) | `git submodule update --init --recursive` |

```bash
# from the repository root
cmake -S src -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j8
ctest --test-dir build --output-on-failure </dev/null   # what CI runs; or simply: make test
```

Run ctest with standard input from `/dev/null`, as CI does. A unit suite run by hand needs the
environment ctest gives it, for example
`SX_TEST_DOM=src/tests/data/TRAP2.DOM build/sintranx_unit_tests --suite run`.

## What the code looks like

- C11. Comments say what the code does and where the rule comes from (a manual, a measurement
  on real SINTRAN III); keep them.
- Every MON call lives in ndmonlib, never in sintranx.
- The real SINTRAN III is the authority. A behaviour is copied from what the real system does,
  measured, not from what seems reasonable.
- No absolute machine paths in any file (`python3 src/tools/check-docs.py .` reports them).

## What gets a change sent back

- A test that tolerates failures, or a test skipped to make the run green.
- A made-up answer where the real behaviour is not known: stop with a clear message instead.
- Unit tests missing for new behaviour.

## Submitting a change

Branch off `master`, keep one concern per commit, run the unit tests and the docs checker, and
open a pull request that says what changed and how it was checked.
