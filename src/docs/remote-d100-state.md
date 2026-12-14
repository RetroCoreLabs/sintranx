# CONNECT-TO and remote files between sintranx and D100: what works (state 2026-12-14)

Written from the measurement pages listed at the end; nothing new was run for this page. Paths written
`measurements/...` are in the nd-lang repository.

## The short answer

| | Over HDLC (XMSG over HDLC-over-TCP) | Over Ethernet (COSMOS Ethernet) |
|---|---|---|
| Real D100 | **never tried**: the real D100 is hands off; every run used a private copy | **never tried** |
| Private copy of D100 (SINTRAN III VSX/500 K, system 100) | partly works, last run 2026-12-09/10 (below) | **not possible**: sintranx has no Ethernet link (PLAN L3, open) |

- Every run is older than the fixes of 2026-12-10 to 12-14 (ndmonlib up to 48cbf92); none was repeated since.
- The test root `~/sintranx-test/root` has **no link** set up today: its `SINTRANX/settings/XMSG.json` holds only
  `system_number` 900 and `system_name` SINTRANX. The `link` entry was taken out on the owner's order so that no
  run could reach the D100. Nothing in the test system talks to another machine until a `link` is added again.

## Over HDLC, against the private copy of D100

| What | Direction | State | Where measured |
|---|---|---|---|
| CONNECT-TO D19999 from the D100 copy into sintranx | D100 copy -> sintranx | **works**: CONNECTION ESTABLISHED, TAD 768, sintranx's banner and log-in | `measurements/d100-copy-connect-to-2026-12-09.md` |
| CONNECT-TO D100 (COS-CONN-TO-E02) from sintranx | sintranx -> D100 copy | **worked** in the second run (sintranx 6f7439c); the first run stopped at MON 336B function 12B, and sintranx stopped the link on a message for a closed port | both 2026-12-09 pages |
| sintranx linked while the copy was still booting | both | **fails**: the copy's XSGSY letter (service 113B) stopped sintranx's link by name; not run again since | `measurements/d100-copy-cosmos-fa-2026-12-09.md` run 0 |
| COPY-FILE from the copy **to** sintranx (write a file) | D100 copy -> sintranx file server | **works**, the file byte-equal | same page, step 2a |
| COPY-FILE from sintranx **to** the copy (read a file) | D100 copy reads from sintranx | **fails**: `NO ANSWER FROM REMOTE SYSTEM`; in the rerun the open was served, then the server stopped: "the link to system 100 has no room for a message now (window full): waiting for it is not built" | same page, 2b and rerun R1 |
| LIST-FILES D19999(SYSTEM). from the copy | D100 copy -> sintranx | **fails**: the directory walk ends its conversation by name (ndmonlib M90) | same page, 2c and R4 |
| A missing file from the copy | D100 copy -> sintranx | **not reached**: the open stopped first | same page, 2d |
| LIST-FILES / COPY-FILE D100... typed on sintranx | sintranx -> D100 copy | **not tried against the copy**; built and tested only against recorded frames (ndmonlib test_fa_client.c, sintranx fa_link_app) | `cosmos-coverage.md` RF5, RF16 |
| Error texts for an unknown system, a wrong password, no access | on the copy itself | measured (what SINTRAN K prints); sintranx's client has the texts but does not print them yet | `measurements/cosmos-file-access-errors-d100-copy-2026-12-10.md` |

## Over Ethernet

Nothing. sintranx does not emulate the Ethernet card, and libxmsg has no Ethernet transport (PLAN L3). The
D100-copy runs had the copy's Ethernet line commented out. RetroServer talks to D100 over Ethernet through the
TCP 5010 hub, but that is RetroServer, not sintranx (`analysis-xmsg-links.md` section 2).

## Programs and files that are supposed to work

| Program or file | What for | State |
|---|---|---|
| `COS-CONN-TO-E02:PROG` (also as `CONNECT-TO:PROG` in SYSTEM) | CONNECT-TO, Norsk Data's program | runs; the C-T: commands are in `cosmos-coverage.md` (CT1-CT19, most T) |
| `START-TADADM` (command) | starts the terminal server, so another system can CONNECT-TO this one | built |
| `XMSG-COMMAND-L03:PROG`, a start-up `:MODE` file | system number, remote names, routes | runs (`guide/08-xmsg-systems.md`) |
| `XMSG-SYSTEMS:SNX` | shows the systems and routes in a window | runs |
| `SINTRANX/settings/XMSG.json` key `link` | the HDLC-over-TCP line: `mode` connect or listen, address, port, `logical_unit`, `remote_number`, `remote_name` | built; absent in the test root today |
| `SINTRANX/services/FASERV.json` | sintranx's own COSMOS file server (`*FA-SERVER`) | writes work; reads, listing and missing files stop (above) |
| LIST-FILES, COPY-FILE with a remote name | the file-access client | one side remote only; other file commands stop by name or say "not in sintranx yet" (`cosmos-coverage.md` RF6-RF20) |
| `COS-FILE-TRA-E02:PROG`, `COS-XFTRA-E02:PROG` | File Transfer (TRANSFER-FILE, APPEND-REMOTE-BATCH) | **not expected to work**: no XFTRA server in sintranx (`cosmos-coverage.md` FT1-FT13) |
| COSMOS spooling (`*COSPO`) | remote printing | **not built** (SP1-SP5) |

## What would have to happen to say "works with D100"

1. Run the HDLC tests again against a private copy of D100 with today's build, through a logging relay, as the
   2026-12-09 pages did: both CONNECT-TO directions, a write, a read, a LIST-FILES.
2. Build waiting on a full send window (the read stop), and the directory walk (M90).
3. Ethernet: PLAN L3, which starts with an Ethernet transport in libxmsg.
4. Only after that, and only with the owner's go, anything against the real D100.

## Sources

- nd-lang `measurements/d100-copy-connect-to-2026-12-09.md`, `measurements/d100-copy-cosmos-fa-2026-12-09.md`,
  `measurements/cosmos-file-access-errors-d100-copy-2026-12-10.md`, `measurements/retroserver-sintranx-2026-12-08.md`
- sintranx `src/docs/cosmos-coverage.md`, `src/docs/analysis-xmsg-links.md`, `src/docs/guide/08-xmsg-systems.md`,
  `src/docs/PLAN.md` (G3, G4, G5, L3)
