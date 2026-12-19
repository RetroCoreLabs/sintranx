#!/usr/bin/env python3
# test_root_users.py - tools/root_users.py (ctest entry root_users_tool): the users and object
# blocks fill-run-root.sh leaves in a SINTRAN root (BUGS S114, owner's decision 2026-12-19).
#
# A user holds ndfs.object_blocks blocks of 256 file entries (1 when absent, as CREATE-USER gives;
# 16 at most) - ndmonlib a516c9f, measured on lane 2 (nd-lang docs/measurements/
# user-file-limit-2026-12-18.md). A tool that puts files into a user's folder gives the user the
# blocks those files need, as GIVE-OBJECT-BLOCKS would; more files than 16 blocks hold is refused.
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
# Usage: test_root_users.py <folder of tools/root_users.py>
import json
import os
import shutil
import sys
import tempfile

sys.path.insert(0, sys.argv[1])
import root_users  # noqa: E402

bad = []


def check(ok, what):
    if not ok:
        bad.append(what)


def users(root):
    with open(os.path.join(root, "USERS.JSON"), encoding="utf-8") as f:
        return {u["name"]: u for u in json.load(f)["users"]}


def put(root, user, n, prefix="F"):
    os.makedirs(os.path.join(root, user), exist_ok=True)
    for i in range(n):
        open(os.path.join(root, user, "%s%d.DATA" % (prefix, i)), "w").close()


tmp = tempfile.mkdtemp(prefix="sxrootusers")
try:
    root = os.path.join(tmp, "root")
    os.makedirs(root)
    with open(os.path.join(root, "USERS.JSON"), "w", encoding="utf-8") as f:
        json.dump({"comment": "kept", "users": [
            {"name": "SYSTEM", "directory_index": 0, "user_index": 0, "other": 7},
            {"name": "GUEST", "directory_index": 0, "user_index": 9},
            {"name": "BIG", "directory_index": 0, "user_index": 3, "ndfs.object_blocks": 5}]}, f)

    # The files of a user: every file but the side files (.xat, .xat.tmp).
    put(root, "SYSTEM", 3)
    open(os.path.join(root, "SYSTEM", "F0.DATA.xat"), "w").close()
    open(os.path.join(root, "SYSTEM", "F1.DATA.xat.tmp"), "w").close()
    check(root_users.count_files(root, "SYSTEM") == 3, "side files are not files")

    # A user is matched without regard to case. The tool makes no user (which slot CREATE-USER takes
    # was not measured): a user that is not there is refused by name, and nothing is written.
    check(root_users.has_user(root, "guest") and not root_users.has_user(root, "GAMES"), "has_user")
    check(root_users.main(["root_users.py", root, "--has", "GUEST"]) == 0 and
          root_users.main(["root_users.py", root, "--has", "GAMES"]) == 1, "--has")
    before = open(os.path.join(root, "USERS.JSON"), encoding="utf-8").read()
    check(root_users.main(["root_users.py", root, "GAMES"]) == 1, "a missing user is refused")
    check(open(os.path.join(root, "USERS.JSON"), encoding="utf-8").read() == before, "refused: nothing written")

    # Blocks: 256 files fit one block, 257 need two; 834 (the B1 root's SYSTEM) need four.
    put(root, "SYSTEM", 834)
    put(root, "GUEST", 256)
    put(root, "BIG", 10)
    changed = root_users.give_object_blocks(root)
    u = users(root)
    check(u["SYSTEM"]["ndfs.object_blocks"] == 4, "834 files: 4 blocks")
    check("ndfs.object_blocks" not in u["GUEST"], "256 files: the one block a user has, nothing written")
    check(u["BIG"]["ndfs.object_blocks"] == 5, "blocks are never taken away")
    check(changed == [("SYSTEM", 1, 4)], "what changed: %r" % (changed,))
    check(u["SYSTEM"]["other"] == 7, "other keys kept")
    with open(os.path.join(root, "USERS.JSON"), encoding="utf-8") as f:
        check(json.load(f)["comment"] == "kept", "the top keys kept")

    # More than 16 blocks (4096 files) hold: refused by name, USERS.JSON not changed.
    put(root, "GUEST", 4097, "G")
    before = open(os.path.join(root, "USERS.JSON"), encoding="utf-8").read()
    try:
        root_users.give_object_blocks(root)
        check(False, "4097 files refused")
    except root_users.RootError as e:
        check("GUEST" in str(e) and "4096" in str(e), "the refusal names the user and the limit: %s" % e)
    check(open(os.path.join(root, "USERS.JSON"), encoding="utf-8").read() == before, "nothing written")
finally:
    shutil.rmtree(tmp, True)

for b in bad:
    print("FAIL " + b)
print("root_users: " + ("passed" if not bad else "%d failed" % len(bad)))
sys.exit(1 if bad else 0)
