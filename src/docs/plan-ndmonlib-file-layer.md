# Plan: one shared file layer in ndmonlib

> Moved here from the nd-lang repository on 2026-12-12. A path written `measurements/...`, `tests/...`, `tools/...` or `docs/...` in this page is in nd-lang, except the documents moved with it (`analysis-*`, `plan-*`, `cosmos-coverage`, `design-nd100-monitor-frontend`, `file-rights-xat-analysis`, `not-implemented-stops`), which now sit beside this page in sintranx `src/docs/`.

**Next:** step 1 - make MON 54B DeleteFile find its file the way MON 50B OPEN does, with a test
that deletes a file in the user's folder under the SINTRAN root.

The owner's rule: monitor calls share code, and all file work goes through one shared file-system
layer with a cache of open files and similar objects. Today that layer is
`src/support/mon_file_table.c` (open-file table, device reservations, abbreviated names) and
`src/support/mon_path.c` (SINTRAN name to host path). This plan lists what does not go through it
yet and the order to fix that.

The audit was read-only, on ndmonlib at commit 78b62bf with other sessions' uncommitted edits in
the tree; line numbers are from that tree and will move. Nothing in ndmonlib was changed.

## 1. Handlers that do host file work themselves

15 handlers call the C library on a host file directly (terminal `putchar`/`getchar` not counted).

| Handler | What it does itself | Lines |
|---|---|---|
| 54B DeleteFile | `fopen` to test, `remove` | 64-73 |
| 221B CreateFile | `fopen` to test, `unlink` a scratch file, `fopen "wb"` | 96-124 |
| 256B FullFileName | `access` to test for the file | 114 |
| 117B ReadFromFile | `fseek`, `fread`, `ferror`, `ftell` | 137-184 |
| 120B WriteToFile | `fseek`, `fwrite`, `fflush`, `ftell` | 135-186 |
| 74B SetStartByte | `fseek` | 51 |
| 62B GetBytesInFile | `ftell`, `fseek` to the end and back | 72-75 |
| 144B DeviceFunction | `fflush`, `fseek` to the end, `ftell`, `fseek`, `fread` | 127-150 |
| 1B InByte | `fgetc` on a file | 167 |
| 2B OutByte | `fputc` on a file | 128 |
| 24B Out8Bytes | `fwrite`, `fflush` | 99-105 |
| 503B InputString | `fgetc`, `feof` | 434-464 |
| 504B OutputString | `fwrite` | 150 |
| 412B FileAsSegment | `fflush` | 105 |
| 416B SaveND500Segment | `fflush` | 54 |

About 30 more file-system handlers are stubs of 25 to 40 lines that only answer an error (232B
rename, 233B, 236B, 237B, 231B, 253B, 5B, 6B, 7B, 10B, 235B, 220B, 270B, 271B, 272B, 251B, 252B,
311B, 213B, 215B, 216B, 217B, 241B to 245B, 250B, 273B, 274B, 44B). Each of them should be written
on top of the shared layer, not beside it.

## 2. The same logic in more than one place

16 spots, in 9 groups.

| What | Where |
|---|---|
| Own folder first, then SYSTEM, for a name with no user | `mon_path.c` 278-333 (exact name); `mon_file_table.c` 802-833 (abbreviated name); 256B 128-162 (abbreviated name again) |
| "A name starting SCRATCH- goes to the SCRATCH folder" | `mon_path.c` 218 and 307; `mon_file_table.c` 810; 221B 78 |
| SINTRAN name to host path | `mon_translate_path` (`mon_path.c` 187); `mon_build_host_path` (`mon_file_table.c` 1756, no root, no user, adds `.dat`), used by 54B 61 and as 221B's fallback at 92; a third fallback in `mon_file_table.c` 640-645 |
| Make the parent folder | `mon_path.c` 262-273; `mon_file_table.c` 647-660 |
| Find the last path separator | `host_last_separator` (`mon_file_table.c` 353); `is_host_separator` (`mon_path.c` 394); `host_base_name` (256B 34); inline in `mon_file_table.c` 649 and `mon_path.c` 265 |
| Owner of an open file and the full name `(PACK-ONE:USER)NAME:TYPE;1` | 256B 205-215 and 327B 111-120, the same block twice |
| Read a fixed SINTRAN name field, upshift | `copy_sintran_field` (327B 29); `name_eq` (257B 53); `to_upper` (`mon_path.c` 59); `sintran_upshift` (`mon_file_table.c` 476); `mon_config.c` 114 |
| Fill an object entry from the host file (dates, size, pages) | `mon_file_table.c` 969-974 and 1957-1968; page count `(bytes + 2047) / 2048` at 1179 and 1963; access bits are `0x1F1F` in one and `0x07` in the other |
| File size, position and existence | size by seek-to-end in 62B 72-75 and 144B 128-132; seek to the current position in 117B 135-152, 120B 133-150, 74B 51; existence by `fopen` (54B, 221B) or `access` (256B, `mon_path.c` 285) |

Error codes use two vocabularies: `mon_file_table.c` returns bare decimals (-46, -47, -52, -54,
-55, lines 588-612 and 793-840), the handlers use `MON_ERR_*` names. Date conversion has one place
(`unix_to_nd_date`, `mon_file_table.c` 1867) and is not duplicated.

**Root-escape check: none found.** `mon_parse_sintran_name` copies the user and the name into the
host path as they are (`mon_path.c` 110-160); nothing refuses `..`, `/` or `\`. A user part of
`(..)` or a name with a slash reaches a path outside the SINTRAN root. What SINTRAN III answers
for such a name is not measured.

## 3. The open-file table today, and what it lacks

What each slot holds today (`include/ndmon/mon_file_table.h`, `OpenFileEntry`): in use, scratch
flag, a copy of the 64-byte object entry, the current byte position, the open access code, block
size, the 73B max-bytes flag, the sequential-write length flag, segment mapping (412B), the host
path, one host `FILE*`, and the nesting depth that opened it (`open_gen`, pushed and popped around
317B). File numbers are 100B to 177B, one table for the whole process. Device reservations
(122B/123B) are a separate table keyed on device number.

What SINTRAN III has that the table does not (sources: SINTRAN III Users Guide ND-60.050.06 lines
1798, 2805, 3046, 3425; Monitor Calls ND-860228; NDInsight `SINTRAN/Filesystem/code-logic/file-io.md`):

- **Owner.** SINTRAN closes "all opened files for this user" (43B with -1); an RT program's LEAVE
  closes none. The table has no user and no "opened by an RT program" mark.
- **Permanent open.** 43B with 1 skips files set permanently open (236B), and LEAVE leaves them.
  No flag exists; 236B is a stub.
- **The scratch file is file number 100B.** 5B/6B read and write it, and 43B leaves it open. Here a
  scratch file is any `:TYPE` open at the first free number, deleted at close; 5B, 6B and 235B are
  stubs.
- **One object per file.** In SINTRAN two opens of one file share one object entry (open count at
  bytes 36-39). Here each open has its own copy and its own `FILE*`; a write through one is seen by
  the other only because 120B flushes every time.
- **The descriptor's own error checks.** RFILE/WFILE check the open status before any transfer
  (125B, 126B, 132B, 133B; `file-io.md` section 2). Here each handler checks access by itself.
- **Reservations of files.** Reservation is by device number only; a file number is not tied to it.
- **One body for delete, rename, set-temporary, set-permanent** (`MDLFI`/`MRNFI`/`STEFI`/`SPEFI`,
  `file-io.md` section 5). ndmonlib has 54B alone, through a different resolver, and three stubs.

Not checked here: whether temporary files, the friend/access check after name lookup (`GFIAC`),
and versions belong in step 2 or later; all three are open and not measured.

## 4. Steps, lowest risk first

Each step is one commit in ndmonlib, then nd-lang moves its submodule. Before and after each:
ndmonlib `ctest` (dispatcher, params, file_table, calling, command, mon_handlers), and in nd-lang
`moncall_host`, `moncall_nd500`, `e2e_host`, `tutorial_host` (run with `</dev/null`), plus the
nd500x shell-mode runs of PLANC-500 G and FORTRAN-500 K02 from `plan-monitor-calls.md` M6b, which
open, read, write and close files at volume.

1. **54B finds its file as OPEN does.** Replace `mon_build_host_path` in 54B with the same lookup
   50B uses; refuse to delete an open file only after measuring what SINTRAN answers. Guard: new
   M54 case in `tests/moncall`, goldens from lane 2. Then remove `mon_build_host_path` once 221B
   no longer falls back to it (owner's word needed for the removal).
2. **One name resolver.** A single function: SINTRAN name plus default type to user, name, type,
   host path, with one rule each for SCRATCH-, own-folder-then-SYSTEM (exact and abbreviated),
   ambiguity (057B) and not found (056B). 50B, 221B and 256B call it; the three copies in section
   2 go. Guard: `file_table` tests, M50, M221 and the 256B linker cases (FORTRAN-LIB-K).
3. **The root-escape check, inside the resolver.** Refuse `..`, `/`, `\` in the user and name parts;
   measure on lane 2 which error SINTRAN gives for each before choosing the code. Guard: unit
   tests for each refused form.
4. **One "SINTRAN file object".** User, name, type, version, host path, object entry, open count,
   host handle. The resolver returns it; the table holds pointers to it, so two opens of one file
   share it. Object entry filling (dates, size, pages, access bits) lives only here. Guard:
   `file_table`, 41B and 257B cases, a new test that opens one file twice and writes through both.
5. **Shared byte operations.** read, write, seek, size, flush on the file object; 117B, 120B, 74B,
   62B, 144B, 1B, 2B, 24B, 503B, 504B, 412B, 416B call them and keep no `fseek`/`ftell` of their
   own. The open-status checks (125B, 126B, 132B, 133B) go here once. Guard: M1, M2, M62, M76 and
   the compiler runs.
6. **Shared name and owner output.** One function builds `(PACK-ONE:USER)NAME:TYPE;1` for 256B and
   327B; one reads fixed SINTRAN name fields and upshifts. Guard: 256B and 327B unit tests.
7. **One error vocabulary.** The layer returns `MON_ERR_*` codes; the bare decimals go. Guard: the
   full suites, since every code is checked by a golden.
8. **The SINTRAN open model.** Owner and RT mark per open, permanent-open flag, the scratch file at
   100B, close-all by 43B -1 / 1 and LEAVE as the Users Guide says. Each rule measured on lane 2
   first. Then 236B, 235B, 5B, 6B are written on the layer. Guard: new M43, M235, M5/M6 cases.
9. **Delete, rename, set-temporary, set-permanent as one operation**, as SINTRAN's `MDLFI` body;
   54B, 232B, 233B and the permanent arm call it. Guard: new M232, M233 cases from lane 2.
10. **The remaining stub handlers** (directory, object entry, page and block calls) are written on
    the layer, one at a time, each with its lane-2 case.
