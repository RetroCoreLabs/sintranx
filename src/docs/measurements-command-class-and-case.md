# Measurements: command class (PROTECTED COMMAND) and capitals at the @ prompt

Measured 2026-12-04 on lane 2: real SINTRAN III VSX/500 L on nd100x, a private copy of the lane-2 pack
for each run (nd-lang `tools/image/lane2-commands.sh`, driven by `tools/bak_compare.py lane2`). Only
behaviour was measured; no machine code was read. The typed lines are the corpora
`tests/bak-corpus/third.corpus` .. `seventh.corpus`; the bytes SINTRAN printed after each line are in
the matching `*.expected/NN.out`. For BUGS S37 and S35.

Marks: **proven** = shown by the bytes of these runs; **open** = not settled by them.

## 1. Command class (S37)

### 1.1 The users

| User | Slot (`ndtool -u`) | How it came | Corpus |
|---|---|---|---|
| SYSTEM | 0 | on the pack | fourth |
| UTILITY | 2 | on the pack, ordinary | sixth |
| RT | 5 | on the pack | fifth |
| LANE2 | 11B | `ndtool --useradd LANE2 6000` before the boot | third |

None of the four has a password. The user entry has no field named for a privilege
(NDInsight `SINTRAN/Filesystem/on-disk-format/user-entry.md`); its open bytes 38-39 and 42-46 were not
looked at.

### 1.2 What came back

Every refusal below is printed as: the echo, an empty line, `PROTECTED COMMAND`, an empty line, `@`.
"passed" means the command went on (a question, or its own error), so the class check let it through.

| Command (class in 3COMT word 3) | LANE2 | UTILITY | RT | SYSTEM |
|---|---|---|---|---|
| `RT XYZ` (1) | PROTECTED COMMAND | PROTECTED COMMAND | passed: `ILLEGAL PARAMETER` | passed: `ILLEGAL PARAMETER` |
| `LIST-RT-PROGRAMS` (1) | PROTECTED COMMAND | PROTECTED COMMAND | passed: asks `OUTPUT FILE:` | passed: asks `OUTPUT FILE:` |
| `LIST-RT-ACCOUNT` (1) | PROTECTED COMMAND | PROTECTED COMMAND | not measured (taken as the answer to the line before) | not measured (same) |
| `LIST-INITIAL-COMMANDS` (2) | PROTECTED COMMAND | PROTECTED COMMAND | PROTECTED COMMAND | passed: asks `OUTPUT FILE:` |
| `GET-ERROR-DEVICE` (2) | PROTECTED COMMAND | PROTECTED COMMAND | PROTECTED COMMAND | not measured (answer to the line before) |
| `LIST-SERVERS` (2) | PROTECTED COMMAND | PROTECTED COMMAND | PROTECTED COMMAND | passed: asks `OUTPUT FILE:` |
| `WHO-IS-ON` (0) | runs | runs | runs | not measured (answer) |
| `LIST-RT-DESCRIPTION XYZ` (0) | `ILLEGAL PARAMETER` | `ILLEGAL PARAMETER` | `ILLEGAL PARAMETER` | `ILLEGAL PARAMETER` |
| `CREATE-USER` (0), then a bare RETURN | asks `USER NAME:`, then empty line, `YOU ARE NOT AUTHORIZED TO DO THIS`, `@` | same | same | asks `USER NAME:`, then `@` |

The corpus fault behind "not measured": a command that asks `OUTPUT FILE:` takes the next corpus
line as the answer, so for SYSTEM and RT the line after it was a file name (`NO SUCH FILE NAME`), not
a command. The corpus files say so in their comments. STOP-SYSTEM, COLD-START, RESTART-SYSTEM and the
other class-2 commands that change the running system were **not typed**: as SYSTEM they would act at
once, and for the other users that they are refused could not be known before typing them.

### 1.3 Conclusions

- **Proven:** the class check refuses with `PROTECTED COMMAND` before the command asks anything or
  reads its parameters (`RT XYZ` is refused for LANE2 and UTILITY; for RT and SYSTEM the same line gets
  as far as `ILLEGAL PARAMETER`).
- **Proven:** an ordinary user (LANE2 made by ndtool, UTILITY on the pack) is refused class 1 and
  class 2: its class is 0.
- **Proven:** RT passes class 1 and is refused class 2: its class is 1.
- **Proven:** SYSTEM passes class 1 and class 2: its class is 2 or more.
- **Proven:** `CREATE-USER` is not refused by the class: it asks `USER NAME:` for every user, and the
  refusal for a non-SYSTEM user is a different text, `YOU ARE NOT AUTHORIZED TO DO THIS`, printed after
  the answer (here a bare RETURN). RT gets that refusal too, so this check is not "class 1 or more".
- **Open:** what decides the class: the user's name (SYSTEM, RT), its slot (0, 5) or a byte of the user
  entry. These runs cannot tell them apart, because the pack's RT is both named RT and in slot 5.
  A run that tells them apart needs a user named RT in another slot, or a SYSTEM/RT entry with other
  bytes; neither was made here.
- **Open:** whether any other user can get class 1 or 2 (a command or a user-entry field that gives it).
  None of the ordinary users has it; the manual was not searched for one in this task.

## 2. Capitals (S35)

All as LANE2 (`seventh.corpus`).

| Typed | What came back | Files afterwards |
|---|---|---|
| `li-fi a,terminal` | `FILE 0 : (PACK-ONE:LANE2)A:SYMB;1` | |
| `List-Files A,Terminal` | the same | |
| `cr-fi new1:symb,0` | `@` | `NEW1:SYMB` |
| `Cr-Fi MixEd:Symb,0` | `@` | `MIXED:SYMB` |
| `copy-file lowc:symb,a:symb` | `"LOWC:SYMB"`, `NO SUCH FILE NAME` | |
| `create-file`, answers `qans:symb`, `0` | `FILE NAME:`, `NUMBER OF PAGES:`, `@` | `QANS:SYMB` |
| `xyzzy` | `"XYZZY"`, `NO SUCH FILE NAME` | |
| `Zork` | `"ZORK"`, `NO SUCH FILE NAME` | |
| `abc:prog` | `"ABC:PROG"`, `NO SUCH FILE NAME` | |
| `(lane2)abc` | `"(LANE2)ABC"`, `NO SUCH FILE NAME` | |
| `@cc hello World` | an empty line and `@` | |
| `co` | `AMBIGUOUS COMMAND` | |
| `del-fi qans:symb` | `@` | `QANS:SYMB` gone |

The echo of each line is always exactly as typed (lower case stays lower case in the echo).

### 2.1 Conclusions

- **Proven:** command names are matched without regard to case (`li-fi`, `List-Files`, `cr-fi`,
  `Cr-Fi`, `copy-file`, `create-file`, `del-fi`, and `co` is ambiguous as `CO` is).
- **Proven:** file names in parameters are turned into capitals, both for a file that is made
  (`new1:symb` -> `NEW1:SYMB`, `MixEd:Symb` -> `MIXED:SYMB`) and for one that is looked up (`a:symb`,
  `qans:symb` deleted).
- **Proven:** a file name given as the answer to a question is turned into capitals too (`qans:symb`
  -> `QANS:SYMB`).
- **Proven:** a word that is not a command is quoted in capitals, the whole of it, with the type and
  the directory part (`"ABC:PROG"`, `"(LANE2)ABC"`), and a file name in a refusal likewise
  (`"LOWC:SYMB"`).
- **Proven:** the echo is not changed: only what the command processor and the file system use and
  print is in capitals.
- **Open:** whether free text that a command keeps (not a name) is changed. `@cc hello World` prints
  nothing of its text, so it cannot tell. A command that prints or stores a text parameter is needed.
- **Open:** where in SINTRAN the change is made (the reader of a word, or each user of it). Not
  looked for (behaviour only).

## 3. What this means for ndmonlib (not changed in this task)

- **S37:** the user's class is 2 for SYSTEM, 1 for RT, 0 for the others (how SINTRAN picks it is open,
  1.3). `mon_command_begin` would compare it with the class of the command (3COMT word 3) after the
  lookup and before any question, and print the 342B text (`PROTECTED COMMAND`) framed as above.
  CREATE-USER's refusal is a separate check after `USER NAME:`, with its own text.
- **S35:** the word given to `mon_command_program`'s `"NAME"` message, and every name that the commands
  pass to the file layer, would be the capitals form; the echo stays as typed.

## 4. File numbering (the FILE number of a new file; S41 item 5)

Measured 2026-12-04 on lane 2 the same way (`tools/bak_compare.py lane2`), user LANE2 with one start
file A:SYMB. The corpus was a measurement only and is not kept in `tests/bak-corpus`; its lines and
what LIST-FILES ,TERMINAL printed after them, in order:

| Lines typed | FILE numbers listed after |
|-------------|---------------------------|
| CR-FI B:SYMB,0; CR-FI C:SYMB,0; CR-FI D:SYMB,0 | 0 A, 1 B, 2 C, 3 D |
| DEL-FI C:SYMB | 0 A, 1 B, 3 D |
| CR-FI E:SYMB,0 | 0 A, 1 B, 2 E, 3 D |
| DEL-FI B:SYMB; DEL-FI D:SYMB | 0 A, 2 E |
| CR-FI F:SYMB,0 | 0 A, 1 F, 2 E |
| CR-FI G:SYMB,0 | 0 A, 1 F, 2 E, 3 G |
| DEL-FI G:SYMB; CR-FI H:SYMB,0 | 0 A, 1 F, 2 E, 3 H |
| COPY-FILE I:SYMB,A:SYMB | no change: COPY-FILE printed `"I:SYMB"` and `NO SUCH FILE NAME` (the copy does not make its destination) |
| CR-FI J:DATA,0; CR-FI E:DATA,0 | 0 A, 1 F, 2 E, 3 H, 4 J:DATA, 5 E:DATA |
| DEL-FI A:SYMB; CR-FI K:SYMB,0 | 0 K, 1 F, 2 E, 3 H, 4 J:DATA, 5 E:DATA |

### 4.1 Conclusions

- **Proven:** a new file gets the LOWEST free FILE number in the user's directory, also 0 and also a
  number freed by a delete just before.
- **Proven:** a delete frees its number and changes no other file's number; SINTRAN does not renumber.
- **Proven:** LIST-FILES lists in FILE-number order, not in name order and not in the order the files
  were made.
- **Proven:** the same name with another type (E:SYMB, E:DATA) is a file of its own with its own number.
- **Proven:** COPY-FILE to a name that does not exist is refused with `NO SUCH FILE NAME` and makes nothing.
- seventh.corpus lines 10 and 18 follow from this: `copy-file lowc:symb,a:symb` made nothing, so MIXED
  (made second) is 2 and QANS 3; after QANS is deleted MIXED keeps 2. Lane 2 did NOT renumber there.
- **Open:** numbers above 5, and whether the rule holds when a directory's file table spans more than
  one block. Not measured.

### 4.2 What this means for ndmonlib (not changed in this task)

ndmonlib must keep each file's FILE number with its directory entry (the `.xat` record) from the
moment the file is made, give a new file the lowest free number of that user, and list in number
order. sintranx today lists seventh's files as QANS 2, MIXED 3 and keeps MIXED at 3 after the delete,
so its number does not follow this rule.
