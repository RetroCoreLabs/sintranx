/*
 * test_s3cp_real.c - run pieces of SINTRAN III's real command processor (segment 003-S3CP, with
 * the line routines of segment 041-S3IMED) on the emulated ND-100 CPU of nd100x, and read back
 * what they answer. The answers are the data a port of the command processor is checked against
 * (src/docs/PLAN.md, "SINTRAN command parsing at 100%").
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The segments are Norsk Data files and are never in this repository. They are read from the
 * paths in SX_S3CP_BIN and SX_S3IMED_BIN, else from the test-data folder (SX_TESTDATA or
 * ~/sintranx-testdata; the carved files 003-S3CP.bin and 041-S3IMED.bin of SINTRAN III L07,
 * VSX/500 L: big-endian words, S3CP loaded at 030000B, S3IMED at 026000B). When either is missing
 * the test FAILS and names the file and the folder; it is never skipped (BUGS.md S118).
 *
 * No C stands in for SINTRAN code. Every instruction is the carved code run by nd100x. The run
 * stops, and the test fails naming the address, when the code:
 *  - jumps outside the two loaded segments (a call into resident SINTRAN, which is not loaded);
 *  - makes any MON call;
 *  - runs a privileged or an illegal instruction, or faults on memory.
 *
 * What the test sets up, and nothing else:
 *  - Memory: the two segments at their addresses. Paging is off, so there is one map: the reads
 *    the code makes with the alternate page table (status bit PTM set) and with the normal one
 *    see the same words. That both of SINTRAN's maps show the carved S3CP at the addresses read
 *    here is an assumption, not measured; every PTM change is counted and printed.
 *  - The background program's frame, base register B = SX_FRAME_B (chosen here; SINTRAN's own
 *    value is not known), with the cells the routines read:
 *      B-37  = 027346B, S3IMED label 3ENTE: the routine every NPL routine here calls on entry
 *              (COPY SL DD; JPL I ,B-37). 3ENTE pushes L and the cells B-200..B-170 onto a stack.
 *      B-36  = 027430B, label 3LEAV: the routine every routine leaves through (JMP I ,B-36); it
 *              pops them and returns to L. That B-37/B-36 hold these two is read from the code
 *              shape (3ENTE saves what the entry left in D, 3LEAV puts it back in L and EXITs);
 *              who sets the cells in SINTRAN is not known.
 *      B-116 = 144566B, the stack pointer of 3ENTE; the value 3ENTE itself resets it to on a stack
 *              error (literal at 027462B), and below its limit 144744B (literal at 027461B).
 *      B-143 = the word address of the typed line, B-145 = 0, its byte index: S3IMED CREAD
 *              (027222B) reads LBYT with T = B-143, X = B-145 and counts B-145 up.
 *    Every other frame cell is 0. B-35 (S3IMED's error routine) is 0 on purpose: a jump there
 *    lands outside the segments and stops the run by name.
 *  - The registers for the call: X = the table, L = SX_RETURN (an address outside the segments;
 *    reaching it is the routine's return), P = the routine.
 *
 * The routine: COMAB 035344B, the name lookup in the command table 3COMT (052077B, 256 records
 * of 4 words: name pointer, kind, routine, class; the end is a name word of 177777B). Read from the
 * code (NDInsight .../re/command-processor/COMMAND-PROCESSOR-CARVE-2026-12-03.md section 2 and
 * re/003-S3CP.dis): it calls the name compare ABL1 035457B per record; ABL1 returns 0 on an exact
 * match (COMAB returns at once, the record in T), 1 on a partial match; COMAB returns in A -1 (no
 * record), 0 (one record) or -2 (more than one), with the record in X and T. Entry 035344B skips
 * the records whose class word has bit 15 set.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cpu_types.h"
#include "nd100_run.h"

/* Where the segments go [byte: the carve's load addresses]. */
#define SX_S3IMED_BASE 0026000u
#define SX_S3IMED_WORDS 1024u
#define SX_S3CP_BASE 0030000u
#define SX_S3CP_WORDS 53248u

/* Routines and cells read from the carved code. */
#define SX_COMAB 0035344u /* COMAB entry that skips class bit 15 */
#define SX_3COMT 0052077u /* the command table */
#define SX_3ENTE 0027346u
#define SX_3LEAV 0027430u
#define SX_STACK_BASE 0144566u

/* The frame base the carve worked out (NDInsight .../re/command-processor/ITEM2-NAME-COMPARE-COMAB.md
 * section 5; inferred there, not measured), inside the zero words at the end of the S3CP carve. */
#define SX_FRAME_B 0144200u
#define SX_LINE 0147000u  /* the typed line, word address */
#define SX_RETURN 0000400u /* below both segments: reaching it is the return */
#define SX_MAX_STEPS 400000

/* A missing segment file is a failed test that names the file and the folder, never a skip (BUGS.md S118:
 * a skipped test is not a passing one). */
#define SX_MISSING_FILE 1

static int g_failures;

#define CHECK(cond)                                                                            \
    do                                                                                         \
    {                                                                                          \
        if (!(cond))                                                                           \
        {                                                                                      \
            printf("%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);                    \
            g_failures++;                                                                      \
        }                                                                                      \
    } while (0)

/* A MON call stops the run: which number, at which address. */
typedef struct
{
    bool called;
    uint16_t number;
    uint16_t p;
} MonSeen;

static void on_mon(void *context, uint16_t mon_number)
{
    MonSeen *seen = (MonSeen *)context;
    seen->called = true;
    seen->number = mon_number;
    seen->p = (uint16_t)(gPC - 1u);
    cpu_set_run_mode(CPU_SHUTDOWN);
}

/* Read a carved file of big-endian words into memory at base. 0, or -1 with why set. */
static int load_segment(const char *path, uint32_t base, uint32_t words, char *why, size_t whyn)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL)
    {
        snprintf(why, whyn, "cannot open %s", path);
        return -1;
    }
    uint32_t n = 0;
    int hi = 0;
    int lo = 0;
    while (n < words && (hi = fgetc(f)) != EOF && (lo = fgetc(f)) != EOF)
    {
        cpu_phys_mem_write((uint16_t)(((unsigned)hi << 8u) | (unsigned)lo), base + n);
        n++;
    }
    (void)fclose(f);
    if (n != words)
    {
        snprintf(why, whyn, "%s: %u words, expected %u", path, (unsigned)n, (unsigned)words);
        return -1;
    }
    return 0;
}

/* The name of a 3COMT record: packed two characters a word, ended by '. */
static void record_name(uint16_t record, char *out, size_t outn)
{
    const uint16_t ptr = cpu_phys_mem_read(record);
    size_t k = 0;
    for (uint16_t a = ptr; k + 1u < outn; a++)
    {
        const uint16_t w = cpu_phys_mem_read(a);
        const char c1 = (char)((w >> 8u) & 0x7fu);
        const char c2 = (char)(w & 0x7fu);
        if (c1 == '\'')
        {
            break;
        }
        out[k++] = c1;
        if (c2 == '\'' || k + 1u >= outn)
        {
            break;
        }
        out[k++] = c2;
    }
    out[k] = '\0';
}

/* How one call ended. */
typedef struct
{
    bool returned;  /* reached SX_RETURN */
    char stop[160]; /* else why it stopped */
    uint16_t a, d, t, x;
    long steps;
    int ptm_changes;
} CallResult;

static bool in_code(uint16_t p)
{
    return (p >= SX_S3IMED_BASE && p < SX_S3IMED_BASE + SX_S3IMED_WORDS) || p >= SX_S3CP_BASE;
}

static void frame_set(uint16_t offset_below_b, uint16_t value)
{
    cpu_phys_mem_write(value, (uint32_t)(SX_FRAME_B - offset_below_b));
}

/* Call COMAB (entry) on the typed bytes: one run of the real code. */
static void call_lookup(uint16_t entry, const char *typed, size_t typedn, CallResult *r)
{
    memset(r, 0, sizeof *r);
    /* A clean frame and line each call. */
    for (uint32_t a = SX_FRAME_B - 0400u; a <= SX_FRAME_B + 0100u; a++)
    {
        cpu_phys_mem_write(0, a);
    }
    for (uint32_t a = SX_STACK_BASE; a < SX_STACK_BASE + 0200u; a++)
    {
        cpu_phys_mem_write(0, a);
    }
    for (uint32_t a = SX_LINE; a < SX_LINE + 0100u; a++)
    {
        cpu_phys_mem_write(0, a);
    }
    for (size_t i = 0; i < typedn; i += 2u)
    {
        const unsigned hi = (unsigned char)typed[i];
        const unsigned lo = (i + 1u < typedn) ? (unsigned char)typed[i + 1u] : 0u;
        cpu_phys_mem_write((uint16_t)((hi << 8u) | lo), SX_LINE + (uint32_t)(i / 2u));
    }
    frame_set(037, SX_3ENTE);
    frame_set(036, SX_3LEAV);
    frame_set(0116, SX_STACK_BASE);
    frame_set(0143, SX_LINE);
    frame_set(0145, 0);

    MonSeen seen = {false, 0, 0};
    cpu_set_mon_handler_ctx(on_mon, &seen);
    cpu_set_privileged_stop(true);
    gB = SX_FRAME_B;
    gX = SX_3COMT;
    gL = SX_RETURN;
    gA = 0;
    gT = 0;
    gD = 0;
    gPC = entry;
    cpu_set_run_mode(CPU_RUNNING);

    unsigned ptm = STS_PAGE_TABLE_MODE_IS_SET;
    for (r->steps = 0; r->steps < SX_MAX_STEPS; r->steps++)
    {
        const uint16_t p = gPC;
        if (p == SX_RETURN)
        {
            r->returned = true;
            break;
        }
        if (!in_code(p))
        {
            snprintf(r->stop, sizeof r->stop,
                     "jumped outside S3CP/S3IMED to %06oB (resident SINTRAN is not loaded)",
                     (unsigned)p);
            break;
        }
        (void)cpu_run(1);
        if (STS_PAGE_TABLE_MODE_IS_SET != ptm)
        {
            ptm = STS_PAGE_TABLE_MODE_IS_SET;
            r->ptm_changes++;
        }
        uint16_t sp = 0;
        uint16_t si = 0;
        uint32_t fa = 0;
        if (seen.called)
        {
            snprintf(r->stop, sizeof r->stop, "MON %oB at %06oB", (unsigned)seen.number,
                     (unsigned)seen.p);
            break;
        }
        if (cpu_get_privileged_stop(&sp, &si))
        {
            snprintf(r->stop, sizeof r->stop, "privileged instruction %06oB at %06oB",
                     (unsigned)si, (unsigned)sp);
            break;
        }
        if (cpu_get_illegal_stop(&sp))
        {
            snprintf(r->stop, sizeof r->stop, "illegal instruction before %06oB", (unsigned)sp);
            break;
        }
        const uint16_t fault = cpu_get_memory_fault_stop(&sp, &fa);
        if (fault != 0)
        {
            snprintf(r->stop, sizeof r->stop, "memory fault %o at %06oB, address %06oB",
                     (unsigned)fault, (unsigned)sp, (unsigned)fa);
            break;
        }
        if (cpu_get_run_mode() == CPU_SHUTDOWN)
        {
            snprintf(r->stop, sizeof r->stop, "the CPU stopped at %06oB", (unsigned)gPC);
            break;
        }
    }
    if (!r->returned && r->stop[0] == '\0')
    {
        snprintf(r->stop, sizeof r->stop, "no return after %d instructions, P=%06oB",
                 SX_MAX_STEPS, (unsigned)gPC);
    }
    cpu_set_privileged_stop(false);
    cpu_set_mon_handler_ctx(NULL, NULL);
    r->a = gA;
    r->d = gD;
    r->t = gT;
    r->x = gX;
}

/* The words tried, each as typed with the end shown after it. */
typedef struct
{
    const char *typed;
} Word;

static const Word WORDS[] = {
    {"RECOVER\r"},     {"LIST-FILES\r"},  {"LI-FI\r"},      {"L-F\r"},
    {"LIST\r"},        {"LI\r"},          {"L\r"},          {"MODE\r"},
    {"MO\r"},          {"CC\r"},          {"STATUS\r"},     {"ST\r"},
    {"XYZZY\r"},       {"list-files\r"},  {"LIST-FILES \r"}, {"LIST-FILES,X\r"},
    {"CR-FI\r"},       {"CREATE-FILE\r"}, {"DEL-FI\r"},     {"LO\r"},
    {"LOGOUT\r"},      {"STOP-SYSTEM\r"}, {"RT\r"},         {"ABORT\r"},
    {"COPY-FILE\r"},   {"CO-F\r"},        {"COP\r"},        {"*\r"},
    {"LI--FI\r"},      {"LIST-F\r"},      {"\r"},           {"HELP\r"},
    {" LIST-FILES\r"}, {"Li-Fi\r"},       {"LI-FI-X\r"},    {"L*ST-FILES\r"},
};

static void print_typed(const char *s)
{
    for (; *s != '\0'; s++)
    {
        if (*s == '\r')
        {
            printf("<CR>");
        }
        else
        {
            putchar(*s);
        }
    }
}

/* The folder that holds the Norsk Data test files: SX_TESTDATA, else ~/sintranx-testdata (its README.txt
 * lists each file, where it was copied from and its sha256; src/tests/sx_testdata.py has the same rule). */
static void testdata_folder(char *out, size_t n)
{
    const char *d = getenv("SX_TESTDATA");
    if (d != NULL && d[0] != '\0')
    {
        (void)snprintf(out, n, "%s", d);
        return;
    }
    const char *home = getenv("HOME");
    (void)snprintf(out, n, "%s/sintranx-testdata", (home != NULL) ? home : "");
}

/* The file the variable var names, else name in the test-data folder. */
static void testdata_path(const char *var, const char *name, const char *folder, char *out,
                          size_t n)
{
    const char *v = getenv(var);
    if (v != NULL && v[0] != '\0')
    {
        (void)snprintf(out, n, "%s", v);
        return;
    }
    (void)snprintf(out, n, "%s/%s", folder, name);
}

int main(void)
{
    char folder[512];
    char cp[600];
    char im[600];
    testdata_folder(folder, sizeof folder);
    /* the L07 (SINTRAN III VSX/500 L) carve: NDInsight tools/sintran-segment-carver/versions/L-VSX-500 */
    testdata_path("SX_S3CP_BIN", "003-S3CP.bin", folder, cp, sizeof cp);
    testdata_path("SX_S3IMED_BIN", "041-S3IMED.bin", folder, im, sizeof im);
    FILE *probe = fopen(cp, "rb");
    FILE *probe2 = fopen(im, "rb");
    if (probe == NULL || probe2 == NULL)
    {
        printf("FAILED: missing %s%s%s. Copy the carved L07 segments 003-S3CP.bin and "
               "041-S3IMED.bin into %s "
               "(its README.txt lists each file) or set SX_S3CP_BIN and SX_S3IMED_BIN.\n",
               (probe == NULL) ? cp : "", (probe == NULL && probe2 == NULL) ? ", " : "",
               (probe2 == NULL) ? im : "", folder);
        if (probe != NULL)
        {
            (void)fclose(probe);
        }
        if (probe2 != NULL)
        {
            (void)fclose(probe2);
        }
        return SX_MISSING_FILE;
    }
    (void)fclose(probe);
    (void)fclose(probe2);

    char why[256];
    Nd100MachineSettings s;
    nd100_run_machine_defaults(&s);
    if (nd100_run_machine_start(&s, why, sizeof why) != 0)
    {
        printf("FAIL: machine: %s\n", why);
        return 1;
    }
    Nd100Cpu *cpu = cpu_new(why, sizeof why);
    if (cpu == NULL)
    {
        printf("FAIL: cpu: %s\n", why);
        nd100_run_machine_stop();
        return 1;
    }
    Nd100Cpu *before = cpu_bind(cpu);
    cpu_reset();

    if (load_segment(im, SX_S3IMED_BASE, SX_S3IMED_WORDS, why, sizeof why) != 0 ||
        load_segment(cp, SX_S3CP_BASE, SX_S3CP_WORDS, why, sizeof why) != 0)
    {
        printf("FAIL: %s\n", why);
        g_failures++;
    }
    else
    {
        printf("paging on: %u (0: one map, PTM changes see the same memory)\n",
               (unsigned)STS_PAGING_ON_IS_SET);
        CHECK(!STS_PAGING_ON_IS_SET);

        /* The table read straight from the bytes, to check the exact names. */
        uint16_t records = 0;
        while (cpu_phys_mem_read(SX_3COMT + 4u * records) != 0177777u && records < 512u)
        {
            records++;
        }
        printf("3COMT: %u records\n", (unsigned)records);
        CHECK(records == 256u);

        /* Every record's own full name must come back as that record. Through COMAB, not ABLOO:
         * ABLOO reads resident cell 004325B (label GNSRE, ITEM2 section 4), which is not loaded,
         * so its answer would rest on a word nobody set. COMAB skips records whose class word
         * has bit 15 set; those are counted, not looked up. */
        int exact_bad = 0;
        int exact_runs = 0;
        int skipped15 = 0;
        for (uint16_t i = 0; i < records; i++)
        {
            const uint16_t rec = (uint16_t)(SX_3COMT + 4u * i);
            char name[64];
            record_name(rec, name, sizeof name);
            if (name[0] == '\0')
            {
                continue; /* spare records: an empty name */
            }
            if ((cpu_phys_mem_read((uint16_t)(rec + 3u)) & 0100000u) != 0)
            {
                skipped15++;
                continue;
            }
            char typed[70];
            snprintf(typed, sizeof typed, "%s\r", name);
            CallResult r;
            call_lookup(SX_COMAB, typed, strlen(typed), &r);
            exact_runs++;
            char got[64] = "";
            if (r.returned && r.a == 0)
            {
                record_name(r.t, got, sizeof got);
            }
            if (!r.returned || r.a != 0 || strcmp(got, name) != 0)
            {
                exact_bad++;
                printf("exact %-24s -> %s A=%06o T=%06o (%s)\n", name,
                       r.returned ? "returned" : r.stop, (unsigned)r.a, (unsigned)r.t, got);
            }
        }
        printf("exact names: %d looked up, %d not found as themselves, %d with class bit 15 not "
               "tried\n",
               exact_runs, exact_bad, skipped15);
        CHECK(exact_runs > 200);
        CHECK(exact_bad == 0);

        printf("\nCOMAB 035344B on typed words:\n");
        for (size_t w = 0; w < sizeof WORDS / sizeof WORDS[0]; w++)
        {
            CallResult r;
            call_lookup(SX_COMAB, WORDS[w].typed, strlen(WORDS[w].typed), &r);
            printf("  ");
            print_typed(WORDS[w].typed);
            if (!r.returned)
            {
                printf("  STOPPED: %s\n", r.stop);
                g_failures++;
                continue;
            }
            char got[64] = "";
            const char *what = "?";
            if (r.a == 0)
            {
                what = "one record";
                record_name(r.t, got, sizeof got);
            }
            else if (r.a == 0177777u)
            {
                what = "no record";
            }
            else if (r.a == 0177776u)
            {
                what = "more than one";
                record_name(r.t, got, sizeof got);
            }
            printf("  -> %s %s  (A=%06o D=%06o T=%06o X=%06o; %ld instructions, PTM changes %d)\n",
                   what, got, (unsigned)r.a, (unsigned)r.d, (unsigned)r.t, (unsigned)r.x,
                   r.steps, r.ptm_changes);
        }
    }

    (void)cpu_bind(before);
    cpu_free(cpu);
    nd100_run_machine_stop();
    printf("%s: %d failure(s)\n", g_failures == 0 ? "PASS" : "FAIL", g_failures);
    return g_failures == 0 ? 0 : 1;
}
