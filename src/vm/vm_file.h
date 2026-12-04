/*
 * vm_file.h - the virtual machine definition file: <root>/SINTRANX/vms/NAME.json.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * src/docs/plan-virtual-machines.md, "What is built". Owner, 2026-12-04: one shared folder
 * SINTRANX/vms, and structured files, JSON. One JSON object a machine:
 *
 *   {
 *     "name": "LAB1",
 *     "kind": "SINTRAN-ND100",
 *     "cpu_number": 102,
 *     "memory_kw": 1024,
 *     "disks": [ { "unit": "SMD.0.0", "image": "lab1-smd0.img" } ],
 *     "boot": "SMD.0.0",
 *     "terminals": [ { "line": 0, "type": "TDV2200" }, { "line": 1, "type": "VT100" } ],
 *     "hdlc": [ { "line": 0, "cable": "VM", "machine": "LAB2", "machine_line": 0 },
 *               { "line": 1, "cable": "TCP-CLIENT", "host": "localhost", "port": 5001 } ],
 *     "ethernet": [ { "switch": "LABNET" } ],
 *     "start": "MANUAL",
 *     "stop": "ASK",
 *     "comment": "the first test machine"
 *   }
 *
 * The members:
 * - name (required): 1 to 16 letters, digits or '-', kept in capitals; the file is NAME.json and
 *   must say the same name.
 * - kind (required): "SINTRAN-ND100" (SINTRAN III on nd100x), "SINTRAN-ND100-ND500" (with an
 *   ND-500 on nd500x), "NDIX-ND500" (NDIX on nd500x).
 * - cpu_number: a whole number 0..65535: what SINTRAN prints as CPU NUMBER (nd100x reads it from
 *   the VERSN PROM). Missing: not set.
 * - memory_kw: memory in K words (1024 16-bit words), 1..65536. Missing: not set. The range is
 *   this file's own limit, not a measured hardware limit.
 * - disks: at most 8 of { unit, image }. unit is "CONTROLLER.N.N" as nd100x names a boot device
 *   ("SMD.0.0"), kept in capitals, no unit twice; image is the image file, relative to
 *   SINTRANX/vms unless it starts with '/'.
 * - boot: one of the disks' units. Missing: not set.
 * - terminals: at most 16 of { line 0..63, type "TDV2200" or "VT100" }; no line twice; the first
 *   is the console.
 * - hdlc: at most 4 of { line 0..3, cable, ... }; no line twice. cable is "NONE" (the card, no
 *   cable); "VM" with machine (a machine name) and machine_line (0..3); "TCP-CLIENT" with host
 *   and port (1..65535); "TCP-SERVER" with port; "SERIAL" with device (plan section 4).
 * - ethernet: at most 4 of { switch: a switch name }; empty or missing: no ethernet card. The
 *   number 4 is this file's own limit (plan section 5: one card per process in nd100x today).
 * - start: "MANUAL" or "AUTOMATIC" (started with sintranx). Missing: MANUAL.
 * - stop: "ASK" or "POWER-OFF", what happens to a running machine when sintranx quits.
 *   Missing: ASK. (Marked open: question Q2.)
 * - comment: a string of at most 120 characters.
 *
 * Words such as kind, type, cable, start and stop are taken in any case and written in
 * capitals. A member that is not listed, a value of the wrong JSON type or out of range, or a
 * file that is not one JSON object refuses the whole file, with where in the file and what is
 * wrong: "hdlc[1].port: not a whole number from 1 to 65535". Text is ASCII; at most 8192 bytes.
 *
 * Nothing here starts a machine: the VM engine is not built (plan-virtual-machines.md).
 *
 * Threads: any thread; no shared state.
 */
#ifndef SX_VM_FILE_H
#define SX_VM_FILE_H

#include <stdbool.h>
#include <stddef.h>

#define SX_VM_FILE_TYPE     "json"
#define SX_VM_DIR           "SINTRANX/vms" /* in the SINTRAN root, beside SINTRANX/services */
#define SX_VM_FILE_MAX      8192           /* a longer file is refused */
#define SX_VM_NAME_MAX      16
#define SX_VM_UNIT_MAX      23 /* "WINCHESTER.10.10" */
#define SX_VM_TEXT_MAX      120
#define SX_VM_DISKS_MAX     8
#define SX_VM_TERMINALS_MAX 16
#define SX_VM_HDLC_MAX      4
#define SX_VM_ETHERNET_MAX  4
#define SX_VM_LINES_MAX     64 /* terminal lines 0..63 */
#define SX_VM_MEMORY_MAX    65536
#define SX_VM_COUNT_MAX     64 /* machines listed */

/** What runs in the machine, and on which emulator. */
typedef enum
{
    SX_VM_SINTRAN_ND100 = 0, /* SINTRAN III on nd100x */
    SX_VM_SINTRAN_ND500,     /* SINTRAN III on nd100x with an ND-500 on nd500x */
    SX_VM_NDIX_ND500         /* NDIX on nd500x */
} SxVmKind;

typedef enum
{
    SX_VM_START_MANUAL = 0,
    SX_VM_START_AUTOMATIC
} SxVmStart;

typedef enum
{
    SX_VM_STOP_ASK = 0,
    SX_VM_STOP_POWER_OFF
} SxVmStop;

typedef enum
{
    SX_VM_CABLE_NONE = 0,
    SX_VM_CABLE_VM,         /* machine, machine_line */
    SX_VM_CABLE_TCP_CLIENT, /* host, port */
    SX_VM_CABLE_TCP_SERVER, /* port */
    SX_VM_CABLE_SERIAL      /* device */
} SxVmCable;

typedef struct
{
    char unit[SX_VM_UNIT_MAX + 1];
    char image[SX_VM_TEXT_MAX + 1];
} SxVmDisk;

typedef struct
{
    unsigned line;
    bool vt100; /* false: TDV2200 */
} SxVmTerminal;

typedef struct
{
    unsigned line;
    SxVmCable cable;
    char machine[SX_VM_NAME_MAX + 1]; /* VM */
    unsigned machine_line;            /* VM */
    char host[SX_VM_TEXT_MAX + 1];    /* TCP-CLIENT */
    unsigned port;                    /* TCP-CLIENT, TCP-SERVER */
    char device[SX_VM_TEXT_MAX + 1];  /* SERIAL */
} SxVmHdlc;

/** One machine's definition, as its file holds it. */
typedef struct
{
    char name[SX_VM_NAME_MAX + 1];
    SxVmKind kind;
    long cpu_number; /* -1: not set */
    unsigned memory; /* K words; 0: not set */
    SxVmDisk disks[SX_VM_DISKS_MAX];
    size_t disk_count;
    char boot[SX_VM_UNIT_MAX + 1]; /* "": not set */
    SxVmTerminal terminals[SX_VM_TERMINALS_MAX];
    size_t terminal_count;
    SxVmHdlc hdlc[SX_VM_HDLC_MAX];
    size_t hdlc_count;
    char ethernet[SX_VM_ETHERNET_MAX][SX_VM_NAME_MAX + 1]; /* the switch of each card */
    size_t ethernet_count;
    SxVmStart start;
    SxVmStop stop;
    char comment[SX_VM_TEXT_MAX + 1];
} SxVmDef;

/**
 * @brief Read the text of a definition file (one JSON object).
 * @param out Gets the fields; unchanged when refused.
 * @param why Gets the reason when refused: where in the file and what is wrong.
 * @return 0, or -1.
 */
int sx_vm_text(const char *text, size_t n, SxVmDef *out, char *why, size_t whyn);

/**
 * @brief Write a definition as the text of its file: JSON, two-space indents, members in the
 *        order of the header comment, members not set left out, a line end at the end.
 * @return Its length, or -1 when it does not fit or d is NULL.
 */
int sx_vm_format(const SxVmDef *d, char *text, size_t n);

/** @brief The name of a kind as the file writes it ("SINTRAN-ND100"). */
const char *sx_vm_kind_name(SxVmKind k);

/** @brief One HDLC line's cable in short ("VM LAB2.0", "TCP-CLIENT localhost:5001", "NONE"). */
void sx_vm_cable_text(const SxVmHdlc *h, char *out, size_t n);

/* ---- the files in <root>/SINTRANX/vms ---- */

/** @brief Read <root>/SINTRANX/vms/NAME.json. 0; -1 refused with why. */
int sx_vm_load(const char *root, const char *name, SxVmDef *out, char *why, size_t whyn);

/** @brief Write NAME.json (to NAME.json.new, then renamed over); the folder made when missing. */
int sx_vm_save(const char *root, const SxVmDef *d, char *why, size_t whyn);

/** @brief Delete NAME.json; the disk images are not touched. 0, or -1 with why. */
int sx_vm_remove(const char *root, const char *name, char *why, size_t whyn);

/** @brief The names of the machines (every NAME.json in the folder), in capitals, sorted. */
size_t sx_vm_names(const char *root, char names[][SX_VM_NAME_MAX + 1], size_t max);

/** @brief Is name a machine name: 1 to 16 letters, digits or '-'. */
bool sx_vm_name_ok(const char *name);

/* ---- the edit form: one text field a member of the file ---- */

/** The form's fields; the arrays are one field each, entries with ';' between. */
typedef enum
{
    SX_VM_F_NAME = 0,
    SX_VM_F_KIND,
    SX_VM_F_CPU_NUMBER,
    SX_VM_F_MEMORY,
    SX_VM_F_DISKS,     /* "SMD.0.0,a.img; FLOPPY.0.1,b.img" */
    SX_VM_F_BOOT,
    SX_VM_F_TERMINALS, /* "0,TDV2200; 1,VT100" */
    SX_VM_F_HDLC,      /* "0,VM:LAB2.0; 1,TCP-CLIENT:host:5001; 2,TCP-SERVER:5002;
                          3,SERIAL:/dev/ttyS0; 0,NONE" */
    SX_VM_F_ETHERNET,  /* "LABNET; OTHER", empty for none */
    SX_VM_F_START,
    SX_VM_F_STOP,
    SX_VM_F_COMMENT,
    SX_VM_F_COUNT
} SxVmField;

#define SX_VM_FIELD_MAX 1024 /* room for one form field's text */

/** @brief The member a form field stands for ("name", "disks", ...). */
const char *sx_vm_field_key(SxVmField f);

/** @brief A definition's members as the form shows them. */
void sx_vm_fields(const SxVmDef *d, char values[SX_VM_F_COUNT][SX_VM_FIELD_MAX]);

/**
 * @brief The form's fields as the text of a file (JSON), for sx_vm_text to judge: empty fields
 *        left out, a field of digits only as a number, an entry that cannot be split as its
 *        text so that sx_vm_text refuses it with where it is.
 * @return Its length, or -1 when it does not fit or a field holds a line end.
 */
int sx_vm_form_text(const char values[SX_VM_F_COUNT][SX_VM_FIELD_MAX], char *text, size_t n);

#endif /* SX_VM_FILE_H */
