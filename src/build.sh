#!/bin/bash
# build.sh - build and check sintranx (Linux / WSL). Run from anywhere; it works from the
# folder above src/.
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
# Modes (nd100x's Makefile has the same ones):
#   debug     Debug build in build/ (default)
#   release   Release build in build-release/
#   test      debug build, then every ctest entry: unit suites, the real run, valgrind
#   sanitize  build in build-san/ with the address and undefined-behaviour sanitizers, then
#             the unit suites and the real run under them
#   valgrind  debug build, then only the valgrind entries (label memcheck)
#   all       test, then sanitize: every check CI runs
#   clean     remove the build folders this script makes
#
# ctest always runs with </dev/null (see nd-lang's ctest rule: a program that waits on
# standard input must never hang a test run).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$ROOT/src"
JOBS="$(nproc 2>/dev/null || echo 4)"
MODE="${1:-debug}"

configure_build() { # dir, extra cmake args...
    local dir="$1"
    shift
    cmake -S "$SRC" -B "$ROOT/$dir" -G Ninja "$@"
    cmake --build "$ROOT/$dir" -j"$JOBS"
}

run_ctest() { # dir, extra ctest args...
    local dir="$1"
    shift
    ctest --test-dir "$ROOT/$dir" --output-on-failure "$@" </dev/null
}

case "$MODE" in
debug)
    configure_build build -DCMAKE_BUILD_TYPE=Debug
    ;;
release)
    configure_build build-release -DCMAKE_BUILD_TYPE=Release
    ;;
test)
    configure_build build -DCMAKE_BUILD_TYPE=Debug
    run_ctest build
    ;;
sanitize)
    configure_build build-san -DCMAKE_BUILD_TYPE=Debug -DSX_SANITIZE=ON
    run_ctest build-san
    ;;
valgrind)
    command -v valgrind >/dev/null || { echo "valgrind is not installed" >&2; exit 2; }
    configure_build build -DCMAKE_BUILD_TYPE=Debug
    run_ctest build -L memcheck
    ;;
all)
    "$0" test
    "$0" sanitize
    ;;
clean)
    rm -rf "$ROOT/build" "$ROOT/build-release" "$ROOT/build-san"
    ;;
*)
    echo "usage: $0 [debug|release|test|sanitize|valgrind|all|clean]" >&2
    exit 2
    ;;
esac
