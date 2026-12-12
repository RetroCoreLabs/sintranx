# COSMOS user functions: what is built, what is tested, what is outstanding

> Moved here from the nd-lang repository on 2026-12-12. A path written `measurements/...`, `tests/...`, `tools/...` or `docs/...` in this page is in nd-lang, except the documents moved with it (`analysis-*`, `plan-*`, `cosmos-coverage`, `design-nd100-monitor-frontend`, `file-rights-xat-analysis`, `not-implemented-stops`), which now sit beside this page in sintranx `src/docs/`.

**Next:** the CR LF after a command typed at `C-T:` (item 1): find which call makes SINTRAN's own line reader
read the line (`measurements/cosmos-ct-echo-xfm2p-lane2-2026-12-09.md` section 5).

The items are those of the COSMOS User Guide ND-60.163.4 (COSMOS D, SINTRAN III K). The compact reference with every
command, question, text and page: NDInsight `Operations/Cosmos/COSMOS-USER-COMMANDS-COMPACT.md`; the ids (CT1, RF7,
...) are the same there. What lane 2 printed for them: `measurements/cosmos-user-commands-lane2-2026-12-09.md`.
Lane 2 decides where it and the manual differ; both are written down there.

Survey made 2026-12-09 by an AI session from the code and tests of sintranx 07c7c05, ndmonlib 91c9ccc (main, not
pushed) and RetroIO main. No real ND hardware.

## Outstanding work

Only open items; a finished one is deleted.

1. **C-T: echo**: after a command typed at `C-T:` lane 2 writes CR LF before the program's answer; sintranx writes
   none (`HELP,,,The ASCII ...`, measurement section 1). The program reads the line byte by byte with 1B after
   4B 1 and 3B 1; on lane 2 those settings echo no CR or LF and 1B gives RETURN as 215B, as in sintranx
   (`measurements/cosmos-ct-echo-xfm2p-lane2-2026-12-09.md` section 1). So the CR LF is written by the program
   on lane 2, sent another way by an earlier answer; which one is not found. Open defect, not yet in a BUGS file.
   The MON trace of lane 2 (section 5) shows SINTRAN's own line reader (the one of the `@` prompt, P=027153B)
   reading the line while the program waits in 1B, and writing the CR LF with 2B; the program then reads the
   line from its second byte. Which call sets this up is not found.
2. **Remote file names in the other SINTRAN commands** (RF6-RF15, RF17-RF19): lane 2 takes a remote name in every
   file command; sintranx carries only LIST-FILES and COPY-FILE (with a COSMOS link). CREATE-FILE and DELETE-FILE now
   stop by name (ndmonlib 91c9ccc); FILE-STATISTICS, OPEN-FILE, SET-DEFAULT-REMOTE-SYSTEM, SET-REMOTE-MODE,
   SET-LOCAL-MODE say "not in sintranx yet" (rows C1, C6). A remote name in a MON call from a program (RF20) does not
   reach the file-access client at all.
5. **What SINTRAN prints with the file-access segments loaded** for an unknown system, a wrong password or no access
   (RF2, RF22) was not measured: the lane-2 pack has no file-access segments. Needs a pack with COSMOS file access
   loaded, or the two-machine lane-2 set-up (`tools/image/lane2-two-tadadm.sh`) with the segments loaded.
6. **Password, FLOPPY-USER and project password** in remote names (RF2): ndmonlib's parser stops on `USER(PASSWORD)`
   and on a name without `(USER)`; no own-password-then-RETURN rule, no FLOPPY-USER fallback.
7. **File-Transfer (FT1-FT13)** and **COSMOS spooling (SP1-SP5)**: nothing on the C side. RetroIO builds the XFTRA
   TRANSFER-FILE and APPEND-REMOTE-BATCH letters (client) but has no XFTRA/XFTRAD or COSPO server. Whether the ND
   programs (TRANSFER-FILE, COS-SPOOL-SERVIC) run under sintranx was not tried.
8. **For RetroIO** (not edited beyond one test, see the matrix): no FA operations for rename, expand,
   create-new-version, set-temporary (RF8-RF10, RF12); FileEntryDisconnect (0x01) and DeviceFunction (0x0D) are
   refused; no TAD idle timeout (CT8); no FLOPPY-USER fallback in the FA server (RF2); no XFTRA/XFTRAD/COSPO server.
9. **Not tested anywhere yet** although the ND program does it under sintranx: CT8 (timeouts and their texts), CT14
   (SERVICE-PROGRAM, CHANGE-LOCAL-CHARACTER), CT15 (SCRIPT), CT16 (already connected, batch job), CT18. CT2 by
   number and with no name (own system).

## Matrix

Marks: **T** implemented and tested; **U** implemented, untested; **P** partly (what is missing is said);
**-** missing; **n/a** not this program's part (a user-side command runs only on the SINTRAN machine, or the
other way round). "ND prog" = the real Norsk Data program (COS-CONN-TO-E02) does it; sintranx supplies the machine,
the TAD server (`src/tad/tad.c`, ndmonlib TADADM) and the link (`src/net/xlink.c`).

Tests named: sintranx `src/tests/test_*.py` (ctest entries `*_app`), ndmonlib `test/unit/test_*.c`, RetroIO xUnit
classes under `src/RetroIO.Protocols.Xmsg*/tests/`.

### CONNECT-TO

| Id | sintranx (+ ndmonlib system side) | Test | RetroIO | Test |
|---|---|---|---|---|
| CT1 banner, C-T: | T (ND prog) | connect_to_commands_app | n/a | |
| CT2 connect direct / at C-T: | P (ND prog): by name tested; by number, no name untested | connect_to_app, link_app, link_real_app | T (TAD server, TadConnectClient) | TadConnectAcceptTests, TadConnectRequestTests, TwoNodeTerminalTests |
| CT3 connect lines | T (ND prog; TAD 768 from ndmonlib TADADM) | connect_to_commands_app, connect_to_app | T (TAD unit number) | TwoNodeTerminalTests.ServerHost_TwoSessions_AreGivenDifferentTadLogicalUnits |
| CT4 log-in through the TAD | T (`tad.c`) | connect_to_app, link_app, link_real_app; test_tad.c tad_connect_to_session | T | TwoNodeTerminalTests.Login_*, TadTerminalMenuTests |
| CT5 local character twice | T (ND prog) | connect_to_commands_app (logged in), connect_to_app (after LOGOUT) | n/a (teardown tested) | TwoNodeTerminalTests.ClientTypesDisconnect_* |
| CT6 local character once | T (ND prog; prints nothing, as lane 2) | connect_to_commands_app | n/a | |
| CT7 once after LOGOUT | T | connect_to_app, link_app, link_real_app | T | TwoNodeTerminalTests.ServerHost_Leave_* |
| CT8 timeouts | P: TADADM hold-loop clock only; texts untested | test_tad.c tad_hold_loop_clock | - (no idle timeout) | |
| CT9 HELP | P (ND prog): text T; the CR LF echo differs (outstanding 3) | connect_to_commands_app | n/a | |
| CT10 LIST-SYSTEMS | P: the table (XFM2P of a port-0 magic number, ndmonlib d1b7fb8; T-ACC NO without START-TADADM) | | T (route answer, TADADM count) | ListRouteNodeTests, TwoNodeTerminalTests.ServerHost_TadadmAnswer_* |
| CT11 LIST-LOCAL-CHARACTER | T (ND prog) | connect_to_commands_app | n/a | |
| CT12 LIST-TIMEOUT-VALUES | T (ND prog) | connect_to_commands_app | n/a | |
| CT13 EXIT | T (ND prog) | connect_to_commands_app | n/a | |
| CT14 SERVICE-PROGRAM | U (ND prog) | | n/a | |
| CT15 SCRIPT | U (ND prog) | | n/a | |
| CT16 already connected / batch | U (ND prog) | | n/a | |
| CT17 UNSUCCESSFUL CONNECT | P: "not running" T; unknown name as lane 2 (secure XRUKS, ndmonlib d1b7fb8); other three untested | link_app not_running | T (refusal codes) | TadConnectRequestTests.FullForm_*, TadServerLimitTests |
| CT18 MALFUNCTION texts | U (ND prog) | | P (TAD protocol rejects) | TwoNodeTerminalTests.ServerHost_UnknownTadOpcode_* |
| CT19 command errors | U (ND prog; lane 2 measured) | | n/a | |
| UE1 User Environment | - | | n/a | |

### Remote file access in SINTRAN

| Id | sintranx / ndmonlib (client) | Test | ndmonlib / sintranx (FA server) | Test | RetroIO | Test |
|---|---|---|---|---|---|---|
| RF1 name syntax | P: `SYS(USER).NAME`, `SYS.(USER)NAME`, quotes; no password, no (DIR:USER) after the dot, no project password | test_fa_client.c name_forms | T | test_fa_service.c | T (server) | FaPerUserFolderTests, FaFileNameFieldTests |
| RF2 defaults, FLOPPY-USER | - (stops) | name_forms (the stops) | | | P: no FLOPPY-USER | FaPerUserFolderTests |
| RF3 `.NAME` default system | - | | | | n/a | |
| RF4 new file in quotes | P: COPY-FILE destination only | name_forms; fa_link_app | T (create on write) | test_fa_service.c replay k_write | T | FaRightsTests, FaWriteFileWiringTests |
| RF5 LIST-FILES | T (another user's files untested) | test_fa_client.c listing_from_the_capture; fa_link_app | T | test_fa_service.c | T | FaServerWiringTests.DirectoryWalk_*, FaNamedFileListingTests, FaListingRegressionTests |
| RF6 FILE-STATISTICS | - ("not in sintranx yet") | | T (file info) | test_fa_service.c | T | FaServerWiringTests, FaReadFileWiringTests |
| RF7 CREATE-FILE | - (stops by name, ndmonlib 91c9ccc) | test_command_line.c remote_names | | | T | FaRightsTests |
| RF8 CREATE-NEW-VERSION | - | | | | - | |
| RF9 RENAME-FILE | - | | | | - | |
| RF10 EXPAND-FILE | - | | | | - | |
| RF11 DELETE-FILE | - (stops by name, ndmonlib 91c9ccc) | test_command_line.c remote_names | | | T (server; client codec) | FaDeleteFileWiringTests (new), FaDeleteFileCodecTests |
| RF12 SET-TEMPORARY-FILE | - | | | | - | |
| RF13 OPEN-FILE | - ("not in sintranx yet") | | T (open/read/write) | test_fa_service.c | T | FaRightsTests, FaReadFileWiringTests |
| RF14 LIST-OPEN-FILES | - | | | | n/a | |
| RF15 RECOVER remote | - | | | | T (read) | FaReadFileWiringTests |
| RF16 COPY-FILE / COPY | P: COPY-FILE one side remote T; both remote stops; COPY - | test_fa_client.c copy_from_the_capture; fa_link_app copy_and_check | T | test_fa_service.c | T | FaReadDriverTests, FaWriteDriverTests, FaReadLadderTests, FaWriteLadderTests |
| RF17 SET-DEFAULT-REMOTE-SYSTEM | - ("not in sintranx yet") | | | | n/a | |
| RF18 SET-REMOTE-MODE / -LOCAL-MODE | - ("not in sintranx yet") | | | | n/a | |
| RF19 other appendix-G commands | - | | P | | P (0x0D refused) | FaServerWiringTests.UnsupportedOperation_* |
| RF20 programs opening remote files | - (MON calls do not reach the client) | | T (server) | test_fa_service.c | T | FaReadFileWiringTests, FaWriteFileWiringTests |
| RF21 BACKUP-SYSTEM | - | | | | n/a | |
| RF22 error texts | P: texts in the table (`mon_error_text.c`), not printed by the client; 260B printed for LIST-FILES `(USER).` with no client | | | | T (status codes) | FaServerStatusMeaningTests |

### File-Transfer, spooling

| Id | sintranx / ndmonlib | RetroIO | Test |
|---|---|---|---|
| FT1-FT3 TRANSFER-FILE, TRANSFER | - | P: client letter only, no XFTRA server | XftraRequestTests.TransferFile_* |
| FT4, FT5, FT10, FT13 | - | - | |
| FT6, FT7, FT11 | - | n/a | |
| FT8 LIST-NAMES | - | T (server and client) | ListNamesTests, ListNamesNodeTests, KernelNamesInListNamesTests |
| FT9 APPEND-REMOTE-BATCH | - | P: client letter only | XftraRequestTests.AppendRemoteBatch_* |
| FT12 error texts | - | - | |
| SP1-SP5 spooling | - | - (`*COSPO` is only a known name) | |
