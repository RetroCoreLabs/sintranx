# Plan: several directories

Next: step 1 (a test of the directory table in ndmonlib). Outstanding work only. Nothing here is built.

"Directory" is SINTRAN III's word for one disc or floppy with a name, its users and their files:
`(DIRECTORY:USER)NAME:TYPE;VERSION`. It is not a host folder.

The owner's request (2026-12-02), in his words: "can we plan to have multiple DIRECTORIES ? one
directory is the native file system. One or more will be HDD or floppy images mounted - and the names
in the .IMG decides the DIR name. For the DIR name for the sintranx file system, i dont want it to
collide with default PACK-ONE or PACK-TWO , so lets have this as a config, but we can default call it
PACK-X. ndmonlib must use the ndfs c code to mount zero or more .img files and the ndmonlib code looking
for files via filenames must support rouiting based on directory name, and defult directory name (PACK-X)
could also be a config. File explorer must also have the option to swtich directory. later we will exgend
filebrowser to have one more level, COSMOS machine id".

**In force: the owner's two later decisions (2026-12-02).** They replace the PACK-X default and the rule
that the name in the .IMG always decides:

1. "ok, lets turn it around. Lets do our main filesystem will be PACK-ONE, and when mounting other disks we
   can give an aliase for the HDD directory so we dont use the directory name in the HDD .IMG file. But i still
   want to be able to configure what we call the sintranx main dir"
2. "yes, read write! the ndfs library support both. just be careful with setting the xat/ndfs fields correct
   and map users via name not user id - user id's can be very different from diretory to directory but the
   name should be the key"

Sources: *manual* = read there; *code* = read in the code at sintranx f100034, ndmonlib 9371a37,
norskdata-ndfs c4d71b1 (WSL checkout); *carve* = NDInsight's disassembly notes; *inference* = marked so.
Nothing was run or measured for this plan.

Short names used below:

| Short | File |
|---|---|
| REF | NDInsight `Reference-Manuals/ND-60.128.5 EN SINTRAN III Reference Manual.md` |
| UG | NDInsight `Reference-Manuals/ND-60.050.06 SINTRAN III Users Guide.md` |
| TS | NDInsight `Reference-Manuals/ND-60.132.03 SINTRAN III Timesharing Batch Guide.md` |
| SUP | NDInsight `Operations/SINTRAN/ND-30.003.007 EN SINTRAN III System Supervisor.md` |
| MC | NDInsight `Reference-Manuals/ND-860228-2-EN SINTRAN III Monitor Calls.md` |
| GFILI | NDInsight `006-S3FS/GFILI-COMPLETE-CARVE.md` (carved L07 segment notes) |
| FLPAR | NDInsight `006-S3FS/FLPAR-MDEAB-FILENAME-RESOLVER-CARVE.md` |

## 1. What SINTRAN III does

### Names

| Rule | Source |
|---|---|
| A directory has a name of up to 16 characters, kept on the disc itself | UG 5085, 1529 |
| Full file name `(directory:user)file:type;version`; on another machine `system(user(password:project)).(directory:user)file:type;version` | UG 1527; REF 4836; MC glossary "File name", page 650 |
| `(PACK-TWO:)NAME:TYPE` (no user) is used in an example | ND-60.133.02A Real Time Guide 2711 |
| An owner may give the directory name alone in the parentheses | UG 1519. How it is told from `(USER)` is not found: measure |
| A directory name may be shortened; none fits: 026B DIRECTORY NOT ENTERED; two fit: 027B AMBIGUOUS DIRECTORY NAME; a whole name wins | FLPAR 128-138 (GDIRI); UG 10316-10317 |
| ENTER-DIRECTORY takes the name found on the device; the given name must match it or be a short form of it | REF 4685 |
| Without a name the directory on the unit is entered "as long as no other directory with the same name already is entered" | REF 4688. The error number is not given; 032B DIRECTORY ENTERED (UG 10331) is an inference |

### Main and default

| Rule | Source |
|---|---|
| The first directory entered is the main directory, and it is always a default directory | UG 5087, 1412; REF 8718 |
| All users must exist in a main directory; the log-in looks for name and password in the main directories, lowest directory index first | SUP 6591, 6612; UG 1408 |
| Friends, their rights and the password are kept in the **main** directory | UG 1408 |
| Friends must belong to the same main directory; at most 8 | REF 2189, 9023; 257B USER DOES NOT EXIST IN THE SAME MAIN DIRECTORY AS YOU |
| A floppy cannot be a main directory | SUP 6602; REF 9022 |
| Any number of directories can be default. A user's default directory is the default directory with the lowest index **where the user has space**; it is used when the name has no directory | SUP 6608-6610; TS 2064 |
| Example: SYSTEM has PACK-ONE, DORIS has PACK-TWO, HARRY (no space anywhere) has none | SUP 6626-6639 |
| A user with space in two default directories "must still specify the directory name" | UG 1412; REF 8719 |
| A user is created on a main directory first, then on others; space is given per directory | REF 2266; UG 1406, 5284 |
| The user's default file access is listed only for a main directory | TS 3332 |

The owner's "default directory" setting therefore is SINTRAN's "default directory" with the lowest
index. There is no single default directory for everybody in SINTRAN III.

### How a name with no directory is found

1. The user's default directory (carve: GDEFD, GFILI 158).
2. On 56B or 57B, and only when **no user was named**, the next directories (carve: GDIRT loop, GFILI 133-143,
   159). Which directories the loop takes is not decoded: measure.
3. User SYSTEM, found by name, in its directory (GFILI 144-149, 160).
4. 56B NO SUCH FILE NAME.

A named user stops steps 2 and 3 (GFILI 140, 162). Programs: command table, reentrant table, :PROG of the
user's default directory, then SYSTEM's default directory (REF 7322-7326; SUP 4286-4291).
ndmonlib has step 1 and step 3 only (`src/support/mon_path.c`, `mon_translate_path_lookup`).

### Enter, release, commands

| Command | Rule | Source |
|---|---|---|
| ENTER-DIRECTORY name,device,unit | SYSTEM for a hard disc, any user for a floppy. "All open files are closed" and enter counts set to 0 - whether that is the new directory's files or everybody's is not said | REF 4684-4690 |
| RELEASE-DIRECTORY name | SYSTEM for a hard disc, any user for a floppy. Refused while a file is open on it (041B) or a user is logged in with it as main or default. Main must be last (042B) | REF 7440-7445; UG 1402, 10338-10339 |
| SET-DEFAULT-DIRECTORY, CLEAR-DEFAULT-DIRECTORY, SET-MAIN-DIRECTORY, CLEAR-MAIN-DIRECTORY | SYSTEM (floppy: any user may set or clear default; never main). A default or main directory some user is logged in with cannot be cleared | REF 8717-8720, 1602-1604, 1664-1666, 9018-9023 |
| LIST-DIRECTORIES-ENTERED name,file | all users; `DIR INDEX 1: DISC-2-75MB-1 UNIT 0 SUBUNIT 0: PACK-ONE` | REF 5682-5699 |
| DIRECTORY-STATISTICS name,file | all users; `DIR INDEX 0: DISC-75MB-1 UNIT 0 : name`, `(MAIN AND DEFAULT DIRECTORY)`, pages | REF 4055-4080 |
| RESERVE-DIRECTORY, UNRESERVE-DIRECTORY; 246B, 247B | a directory kept for special use: nobody else opens files on it; all files closed first | 246B YAML; REF 7729-7735 |

Others in ndmonlib's command list, all not built: CREATE-, RENAME-, COPY-, SAVE-, TEST-, REGENERATE-,
UNLOCK-, DUMP-DIRECTORY-ENTRY, CHANGE-DIRECTORY-ENTRY, SET-DIRECTORY-UNAVAILABLE / -AVAILABLE
(`metadata/sintran_commands.txt`).

The disc itself says "entered by system N" (extended information block, flag word bit 15); entering a disc
another system has entered is an error (NDInsight `SINTRAN/Filesystem/code-logic/enter-directory.md`,
CHDSI; ndfs `include/ndfs/master_block.h`, NDFS_EXT_FLAG_ENTERED).

Not found: how many directories SINTRAN allows; what a write to a write-protected floppy answers through a
file call (175B WRITE-PROTECT VIOLATION exists, REF 18551 and 19791).

## 2. What exists today

### The NDFS C library

| Question | Answer | Source |
|---|---|---|
| Repository, licence | `RetroCoreLabs/norskdata-ndfs`, part `ndfs-c`. MIT. ndmonlib is MIT, sintranx GPL-2.0-only: MIT code may go into both | `LICENSE` of the three |
| Language, build | C99, CMake, static library `ndfs` 0.0.9; no other library needed | `ndfs-c/CMakeLists.txt` 1-63 |
| Submodule of | nd100x (`template-glass/external/norskdata-ndfs`, at 2d394b3) and norskdata-software-archive. Not of ndmonlib, nd500x or sintranx | `.gitmodules` of each |
| Inside another build | its tests and ndtool are always added, and ndtool's include folder is `CMAKE_SOURCE_DIR`: an option to leave both out is needed | `ndfs-c/CMakeLists.txt` from "Tests" on |
| Threads | one handle must not be used by two threads, also not for reading (page cache) | `include/ndfs/block_io.h`, THREAD-SAFETY |
| Memory | 8 pages of cache, plus the user and object entries | `src/filesystem.c` 55-110 |
| Image on the host | `ndfs_open_file(path, read_only)`, or `ndfs_open_block` with our own page functions. No host lock on the file | `block_io.h`; `src/backend_stdio.c` |
| HDD and floppy | the same page format; one directory in one file. Disc-label layouts with several directories in one image (subunits): no call for it found | `include/ndfs/filesystem.h`, `docs/NDFS-FORMAT.md` |
| Name | `ndfs_get_directory_name`, from the master block, 16 characters | `filesystem.h` 73 |
| Users, quota, friends, default access | `ndfs_get_users`, `ndfs_list_friends`, `ndfs_get_default_file_access` | `filesystem.h` |
| Files | `ndfs_get_object_entries` (access word, dates, open counts, pages, bytes, slot) | `object_entry.h` |
| Reading | whole file (`ndfs_read_file`), or page by page: `ndfs_get_file_blocks` then `ndfs_read_disk_page`; block 0 is a hole | `filesystem.h` 105, 135, 563 |
| Writing | yes, whole files and file administration; not yet an open file written in parts. Section 3, "What the library can write" | `src/filesystem.c`, read there |
| Entered flag | `ndfs_release_directory` clears it; nothing in `filesystem.c` sets it (the callers of `ndfs_mb_write_extended` are 3136 release, 4876 fsck and image_creator.c 388) | `filesystem.c` 3119 |
| Parity | none by itself: bytes as stored, or strip / set on request | `filesystem.h` 93-97 |
| Damage | a page that cannot be read is counted, not hidden (`ndfs_get_damage_report`) | `filesystem.h` 639 |

The date call `ndfs_set_file_dates` is in c4d71b1, which is not pushed; that is with the owner already.

### ndmonlib: where a name becomes a host file

| Place | What it assumes |
|---|---|
| `src/support/mon_path.c`, `mon_parse_sintran_name` | reads `(DIR:USER)`, throws DIR away |
| `mon_translate_path`, `mon_translate_path_lookup` | one root: `<root>/<USER>/<NAME>.<TYPE>`; SYSTEM by name; SCRATCH- names to SCRATCH; makes the folder |
| `mon_check_sintran_name` (include `mon_path.h` from 156) | refuses a directory part by name ("not measured"). Used by DELETE-FILE, 54B, COPY-FILE, programs and the editor |
| `mon_path_owner` | the user is the folder name in a host path |
| `src/support/mon_file_table.c` | `OpenFileEntry` holds `FILE*` and a 256 byte host path (`mon_file_table.h` 129-130); `opendir` / `stat` / `fopen` in lookup, listing, copy, dates, scratch; SYSTEM's folder written out in 50B's fallback (1439) |
| `src/support/mon_command.c` | 750: `<root>/SYSTEM/NAME.DOM`; 1054: `PACK-ONE` in LIST-FILES |
| `src/support/mon_config.c` | USERS.JSON of the root; each user has `directory_index` |
| `src/support/mon_xat.c`, `mon_parity.c` | the side file beside the host file; folder `<root>/<USER>` |
| `src/support/mon_terminal_types.c` | looks in the root |
| handlers with `PACK-ONE` written in | 256B (249-251), 327B (142-144), 421B (133-173) |
| handlers that use `host_file` or `host_path` themselves | 1B, 2B, 24B, 43B, 54B, 62B, 74B, 117B, 120B, 144B, 221B, 256B, 257B, 327B, 412B, 413B, 416B, 421B, 503B, 504B |

Calls that take or give a directory. The list in the task had three names that are other calls: 220B is
DirectOpen, 232B RenameFile, 260B UserControl.

| Call | Today |
|---|---|
| 143B ExecutionInfo, 217B GetAllFileIndexes | directory index from USERS.JSON |
| 214B GetUserName | 26B for a directory index no user has (measured: (1,0) on lane 2) |
| 213B, 215B, 216B, 243B, 244B, 245B, 246B, 247B, 250B, 253B, 270B, 271B, 273B, 274B, 311B, 232B, 231B, 44B | stubs that give an error |
| 50B, 54B, 220B, 221B, 237B, 256B, 257B, 327B, 70B | take a file name |

Reservations (`include/ndmon/mon_session.h`, MonSystem) and open files (per session) know nothing of
directories; the checks between sessions are missing for every file (sintranx BUGS S17).

### The programs' loaders

nd100x `nd100_run_load` and nd500x `nd500_run_stage_dom` take a **host path** and open it themselves
(`nd100_run.h` 59-63; `nd500_run.h` 98-100, which wants `<root>/<USER>/<NAME>.DOM`). A program on an image
has no host path.

### sintranx: what assumes one directory

| Place | Assumption |
|---|---|
| `core/core.c` 27, `app/main.c` (`--root`) | one root, given to `mon_config_set_sintran_root` |
| `run/run.c` (root in SxRunner; user check 243; `mon_command_program` 469) | the program is a host path |
| `run/program_find.c` | host folder; used only by tests (plan-sessions.md 368) |
| `native/native.c` 103, 156, 228-231, 321; `native.h` 96-150 | user list of the root; a file is (user, NAME:TYPE); rights through a host path |
| `native/nativetext.c` 91, 135, 163, 337 | `(USER)NAME:TYPE` |
| `apps/files.c` 90, 204, 339 | users of the root, `(USER)NAME:TYPE` started |
| `apps/editdialogs.c` 169, 186, 248 | the same, in the open and save dialogs |
| `session/`, `login/`, passwords | USERS.JSON; a user is a name |
| `mcp/` | user names for log-in; terminals |
| `src/tools/fill-run-root.sh` | `<root>/SYSTEM` |

## 3. Design

### The directory table (in ndmonlib, MonSystem)

One entry a directory; its place is the directory index.

| Field | Native | Image |
|---|---|---|
| name | setting, default `PACK-ONE` | the alias when one is given, else the name in the master block. The image is not renamed |
| kind | host folder | NDFS image |
| name on the disc | - | kept beside the alias, shown only in the Files window's mount text |
| host path | the root | the .IMG file |
| read only | no | when mounted so, or a reason in "Damage guard" |
| main | yes | no (section "Users") |
| default | yes | by setting |
| handle, damage text, open files | - | ndfs handle, opened and used only on the kernel thread |

The table is filled before the first program and changes only through one call to enter and one to release,
both on the kernel thread. That fits ndfs's one-thread rule.

**Name in ndmonlib.** The library's own default stays `PACK-ONE`, so nothing changes for the nd100x and nd500x
shells or the comparisons with lane 2. sintranx uses the same default; a setting changes it.

**Default directory.** The directory named by the setting gets directory index 0; the others follow in the
order they are mounted. With SINTRAN's own rule "lowest index where the user has space" it is then
everybody's default who has space on it, and the rule itself is not changed. The native directory stays main
and default. "Has space": on an image, `pages_reserved` above 0 in its user entry; on the native directory,
any user in USERS.JSON unless `ndfs.pages_reserved` is there and 0 (ours: the host tree has users
without a quota).
USERS.JSON's `directory_index` is then an old copy: 143B, 214B and 217B take it from the table; the
key is still read by nobody else and is kept.

**Names and aliases.** The alias replaces the disc's own name everywhere in sintranx: file names, 256B, 327B,
421B, lists, windows. Only the Files window's mount text also shows the disc's own name.

A valid native name or alias: 1 to 16 letters, digits and hyphens (CREATE-DIRECTORY, REF 2068 onwards,
"maximum of 16 alphanumeric characters, including the hyphen"). Lower case is made upper case. Anything else is
refused with the reason; nothing is cut or changed. RENAME-DIRECTORY (REF 7556) refuses a new name that is entered
on another unit; ENTER-DIRECTORY the same (REF 4688). So:

- alias, or name without alias, equal to the native name, another image's name or alias: the second mount is
  refused, and the text says to give an alias. The native directory is always first, so it wins;
- an image PACK-ONE without an alias while the native one is PACK-ONE: refused, "give an alias". Two packs both
  named PACK-ONE can be mounted with two aliases;
- the disc's own name is not a second name: with alias OLDPACK, `(PACK-ONE:...)` never means that image;
- an alias that is a short form of another name (PACK and PACK-ONE) is allowed: a whole name wins, and a short
  form that fits two gives 027B (FLPAR 128-138);
- a disc whose own name is not valid (empty, other characters): mountable only with an alias;
- one image file mounted twice, also under two aliases: refused (compared by the host's file identity).

| Reads the name | Answers |
|---|---|
| 256B, 327B, 421B | the alias or native name of the file's directory; today PACK-ONE is written in |
| LIST-FILES, LIST-DIRECTORIES-ENTERED, DIRECTORY-STATISTICS, LIST-USERS and the like | the same |
| a program that reads page 0 of the image itself | the disc's own name |

### Settings

The owner's decision: settings are SINTRAN files, SYSTEM's (plan-native-apps.md, "Where settings and logs
live"). The store does not exist. It also lies on the native directory, so the native directory must be up
before it can be read. So two things are known before any file is read: the root and the native name.

| Key | Meaning | Default |
|---|---|---|
| `directory.native` | the native directory's name | PACK-ONE |
| `directory.default` | the name that gets index 0 | the native name |
| `directory.image.N` | host path of an image, in mount order | none |
| `directory.image.N.alias` | its name in sintranx | the disc's own name |
| `directory.image.N.access` | `write` or `read` | `write` |

Until the store exists, and after it for a test run: `--directory NAME`, `--default-directory NAME`,
`--image FILE[,alias=NAME][,read]` (many times). The command line wins over the keys. A default directory that
is not mounted: sintranx starts with the native directory as default and says so in a notice; it does not stop.

### Finding a file

One routine in ndmonlib takes a name and gives (directory, user, name, type, version); nothing else
decides where a file is. All of 50B, 54B, 220B, 221B, 237B, 256B, 257B, 327B, 70B and the commands call it.

1. Parse `(DIR:USER)`, `(DIR:)`, `(USER)`, no parentheses. The form is told by the ':' only; `(X)` is a user
   until lane 2 says otherwise (UG 1519).
2. A `SYSTEM.` or `NODE(...).` part before the parentheses: stopped by name, kept for COSMOS (section 4).
3. Directory named: look it up in the table by SINTRAN's comparison (whole, short, 026B, 027B).
4. No directory, user named: the named user's default directory, only there.
5. No directory, no user: the caller's default directory; then, as measured, the others; then SYSTEM's.
   Only the own directory and SYSTEM's until lane 2 has measured the loop between.
6. Create: never leaves step 3 or the user's default directory; a user with space nowhere gets 073B NO SPACE
   IN DEFAULT DIRECTORIES (text read, case not measured).

A program or mode file with `(PACK-ONE:...)` in it keeps working with the default native name. When the setting
gives the native directory another name, it gets 026B as on SINTRAN III unless something else is named PACK-ONE.

### Keeping a file: one store, two kinds

`OpenFileEntry` gets a small table of functions (open, read at, write at, size, set size, close) in place of
`FILE*`, and a directory and user of its own in place of "the folder in the path":

- **host store**: what it does now, unchanged.
- **image store**: page reads and writes through ndfs (section "What the library can write"). A hole reads as 0 in a 117B or a byte read only when lane 2 says
  so; SINTRAN gives NO SUCH PAGE for a hole in some paths (ndfs `filesystem.h` 143-157), so a hole stops the
  call by name until measured.

No host file call in handlers; the list in section 2 is moved to the store, in step 2, with no change in
what they answer. ndmonlib is changed only by nd-lang.

### What the library can write

"The ndfs library supports both" is right for whole files and for the administration of a directory. It is not
yet right for what SINTRAN's file calls do: open, write one page or byte, close. The list is from reading every
function of `src/filesystem.c` (lines given) at c4d71b1, with `xat.c`, `object_entry.c`, `backend_stdio.c`.

| Writes today | Line |
|---|---|
| whole file made or overwritten, with holes, parity and access word | 2543-2709 |
| empty contiguous file | 2786 |
| bytes changed in place in pages that exist | 3557 |
| delete, rename | 2874, 2931 |
| users, quota, password cleared, friends, default access, object blocks | 3014-3360, 3434, 3694-3760 |
| access word, three dates | 3617, 3633 |
| one raw disc page (no allocation, not committed until something else commits) | 5285 |
| clear the entered flag; fsck with undo | 3119, 4935, 5035 |

Missing or unsafe for us; each is a request in section 6:

| No. | What | Where |
|---|---|---|
| W1 | Open by object, not by path. A path has no version: `parse_path` cuts the type to 4 characters, so `NAME:SYMB;2` becomes `NAME:SYMB`; `find_object` takes the first match, and a name without a type matches any type | 310-371, 396-445 |
| W2 | Add one page to a file (index and sub-index), fill a hole. Patch refuses past the end and in a hole | 3579, 3586 |
| W3 | Write into a contiguous file that is made but empty: the block list is as long as the byte count, so it is empty | 3466 onwards, `logical_pages` |
| W4 | Set the byte count alone (73B, close) | only inside the writers, 1772, 1882, 1953 |
| W5 | Set current and total open count, header bits 14, 12 and 11 | stored by `object_entry.c` 173-175; header kept from the disc, 144-149; no caller may set them |
| W6 | Set the entered flag and system number | only cleared, 3119 |
| W7 | A write over the quota must fail. Today the user's `pages_reserved` is raised silently | 2688-2695, 2829-2834 |
| W8 | An overwrite must keep file type flags (it sets INDEXED alone) and byte 32 of a new file must be given by the caller | 1961, 1810, `ndfs_oe_init` |
| W9 | Safe order: the old blocks are freed, and may be reused, before the entry points to the new ones. The notes of the format say bit file, user, object (`docs/NDFS-FORMAT.md` 643); the code makes object, user, bit file (1972-1974) and the cache writes in slot order (183) | 1939-1974 |
| W10 | A failed page write in the middle: `write_object_page` and `write_bit_file` results are not checked | 1831-1833, 1972-1974, 2923-2925 |
| W11 | Flush to the disc itself, not only to the host (`fflush` only) | backend_stdio.c 60 |
| W12 | `find_user_by_name` is by name, but `resolve_user_ref` (friends, default access) takes a name made only of digits as an index. ndmonlib must never pass such a name | 3165-3185 |
| W13 | Rename ignores the user of the new path and does not refuse a name already there | 2931-2966 |
| W14 | A path without a user means the first user of the pack: ndmonlib always gives the user | 2626-2633 |

Rewriting the whole file at every close instead of W2 to W4 is not planned: it changes the pages SINTRAN would
have kept, loses holes and dates, and a crash in it loses the file.

Reading needs nothing new.

### Users, rights, quotas, dates, reservations, parity on an image

| What | Native directory | Image |
|---|---|---|
| Log-in, password | USERS.JSON | never: images are not main |
| Who is who | - | by **name**, see "Users by name" |
| Owner of a file | folder's user | the object entry's user on that image |
| Friends | USERS.JSON | USERS.JSON (main directory): UG 1408. The image's own friend list is not used or changed |
| Password word on the image | - | not read |
| Access word of a file | .xat side file | object entry |
| Default access for a new file | USERS.JSON | USERS.JSON of the main user (inference from TS 3332), given to the writer by us, not taken from the image's user entry (create_new_file 1803-1808) |
| Quota | USERS.JSON `ndfs.pages_*` | the image's user entry (manual: space is per directory) |
| Dates, open counts, bytes, pages, slot (217B) | .xat, USERS.JSON `object_indexes` | object entry; section "Every field" |
| User index (143B, 214B, 217B) | USERS.JSON | `user_index` of the entry on that image |
| Reservations, "opened by another user" (155B, 156B) | per file | per file, the same table; key is directory, user, name, type, version. Missing for all files today (S17); rules in nd-lang `docs/measurements/log-in-out-2026-12-02.md` |
| Text parity | .xat `ndfs.parity` | as stored: bit 7 is on the disc already, so no conversion and no .xat |
| Scratch | `(SCRATCH)SCRATCHnn` of the native directory | never on an image; lane 2 has it in (PACK-ONE:SCRATCH), its main directory (log-in-out-2026-12-02.md 157) |
| Crash dumps, settings, logs | native | never |

Log-in as an image's user is not possible; the image must not change who may log in. Making an image
main would mean log-in from its user file: not planned.

### Users by name

The key is the user name, any case. An index belongs to one directory and is looked up there, by name, when a
call must give or take one; it is never compared between two directories and never copied from one to another.

| Where an index is kept or compared | What it means | Rule |
|---|---|---|
| object entry byte 34, object index, versions (`object_entry.h`; ndfs `user_index`) | owner on that disc, fixed by the slot | found by name in that disc's user file; a new file gets that disc's index (create_new_file 1750) |
| file number (217B, 274B, 273B) | slot in that user's own region | with (directory, user of that directory) only |
| ndfs delete and friends (2901, 3251) | index inside the same image | stays inside the image: right as it is |
| friends of an image's user entry | index on that disc | not used. USERS.JSON `ndfs.friends` holds names ("NAME=LETTERS"), used for all directories |
| friends given or listed on an image (ndfs call) | index or digits read as index (W12) | not called by ndmonlib |
| `ndfs.user_index` in a .xat | the index on the disc the file came from | a copy of where it was; ndmonlib does not read it. `ndfs_xat_to_object` (xat.c 160) would put it into an entry: that function is not used |
| `ndfs.user_name`, `rights.owner` in a .xat | a name | the name decides, then the folder; the index never |
| USERS.JSON `user_index`, `directory_index` | index on the native directory | 143B, 214B, 217B, 41B of a native file; the directory part comes from the table |
| 143B, 213B, 214B, 217B, 250B, 273B, 274B, 215B, 216B, 41B | (directory index, user index) | translated to and from a name at the edge of the call with that directory's list. 214B of (1,n) is image user n; 213B gives the index of the name in the directory asked for |
| quota (USERS.JSON `ndfs.pages_*`; image user entry) | by user | by name in each |
| reservations, open files | by session and file | user name in the session; the file key is directory, owner name, name, type, version |
| rights on a file | owner index on disc | `mon_rights_for_user` compares names already (mon_file_rights.c); the image store gives it the owner's name |
| RT programs, terminal and scratch files | - | native only |

A name that is on one side only:

- **On the image, not in USERS.JSON.** Its files are reached as `(DIR:OLDUSER)NAME:TYPE` through the public
  tier; nobody is its owner, and a friend rule needs a main user. That the user of a named directory is looked
  up in that directory is inference: 046B (no such user) and 047B (none in main directory) are two errors, and
  ndmonlib's measured 047B came from one directory only. Until lane 2 answers, the open stops by name.
  Listing the users and files in the Files window does not wait: SINTRAN's own rule only forbids
  **making** a user on a second directory before the main one (REF 2266).
- **In USERS.JSON, not on the image.** No space there (UG 5284): reads by public tier, SYSTEM as SINTRAN's
  rules give it, no file made. ndmonlib does not add a user by itself; SYSTEM gives CREATE-USER and
  GIVE-USER-SPACE (not built). What create answers: measure (046B, 047B or 073B).
- **SYSTEM on the image** is just the user of that name. An image's SYSTEM has no power over the native one.
- **Two spellings** that differ in case only are one name; a disc holding both is mounted read only, with a notice
  (ndfs would always take the first).

### Every field

Native: .xat key, USERS.JSON key or host value. Image: object entry bytes, ndfs field. "Copy" is COPY-FILE, 2 ways.

| Field | Native | Image | Copy between directories |
|---|---|---|---|
| name, type | host file name | bytes 2-21 | same name rules, 16 and 4 characters |
| owner | user folder, `rights.owner` | byte 34, by slot | the person copying, by name |
| access word | `rights`, else `ndfs.access_bits` | 26-27 | new file: the copier's default; existing file: kept (as measured in COPY-FILE) |
| created | `ndfs.date_created` (+ `ndfs.host_created`) | 40-43 | now, as COPY-FILE makes it |
| last read, last write | `ndfs.last_read_date`, `ndfs.last_write_date` (+ `ndfs.host_written`) | 44-47, 48-51 | source read now, destination written now. Both sides use packed ND dates with the 30-year rule, so a word needs no change; the host times exist only natively |
| total open count | `ndfs.total_open_count` | 38-39 (W5) | each counts its own open |
| current open count | not kept; not in .xat | 36-37 (W5) | not copied; set back to 0 at release |
| bytes | host size; parity flag does not change it | 56-59, minus 1; empty 0xFFFFFFFF (W4) | equal. ndmonlib's `object_entry_to_buffer` writes 0 for an empty file (mon_file_table.c), only its own 41B path corrects it |
| pages | `ndfs.pages_in_file` for a contiguous file, else from the size | 52-55, real pages without holes; quota also counts index pages | worked out on the destination |
| parity | `ndfs.parity`: host bytes are 7-bit | bit 7 is in the bytes; no key | native flagged to image: bit 7 set. Image to native: bytes as stored, no flag. A file never gets two parities |
| file type flags: indexed, contiguous | `ndfs.file_type_flags`, read only today | 28-29, bits 3 and 4 (W8) | destination made as COPY-FILE makes one. Contiguous source: what lane 2 makes is not measured, so refused by name until then |
| allocated, library, spooling, peripheral, terminal, tape flags | not kept natively | 28-29 | a source or destination with one of these is refused by name |
| device number, terminal | not kept | 30-31 | refused by name when not 0 |
| file type code, byte 32 | `ndfs.file_type`, not read by ndmonlib | 32 (W8) | not copied; what SINTRAN writes on a new file: measure |
| versions | not built natively | 22-25, several entries one name (W1) | a version above 1 refused by name; a single file points to itself |
| header bits 15, 14, 12, 11 | worked out from the open (41B) | 0-1 (W5) | not copied |
| holes | `ndfs.holes`, not read by ndmonlib (and not by `ndfs_xat_deserialize`, xat.c 318-364) | in the index | a file with holes refused by name until lane 2 shows what COPY-FILE makes |
| object index | USERS.JSON `object_indexes` | position on disc | new on the destination |
| keys of other programs in the .xat | kept | no place | native to image: copying a file with such keys is allowed, as COPY-FILE copies content; the source .xat is not changed |
| the .xat | beside the host file | **never**: an image file has no side file | - |

COPY-FILE copies content, not these fields, so nothing is lost there that SINTRAN keeps; the refusals are for
what would change the content or its kind. A move between directories does not exist in SINTRAN.

### Damage guard

What SINTRAN does: the entered flag with a system number refuses a disc another system has entered
(code-logic/enter-directory.md 400-422); a directory is released before it is taken off; page errors are
repaired by TEST-DIRECTORY, which rebuilds the bit file, and REGENERATE-DIRECTORY, with a backup first
advised (SUP 13393, 13491-13517). No write journal was found in those texts.

What we do, and no more:

1. Mount for writing: **host lock** on the image file, kept until release, refused when another program has it.
   This stops a second sintranx; nd100x takes no such lock (no flock, fcntl lock or LockFile in its source),
   so rule 2 is what stops it. Windows: opened without write sharing.
2. **Entered flag** (W6) with sintranx's system number, which must not be 0 (0 means nobody). Entered by another
   number: write refused, read allowed with a notice. Entered by our own number: the last run ended without a
   release; allowed as SINTRAN allows it, after rule 3. Released at shutdown and at release.
   Known gap: an emulator that has the image open but whose SINTRAN has released it is not seen.
3. **fsck, read only, at each mount for writing.** Not clean: mounted read only, with the report in the notice.
   sintranx never repairs by itself.
4. **Order of writes** (W9): new pages marked used, data, index, entry, then old pages freed; a crash then leaves
   pages marked used that nobody owns, which TEST-DIRECTORY repairs, and never two files on one page.
5. Flush to the disc (W11) at every close and release.
6. **No copy first.** SINTRAN makes none and the owner asked for none; an image may be large. Backup is the
   user's, as on a real pack. Tests use images made at test time, never an owner's pack.

An image the host gives no write right to, a short or unaligned image, a virtual machine's disc
(plan-virtual-machines.md): read only. A failed page write: the directory becomes read only, the call gives
an I/O error by name, the notice says so. That error's number is not measured.

Release while a program from the image is open: 041B; users cannot have it as main; nothing is closed by
force. sintranx's shutdown closes files, then releases.

### Programs

- A name with no directory: own default directory, then SYSTEM's, then the rest as measured. `(DIR:USER)NAME`
  runs from that directory only.
- The run libraries take the program as bytes and a SINTRAN name, not a host path. ndmonlib hands over the
  bytes (it has `mon_file_host_load`, mon_file_table.c 803, for host files). ND-500: the :DOM's link
  segments and description file names are found through the same routine.
- The program's record keeps directory and user: 143B, 421B.

### Commands and screens

| Part | Change |
|---|---|
| LIST-FILES | the directory of the line is the one the file is on; a directory part in the parameter is routed. Form on two directories: measure |
| LIST-DIRECTORIES-ENTERED, DIRECTORY-STATISTICS | measured, then built in ndmonlib; the device text of an image is a choice until measured |
| ENTER-DIRECTORY, RELEASE-DIRECTORY | the device parameter names a SINTRAN disc unit; a host file has none. Not a SINTRAN form: the native mount goes through settings and the Files window (a mounting call for SYSTEM; a floppy-size image by any user, as in SINTRAN) |
| SET-DEFAULT-DIRECTORY, CLEAR-DEFAULT- | changes the table at run time; later |
| Files window | a directory list to the left of the users (name, native or image, read only, free pages), the chosen directory shown; starts at the caller's default directory. Rows the door gives: directory, user, file |
| Editor open/save dialogs | the same list as a drop-down above the users; the file name box takes `(DIR:USER)NAME`; a read-only directory is shown and Save is refused before the file is opened |
| Native door | `sx_native_dirs` added; every other call takes a directory name (empty: the caller's default) |
| MCP server | no new tool until a user asks; `run` types `(DIR:USER)NAME` like a terminal |

## 4. Later: the COSMOS machine level

Tree: machine, directory, user, file. SINTRAN's own form for a remote file is
`system(user(password:project)).(directory:user)file:type;version` (REF 4836).

- Only the name parser is prepared: a part before `.(` is kept apart as the system name and stopped by name.
- The directory table stays one machine's; the table of machines is above it. A directory index is 8 bits in
  143B and 214B; 217B uses bit 7 of DirIndex for "on a remote system" (ndmonlib `mon_217B_GetAllFileIndexes.c`
  11, 20). So local indexes stay 0 to 127 (inference).
- Open names: the key for a machine (`node`), how it is found, which user it runs as, and what the
  Files window calls this level. The owner's word is "COSMOS machine id".
- No XMSG work is part of this plan (nd-lang CLAUDE.md, HOLD; the local part only, in sintranx).
- The directory list is written as one more level of the same list, so that a level above it is a second list.

## 5. Steps, in order

Each step: the test first, seen to fail, then the code. "N" is nd-lang's work in ndmonlib or its friends,
"S" is sintranx's.

1. **N: directory table and name routing on one native directory.** Test first: unit test `test_directories`
   in ndmonlib: a table with one native directory named MAIN-X by the setting; 256B of `A:SYMB` gives
   `(MAIN-X:USER)...` (today `(PACK-ONE:...`), and `(MAIN-X:USER)A:SYMB` opens while `(OTHER:USER)A:SYMB` gives 026B
   (today it opens). Includes the two written-in places, 421B and 327B.
2. **N: the store under the file table.** Test first: a store with a fake backend; 1B, 117B and 62B read it.
   Every existing ndmonlib test stays green, and the handlers of section 2 lose `host_file`.
3. **N: norskdata-ndfs as a submodule of ndmonlib.** Needs ndfs's build option first. Test first: a build of
   ndmonlib with `-DNDMON_WITH_NDFS=ON` fails until the target exists; a unit test mounts a small image made
   by ndfs `image_creator.h` at test time (no ND file in the repository).
4. **N: images, reading.** Test first: two users on a made image, one native root; open, byte count, text with
   parity, another user's file without right refused, a hole stopped by name; an alias and the collisions of
   section 3 one by one; image users in another index order than USERS.JSON: owner, 143B, 214B, 217B by name;
   release with an open file 041B.
5. **N: images, writing.** Needs W1 to W11. Tests first, each on a made image, fsck clean after it: create and
   write in parts past 512 pages, then read; overwrite keeps access, created date and flags; contiguous
   file made and written; the open counts and byte count after open, write, close equal lane 2's; user index 7 on
   the image and 2 in USERS.JSON, same name, and the file is in the image's region 7; quota full refused and
   `pages_reserved` unchanged; copy both ways with parity; each refusal of "Every field"; a user on one side
   only; two locks refused; entered by another number refused; not-clean image read only; killed between two
   page writes (a page store that stops after N writes, for every N): never two files on one page, old or new file whole.
6. **N: user's default directory, then LIST-FILES with the real name, then LIST-DIRECTORIES-ENTERED and
   DIRECTORY-STATISTICS.** Test first: LIST-FILES on the MAIN-X table prints MAIN-X.
7. **N: programs as bytes.** Run libraries of nd100x and nd500x take bytes and a name. Test first: ctest of
   `nd100_run` on a :BPUN in memory; ND-500 on TRAP2.DOM in memory.
8. **S: move the pins, the command line keys, `--image` with alias.** Test first: `test_core` - a core with root
   and one made image named PACK-ONE, alias OLD, has PACK-ONE and OLD; without the alias the mount is refused.
   Then the real-program test: a program on the image runs from `@(OLD:USER)NAME` and one writes a file there.
9. **S: the native door.** Test first: `test_native` lists directories, and files of the image as a user with
   and without right; saves one.
10. **S: Files window.** Test first: `test_files` - the rows of the directory list; a click changes users and files.
11. **S: editor dialogs.** Test first: `test_editor` - open from and save to an image; save to a read only one
    refused with a text.
12. **S: settings keys** when the settings store exists (plan-native-apps.md step 8); test: the
    file's keys give the same table as the command line.
13. **S: mount (with an alias box) and release from the desktop**, SET-DEFAULT-DIRECTORY, the rights of section 1.
14. **Later: the machine level.**

No step waits for an owner answer.

## 6. Requests

To nd-lang (ndmonlib, nd100x, nd500x):

1. Steps 1 to 7, in that order, each with its pin moves.
2. Measure on lane 2, when the owner says build (two packs and a floppy entered):
   - `(DIR:USER)F:T`, `(DIR:)F:T`, `(X)F:T` where X is a directory, a user, both; shortened directory names; an
     unknown one; two that fit; lower case; the answers of 50B, 54B, 221B, 237B, 256B, 257B, 327B, CREATE-FILE,
     DELETE-FILE, COPY-FILE, LIST-FILES.
   - a name with no directory: user with space on two default directories, on one not default, on none;
     the same file on both; the loop between own directory and SYSTEM (GFILI 159);
     program finding across them; create by a user with space nowhere (073B?).
   - 256B, 143B, 214B, 217B, 213B, 243B, 244B, 245B, 250B, 274B for a file on the second directory.
   - a friend and a password set for a user of the second directory: which directory's entry decides.
   - friends of the main directory for a file on the second one; a user absent from the second one; a user on the second one only.
   - ENTER-DIRECTORY with files open elsewhere (REF 4686 "All open files are closed"), of a name entered
     already, of a floppy by a plain user; RELEASE-DIRECTORY with a file open, with the user's default, of the
     main one; what open files, reservations and a running program see.
   - COPY-FILE between two directories: holes, contiguous source, versions, access word, byte 32; a new file's byte 32.
   - current and total open count, header bits and byte count on the disc page during an open and after its close;
     write over the quota; what a crash during a write leaves.
   - a write, create, delete and open-for-write on a write-protected floppy; whether an open updates it.
   - reading a hole through 1B, 117B, 412B.
   - LIST-DIRECTORIES-ENTERED, DIRECTORY-STATISTICS, SET-DEFAULT-DIRECTORY, CLEAR-DEFAULT-DIRECTORY texts.
   - whether a log-in user's scratch file is on the main directory when the default is another.
3. The YAML of every call measured, in both copies.

To norskdata-ndfs: a build option without tests and ndtool; `${CMAKE_SOURCE_DIR}` in ndtool made its own folder;
W1 to W11 and W13 of "What the library can write", each with its line; W12: a digits-only name is a name when
the caller says so; `ndfs_xat_deserialize` to read `ndfs.holes`. Each one test first in its own suite, and in the
other languages of that repository where the function exists.

## 7. Questions for the owner

None open. Both earlier questions are answered (top of this file).

Not asked because SINTRAN III or an earlier answer decides: who may mount (SYSTEM; floppies anybody), that the
native directory stays main, that images never log anybody in, that a second directory of the same name is
refused, no copy before writing, no repair by itself. What lane 2 must show stops by name until measured.
