#!/bin/bash
# test_root_env.sh - the environment variable SINTRANX_ROOT names the SINTRAN root folder when
# --root is not given, --root wins over it, and with neither sintranx stops, says that one of the two
# must be given and writes nothing (app/main.c root_folder).
#
# Usage: test_root_env.sh <sintranx>
#
# How a run shows which root it used: the log-in of --user SYSTEM reads USERS.JSON in the root (exit
# code 1 when it is refused), and the start writes SINTRANX/settings/ND100.json into it (core/core.c
# nd100_machine_setting). Every folder is made for this test and removed after it (BUGS S31), and
# sintranx is started in one of them, "here", so that a run that wrongly takes the current folder is
# seen and leaves nothing behind.
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
set -u
app=$(realpath "${1:?usage: test_root_env.sh <sintranx>}") || exit 1
top=$(mktemp -d "${TMPDIR:-/tmp}/sxrootenv.XXXXXX") || exit 1
trap 'rm -rf "$top"' EXIT
written=SINTRANX/settings/ND100.json
failed=0

fail()
{
    echo "FAIL: $*"
    failed=1
}

# fresh: three new folders. "env" and "line" are roots where SYSTEM logs in without a password;
# "here", the current folder of the runs, is empty.
fresh()
{
    rm -rf "$top/env" "$top/line" "$top/here"
    mkdir "$top/env" "$top/line" "$top/here"
    for root in env line; do
        printf '{"users": [{"name": "SYSTEM", "directory_index": 0, "user_index": 0}]}\n' \
            >"$top/$root/USERS.JSON"
    done
}

# run <value of SINTRANX_ROOT> [arguments...]: start sintranx in "here"; its exit code is returned.
run()
{
    local value=$1
    shift
    (cd "$top/here" && SINTRANX_ROOT=$value "$app" --user SYSTEM --exit-after 1500 --mcp-port 0 "$@")
}

# used <case> <folder>: that folder was the root of the run, and the other two were not. The folder
# "none": no folder was used.
used()
{
    for folder in env line here; do
        if [ "$folder" = "$2" ]; then
            [ -f "$top/$folder/$written" ] || fail "$1: '$folder' was not used as the root"
        elif [ -e "$top/$folder/SINTRANX" ]; then
            fail "$1: '$folder' was written to"
        fi
    done
}

fresh
run "$top/env" || fail "variable alone: exit code $?"
used "variable alone" env

fresh
run "$top/env" --root "$top/line" || fail "--root and variable: exit code $?"
used "--root and variable" line

# refused <case> <exit code> <output>: the run ended with code 2 and its text names both ways.
refused()
{
    [ "$2" = 2 ] || fail "$1: exit code $2, not 2"
    case $3 in
    *"--root <folder>"*"SINTRANX_ROOT=<folder>"*) ;;
    *) fail "$1: the text does not name --root and SINTRANX_ROOT: $3" ;;
    esac
}

fresh
out=$(cd "$top/here" && env -u SINTRANX_ROOT "$app" --user SYSTEM --exit-after 1500 --mcp-port 0 2>&1)
refused "neither" $? "$out"
used "neither" none

# An empty variable counts as not set.
fresh
out=$(run "" 2>&1)
refused "empty variable" $? "$out"
used "empty variable" none

[ "$failed" = 0 ] && echo "test_root_env: all passed"
exit "$failed"
