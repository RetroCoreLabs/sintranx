#!/usr/bin/env python3
# root_users.py - the users and object blocks of a SINTRAN root that a tool has put files into
# (fill-run-root.sh; sintranx BUGS S114, owner's decision 2026-12-19).
#
# A real SINTRAN user holds ndfs.object_blocks blocks of 256 file entries: 1 when the key is
# absent, as CREATE-USER gives, 16 at most (ndmonlib a516c9f, measured on lane 2: nd-lang
# docs/measurements/user-file-limit-2026-12-18.md). ndmonlib keeps that limit, so a root whose
# folders were filled by hand must give each user the blocks its files need, as SYSTEM's
# GIVE-OBJECT-BLOCKS would. This tool does that. It makes no user: which slot of the user file
# CREATE-USER takes was not measured, so a user that is not in USERS.JSON is refused by name.
#
#   root_users.py ROOT [USER ...]   check that every USER is there, then give every user of
#                                   USERS.JSON the blocks its folder's files need
#   root_users.py ROOT --has USER   exit 0 when USERS.JSON has the user, 1 when not (no change)
#
# Blocks are only raised, never taken away. More files than 16 blocks hold (4096) is refused by
# name and USERS.JSON is not written. USERS.JSON's other keys are kept as they are.
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
import json
import os
import sys

ENTRIES_PER_BLOCK = 256
MAX_BLOCKS = 16


class RootError(Exception):
    """A root this tool will not change, with the reason."""


def _load(root):
    with open(os.path.join(root, "USERS.JSON"), encoding="utf-8") as f:
        return json.load(f)


def _save(root, data):
    path = os.path.join(root, "USERS.JSON")
    tmp = path + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        json.dump(data, f, indent=2)
        f.write("\n")
    os.replace(tmp, path)


def count_files(root, user):
    """The SINTRAN files in a user's folder: every plain file but the side files (.xat, .xat.tmp)."""
    folder = os.path.join(root, user)
    if not os.path.isdir(folder):
        return 0
    n = 0
    for name in os.listdir(folder):
        if name.endswith(".xat") or name.endswith(".xat.tmp"):
            continue
        if os.path.isfile(os.path.join(folder, name)):
            n += 1
    return n


def has_user(root, name):
    """USERS.JSON has the user, matched without regard to case."""
    return any(u.get("name", "").upper() == name.upper() for u in _load(root)["users"])

def give_object_blocks(root):
    """Give every user of USERS.JSON the object blocks its folder's files need. Returns
    [(user, blocks before, blocks after)] for the users changed; raises RootError, writing nothing,
    for a user with more files than 16 blocks hold."""
    data = _load(root)
    changed = []
    for u in data["users"]:
        name = u.get("name", "")
        n = count_files(root, name)
        need = max(1, -(-n // ENTRIES_PER_BLOCK))
        if need > MAX_BLOCKS:
            raise RootError("%s has %d files: more than %d blocks of %d hold (%d)" %
                            (name, n, MAX_BLOCKS, ENTRIES_PER_BLOCK, MAX_BLOCKS * ENTRIES_PER_BLOCK))
        have = u.get("ndfs.object_blocks", 1)
        if need > have:
            u["ndfs.object_blocks"] = need
            changed.append((name, have, need))
    if changed:
        _save(root, data)
    return changed


def main(argv):
    if len(argv) < 2:
        print("usage: root_users.py ROOT [USER ...]", file=sys.stderr)
        return 2
    root = argv[1]
    if len(argv) == 4 and argv[2] == "--has":
        return 0 if has_user(root, argv[3]) else 1
    try:
        for name in argv[2:]:
            if not has_user(root, name):
                raise RootError("no user %s in USERS.JSON: make it with CREATE-USER first" % name.upper())
        for name, have, need in give_object_blocks(root):
            print("root_users: %s gets %d object blocks (had %d)" % (name, need, have))
    except RootError as e:
        print("root_users: " + str(e), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
