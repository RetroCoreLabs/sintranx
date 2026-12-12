# One set of commands for the three shells?

> Moved here from the nd-lang repository on 2026-12-12. A path written `measurements/...`, `tests/...`, `tools/...` or `docs/...` in this page is in nd-lang, except the documents moved with it (`analysis-*`, `plan-*`, `cosmos-coverage`, `design-nd100-monitor-frontend`, `file-rights-xat-analysis`, `not-implemented-stops`), which now sit beside this page in sintranx `src/docs/`.

Analysis, 2026-12-02; built since, section 7. No code was changed and nothing was run on an emulator. The owner's question,
about nd100x's own LIST-FILES: "maybe we need a "shell-plugin" for commands to be run in the 100x and
500x shell modes, and also in sintranx - which is native in the ndmonlib ? analyse".

Everything is read from the code named beside it, unless marked **Inference**. Read at: ndmonlib
8908600, nd100x b1fc0c8, nd500x 0b83f2f, sintranx 38a15eb (its ndmonlib pin is the older 804daed).

| Short | File |
|---|---|
| MC | ndmonlib `src/support/mon_command.c` |
| MCH | ndmonlib `include/ndmon/mon_command.h` |
| S100 | nd100x `src/frontend/nd100x/nd100x_shell.c` |
| S500 | nd500x `src/frontend/nd500x/nd500x_shell.c` |
| SX | sintranx `src/shell/shell.c` |
| SXR | sintranx `src/run/run.c` |

"Prompt" is the `@` line. "70B" and "317B" are the monitor calls by which a running program gives a
command line; 317B from an ND-500 program also starts programs.

## 1. What there is today

### 1.1 Every command

"ndmonlib" = shared code carries out the SINTRAN behaviour; "own" = the shell has its own code;
"-" = not there. SINTRAN = one of the 252 names `HELP,,,` printed on lane 2
(ndmonlib `metadata/sintran_commands.txt`).

| Command | SINTRAN? | nd100x (S100:90) | nd500x (S500:564) | sintranx | What differs |
|---|---|---|---|---|---|
| LIST-FILES | yes | own: host files in the root folder, `*.ext` filter (S100:203) | ndmonlib (S500:690) | ndmonlib (SXR `sx_session_command`) | nd100x: another meaning, same name |
| COPY-FILE | yes | - | ndmonlib (S500:873) | ndmonlib | parameter text cut differently (1.2) |
| CREATE-FILE | yes | - | own (S500:739): name only, `fopen`, prints `Created <host path>` | ndmonlib | ndmonlib wants the page count, prints nothing |
| DELETE-FILE | yes | - | own (S500:750): `unlink`, no rights check, prints `Deleted` | ndmonlib | ndmonlib checks name, user and rights |
| TERMINAL-MODE | yes | - | - | ndmonlib | only the answers "no change" and N |
| RENAME-FILE | yes | - | own (S500:864): host `rename` | - | no rights check |
| LIST-USERS | yes | - | own (S500:880): folders in the root | - | not SINTRAN's output |
| CREATE-USER | yes | - | own (S500:901): `mkdir` | - | does not write USERS.JSON |
| MODE | yes | - | own (S500:974) | - | command lines and program input in one file |
| SET-/GET-TERMINAL-TYPE | yes | shared helper | shared helper | - | ndmonlib `mon_shell_set_terminal_type`, outside the command layer; nd100x cuts the parameters itself (`src/ndmon/nd100x_ndmon.c:365`) |
| LOGOUT | yes | - | own (S500:610), calls `mon_session_logout` | - | |
| HELP | yes | own list | own list, `HELP <cmd>` | - | SINTRAN's asks OUTPUT FILE: (`docs/measurements/sintran-commands-2026-11-30.md`) |
| RECOVER | yes | - | taken as RECOVER-DOMAIN (1.3) | - | SINTRAN's runs a :PROG, never a :DOM (`docs/measurements/sintran-commands-2026-12-02.md` section 3) |
| CC (comment) | yes | - (`#` in scripts) | only inside MODE (S500:1026) | - | ndmonlib: from an ND-100 program only |
| 237 others | yes | - | - | name known: "not in sintranx yet" | |
| a program name alone | (rule) | - (Unknown command) | own: :DOM of the user, then SYSTEM; then :PSEG/:DSEG | ndmonlib: :PROG only, own user then SYSTEM | SINTRAN's rule is sintranx's |
| RUN-PROGRAM | no | own (S100:372) | - | - | a file of the root folder |
| RECOVER-DOMAIN | no (ND-500 Monitor) | - | own (S500:706) | - | |
| LOGIN | no | - | own (S500:602) | - | no password |
| EXIT | no | own | own | - | |
| TYPE, EDIT | no | - | own (S500:778, 810) | - | print a file; open it in the host's editor |
| SHOW-REGISTERS, RADIX | no | own | - | - | |
| SHELL-PARITY | no | shared helper, PC names | shared helper, SINTRAN names | - | ndmonlib `mon_parity_command` |

No debugger or device command is in any of the three tables. The debuggers, nd100x's F12 menu and
the `0xFF` control commands of nd100x's `--pipe` (sintranx `src/docs/plan-scripting.md:17`) are
separate ways in and stay so.

### 1.2 The same work is written several times

- **Four name matchers.** ndmonlib `mon_command_find` (MC:463, upper case only, measured); sintranx
  `sx_command_lookup` (`src/shell/command_lookup.c:56`, same rule, any case); nd500x `cmd_matches`
  (S500:232, over its 18 names, no "full name wins" rule); nd100x `cmd_matches` (S100:111, one fixed
  short form and whole leading words, first hit wins, never ambiguous).
- **Four lists "name -> function".** MC:638 (70B, ND-500: 2), MC:552 (70B, ND-100: 4 with CC), MC:723
  (317B: 1), SXR (prompt: 5); nd500x has two more entries in its own table.
- **Three cuts between name and parameters.** SX:208 drops one comma or the spaces, S500:950 drops
  nothing, MC:490 drops spaces and keeps a comma. From reading, not run: `LIST-FILES,ABC,TERMINAL` has
  ABC as first parameter in sintranx, but an empty one in nd500x, where it is then three parameters
  and "not carried out". `TERMINAL-MODE,,N,N,,` reaches the shared function one field short in
  sintranx; the answer is the same today only because every accepted answer means "no change".
- **Two question loops**, S500:653 and SX:235, with limits 2 and 3, each holding the exception that an
  empty answer to LIST-FILES' OUTPUT FILE: is TERMINAL.
- **Two faults, read and not run:** nd500x's command console writes to the host's standard output
  (S500:642), so over telnet the listing does not go to the client; and in a MODE file the question is
  answered from the keyboard (S500:669), not from the next line of the file.

### 1.3 Names of our own that meet SINTRAN's names

Checked against the 252 with the measured shortening rule:

| Typed | Shells today | SINTRAN's list |
|---|---|---|
| `LIST` | nd100x: LIST-FILES | 27 fit: AMBIGUOUS COMMAND |
| `LI` | nd100x: no match, although `docs/SHELL_MODULE.md` says it works | 27 fit |
| `LI-FI` | LIST-FILES | LIST-FILES |
| `EX` | nd100x: EXIT | EXPAND-FILE and EXECUTE-IOX fit |
| `RECOVER` | nd500x: RECOVER-DOMAIN | RECOVER, exact |
| `LOG` | nd500x: ambiguous (LOGIN, LOGOUT) | LOGOUT |
| `COPY` | nd500x: COPY-FILE | COPY, exact |
| RUN-PROGRAM, RADIX, SHOW-REGISTERS, SHELL-PARITY, TYPE, EDIT, LOGIN, EXIT, RECOVER-DOMAIN in full | ours | none fits |

Full names do not meet; short forms do. A command name also hides a program of that name (SINTRAN
looks for a command first, then a program).

## 2. What any shared mechanism must do

1. **Know who asks** (the door): prompt, MODE file, 70B from an ND-100 program, 70B from an ND-500
   program, 317B. The ND-500 may give 29 commands and gets error 174B for an ambiguous name; the ND-100
   gets the text with an empty line before (MC:584); the prompt an empty line after as well (MC:1133).
   Measured at one door is not measured at another: LIST-FILES and COPY-FILE only at the prompt.
2. **Never wait for the user inside ndmonlib.** In sintranx it runs on the one kernel thread
   (`src/kernel/kernel.c:133`). MON_COMMAND_ASK ("ask this, call me again") already has the right form.
3. **Give up long commands in pieces.** COPY-FILE runs to its end in one call (MC:1055). **Inference:**
   a large copy holds sintranx's kernel thread and cannot be aborted; the abort flag
   (`sx_session_abort`) is looked at by program runs only. What ESCAPE does to a running command on
   SINTRAN was not found in the measurements.
4. **Keep unmeasured forms as a named refusal.** From a program, a missing parameter is unmeasured and
   stops the program by name; it must not become a question.
5. **Keep nothing in globals.** A pending question belongs to the session (`include/ndmon/mon_session.h`;
   `docs/plan-sintran-state.md` section 7).

## 3. The choices

(a) Grow today's layer: one function per command, one array in ndmonlib; shells keep lookup, questions
and their own commands.
(b) A command interface inside ndmonlib, compiled in: a row per command (name, parameters with prompt,
type, default and meaning of an empty answer, doors, who may run it, help, function). ndmonlib does lookup,
cutting, questions, access, output; a shell supplies callbacks (print, read an answer, start a program,
terminal, hop to the SINTRAN thread) and may add rows of its own.
(c) Plugins loaded while running (shared libraries).

| | (a) | (b) | (c) |
|---|---|---|---|
| Who owns what | ndmonlib functions; shells lookup, questions, cutting | ndmonlib everything SINTRAN; shell line editing, callbacks, own rows | as (b), files built and versioned apart |
| Calls from the shells | own code each | `begin(door, line)`, then `answer(text)` while it asks | as (b) |
| Calls from 70B / 317B | one array instead of three lists | same call, other door | same, but a program could reach foreign code |
| Threads | a hop per kind of call in sintranx | each call is short; sintranx wraps it in `sx_session_kernel_call` (end of SXR), nd100x and nd500x call directly | a plugin that breaks the rule stops sintranx |
| Abort | none | `more` gets an abort flag between pieces | as (b) |
| Missing parameters | tests in each function, loop in each shell | prompts in the row, one loop, MODE answers from the file | as (b) |
| Shortening, ambiguity | four matchers unless all change | `mon_command_find` only | load order could change it |
| Session state | in the shell | pending command in MonSession | MonSession layout becomes a public binary interface |
| Not SINTRAN's commands | apart in each shell | a second list, searched after (3.1) | anyone's |
| Output to a file | each function | one output function: console or an open SINTRAN file (`mon_file_table`) | as (b) |
| Scripts | unchanged | same lines in MODE, `--script`, sintranx's MCP `run` | as (b) |
| Tests | existing | plus one walk of the table for every door | also build, load, version tests |
| Help text | in the shells | from the YAML into the row | in the plugin |
| A new command | measure, function, up to four lists | measure, YAML, function, test; nothing in the shells | measure, YAML, a project |
| Against | keeps 1.2 | medium rewrite of the dispatch part of MC; each shell changes once | below |

Against (c): every command is ours, so there is no use for it yet. nd100x has a WebAssembly build, and it
is not shown that loading works there. No loading code was found in the searched sources except nd100x's
network capture (`src/devices/ethernet/net/eth_pcap.c`). A loaded file runs inside the process and can
skip file rights and the measured-only rule. Licences are mixed (ndmonlib and nd500x MIT, nd100x and
sintranx GPL); what a foreign plugin could be under was not looked into. For programs built outside,
sintranx already plans native programs reached through a call layer with the user's rights
(`src/docs/plan-native-apps.md`); **Inference:** that answers the wish (c) would answer.

### 3.1 Keeping our own commands from meeting SINTRAN's

Search in three steps: (1) the 252 with SINTRAN's rule; (2) only if none fits, the host's list;
(3) only if none fits, a program name. Ambiguous in step 1 ends there.

- No SINTRAN shortening changes, whatever we add (one joined list would make `LOG` ambiguous).
- 70B and 317B never search step 2, so a program never reaches EXIT or EDIT.
- Our full names work; some short forms do not (`EX`).
- A program hidden by one of our names is started with `RECOVER <name>`, measured to do the same.

A test must refuse a host row whose full name is, or fits, a SINTRAN command. SHELL-... is in use for our
own (SHELL-PARITY) and no SINTRAN command fits a first part SHELL. sintranx's lookup and TAB completion
come from a table of the 252 only (`src/CMakeLists.txt:69`), so its host list is new and may be empty.

### 3.2 The table as data

`docs/plan-modern-sintran.md` section 9 asks for one YAML per command and a reader driven by it: that is
(b). `metadata/commands/<NAME>.yaml` beside `metadata/calls/`, a generator with `--check` like
`tools/gen_mon_calling.py`, master copy in NDInsight as for the calls. No command YAML exists in
ndmonlib's metadata today; `sintran_commands.txt` (name, and nothing / RT / SYSTEM as HELP printed: 183,
31, 38) is the start. That the marks decide who may run a command is **Inference**; one refusal was measured
(DUMP-OBJECT-ENTRY as LANE2: YOU ARE NOT AUTHORIZED TO DO THIS). "Who may run it" stays "not measured"
until it is.

## 4. What can be built on, the first step, what breaks

### 4.1 Existing parts

| Part | Where |
|---|---|
| Lookup, measured | MC:463; `test/unit/test_command.c:71` |
| Five commands, prompts, texts | MC:45, 118, 662, 946, 1055; `test/unit/test_command_files.c:163`, `:229` |
| Program finding | MC:1099; same test `:294` |
| Ask, call again | MC:898 |
| 70B / 317B entries | `src/handlers/mon_70B_CallCommand.c:39`, `:110`; `mon_317B_ExecuteCommand.c:42`; MC:514 |
| Host callbacks | `include/ndmon/mon.h:198-226`; ConsoleIO in `mon_file_table.h` |
| Record of commands programs asked for | MC:796-890 |
| Thread hop, abort, line result | SXR `sx_session_kernel_call`, `sx_session_abort`, `sx_session_line_done` |
| Shell tests | nd100x `tests/test_shell.c:317`, `:703`; sintranx `src/tests/test_run.c:398`. nd500x: only `shell_typeahead*`, which need files not in the repository; no test of its command table was found |

MCH's comment on `mon_command_line_nd100` says the ND-100 side goes through the registered command
runner; the code (MC:550) calls the functions directly. No registration of any of the three callbacks was
found in sintranx's run, core and native folders; **Inference:** 70B from an ND-500 program stops there by name.

### 4.2 First step (no visible change except the faults of 1.2)

1. ndmonlib: one row table for CREATE-FILE, DELETE-FILE, TERMINAL-MODE, LIST-FILES, COPY-FILE, CC, with
   the doors each was measured at; the lists in MC and sintranx read it. Same answers at every door.
2. ndmonlib: `begin` / `answer`, with cutting and the LIST-FILES exception inside. First measure on lane 2
   what separates name from parameters (`LIST-FILES,ABC`, `LIST-FILES ,ABC`, `LIST-FILES ABC`).
3. nd500x and sintranx call it instead of their own question loops; MODE answers come from the file,
   output goes to the terminal in use.
4. nd100x after question 1: host list and prompt lookup.

Tests that fail first: the table walk; `LIST-FILES,ABC,TERMINAL` equal from both shells; a question in a
MODE file answered by the next line; a telnet listing; a host row named LIST-FILES refused; `RECOVER X`
and `LOG` found as SINTRAN does with the host list loaded. The existing tests stay equal to the byte.

### 4.3 What breaks for users

| Change | Who notices |
|---|---|
| nd100x LIST-FILES becomes SINTRAN's | Lists user SYSTEM's files (nd100x enables ndmonlib with no user, `src/frontend/nd100x/nd100x.c:2116`), not the root; `*.bpun` is not carried out; it asks for parameters. To change: `docs/SHELL_MODULE.md`, `docs/ND100X_SHELL_QUICKSTART.md`, `docs/ND100X_SHELL_IMPLEMENTATION_PLAN.md`, `README.md:41`, `tools/examples/shell/` (3 files), the hint S100:450, the test `tests/test_shell.c:703` |
| Scripts | nd100x `tools/installs/*/install.py` and nd-lang's `tools/oracle/planc100-oracle.sh` and `tools/image/verify-nd-planc-img.sh` type it at real SINTRAN in the emulator: no effect. `tools/examples/shell/example-shell-commands.sh` changes |
| nd100x `LIST`, `EX` | become ambiguous |
| nd100x RUN-PROGRAM | unchanged; a program name alone can start working (user, then SYSTEM) |
| nd500x `CREATE-FILE X` without pages | not carried out (unmeasured); nd500x `docs/SINTRAN-SHELL-SPEC.md:229-231` uses it |
| nd500x CREATE-FILE, DELETE-FILE | silent on success; rights, quota, USERS.JSON checked |
| nd500x `RECOVER X` | means a :PROG. `X` alone must keep starting a :DOM there or scripts break: nd500x's own rule, kept in the host's program starter |

## 5. Recommendation

**(b), compiled in, in small steps on today's layer. Not (c).**

- The owner's idea is right for SINTRAN's half: the faults of 1.2 exist because lookup, cutting and
  questions live in each shell, and (a) leaves them there.
- The return values (done, not supported, ask, start program) already are the interface; (b) mostly
  moves code, and its table is the YAML table the plan asks for.
- "Plugin" then means: a shell adds its own list at start. RUN-PROGRAM, RADIX, EDIT stay in the shell that
  owns them.
- Commands move one at a time, after measuring. Nothing a shell has is removed before that.

Order after the first step: LIST-FILES in nd100x; CREATE-FILE and DELETE-FILE in nd500x (questions
measured first); SET-/GET-TERMINAL-TYPE as rows; RENAME-FILE, LIST-USERS, CREATE-USER, HELP, WHO-IS-ON,
LOGOUT, MODE as each is measured.

## 6. Owner decisions (2026-12-02)

1. Build (b): the command list inside ndmonlib, in small steps. SINTRAN wins when a short form fits both (recommended
   with it; nothing a shell has is removed before its replacement is measured).
2. nd100x's LIST-FILES becomes SINTRAN's, and the old list gets no new name: "why would we need it ? list files
   with parameter :DOM would list all :DOM files". `LIST-FILES :PROG` is to be measured on lane 2 first.
3. `RECOVER NAME` in nd500x is refused with a hint (the name alone, or RECOVER-DOMAIN).
4. nd500x's CREATE-FILE without pages: measure first, its own code stays until then.
   Measured: SINTRAN III asks `NUMBER OF PAGES: `; nd500x does too now.

## 7. What is built

ndmonlib 019bc21 (`include/ndmon/mon_command_line.h`; what stops by name: its BUGS.md M57) and the nd500x shell, test
`shell_commands` (11 of 12 checks failed with the old shell). Measured:
`measurements/sintran-command-lines-2026-12-02.md`.

In nd500x ndmonlib carries out CREATE-FILE, DELETE-FILE, RENAME-FILE, LIST-FILES, COPY-FILE, LIST-USERS, CREATE-USER,
HELP, SET- and GET-TERMINAL-TYPE, TERMINAL-MODE, CC, DATCL, WHO-IS-ON, ENTER, LOGOUT, CHANGE-PASSWORD and
CLEAR-PASSWORD. nd500x's own: LOGIN, EXIT, RECOVER-DOMAIN, TYPE, EDIT, MODE, SHELL-DUMPS, SHELL-DUMP, SHELL-PARITY and, new,
SHELL-TERMINAL-TYPES (the list of the VTM file that SET-TERMINAL-TYPE without a type printed; SINTRAN III asks there). HELP
prints SINTRAN III's list and then the shell's own commands. Another SINTRAN III command is not carried out, by name.

Not built: MODE (nd500x's own stays; what SINTRAN III does and how nd500x differs: the measurements file, section 3) and TIME-USED (no CPU time is kept per user). Output files are built in ndmonlib since 2026-12-02.

## 8. The change in nd100x (built: nd100x 2aac4fa)

ndmonlib 019bc21, nd500x 2cf6a34. `nd100x_ndmon_command` in `src/ndmon/nd100x_ndmon.c` gives a line to ndmonlib,
`execute_ndmon_command` in `src/frontend/nd100x/nd100x_shell.c` acts on the result. Own commands: RUN-PROGRAM, SHOW-REGISTERS, RADIX,
SHELL-DUMPS, SHELL-DUMP, SHELL-PARITY, SHELL-TERMINAL-TYPES, EXIT. A question takes the next line typed or of the script.
Test: `tests/test_shell_commands.py` (ctest `shell_commands`).

- LOGOUT ends the shell: it has no log-in, the user is always SYSTEM.
- Nothing was done for a telnet line: nd100x's telnet lines go to terminal cards and carry no shell session.
- Without ndmonlib the shell's own commands are as before: what LIST-FILES does there is not decided.
