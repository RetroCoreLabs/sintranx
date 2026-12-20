#!/usr/bin/env python3
# sx_testdata.py - where the tests find the Norsk Data files that are never in this repository
# (BUGS.md S118).
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs
#
# One lasting folder holds them: SX_TESTDATA, else ~/sintranx-testdata. Its README.txt lists each file,
# where it was copied from and its sha256. A test's own variable (SX_COS_CONN_TO_PROG and the others,
# src/local.mk.example) still names a file or folder elsewhere when it is set.
#
# A file that is missing is a FAILED test that names the file and the folder, never a skip: a skipped
# test is not a passing one, and before S118 eleven tests said NOT RUN while the count stayed green.

import os
import sys

FOLDER = os.environ.get("SX_TESTDATA") or os.path.expanduser("~/sintranx-testdata")


def path(var, name):
    """The file the variable var names, else name in the test-data folder."""
    return os.environ.get(var) or os.path.join(FOLDER, name)


def folder(var):
    """The folder the variable var names, else the test-data folder."""
    return os.environ.get(var) or FOLDER


def need(paths, more=()):
    """Ends the test as FAILED (code 1) when a file of paths is missing; more: other missing things,
    already named."""
    missing = [p for p in paths if not os.path.isfile(p)] + list(more)
    if missing:
        print("FAILED: missing " + ", ".join(missing) + ". Copy the Norsk Data files into " + FOLDER +
              " (its README.txt lists each file, where it came from and its sha256) or set the test's"
              " variable (src/local.mk.example).")
        sys.exit(1)
