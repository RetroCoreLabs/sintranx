#!/bin/bash
# run-temp-root.sh - run a sintranx command on a SINTRAN root made for this one run, then remove
# the root. A test never uses the make-run root (build/root) or any root it did not make itself
# (BUGS S31).
#
# Usage: run-temp-root.sh [--forbid] <command> [arguments...]
#   The root is a new folder under $TMPDIR (or /tmp) with a USERS.JSON that holds SYSTEM with no
#   password, so --user SYSTEM logs in. "--root <folder>" is added after the arguments.
#   --forbid: name that folder in SX_FORBIDDEN_ROOT as well, so the run must refuse it (the
#   check that keeps tests off the make-run root, core/core.h sx_core_root_forbidden).
# The command's exit code is returned.
set -u
forbid=0
if [ "${1:-}" = "--forbid" ]; then
    forbid=1
    shift
fi
top=$(mktemp -d "${TMPDIR:-/tmp}/sxrun.XXXXXX") || exit 1
trap 'rm -rf "$top"' EXIT
printf '{"users": [{"name": "SYSTEM", "directory_index": 0, "user_index": 0}]}\n' >"$top/USERS.JSON"
if [ "$forbid" = 1 ]; then
    export SX_FORBIDDEN_ROOT="$top"
fi
"$@" --root "$top"
