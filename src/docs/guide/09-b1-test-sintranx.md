# 9. The second test sintranx (port 5860)

[Guide index](README.md)

A second ready test sintranx, beside the one in [chapter 7](07-test-system.md) and separate from
the one you build and work on. Its programs are Norsk Data's and are never put in this repository.

## Where it is

Everything is in `~/sintranx-b1` in WSL:

| Folder or file | What it is |
|----------------|------------|
| `bin/sintranx` | sintranx built from the master branch (a debug build), copied here |
| `root/` | the SINTRAN root |
| `root/USERS.JSON` | SYSTEM and GUEST; SYSTEM's entry (enter count, date created, page quota and use, default file access) is copied from the pack `SI1.img` with ndmonlib `tools/users_json_from_pack.py` |
| `root/SINTRANX/settings/XMSG.json` | XMSG system number 900, system name SINTRANX |
| `root/SYSTEM/` | every program, see below |
| `start.sh` | starts it |

## Which program is where

All programs are in `root/SYSTEM/`, the folder a name typed at the @ prompt is looked up in after
your own ([chapter 3](03-programs.md)), so every user finds them. Type the name without the type
for a :PROG (or a :BPUN when there is no :PROG); add `:DOM` for an ND-500 program.

| What | Files | Where they came from |
|------|-------|----------------------|
| ND-100 programs | 537 :PROG and 242 :BPUN | every :PROG and :BPUN on every disc image of the ND archive (`ND_ARCHIVE` in `src/local.mk`), first copy of each name, taken out with `ndtool`; six on `HDD/1325.img` could not be taken out (FORTRAN-100-G02, DIR-BACKUP-D00, CVS's A, BM and SHF, PICDISP-10) |
| ND-500 programs | 18 :DOM, e.g. `PLANC-500-G00`, `LINKER-B01`, `LED-NEW`, `TRAP2` | four NFS-*-A00 from the archive (`c3/sintran_m/sintran_m.img`), the rest and TRAP2 by `src/tools/fill-run-root.sh` (nd-lang's oracle root) |
| Files programs read | :VTM, :ERR, :HELP, :INIT, :CNFG | `src/tools/fill-run-root.sh` |
| CONNECT-TO | `CONNECT-TO.PROG`, a copy of `COS-CONN-TO-E02.PROG` | sintranx has no reentrant subsystems, so the command is a program of that name ([chapter 7](07-test-system.md#connect-to)) |
| COSMOS file server | `COS-FA-SERV-E04.PROG` (also D00, F03), `COS-FS-ADMIN-E02.PROG` | archive, image `110.2/HD00_imaged - Copy.img` (user UTILITY) for the E versions |
| COSMOS file transfer | `COS-FILE-TRA-E02.PROG`, `COS-XFTRA-E02.PROG` (also D00, F03) | the same |
| COSMOS :MODE files | `COS-HENT-E04.MODE`, `COS-START-E04.MODE` and 12 more | NDInsight `SINTRAN/XMSG` |

The E versions of CONNECT-TO, the file server, the administrator and both file-transfer programs
were compared byte for byte with the copies in NDInsight `SINTRAN/XMSG`: the same.

## Starting and stopping it

In WSL:

    ~/sintranx-b1/start.sh

It starts `bin/sintranx` on `root/`, logged in as SYSTEM, with the MCP server on
127.0.0.1:5860 (`src/tools/sintranx_mcp.py`, `Sintranx(port=5860)`). The window opens on the
Windows desktop through WSLg; arguments after the command are passed on to sintranx. If port 5860
is in use, start.sh says so and does not start a second copy. Stop it by closing its window.

Without a window (for scripts):

    SDL_VIDEO_DRIVER=dummy SDL_RENDER_DRIVER=software ~/sintranx-b1/start.sh

## Tried on 10 December 2026

Without a window, a terminal opened over MCP, logged in as SYSTEM:

| Typed | Machine | What happened |
|-------|---------|---------------|
| `QED-1644L`, then `EX` | ND-100 | `QED 4.3`, the `*` prompt; EX went back to `@` |
| `TRAP2:DOM` | ND-500 | its three lines, then `@` |
| `CONNECT-TO` | ND-100 | stops before its first prompt: `GetEscLocalChars (230B) on a terminal other than 1 was not measured` (ndmonlib); a dump `CONNECT-TO-001:DUMP` is written in SYSTEM's folder |

Before the user entry and the XMSG name were given, CONNECT-TO stopped earlier: at 44B (a user
entry without the `ndfs.*` keys, ndmonlib BUGS M55) and then at 200B XSGNI (no XMSG system name).
