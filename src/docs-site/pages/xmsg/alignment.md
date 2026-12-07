<!-- nav: 7 -->
# Alignment with RetroIO and NDInsight

Three descriptions of XMSG exist in the RetroCore Labs repositories:

- **sintranx / ndmonlib** (C): the door and kernel that ND programs actually run against, every answer
  measured on lane 2 first.
- **RetroIO** (C#): `RetroIO.Protocols.Xmsg.*`, a full XMSG node - kernel (`IXmsgKernel`, one method
  per user function), XROUT, the HDLC and Ethernet links, servers and chat. Site:
  [retrocorelabs.github.io/RetroIO](https://retrocorelabs.github.io/RetroIO/).
- **NDInsight** (the spec): ND's manuals, constants files and carved code (`SINTRAN/XMSG/`,
  `XMSG-API.md`, the protocol registries in `SINTRAN/XMSG/DOC/protocols/`).

**Agree** = the same value or behaviour in both, with the place it is written. **Differ** = both have
it, differently; the evidence column says which side rests on what. **Not built** = one side does not
have it. Nothing here is a reading of intent: each row cites the line it comes from. RetroIO was read at
commit 3eef2c1, ndmonlib at the commit the [API reference](api-200B.md) names.

## Constants

| Item | State | Evidence |
|---|---|---|
| Function numbers XFDUM 0 to XFGSM 47 | **agree** | ndmonlib `xf_names` in the 200B handler; RetroIO `RetroIO.Protocols.Xmsg/src/Enums/XmsgFunction.cs`; both from ND's `XMSG-VALUES-L.SYMB` |
| Error codes XEIBP -6, XEBNY -7, XENOP -9, XENDM -11, XEBFC -13, XEIMA -19, XEMFL -20, XEILM -21, XEIPN -22, XENRU -37 | **agree** (all ten ndmonlib has) | ndmonlib `include/ndmon/mon_xmsg.h`; RetroIO `Enums/XmsgError.cs` |
| XROUT service XSLET = 65 (101B) | **agree** | ndmonlib `src/support/mon_xrout.c` `XS_LET 0101`; RetroIO `Enums/XroutService.cs` |
| Random part of a magic number: low 7 bits step (53 r + 25) mod 128, values 1 to 126 | **agree** | ndmonlib 200B YAML (ZRAND, L03 131152B); RetroIO `Xrout/XmsgRandomGenerator.cs` (constants 012465B, 033031B) and `XmsgPortWordAllocator.cs` |
| Seed of that generator | **agree** | ndmonlib: SINTRAN cell 004137B = ATIM2, the 20 ms clock, from ND's L07 symbol list and NPL `MP-P2-2` (YAML, verified). RetroIO d6e4e11: ZRAND's rule, the seed is loaded from the clock cell whenever it is 0 (`XmsgRandomGenerator`, `XmsgSintranClock` counts 20 ms units since node start); CI runs 47825313568, 47825313099 |
| Hashed magic number XFRCV gives in A | **agree** | ndmonlib: (system << 11) XOR low word, carved from L03 MFRCV 126217B-126221B, matches every lane-2 value. RetroIO f76729a `XmsgKernel.Hash`: the same rule, test `XmsgHashedSenderTests` with four lane-2 values |

## User functions

| Function | sintranx (ndmonlib door) | RetroIO | State | Evidence |
|---|---|---|---|---|
| XFDUM | T 1, A 010214B, D 006707B, X the starts of XMSG | the password only; "a configuration mask (D) and a restart count (X); this kernel has neither" | **differ** | lane 2 MONXA cases A, B, N; RetroIO `XmsgKernel.Dummy` remarks; guide appendix A 4.1 |
| XFOPN | answered (no XFPRM) | `OpenPort` | **agree** that it exists; which number is chosen is not compared (ndmonlib BUGS M59 lists port choice as not measured) | API reference; RetroIO `IXmsgKernel.OpenPort` |
| XFCLS | a port, -1, -2: T 1, A D X as loaded; queued messages released | `ClosePort`: releases non-secure messages, **returns secure ones to their senders**, clears the port's XROUT name | **differ**: ndmonlib has no secure return yet (YAML "not measured"); RetroIO follows guide 4.3.1.2 | ndmonlib 200B YAML unverified list; RetroIO `IXmsgKernel.ClosePort` remarks |
| XFDCT | answered | `Disconnect` | **agree** | MONXO; guide 4.3.1.5 |
| XFGET, XFREL, XFWRI, XFREA, XFRHD, XFMST, XFSCM | answered for the measured cases | implemented | **agree** that they exist; register-level answers not compared | API reference; RetroIO `IXmsgKernel` list of 27 |
| XFSND | to XROUT (XFSEC+XFROU+XFRRO, A 0) and to a local magic number; to another system: stops | `Send`, also to other systems through a datagram sink | **not built** here for other systems | API reference; RetroIO `XmsgKernel(systemNumber, portSeed, sink)` |
| XFRCV | no option, XFWAK, XFWTF alone; XFWTF + XFWAK stops | implemented with the wait options | **not built** here: XFWTF + XFWAK | API reference |
| XFP2M | T 1, A the system number, D port << 7 \| random | `ConvertPortToMagic` | **agree** on the layout | lane 2 MONXA E, F; RetroIO `XmsgPortWordAllocator` |
| XFWHD, XFPST, XFGST, XFM2P, XFPRV, XFRTN, XFRRH, XFDMM, XFALM, XFFRM, XFLMP, XFRRE, XFCPV | stop by name | implemented | **not built** here | RetroIO `IXmsgKernel` remarks, "IMPLEMENTED (27)" |
| XFSMC | stops by name | deliberately not built: a batch of raw register sets, no meaning for a typed API | **not built** on either side | RetroIO `IXmsgKernel` remarks |
| XFWRT | stops by name | blocked: no section in appendix A, parameters unknown | **not built** on either side | RetroIO `IXmsgKernel` remarks |
| XFGSM | stops by name | implemented from release description X-MESSAGE 210373L section 6.3 | **not built** here | RetroIO `GetGeneralStatusMultiple` |
| Driver and obsolete functions (XFSIN, XFSRL, XFABR, XFABW, XFMLK, XFMUL, XFRIN, XFCRD, XFSTD, XFDIB, XFRIB, XFWIB, XFDUB, XFWDF, XFDBK, XFMRT, XFSFM, XFCRR) | stop by name | deliberately absent (driver, privileged or obsolete) | **not built** on either side | RetroIO `IXmsgKernel` remarks |

## XROUT

| Service | sintranx | RetroIO | State |
|---|---|---|---|
| XSLET to a name nobody holds | answered XRUNN, as lane 2 (probe MONXE) | XROUT in `RetroIO.Protocols.Xmsg.Api/src/Rr/` | answer not compared |
| XSNAM, name a port | **not built** (stops) | `XroutDirectory.RegisterName` | **not built** here |
| XSCRS, XSNSP, XSGIN and the rest | not built | in `Enums/XroutService.cs` and the Rr folder | **not built** here |

## What to do with a difference

A difference is settled by the spec and the measurement, never by one implementation copying the
other: if lane 2 or the carved kernel says otherwise, the side that disagrees is the one to change.
The two differences backed by carved code (the seed and the hash) are candidates for a RetroIO
change; that is RetroIO's decision.
