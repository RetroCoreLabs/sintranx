# File rights in ndmonlib: share the RetroIO .xat side files?

> Moved here from the nd-lang repository on 2026-12-12. A path written `measurements/...`, `tests/...`, `tools/...` or `docs/...` in this page is in nd-lang, except the documents moved with it (`analysis-*`, `plan-*`, `cosmos-coverage`, `design-nd100-monitor-frontend`, `file-rights-xat-analysis`, `not-implemented-stops`), which now sit beside this page in sintranx `src/docs/`.

Analysis, 2026-12-01. No code was changed. Question from the owner: ndmonlib (the C library behind
the nd100x and nd500x shells, sibling repository `ndmonlib`) should keep and check SINTRAN file
access rights. Should it use the same `.xat` side files that RetroIO and RetroCommander use, with
`USERS.JSON` keeping the users, their friends and their default rights?

Every statement below is read from the source or manual named beside it. Statements marked
**Inference** are not.

Sources (all in sibling repositories, named by repository):

- RetroIO: `src/RetroIO.Storage.Core/src/FileSources/SideFile.cs`,
  `src/RetroIO.Server.Core/src/FileSystem/XatSidecar.cs`,
  `src/RetroIO.Storage.Ndfs/src/PropertyBags/NdfsXatSerializer.cs`, `NdfsPropertyBagKeys.cs`,
  `NdfsPropertyBagSerializer.cs`, `src/RetroIO.Storage.Ndfs/src/Security/AccessPermissions.cs`,
  `src/RetroIO.Storage.Core/src/FileRights.cs`, `IFileFriendDirectory.cs`,
  `src/RetroIO.Server.Core/src/FileSystem/RightsCheckingFileSystemBackend.cs`,
  `src/RetroIO.Server.Hosting/src/RetroIdpFileFriendDirectory.cs`,
  `src/RetroIO.Identity/src/RetroUser.cs`, `RetroFriend.cs`, `JsonRetroIDP.cs`.
- RetroCommander: `src/RetroCommander.Core/Operations/SmartFileOperations.cs`,
  `src/RetroCommander.Core/Transfer/PropertyMapperRegistry.cs`.
- ndmonlib (commit 7b4b4b1): `docs/users-json.md`, `include/ndmon/mon_config.h`,
  `src/support/mon_config.c`, `src/support/mon_path.c`, `src/support/mon_file_table.c`,
  `include/ndmon/mon_file_table.h`, `src/handlers/mon_237B_SetFileAccess.c`.
- NDInsight: `SINTRAN/Filesystem/on-disk-format/object-entry.md` (section 4.2),
  `SINTRAN/Filesystem/on-disk-format/user-entry.md` (sections 2, 4.3, 4.4),
  `Reference-Manuals/ND-60.128.5 EN SINTRAN III Reference Manual.md` (@CREATE-FRIEND page 66,
  @SET-DEFAULT-FILE-ACCESS page 256, @SET-FILE-ACCESS page 259, @SET-FRIEND-ACCESS page 260).

---

## 1. What a .xat file holds today

### 1.1 The name

One rule, in `SideFile.NameFor`: the side file of `NAME.EXT` is `NAME.EXT.xat`, in the same
folder. `HELLO` gives `HELLO.xat`; `HELLO.DATA` gives `HELLO.DATA.xat`. The older rule
(`NAME.xat`, extension dropped) is still read by `SideFile.ReadAsync` and
`NdfsXatSerializer.FindXatFile`, never written. The test for a side file is a case-blind
"ends in `.xat`" (or `.xat.bad`).

A side file that is empty or is not a JSON object is moved to `NAME.EXT.xat.bad` by
`XatSidecar.Read` and then reads as "no properties". An empty property bag deletes the side file
(`XatSidecar.Write`).

### 1.2 The form

One JSON object, key to value, written indented, UTF-8 without a byte-order mark. No version
field, no wrapper. Values are JSON numbers, `true`/`false`, or strings. The C# writers:

- `NdfsXatSerializer.SerializeToJson` (the server path, `XatSidecar`): a number stays a number,
  a `byte[]` becomes base64 text, a `DateTime` becomes ISO 8601 text.
- `SideFile.ToJson` (the copy path, `FileCopy`, used by RetroCommander): a number or flag is
  written as a JSON number or boolean when the property's description says so, everything else as
  a string.

Readers take every key; an unknown key is kept. **One .xat holds keys of several owners side by
side**: `ndfs.*` (from a SINTRAN pack), `acorn.*` (the Econet server,
`AcornAttributeStore`), and `rights`, `rights.owner`, `rights.grants` (the rights check).

### 1.3 The keys that matter for rights

Two separate sets exist, and they are not the same thing.

**Set A - the rights check on a host folder** (`FileRights.cs`, `FileRightsGrant.cs`). This is
what RetroIO reads and writes for a plain file in a folder it serves (TNFS, Econet, COSMOS,
management API all go through `RightsCheckingFileSystemBackend`):

| Key | JSON type | What |
|-----|-----------|------|
| `rights` | number 0-65535 | The rights word. Owner bits 0-4, friend bits 5-9, other (public) bits 10-14; in each, R=1 W=2 A=4 C=8 D=16. Bit 15 is an Acorn "locked" bit with no SINTRAN meaning. |
| `rights.owner` | string | The user name of the creator. Written by `RecordOwner` when a file or folder is created. |
| `rights.grants` | string | Extra grants to named users or groups. Not a SINTRAN idea; refused on a SINTRAN pack. |
| `acorn.access` | number | The Econet access byte; used as the rights only when `rights` is missing. |

A file with no `rights` key is checked with `FileRights.SintranDefault` = owner RWACD, friend
RWA, other R (the manual's "when the system is generated" default). A file with no
`rights.owner` belongs to the user whose home folder holds it (a folder pattern from the storage
settings), else to nobody.

**Set B - an export from a SINTRAN pack** (`NdfsPropertyBagKeys.cs`, written when a file is
copied off an NDFS image to a host folder, `NdfsPropertyBagSerializer`):

| Key | Object-entry bytes | JSON form |
|-----|-------------------|-----------|
| `ndfs.header` | 0-1 | number |
| `ndfs.object_index` | slot | number |
| `ndfs.object_name` | 2-17 | string |
| `ndfs.type` | 18-21 | string, e.g. `DATA` |
| `ndfs.next_version`, `ndfs.prev_version` | 22-25 | numbers |
| `ndfs.is_versioned` | derived | boolean |
| `ndfs.access_bits` | 26-27 | number, the access word |
| `ndfs.access_string` | derived | string, the access in letters |
| `ndfs.file_type_flags` | 28-29 | number (T P B I C A M L) |
| `ndfs.file_type_string` | derived | string |
| `ndfs.file_type` | 32 | number (see 1.4: this byte is not a type) |
| `ndfs.device_number` | 30-31 | number |
| `ndfs.reserving_user` | 34 | number (see 1.4) |
| `ndfs.user_name`, `ndfs.user_index` | owner, byte 34 | string, number |
| `ndfs.current_open_count`, `ndfs.total_open_count` | 36-39 | numbers |
| `ndfs.date_created`, `ndfs.last_read_date`, `ndfs.last_write_date` | 40-51 | numbers: the packed ND date word as stored, not converted |
| `ndfs.pages_in_file`, `ndfs.bytes_in_file` | 52-59 | numbers |
| `ndfs.holes` | from the index blocks | page numbers of a sparse file |

User-entry keys exist too (`ndfs.password`, `ndfs.default_file_access`, `ndfs.friends` as
`index:bits,...`, quota, enter count, dates), for the user-entry path; they describe a user, not
a file.

On re-import only `ndfs.access_bits` and the three dates are put back on the new object entry
(`ApplyPortableMetadata`); owner, slot, version links and open counts are recorded only.

When the rights check meets a file that has `ndfs.access_bits`, it uses that word as the rights
and `ndfs.user_name` as the owner, the SINTRAN way (one level only, see 3.3).

### 1.4 Faults found in RetroIO while reading (not fixed here)

1. **Two different access-word layouts in RetroIO.** `FileRights.cs`, the descriptor in
   `NdfsPropertyBagSerializer.cs` and NDInsight `object-entry.md` 4.2 say 5/5/5 bits (own 0-4,
   friend 5-9, public 10-14). `AccessPermissions.cs` and the remarks on
   `NdfsPropertyBagKeys.AccessBits` say public 14-9, friend 8-3, own 2-0 (6/6/3), and name the
   bits delete/execute/append/write/read/list. NDInsight settled the 5/5/5 layout from ND's own
   example (`002377` in ND-30.003.007). So `ndfs.access_string` written by `AccessPermissions`
   may be wrong for any word with friend or public bits set. **Inference**: only the string is
   affected, since the checker reads the number with `FileRights`.
2. `ndfs.file_type` holds byte 32, which NDInsight `object-entry.md` 4.4 settled as the last
   reserving user, not a type code. `ndfs.reserving_user` reads byte 34, the owner.
3. `NdfsXatSerializer.IsKnownByteArrayField` tests `ndfs:FriendList`, `ndfs:DataBlockIds`,
   `ndfs:SparseHoleIndices` (colon), while the keys are `ndfs.` (dot). It never matches.
4. `XatSidecar.Write` opens with `FileMode.Create` and writes: truncate, then write. Not done in
   one step.

### 1.5 RetroCommander

RetroCommander has no .xat code of its own. `SmartFileOperations` calls RetroIO's `FileCopy`,
which writes `NAME.EXT.xat` (Set B keys) when copying off a SINTRAN pack, and reads it back when
copying onto one (`UseXatMetadataOnImport`); the .xat itself is then not copied as a file. It
does not touch Set A.

### 1.6 Where RetroIO keeps users and friends

Not in a .xat. Users are in RetroIO's own user store (`JsonRetroIDP`, a JSON file of
`RetroUser` objects). A user has `Friends`: a list of `RetroFriend` (a user id or a group id, and
`Mask`, default 7 = RWA). `RetroIdpFileFriendDirectory` answers "what mask does this caller have
on this owner's list". There is **no per-user default file access** in RetroIO: a new host file
gets no `rights` key and so falls back to the one fixed default.

---

## 2. What ndmonlib has today

### 2.1 USERS.JSON

In the SINTRAN root, read and written with cJSON (`mon_config.c`, `docs/users-json.md`):

```json
{
  "comment": "...",
  "users": [
    { "name": "LANE2", "directory_index": 0, "user_index": 9,
      "object_indexes": { "G217-A:DATA": 0, "G217-B:DATA": 1 } }
  ]
}
```

| Key | What |
|-----|------|
| `name` | user name, matched case-blind |
| `directory_index` | user entry byte 36 |
| `user_index` | user entry byte 37 |
| `object_indexes` | `"NAME:TYPE": number`, handed out by ndmonlib for 217B |

Unknown keys are kept on write. The file is written in one step (`USERS.JSON.TMP`, then rename).
The header and doc already say friends and default access are to go "into the user's object
under its own key when a monitor call needs it and its values have been measured".

No friends, no default access, no password word.

### 2.2 Files and rights

- A SINTRAN name maps to `{root}/{USER}/{NAME}.{TYPE}` (`mon_translate_path`). The owner of a
  file is the folder it lies in (`mon_path_owner`).
- No rights are checked. The one rule modelled: DELETE-FILE of another user's file gives 070B
  (`mon_file_table.c` near line 580, "friend access was not measured and is not modelled").
  `mon_path.c` says the friend/access check (SINTRAN's GFIAC) is a separate stage, not modelled.
- Object entries built for 41B and friends carry fixed access words: `0x07` for a file
  (own RWA), `0x1F` for a terminal, `0x1F1F` in the host-file path. Under the 5/5/5 layout
  `0x1F1F` is own RWACD, friend C+D, public RWA. **Inference**: these are fill-in values, not
  measured; `0x1F1F` looks like it was meant for a different layout.
- 237B SetFileAccess is a stub that returns an error. CREATE-FRIEND, SET-FRIEND-ACCESS and the
  rest are in the command name table only (`mon_command.c`).
- Dates come from the host `stat`.

### 2.3 Where file attributes would fit

There is no per-file store today apart from `object_indexes` in USERS.JSON. A per-file access
word, and anything else per file, needs a new place: either another per-user map in USERS.JSON,
or a side file. That is the question.

---

## 3. What SINTRAN keeps

### 3.1 Per file (object entry, NDInsight `object-entry.md`)

| What | Where | Note |
|------|-------|------|
| Access word | bytes 26-27 | own bits 0-4, friend 5-9, public 10-14, bit 15 unused; in a tier R=1 W=2 A=4 C=8 D=16 (4.2). Tier split from ND's example; the letter-to-bit order is **inferred** from the NDFS reader. |
| Owner | byte 34 | user index; the file sits in that user's object chain (4.5). Not a name. |
| Last reserving user | bytes 32-33 | directory index / user index (4.4) |
| File-type flags | bytes 28-29 | T P B I C A M L (4.3; only A seen on real bytes) |
| Created, last read, last written | bytes 40-51 | ND timestamps |
| Open counts | bytes 36-39 | inferred |

Meaning of the letters (ND-60.128.5 @SET-FILE-ACCESS rule 2): R read, W write, A append (write
from the maximum byte pointer), C common (open by more than one user at once), D directory
(create, delete, change access, new version). N = none.

### 3.2 Per user (user entry, NDInsight `user-entry.md`)

| What | Where | Note |
|------|-------|------|
| Default file access | bytes 40-41 | same 5/5/5 word; given to every file the user creates. System default public R, friend RWA, own RWACD (ND-60.128.5 p. 256). PACK-ONE SYSTEM holds `0x04F7`. |
| Friends | bytes 48-63 | 8 words: bit 15 in use, bits 12-8 D C A W R, bits 7-0 friend's user index (4.4, from ND-860228-2 appendix C) |
| Password | bytes 18-19 | 16-bit fold (4.2) |

### 3.3 The check (ND-60.128.5)

- A friend must be a user in the same main directory; at most eight (@CREATE-FRIEND rule 2).
- A new friend gets RWA (@CREATE-FRIEND rule 3).
- **Friend access replaces public access, even when it is smaller** (@CREATE-FRIEND rule 4).
- A friend's access to a file is the **intersection** of the friend's own mask and the file's
  friend tier (@SET-FRIEND-ACCESS rule 2).
- @SET-FILE-ACCESS needs directory (D) access to the file (rule 1).

So: owner gets the own tier; else a friend gets (friend mask AND friend tier); else public tier.
RetroIO's `RightsCheckingFileSystemBackend` does exactly this for SINTRAN files ("that one
level only") and a union for other files.

**Not measured** (no lane-2 probe yet): which error number each refusal gives on each monitor
call, the order of the rights check against the other checks, what C does, whether SYSTEM is
exempt. The DELETE-FILE 070B case shows SYSTEM is **not** exempt there.

---

## 4. Recommendation

### 4.1 Yes: ndmonlib can read and write the same .xat JSON with cJSON

The format is one flat JSON object of numbers, strings and booleans. cJSON reads it, keeps every
key it does not know (as ndmonlib already does for USERS.JSON), and writes it back. Nothing in
it needs .NET. So a folder served by RetroIO and run by the shells can share one set of
attributes per file.

What ndmonlib should use, so that RetroIO's rights check and the shells agree:

- **The rights word: `rights`** (Set A), a JSON number, 5/5/5 layout. This is the key RetroIO
  checks on a host folder. Write it with bit 15 clear. On read, ignore bit 15 for the SINTRAN
  check (**Inference**: treating a set lock bit as "no delete/rename/overwrite" would match
  RetroIO, but SINTRAN has no such bit; this is an owner's choice).
- **Do not write `ndfs.access_bits`** on a host folder. In RetroIO that key means "this file
  came from a pack, use the SINTRAN rules and the `ndfs.user_name` owner". If it is there (a file
  exported by RetroCommander) and `rights` is not, read it as the word - the same order RetroIO
  uses (`rights`, then `acorn.access`, then `ndfs.access_bits`).
- **Owner: the folder**, as ndmonlib does now. Do not need `rights.owner`; if present and it
  names another user than the folder, treat it as a fault to report, not as the owner
  (**Inference**: a file moved by hand between user folders is the likely cause).
- **No `.xat` = no stored word**: use the owner's default file access from USERS.JSON (see 4.2),
  else the system default `own RWACD, friend RWA, public R` - which is what RetroIO's
  `SintranDefault` gives, so both sides agree on a bare file.
- **On create**: write `rights` = the creator's default access, so the word does not change if
  the user's default changes later. That is what SINTRAN does (the word is copied into the
  object entry at create time, ND-60.128.5 p. 256).
- **On delete and rename** through ndmonlib: delete or move `NAME.TYPE.xat` with the file, as
  `XatSidecar.Delete`/`Move` do.
- **Name**: `{root}/{USER}/{NAME}.{TYPE}.xat`, the current rule. Never the old `NAME.xat`.

### 4.2 What goes where

| Data | Place | Why |
|------|-------|-----|
| Per-file access word | `.xat`, key `rights` | Belongs to the file; RetroIO already reads it there; travels with the file when copied. |
| Per-file dates, open counts | host file times; not in `.xat` for now | The host keeps the dates. Only add `ndfs.date_*` if a probe shows a SINTRAN date that host times cannot give. |
| Owner | the user folder | The same as SINTRAN (the owner is the chain the file is in) and as RetroIO's SINTRAN rule. |
| Friends | USERS.JSON, per user: `"friends": [ { "name": "GUEST", "access": "RWA" } ]` (proposal) | Belongs to the user (user entry bytes 48-63). |
| Default file access | USERS.JSON, per user: `"default_file_access": "RWA,RWA,RWACD"` or a number (proposal) | Belongs to the user (user entry bytes 40-41). |
| Object indexes | USERS.JSON (as now) | Unchanged. |

Proposal for the friend and default keys: store **names and letters**, not user indexes and raw
words. A name survives a renumbered user list; letters can be read by a person. Add the raw
number as well only if a monitor call must give it back (for example a call that returns the
user entry). The naming follows the user-entry page, as `directory_index` and `user_index` do.

### 4.3 What is missing

From the `.xat` (RetroIO side):

- No per-user default access anywhere in RetroIO; new host files fall back to one fixed word.
  If the owner wants ndmonlib's USERS.JSON defaults honoured by RetroIO too, RetroIO needs that
  field (in `RetroUser`) - or must write `rights` on create the same way.
- No version field and no schema; both sides must agree by convention.
- The faults in 1.4 (two access layouts in RetroIO; misnamed byte 32/34 keys; dead byte-array
  key list; write not done in one step).

From USERS.JSON (ndmonlib side):

- friends, default file access, password word.

**Two user lists.** RetroIO keeps its users and friends in its own store (`JsonRetroIDP`);
ndmonlib keeps them in `USERS.JSON` in the SINTRAN root. A friend list set in one is not seen by
the other. Sharing the `.xat` makes the per-file word common, but the friend check will still
differ unless the two user lists are joined. This needs the owner's decision (for example: one is
the master and the other is made from it, or RetroIO reads USERS.JSON for a SINTRAN-root
folder). Not decided here.

### 4.4 Risks

1. **Two writers of one .xat.** RetroIO (C#) and ndmonlib (C, in another process, maybe on WSL
   while RetroIO is on Windows) can both rewrite the whole file. Neither locks. Last writer wins
   and drops the other's change. RetroIO's write truncates first, so ndmonlib can read an empty
   or half-written file. ndmonlib must:
   - write `NAME.TYPE.xat.TMP` and rename it over, as it already does for USERS.JSON;
   - read-modify-write: keep every key it does not own (`acorn.*`, `rights.grants`, `ndfs.*`);
   - treat an unreadable file as an error to report by name (**Inference**: moving it to `.bad`
     the way RetroIO does is also possible, but then a half-written file from RetroIO would be
     thrown away and the file would fall back to the default rights).
   Changing RetroIO's `XatSidecar.Write` to write-then-rename is a RetroIO change, not ours.
2. **Files with no .xat.** Every file put into the root by hand, or by a host tool, has none.
   Both sides then use the default; that is fine only while both use the same default. If
   ndmonlib uses the per-user default from USERS.JSON and RetroIO uses its fixed one, the same
   file has two different rights. Writing `rights` at create time on both sides avoids it for
   new files, not for hand-copied ones.
3. **A damaged .xat falls back to the default rights**, which give public R. A file locked to
   `N,N,RWACD` becomes readable by everybody after a crash mid-write. **Inference**: a failure
   that should be loud.
4. **.xat files in SINTRAN listings.** `FOO.DATA.xat` in a user folder could be seen by
   ndmonlib's name lookup (abbreviation search, directory listings, 217B) as a file `FOO.DATA`
   of type `XAT`, or as a name with a dot. **Inference** from the host naming rule; not checked
   in the code. Every directory walk in ndmonlib must skip `*.xat` and `*.xat.bad`.
5. **Case.** RetroIO matches `.xat` case-blind; ndmonlib's root may sit on a case-sensitive
   Linux disk. Write lower-case `.xat` (RetroIO's spelling) and look only for that.
6. **The C bit.** RetroIO stores C and does not enforce it ("not measured", `FileRightBits.Common`).
   ndmonlib should do the same until a lane-2 probe shows what SINTRAN does with it.
7. **Error numbers and order are not measured.** The check itself is from the manual (3.3); the
   error each monitor call gives, and where in the call the check stands, must come from lane-2
   probes before ndmonlib refuses anything - otherwise it should stop the program by name, as
   ndmonlib does for other unmeasured cases.

### 4.5 Short form

Share the `.xat`: same name rule, same flat JSON, the `rights` number as the per-file word,
read with cJSON keeping every foreign key, written in one step. Keep friends and default access
per user in USERS.JSON (names and letters). Owner stays the user folder. The open points are the
two separate user lists (RetroIO's store and USERS.JSON), RetroIO's non-atomic write, and the
access-layout fault in RetroIO's `AccessPermissions`.
