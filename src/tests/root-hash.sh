#!/bin/bash
# root-hash.sh - prove a ctest run leaves the make-run root (build/root) byte for byte as it was
# (BUGS S31). Only reads the root.
#
# Usage: root-hash.sh save  <root> <hash file>   record the root's state
#        root-hash.sh check <root> <hash file>   fail when the state differs from the record
# The state is every path under the root with its type and mode, and the SHA-256 of every
# file's bytes. A root that does not exist is recorded as absent.
set -u
state() {
    if [ ! -e "$1" ]; then
        echo "absent"
        return
    fi
    (cd "$1" && find . -printf '%y %m %p\n' | LC_ALL=C sort &&
        find . -type f -print0 | LC_ALL=C sort -z | xargs -0 -r sha256sum)
}
case "${1:-}" in
save)
    state "$2" >"$3" || exit 1
    echo "root-hash: recorded $2"
    ;;
check)
    if ! state "$2" | diff "$3" - >&2; then
        echo "root-hash: $2 CHANGED during the test run (lines above: < before, > after)" >&2
        exit 1
    fi
    echo "root-hash: $2 unchanged"
    ;;
*)
    echo "usage: root-hash.sh save|check <root> <hash file>" >&2
    exit 2
    ;;
esac
