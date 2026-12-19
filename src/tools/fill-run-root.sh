#!/bin/bash
# fill-run-root.sh - put real Norsk Data programs into the SINTRAN root `make run` uses, so
# :PROG, :BPUN and :DOM files can be tried by hand. The programs are Norsk Data's and are not
# in this repository: they are taken from copies on this machine, named by two settings
# (put them in src/local.mk, which git ignores, or in the environment):
#
#   ND_ARCHIVE   the folder of SINTRAN disk images (the ND archive); :PROG and :BPUN files are
#                taken out of the images below with ndtool.
#   ND500_DOMS   a folder holding :DOM files; every *.DOM in it is copied
#                (default: the SYSTEM folder of nd-lang's oracle root, ~/npc-oracle-root/SYSTEM).
#
# Usage: fill-run-root.sh <root>. A program already in the root is left as it is. A source that
# is missing is named and skipped; the script never fails the build for it.
#
# Each file taken out of an image goes to the user it belongs to on that image (SYSTEM/X:PROG to
# SYSTEM, BPUN-FILES/X:BPUN to BPUN-FILES), as ~/sintranx-test/root is laid out, when the root's
# USERS.JSON has that user; otherwise to SYSTEM, and the line says so (this script makes no user:
# which slot CREATE-USER takes was not measured). At the end every user gets the object blocks its
# files need, as GIVE-OBJECT-BLOCKS would (tools/root_users.py; ndmonlib keeps SINTRAN's limit of
# 256 files a block, 16 blocks; BUGS S114, owner's decision 2026-12-19).
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 RetroCore Labs

set -u
ROOT=${1:?usage: fill-run-root.sh <root>}
HERE=$(cd "$(dirname "$0")" && pwd)
# In SYSTEM's folder: SINTRAN III's lookup at the @ prompt finds a program in the logged-in
# user's files, then in SYSTEM's (ndmonlib mon_command_program), so every user finds these.
DEST="$ROOT/SYSTEM"
mkdir -p "$DEST"
ND500_DOMS=${ND500_DOMS:-$HOME/npc-oracle-root/SYSTEM}

# The test program of this repository (nd-lang's TRAP2, see tests/data/README.md).
[ -e "$DEST/TRAP2.DOM" ] || cp "$HERE/../tests/data/TRAP2.DOM" "$DEST/"

# Image (relative to ND_ARCHIVE), file inside it, and the name it gets in the root. The list is
# the programs that started in sintranx on 2026-12-02 (banner and prompt printed); FMAC-1920C was
# refused by the loader and is left out. PED, S3-CONFIG and NOTIS-DS (with the files they read)
# were added 2026-12-04 to measure how far they get (docs/measurements-programs-ped-led-s3config.md).
PROGRAMS="
SI1.img SYSTEM/QED-1644L:PROG QED-1644L.PROG
SI1.img SYSTEM/NPL-1896D:PROG NPL-1896D.PROG
SI1.img SYSTEM/MAC-1628C:PROG MAC-1628C.PROG
SI1.img SYSTEM/GPM-2365B:PROG GPM-2365B.PROG
SI1.img SYSTEM/LOOK-FILE-2244E:PROG LOOK-FILE-2244E.PROG
SI1.img SYSTEM/BRF-EDITOR-1858F:PROG BRF-EDITOR-1858F.PROG
SI1.img SYSTEM/BRF-LINKER-C01:PROG BRF-LINKER-C01.PROG
SI1.img SYSTEM/DITAP-1880D:PROG DITAP-1880D.PROG
SI1.img SYSTEM/NRL-1935J:PROG NRL-1935J.PROG
c3/Tingo-HDD/raw/tingo_raw_debug.img SYSTEM/MAC-1415C:PROG MAC-1415C.PROG
c3/Tingo-HDD/raw/tingo_raw_debug.img SYSTEM/FTN-2090I:PROG FTN-2090I.PROG
c3/2024/WD0-M.IMG BPUN-FILES/QED-1644L:BPUN QED-1644L.BPUN
c3/2024/WD0-M.IMG BPUN-FILES/NPL-1896D:BPUN NPL-1896D.BPUN
c3/2024/WD0-M.IMG BPUN-FILES/MAC-1415C:BPUN MAC-1415C.BPUN
c3/2024/WD0-M.IMG BPUN-FILES/DITAP-1880D:BPUN DITAP-1880D.BPUN
c3/2024/WD0-M.IMG SYSTEM/PED-ENG-J:PROG PED-ENG-J.PROG
c3/2024/WD0-M.IMG SYSTEM/PED-ENG-J:HELP PED-ENG-J.HELP
c3/2024/WD0-M.IMG SYSTEM/UE-ERRORS-ENG-A:ERR UE-ERRORS-ENG-A.ERR
Mega64/nd120/WD0.IMG SYSTEM/S3-CONFIG-E01:PROG S3-CONFIG-E01.PROG
Mega64/nd120/WD0.IMG SYSTEM/S3-CONFIG-E00:CNFG S3-CONFIG-E00.CNFG
HDD/BIGDISK0-M.IMG SYSTEM/S3-CONFIGURATION:PROG S3-CONFIGURATION.PROG
HDD/BIGDISK0-M.IMG SYSTEM/S3-CONFIGURATION:CNFG S3-CONFIGURATION.CNFG
Frode/210691D04-NO/210691D04-NO-01D.img FLOPPY-USER/NOTIS-DS-NO-D04:PROG NOTIS-DS-NO-D04.PROG
Frode/210691D04-NO/210691D04-NO-01D.img FLOPPY-USER/NOTIS-DS-NO-D04:CONF NOTIS-DS-NO-D04.CONF
Frode/210691D04-NO/210691D04-NO-01D.img FLOPPY-USER/NOTIS-DS-NO-D04:NDPF NOTIS-DS-NO-D04.NDPF
"
# Not here: LED (LED-NEW.DOM, LED-FORTRAN-A01.DOM) comes with every *.DOM of ND500_DOMS below.

if [ -z "${ND_ARCHIVE:-}" ]; then
    echo "fill-run-root: ND_ARCHIVE is not set (src/local.mk): no :PROG or :BPUN files"
elif ! command -v ndtool >/dev/null; then
    echo "fill-run-root: ndtool not found: no :PROG or :BPUN files"
else
    TMP=$(mktemp -d)
    while read -r image inside name; do
        [ -n "$image" ] || continue
        owner=${inside%%/*}
        to="$ROOT/$owner"
        if [ "$owner" != SYSTEM ] && ! python3 "$HERE/root_users.py" "$ROOT" --has "$owner"; then
            echo "fill-run-root: no user $owner in $ROOT/USERS.JSON: $name goes to SYSTEM"
            to="$DEST"
        fi
        [ -e "$to/$name" ] && continue
        if [ ! -e "$ND_ARCHIVE/$image" ]; then
            echo "fill-run-root: $image not in ND_ARCHIVE: $name skipped"
            continue
        fi
        (cd "$TMP" && ndtool -x -F "$inside" "$ND_ARCHIVE/$image" >/dev/null 2>&1)
        got=$(find "$TMP" -type f | head -1)
        if [ -n "$got" ]; then
            mkdir -p "$to"
            mv "$got" "$to/$name"
        else
            echo "fill-run-root: $inside not found in $image: $name skipped"
        fi
        rm -rf "${TMP:?}"/*
    done <<< "$PROGRAMS"
    rm -rf "$TMP"
fi

if [ -d "$ND500_DOMS" ]; then
    for f in "$ND500_DOMS"/*.DOM; do
        [ -e "$f" ] || continue
        [ -e "$DEST/$(basename "$f")" ] || cp "$f" "$DEST/"
    done
else
    echo "fill-run-root: ND500_DOMS ($ND500_DOMS) is not a folder: only TRAP2.DOM"
fi

# Files the programs read when they start: terminal tables (:VTM, e.g. DDBTABLES-E:VTM), error
# texts (:ERR, UE-ERMSG-EN-C06:ERR) and the linker's own :INIT and :HELP. Without them
# LINKER-B01 says 'DDBTABLES ... :VTM' FILE DOES NOT EXIST and has no help, unlike the nd500x
# shell, whose SYSTEM folder holds them (ND500_SUPPORT, default ~/ND500USERS/SYSTEM).
ND500_SUPPORT=${ND500_SUPPORT:-$HOME/ND500USERS/SYSTEM}
if [ -d "$ND500_SUPPORT" ]; then
    for f in "$ND500_SUPPORT"/*.VTM "$ND500_SUPPORT"/*.ERR "$ND500_SUPPORT"/*.INIT \
             "$ND500_SUPPORT"/*.HELP; do
        [ -e "$f" ] || continue
        [ -e "$DEST/$(basename "$f")" ] || cp "$f" "$DEST/"
    done
else
    echo "fill-run-root: ND500_SUPPORT ($ND500_SUPPORT) is not a folder: no terminal tables"
fi
echo "fill-run-root: programs in $DEST: $(ls "$DEST" | grep -ciE '\.(prog|bpun|dom)$')"
# The object blocks every user's files need (refused by name past 16 blocks; nothing written then)
if [ -e "$ROOT/USERS.JSON" ]; then
    python3 "$HERE/root_users.py" "$ROOT" || echo "fill-run-root: the object blocks were not given"
else
    echo "fill-run-root: no $ROOT/USERS.JSON: no object blocks given"
fi
