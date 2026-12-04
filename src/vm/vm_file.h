/*
 * vm_file.h - the virtual machine definition file: <root>/SINTRANX/vms/NAME.VM.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * src/docs/plan-virtual-machines.md, sections 2 and "What is built". One text file a machine,
 * one KEY=VALUE line a field, in the same form as a service record (service_file.h):
 *
 *   NAME=LAB1
 *   KIND=SINTRAN-ND100
 *   CPU-NUMBER=102
 *   MEMORY=1024
 *   DISK=SMD.0.0,lab1-smd0.img
 *   BOOT=SMD.0.0
 *   TERMINAL=0,TDV2200
 *   TERMINAL=1,VT100
 *   HDLC=0,VM:LAB2.0
 *   HDLC=1,TCP-CLIENT:localhost:5001
 *   ETHERNET=SWITCH:LABNET
 *   START=MANUAL
 *   STOP=ASK
 *   COMMENT=the first test machine
 *
 * The fields:
 * - NAME (required): 1 to 16 letters, digits or '-', kept in capitals; the file is NAME.VM.
 * - KIND (required): SINTRAN-ND100 (SINTRAN III on nd100x), SINTRAN-ND100-ND500 (SINTRAN III on
 *   nd100x with an ND-500 on nd500x), NDIX-ND500 (NDIX on nd500x).
 * - CPU-NUMBER: 0..65535, decimal; the number SINTRAN prints as CPU NUMBER (plan section 2;
 *   nd100x reads it from the VERSN PROM). Missing: not set.
 * - MEMORY: memory in K words (1024 16-bit words), 1..65536. Missing: not set. The range is
 *   this file's own limit, not a measured hardware limit.
 * - DISK (repeated, at most 8): UNIT,IMAGE. UNIT is CONTROLLER.N.N as nd100x names a boot
 *   device (smd.0.0), kept in capitals; IMAGE is the image file, relative to the vms folder
 *   unless it starts with '/'. No unit twice.
 * - BOOT: the unit to boot from; it must be one of the DISK units. Missing: not set.
 * - TERMINAL (repeated, at most 16): LINE,TYPE. LINE 0..63, no line twice; TYPE TDV2200 or
 *   VT100. The first TERMINAL line is the console.
 * - HDLC (repeated, at most 4): LINE,CABLE. LINE 0..3, no line twice. CABLE is NONE (the card,
 *   no cable), VM:NAME.LINE (a line of another machine in sintranx), TCP-CLIENT:HOST:PORT,
 *   TCP-SERVER:PORT, or SERIAL:DEVICE (plan section 4).
 * - ETHERNET: NONE, or SWITCH:NAME (plan section 5). Missing: NONE.
 * - START: MANUAL or AUTOMATIC (started with sintranx). Missing: MANUAL.
 * - STOP: ASK or POWER-OFF, what happens to a running machine when sintranx quits. Missing: ASK.
 * - COMMENT: free text, at most 120 characters.
 *
 * Keys and values in any case (kept as typed only in IMAGE, HOST, DEVICE and COMMENT); an empty
 * line is passed over; parity bits are left out. An unknown key, a key that may not repeat
 * given twice, or a bad value refuses the whole file, with the line and what is wrong. Written
 * back with CR LF line ends, in the order above.
 *
 * Nothing here starts a machine: the VM engine is not built (plan-virtual-machines.md).
 *
 * Threads: any thread; no shared state.
 */
#ifndef SX_VM_FILE_H
#define SX_VM_FILE_H

#include <stdbool.h>
#include <stddef.h>

#define SX_VM_FILE_TYPE     "VM"
#define SX_VM_DIR           "SINTRANX/vms" /* in the SINTRAN root, beside SINTRANX/services */
#define SX_VM_FILE_MAX      4096           /* a longer file is refused */
#define SX_VM_NAME_MAX      16
#define SX_VM_UNIT_MAX      23 /* "WINCHESTER.10.10" */
#define SX_VM_TEXT_MAX      120
#define SX_VM_DISKS_MAX     8
#define SX_VM_TERMINALS_MAX 16
#define SX_VM_HDLC_MAX      4
#define SX_VM_LINES_MAX     64 /* TERMINAL lines 0..63 */
#define SX_VM_MEMORY_MAX    65536u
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
    SX_VM_CABLE_VM,         /* where: NAME.LINE */
    SX_VM_CABLE_TCP_CLIENT, /* where: HOST:PORT */
    SX_VM_CABLE_TCP_SERVER, /* where: PORT */
    SX_VM_CABLE_SERIAL      /* where: DEVICE */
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
    char where[SX_VM_TEXT_MAX + 1];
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
    char ethernet[SX_VM_NAME_MAX + 1]; /* the switch's name; "": NONE */
    SxVmStart start;
    SxVmStop stop;
    char comment[SX_VM_TEXT_MAX + 1];
} SxVmDef;

/**
 * @brief Read the text of a definition file.
 * @param text The bytes.
 * @param n How many.
 * @param out Gets the fields; unchanged when refused.
 * @param why Gets the reason when refused: the line and what is wrong with it.
 * @param whyn Room in why.
 * @return 0, or -1.
 */
int sx_vm_text(const char *text, size_t n, SxVmDef *out, char *why, size_t whyn);

/**
 * @brief Write a definition as the text of its file, CR LF line ends, fields in the order of
 *        the header comment; fields not set are left out.
 * @return Its length, or -1 when it does not fit or d is NULL.
 */
int sx_vm_format(const SxVmDef *d, char *text, size_t n);

/** @brief The name of a kind as the file writes it ("SINTRAN-ND100"). */
const char *sx_vm_kind_name(SxVmKind k);

/** @brief One HDLC line's cable as the file writes it ("TCP-CLIENT:localhost:5001"). */
void sx_vm_cable_text(const SxVmHdlc *h, char *out, size_t n);

/* ---- the files in <root>/SINTRANX/vms ---- */

/**
 * @brief Read <root>/SINTRANX/vms/NAME.VM.
 * @return 0; -1 refused (why says it: no such machine, cannot be read, or the file's fault).
 */
int sx_vm_load(const char *root, const char *name, SxVmDef *out, char *why, size_t whyn);

/**
 * @brief Write <root>/SINTRANX/vms/NAME.VM (NAME from d): to NAME.VM.new, then renamed over.
 *        The folder is made when missing.
 * @return 0, or -1 with why.
 */
int sx_vm_save(const char *root, const SxVmDef *d, char *why, size_t whyn);

/**
 * @brief Delete <root>/SINTRANX/vms/NAME.VM. The disk images are not touched.
 * @return 0, or -1 with why (no such machine, cannot be deleted).
 */
int sx_vm_remove(const char *root, const char *name, char *why, size_t whyn);

/**
 * @brief The names of the machines (every NAME.VM in the folder), sorted.
 * @param names Gets the names, in capitals.
 * @param max Room in names.
 * @return How many; 0 when the folder is missing.
 */
size_t sx_vm_names(const char *root, char names[][SX_VM_NAME_MAX + 1], size_t max);

/**
 * @brief Is name a machine name: 1 to 16 letters, digits or '-'.
 */
bool sx_vm_name_ok(const char *name);

/* ---- the edit form: one text field a field of the file ---- */

/** The form's fields; the repeated keys are one field each, entries with ';' between. */
typedef enum
{
    SX_VM_F_NAME = 0,
    SX_VM_F_KIND,
    SX_VM_F_CPU_NUMBER,
    SX_VM_F_MEMORY,
    SX_VM_F_DISKS,     /* "SMD.0.0,a.img; FLOPPY.0.0,b.img" */
    SX_VM_F_BOOT,
    SX_VM_F_TERMINALS, /* "0,TDV2200; 1,VT100" */
    SX_VM_F_HDLC,      /* "0,VM:LAB2.0; 1,NONE" */
    SX_VM_F_ETHERNET,
    SX_VM_F_START,
    SX_VM_F_STOP,
    SX_VM_F_COMMENT,
    SX_VM_F_COUNT
} SxVmField;

#define SX_VM_FIELD_MAX 1024 /* room for one form field's text */

/** @brief The key a form field stands for ("NAME", "DISK", ...). */
const char *sx_vm_field_key(SxVmField f);

/**
 * @brief A definition's fields as the form shows them.
 * @param values Gets the texts.
 */
void sx_vm_fields(const SxVmDef *d, char values[SX_VM_F_COUNT][SX_VM_FIELD_MAX]);

/**
 * @brief The form's fields as the text of a file (KEY=VALUE lines, a repeated key a line an
 *        entry, empty fields left out), for sx_vm_text to judge.
 * @return Its length, or -1 when it does not fit or a field holds a line end.
 */
int sx_vm_form_text(const char values[SX_VM_F_COUNT][SX_VM_FIELD_MAX], char *text, size_t n);

#endif /* SX_VM_FILE_H */
