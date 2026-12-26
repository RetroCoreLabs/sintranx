# Contributing to sintranx

Thanks for looking. This file says how to get a build running, what the code is expected to look
like, and what will get a change sent back.

## Getting a build

| # | Requirement | How to check |
|---|---|---|
| 1 | Linux or WSL, gcc | `gcc --version` |
| 2 | CMake 3.16 or newer, Ninja | `cmake --version`, `ninja --version` |
| 3 | python3 (the docs checker and the tests that drive the real program) | `python3 --version` |
| 4 | The development packages for the window and the emulators | on Debian and Ubuntu `make prereq` installs them, with rows 1 to 3; the list is in the `Makefile` |
| 5 | The submodules under `src/external` (nd100x, ndmonlib, SDL3, libssh, Mbed TLS, RetroTermWeb, libwasmvm) | `git submodule update --init --recursive` |

```bash
# from the repository root
cmake -S src -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j8
ctest --test-dir build --output-on-failure -LE "lane2|ndfiles" </dev/null   # what CI runs on Linux
```

`make test` runs every test. The ones labelled `ndfiles` need Norsk Data files that are not in this
repository and fail without them; `src/local.mk.example` lists the files.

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

## The user guide's pictures

The user guide (`src/docs/guide/`) shows sintranx in pictures taken from the program itself, with
no window and no person's desktop: `make docs-images` starts sintranx headless on a fresh
temporary root, drives each chapter over the MCP server and writes the PNG files into
`src/docs/guide/images/` (`src/docs/plan-user-guide.md`).

- **After a large change to anything visible** - the desktop, a window or tool, the start menu,
  the log-in page, a command's output, start-up, the programs a chapter shows - run
  `make docs-images` in the same piece of work and commit the new pictures with it.
- **Look at every PNG** before committing: it shows what the page next to it says, nothing is cut
  off, and no picture is an error screen. Correct the page when the picture changed its meaning.
  `docs_tour.py` prints each picture it made, each chapter it skipped and why, and FAILED for a
  step that did not work; a FAILED line is fixed, never committed around.
- **The architecture pictures** in `src/docs/images/` are redrawn when the architecture changes:
  a new thread, subsystem, service, or way into the program.
- **Everything is reachable over MCP.** A new screen or action gets an MCP tool on the same live
  state, so the tour (and any script) can reach it. A screen the tour cannot reach is listed in the
  plan as "MCP tool needed".

## The documentation site

The site (MkDocs Material, published at https://retrocorelabs.github.io/sintranx/) is put together
from `src/docs-site/pages/`, every tracked file of `src/docs/`, and two generated parts: the XMSG API
reference (from the ndmonlib submodule's YAML, handler and header) and the XMSG pictures. The page tree
is generated too, from the files git tracks. One command regenerates all of it, from the repository
root:

```
pip install -r src/docs-site/requirements.txt
python3 src/docs-site/build_site.py /tmp/sintranx-site
mkdocs build --strict -f /tmp/sintranx-site/mkdocs.yml -d /tmp/sintranx-site/site
```

The build folder must be outside the checkout. A new page in `src/docs-site/pages/xmsg/` puts
`<!-- nav: N -->` on its first line to choose its place in the tree. CI (`.github/workflows/docs.yml`)
runs the same three steps with `--strict` on every push.

## What gets a change sent back

- A test that tolerates failures, or a test skipped to make the run green.
- A made-up answer where the real behaviour is not known: stop with a clear message instead.
- Unit tests missing for new behaviour.

## Submitting a change

Branch off `master`, keep one concern per commit, run the unit tests and the docs checker, and
open a pull request that says what changed and how it was checked.
