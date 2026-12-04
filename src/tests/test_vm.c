/*
 * test_vm.c - unit tests for the VM definition file (vm/vm_file.h, JSON), the VM manager's
 * actions (vm/vm_manager.h), the window's helpers (apps/vm_tool.h) and the MCP tools vm_* that
 * call sx_vm_act.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include "mcp.h"
#include "test.h"
#include "vm_file.h"
#include "vm_manager.h"
#include "vm_tool.h"

/* Every member, words in mixed case. */
static const char FULL[] =
    "{\"name\":\"lab1\",\"kind\":\"sintran-nd100\",\"cpu_number\":102,\"memory_kw\":1024,"
    "\"disks\":[{\"unit\":\"smd.0.0\",\"image\":\"lab1-smd0.img\"},"
    "{\"unit\":\"FLOPPY.0.1\",\"image\":\"/images/Boot.img\"}],"
    "\"boot\":\"SMD.0.0\","
    "\"terminals\":[{\"line\":0,\"type\":\"TDV2200\"},{\"line\":1,\"type\":\"vt100\"}],"
    "\"hdlc\":[{\"line\":0,\"cable\":\"VM\",\"machine\":\"lab2\",\"machine_line\":0},"
    "{\"line\":1,\"cable\":\"tcp-client\",\"host\":\"LocalHost\",\"port\":5001},"
    "{\"line\":2,\"cable\":\"TCP-SERVER\",\"port\":5002},"
    "{\"line\":3,\"cable\":\"SERIAL\",\"device\":\"/dev/ttyUSB0\"}],"
    "\"ethernet\":[{\"switch\":\"labnet\"}],"
    "\"start\":\"automatic\",\"stop\":\"power-off\",\"comment\":\"The first Test machine\"}";

/* The same, as sx_vm_format writes it. */
static const char FULL_WRITTEN[] = "{\n"
                                   "  \"name\": \"LAB1\",\n"
                                   "  \"kind\": \"SINTRAN-ND100\",\n"
                                   "  \"cpu_number\": 102,\n"
                                   "  \"memory_kw\": 1024,\n"
                                   "  \"disks\": [\n"
                                   "    { \"unit\": \"SMD.0.0\", \"image\": \"lab1-smd0.img\" },\n"
                                   "    { \"unit\": \"FLOPPY.0.1\", \"image\": \"/images/Boot.img\" }\n"
                                   "  ],\n"
                                   "  \"boot\": \"SMD.0.0\",\n"
                                   "  \"terminals\": [\n"
                                   "    { \"line\": 0, \"type\": \"TDV2200\" },\n"
                                   "    { \"line\": 1, \"type\": \"VT100\" }\n"
                                   "  ],\n"
                                   "  \"hdlc\": [\n"
                                   "    { \"line\": 0, \"cable\": \"VM\", \"machine\": \"LAB2\", "
                                   "\"machine_line\": 0 },\n"
                                   "    { \"line\": 1, \"cable\": \"TCP-CLIENT\", \"host\": "
                                   "\"LocalHost\", \"port\": 5001 },\n"
                                   "    { \"line\": 2, \"cable\": \"TCP-SERVER\", \"port\": 5002 },\n"
                                   "    { \"line\": 3, \"cable\": \"SERIAL\", \"device\": "
                                   "\"/dev/ttyUSB0\" }\n"
                                   "  ],\n"
                                   "  \"ethernet\": [\n"
                                   "    { \"switch\": \"LABNET\" }\n"
                                   "  ],\n"
                                   "  \"start\": \"AUTOMATIC\",\n"
                                   "  \"stop\": \"POWER-OFF\",\n"
                                   "  \"comment\": \"The first Test machine\"\n"
                                   "}\n";

static const char SMALL[] = "{\"name\":\"NDIX1\",\"kind\":\"NDIX-ND500\"}";

static int parse(const char *text, SxVmDef *d, char *why, size_t whyn)
{
    return sx_vm_text(text, strlen(text), d, why, whyn);
}

static void test_vm_full_file(void)
{
    SxVmDef d;
    char why[256] = "";
    CHECK(parse(FULL, &d, why, sizeof why) == 0);
    if (why[0] != '\0')
    {
        printf("  why: %s\n", why);
    }
    CHECK(strcmp(d.name, "LAB1") == 0);
    CHECK(d.kind == SX_VM_SINTRAN_ND100);
    CHECK(d.cpu_number == 102 && d.memory == 1024u);
    CHECK(d.disk_count == 2 && strcmp(d.disks[0].unit, "SMD.0.0") == 0 &&
          strcmp(d.disks[1].image, "/images/Boot.img") == 0);
    CHECK(strcmp(d.boot, "SMD.0.0") == 0);
    CHECK(d.terminal_count == 2 && d.terminals[0].line == 0 && !d.terminals[0].vt100 &&
          d.terminals[1].vt100);
    CHECK(d.hdlc_count == 4);
    CHECK(d.hdlc[0].cable == SX_VM_CABLE_VM && strcmp(d.hdlc[0].machine, "LAB2") == 0 &&
          d.hdlc[0].machine_line == 0);
    CHECK(d.hdlc[1].cable == SX_VM_CABLE_TCP_CLIENT && strcmp(d.hdlc[1].host, "LocalHost") == 0 &&
          d.hdlc[1].port == 5001);
    CHECK(d.hdlc[2].cable == SX_VM_CABLE_TCP_SERVER && d.hdlc[2].port == 5002);
    CHECK(d.hdlc[3].cable == SX_VM_CABLE_SERIAL && strcmp(d.hdlc[3].device, "/dev/ttyUSB0") == 0);
    CHECK(d.ethernet_count == 1 && strcmp(d.ethernet[0], "LABNET") == 0);
    CHECK(d.start == SX_VM_START_AUTOMATIC && d.stop == SX_VM_STOP_POWER_OFF);
    CHECK(strcmp(d.comment, "The first Test machine") == 0);
    static char text[SX_VM_FILE_MAX];
    CHECK(sx_vm_format(&d, text, sizeof text) == (int)strlen(FULL_WRITTEN));
    CHECK(strcmp(text, FULL_WRITTEN) == 0);
    if (strcmp(text, FULL_WRITTEN) != 0)
    {
        printf("  written:\n%s\n", text);
    }
    CHECK(sx_vm_format(&d, text, 20) == -1); /* does not fit */
    SxVmDef back;
    CHECK(parse(text, &back, why, sizeof why) == -1); /* cut short: not JSON */
    CHECK(sx_vm_format(&d, text, sizeof text) > 0);
    CHECK(parse(text, &back, why, sizeof why) == 0); /* its own output reads back */
}

static void test_vm_defaults(void)
{
    SxVmDef d;
    char why[256] = "";
    CHECK(parse(SMALL, &d, why, sizeof why) == 0);
    CHECK(strcmp(d.name, "NDIX1") == 0 && d.kind == SX_VM_NDIX_ND500);
    CHECK(d.cpu_number == -1 && d.memory == 0u && d.disk_count == 0 && d.boot[0] == '\0');
    CHECK(d.terminal_count == 0 && d.hdlc_count == 0 && d.ethernet_count == 0);
    CHECK(d.start == SX_VM_START_MANUAL && d.stop == SX_VM_STOP_ASK && d.comment[0] == '\0');
    char text[512];
    CHECK(sx_vm_format(&d, text, sizeof text) > 0);
    CHECK(strcmp(text, "{\n  \"name\": \"NDIX1\",\n  \"kind\": \"NDIX-ND500\",\n"
                       "  \"start\": \"MANUAL\",\n  \"stop\": \"ASK\"\n}\n") == 0);
    CHECK(parse("{\"name\":\"A\",\"kind\":\"SINTRAN-ND100-ND500\",\"ethernet\":[],"
                "\"hdlc\":[{\"line\":2,\"cable\":\"none\"}]}",
                &d, why, sizeof why) == 0);
    CHECK(d.kind == SX_VM_SINTRAN_ND500 && d.ethernet_count == 0 && d.hdlc_count == 1 &&
          d.hdlc[0].cable == SX_VM_CABLE_NONE && d.hdlc[0].line == 2);
}

/* Each bad file is refused with a reason that contains want; out is left as it was. */
static void refused(const char *text, const char *want)
{
    SxVmDef d;
    memset(&d, 0x5A, sizeof d);
    char why[256] = "";
    const int rc = parse(text, &d, why, sizeof why);
    CHECK(rc == -1);
    CHECK(strstr(why, want) != NULL);
    if (rc != -1 || strstr(why, want) == NULL)
    {
        printf("  text: %s\n  why: %s\n  want: %s\n", text, why, want);
    }
    CHECK(d.name[0] == 0x5A); /* unchanged */
}

#define K "{\"name\":\"A\",\"kind\":\"SINTRAN-ND100\","

static void test_vm_refusals(void)
{
    refused("NAME=A\nKIND=SINTRAN-ND100\n", "not JSON");
    refused("{\"name\":\"A\",", "not JSON");
    refused("[1,2]", "not one JSON object");
    refused("{\"kind\":\"SINTRAN-ND100\"}", "name is missing");
    refused("{\"name\":\"A\"}", "kind is missing");
    refused(K "\"colour\":\"RED\"}", "colour: not a member of a machine");
    refused("{\"name\":\"A\",\"name\":\"B\",\"kind\":\"SINTRAN-ND100\"}", "name: given twice");
    refused("{\"name\":\"A\",\"kind\":\"VAX\"}", "kind: a bad value \"VAX\"");
    refused("{\"name\":\"A B\",\"kind\":\"SINTRAN-ND100\"}", "name: a bad value \"A B\"");
    refused("{\"name\":7,\"kind\":\"SINTRAN-ND100\"}", "name: not a string");
    refused("{\"name\":\"ABCDEFGHIJKLMNOPQ\",\"kind\":\"SINTRAN-ND100\"}", "name: a bad value");
    refused(K "\"cpu_number\":65536}", "cpu_number: not a whole number from 0 to 65535");
    refused(K "\"cpu_number\":1.5}", "cpu_number: not a whole number");
    refused(K "\"cpu_number\":\"102\"}", "cpu_number: not a whole number");
    refused(K "\"memory_kw\":0}", "memory_kw: not a whole number from 1 to 65536");
    refused(K "\"disks\":{}}", "disks: not an array");
    refused(K "\"disks\":[{\"unit\":\"SMD.0.0\"}]}", "disks[0].image is missing");
    refused(K "\"disks\":[{\"unit\":\"SMD0\",\"image\":\"a\"}]}", "disks[0].unit: a bad value");
    refused(K "\"disks\":[{\"unit\":\"SMD.0.0\",\"image\":\"a\",\"size\":1}]}",
            "disks[0].size: not a member of a disk");
    refused(K "\"disks\":[{\"unit\":\"SMD.0.0\",\"image\":\"a\"},"
              "{\"unit\":\"smd.0.0\",\"image\":\"b\"}]}",
            "disks[1].unit: the unit twice \"SMD.0.0\"");
    refused(K "\"disks\":[\"SMD.0.0\"]}", "disks[0]: not an object");
    refused(K "\"disks\":[{\"unit\":\"SMD.0.0\",\"image\":\"a\"}],\"boot\":\"SMD.0.1\"}",
            "boot: \"SMD.0.1\" is not the unit of one of the disks");
    refused(K "\"terminals\":[{\"line\":64,\"type\":\"TDV2200\"}]}",
            "terminals[0].line: not a whole number from 0 to 63");
    refused(K "\"terminals\":[{\"line\":1,\"type\":\"ADM3A\"}]}",
            "terminals[0].type: a bad value \"ADM3A\"");
    refused(K "\"terminals\":[{\"line\":1,\"type\":\"VT100\"},{\"line\":1,\"type\":\"VT100\"}]}",
            "terminals[1].line: the line twice");
    refused(K "\"hdlc\":[{\"line\":4,\"cable\":\"NONE\"}]}",
            "hdlc[0].line: not a whole number from 0 to 3");
    refused(K "\"hdlc\":[{\"line\":0,\"cable\":\"PIGEON\"}]}", "hdlc[0].cable: a bad value");
    refused(K "\"hdlc\":[{\"line\":0,\"cable\":\"TCP-CLIENT\",\"host\":\"h\"}]}",
            "hdlc[0].port is missing");
    refused(K "\"hdlc\":[{\"line\":0,\"cable\":\"TCP-SERVER\",\"port\":70000}]}",
            "hdlc[0].port: not a whole number from 1 to 65535");
    refused(K "\"hdlc\":[{\"line\":0,\"cable\":\"VM\",\"machine\":\"B\"}]}",
            "hdlc[0].machine_line is missing");
    refused(K "\"hdlc\":[{\"line\":0,\"cable\":\"NONE\",\"host\":\"h\"}]}",
            "hdlc[0].host: not a member of a NONE cable");
    refused(K "\"hdlc\":[{\"line\":0,\"cable\":\"NONE\"},{\"line\":0,\"cable\":\"NONE\"}]}",
            "hdlc[1].line: the line twice");
    refused(K "\"ethernet\":[{\"switch\":\"A B\"}]}", "ethernet[0].switch: a bad value");
    refused(K "\"ethernet\":[{}]}", "ethernet[0].switch is missing");
    refused(K "\"start\":\"SOMETIMES\"}", "start: a bad value \"SOMETIMES\"");
    refused(K "\"stop\":\"PULL-PLUG\"}", "stop: a bad value \"PULL-PLUG\"");
    refused(K "\"comment\":\"a\\u0001b\"}", "comment: not printable ASCII");
    char many[2048] = K "\"disks\":[";
    for (int i = 0; i < 9; i++)
    {
        char one[64];
        (void)snprintf(one, sizeof one, "%s{\"unit\":\"SMD.0.%d\",\"image\":\"d\"}",
                       (i > 0) ? "," : "", i);
        (void)strcat(many, one);
    }
    (void)strcat(many, "]}");
    refused(many, "disks: more than 8");
    static char big[SX_VM_FILE_MAX + 64];
    memset(big, ' ', sizeof big);
    big[sizeof big - 1] = '\0';
    refused(big, "longer than");
}

static void test_vm_form(void)
{
    SxVmDef d;
    char why[256] = "";
    CHECK(parse(FULL, &d, why, sizeof why) == 0);
    static char values[SX_VM_F_COUNT][SX_VM_FIELD_MAX];
    sx_vm_fields(&d, values);
    CHECK(strcmp(values[SX_VM_F_NAME], "LAB1") == 0);
    CHECK(strcmp(values[SX_VM_F_CPU_NUMBER], "102") == 0);
    CHECK(strcmp(values[SX_VM_F_DISKS], "SMD.0.0,lab1-smd0.img; FLOPPY.0.1,/images/Boot.img") ==
          0);
    CHECK(strcmp(values[SX_VM_F_TERMINALS], "0,TDV2200; 1,VT100") == 0);
    CHECK(strcmp(values[SX_VM_F_HDLC], "0,VM:LAB2.0; 1,TCP-CLIENT:LocalHost:5001; "
                                       "2,TCP-SERVER:5002; 3,SERIAL:/dev/ttyUSB0") == 0);
    CHECK(strcmp(values[SX_VM_F_ETHERNET], "LABNET") == 0);
    CHECK(strcmp(sx_vm_field_key(SX_VM_F_DISKS), "disks") == 0);
    static char text[SX_VM_FILE_MAX];
    CHECK(sx_vm_form_text(values, text, sizeof text) > 0);
    SxVmDef back;
    CHECK(parse(text, &back, why, sizeof why) == 0);
    if (why[0] != '\0')
    {
        printf("  why: %s\n  text: %s\n", why, text);
    }
    static char a[SX_VM_FILE_MAX];
    static char b[SX_VM_FILE_MAX];
    CHECK(sx_vm_format(&d, a, sizeof a) > 0 && sx_vm_format(&back, b, sizeof b) > 0);
    CHECK(strcmp(a, b) == 0);
    /* Empty fields are left out; a bad entry is refused by sx_vm_text with where it is. */
    static char few[SX_VM_F_COUNT][SX_VM_FIELD_MAX];
    memset(few, 0, sizeof few);
    (void)snprintf(few[SX_VM_F_NAME], SX_VM_FIELD_MAX, "B");
    (void)snprintf(few[SX_VM_F_KIND], SX_VM_FIELD_MAX, "SINTRAN-ND100");
    CHECK(sx_vm_form_text(few, text, sizeof text) > 0);
    CHECK(parse(text, &back, why, sizeof why) == 0 && strcmp(back.name, "B") == 0 &&
          back.disk_count == 0);
    (void)snprintf(few[SX_VM_F_CPU_NUMBER], SX_VM_FIELD_MAX, "12x");
    CHECK(sx_vm_form_text(few, text, sizeof text) > 0);
    CHECK(parse(text, &back, why, sizeof why) == -1 && strstr(why, "cpu_number") != NULL);
    few[SX_VM_F_CPU_NUMBER][0] = '\0';
    (void)snprintf(few[SX_VM_F_HDLC], SX_VM_FIELD_MAX, "0,PIGEON:7");
    CHECK(sx_vm_form_text(few, text, sizeof text) > 0);
    CHECK(parse(text, &back, why, sizeof why) == -1 && strstr(why, "hdlc[0].cable") != NULL);
    (void)snprintf(few[SX_VM_F_HDLC], SX_VM_FIELD_MAX, "nonsense");
    CHECK(sx_vm_form_text(few, text, sizeof text) > 0);
    CHECK(parse(text, &back, why, sizeof why) == -1 && strstr(why, "hdlc[0]") != NULL);
    few[SX_VM_F_HDLC][0] = '\0';
    (void)snprintf(few[SX_VM_F_COMMENT], SX_VM_FIELD_MAX, "two\nlines");
    CHECK(sx_vm_form_text(few, text, sizeof text) == -1);
}

/* A fresh root in /tmp; the caller removes it with root_down. */
static void root_up(char *dir, size_t n)
{
    (void)snprintf(dir, n, "/tmp/sxvmXXXXXX");
    CHECK(mkdtemp(dir) != NULL);
}

static void root_down(const char *dir)
{
    char cmd[128];
    (void)snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
    CHECK(system(cmd) == 0);
}

static void write_file(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");
    CHECK(f != NULL);
    if (f != NULL)
    {
        (void)fputs(text, f);
        (void)fclose(f);
    }
}

static void test_vm_files(void)
{
    char root[32];
    root_up(root, sizeof root);
    char names[4][SX_VM_NAME_MAX + 1];
    CHECK(sx_vm_names(root, names, 4) == 0); /* no folder yet */
    SxVmDef d;
    char why[256] = "";
    CHECK(sx_vm_load(root, "LAB1", &d, why, sizeof why) == -1);
    CHECK(strstr(why, "no machine LAB1") != NULL);
    CHECK(parse(FULL, &d, why, sizeof why) == 0);
    CHECK(sx_vm_save(root, &d, why, sizeof why) == 0);
    CHECK(parse("{\"name\":\"AAA\",\"kind\":\"NDIX-ND500\"}", &d, why, sizeof why) == 0);
    CHECK(sx_vm_save(root, &d, why, sizeof why) == 0);
    char path[96];
    (void)snprintf(path, sizeof path, "%s/SINTRANX/vms/LAB1.json", root);
    struct stat st;
    CHECK(stat(path, &st) == 0 && (size_t)st.st_size == strlen(FULL_WRITTEN));
    CHECK(sx_vm_names(root, names, 4) == 2);
    CHECK(strcmp(names[0], "AAA") == 0 && strcmp(names[1], "LAB1") == 0);
    CHECK(sx_vm_load(root, "lab1", &d, why, sizeof why) == 0 && d.hdlc_count == 4);
    /* A broken file is refused with the file's fault and where it is. */
    write_file(path, "{\"name\":\"LAB1\",\"kind\":\"PDP11\"}");
    CHECK(sx_vm_load(root, "LAB1", &d, why, sizeof why) == -1);
    CHECK(strstr(why, "LAB1.json") != NULL && strstr(why, "kind: a bad value \"PDP11\"") != NULL);
    /* The file's name must be its file name. */
    write_file(path, "{\"name\":\"OTHER\",\"kind\":\"NDIX-ND500\"}");
    CHECK(sx_vm_load(root, "LAB1", &d, why, sizeof why) == -1);
    CHECK(strstr(why, "\"OTHER\"") != NULL);
    CHECK(sx_vm_remove(root, "LAB1", why, sizeof why) == 0);
    CHECK(sx_vm_remove(root, "LAB1", why, sizeof why) == -1);
    CHECK(strstr(why, "no machine LAB1") != NULL);
    CHECK(sx_vm_load(root, "../x", &d, why, sizeof why) == -1);
    CHECK(strstr(why, "not a machine name") != NULL);
    /* Only NAME.json files count: not NAME.json.new, not the old NAME.VM. */
    (void)snprintf(path, sizeof path, "%s/SINTRANX/vms/OLD.VM", root);
    write_file(path, "NAME=OLD\n");
    (void)snprintf(path, sizeof path, "%s/SINTRANX/vms/X.json.new", root);
    write_file(path, "{}");
    CHECK(sx_vm_names(root, names, 4) == 1);
    root_down(root);
}

static const char LAB1[] =
    "{\"name\":\"LAB1\",\"kind\":\"SINTRAN-ND100\",\"cpu_number\":102,\"memory_kw\":1024}";

static void test_vm_actions(void)
{
    char root[32];
    root_up(root, sizeof root);
    static char out[8192];
    CHECK(sx_vm_act(root, "GUEST", "list", "", "", out, sizeof out) == -1);
    CHECK(strstr(out, "only SYSTEM") != NULL);
    CHECK(sx_vm_act(root, "system", "list", "", "", out, sizeof out) == 0);
    CHECK(strstr(out, "no machines") != NULL);
    CHECK(sx_vm_act(root, "SYSTEM", "create", "", FULL, out, sizeof out) == 0);
    CHECK(strstr(out, "LAB1 created") != NULL);
    CHECK(sx_vm_act(root, "SYSTEM", "create", "", FULL, out, sizeof out) == -1);
    CHECK(strstr(out, "LAB1 is there already") != NULL);
    CHECK(sx_vm_act(root, "SYSTEM", "create", "", "{\"name\":\"X\"}", out, sizeof out) == -1);
    CHECK(strstr(out, "kind is missing") != NULL);
    CHECK(sx_vm_act(root, "SYSTEM", "show", "lab1", "", out, sizeof out) == 0);
    CHECK(strcmp(out, FULL_WRITTEN) == 0);
    CHECK(sx_vm_act(root, "SYSTEM", "list", "", "", out, sizeof out) == 0);
    CHECK(strstr(out, "LAB1") != NULL && strstr(out, "SINTRAN-ND100") != NULL &&
          strstr(out, "off") != NULL && strstr(out, "CPU 102") != NULL);
    /* Start and stop say the engine is missing and change nothing. */
    CHECK(sx_vm_act(root, "SYSTEM", "start", "LAB1", "", out, sizeof out) == -1);
    CHECK(strcmp(out, SX_VM_NO_ENGINE) == 0);
    CHECK(sx_vm_act(root, "SYSTEM", "stop", "LAB1", "", out, sizeof out) == -1);
    CHECK(strcmp(out, SX_VM_NO_ENGINE) == 0);
    CHECK(sx_vm_act(root, "SYSTEM", "start", "NOPE", "", out, sizeof out) == -1);
    CHECK(strstr(out, "no machine NOPE") != NULL);
    CHECK(sx_vm_act(root, "SYSTEM", "list", "", "", out, sizeof out) == 0);
    CHECK(strstr(out, "off") != NULL && strstr(out, "running") == NULL);
    /* Edit, then a rename through edit. */
    CHECK(sx_vm_act(root, "SYSTEM", "edit", "LAB1", LAB1, out, sizeof out) == 0);
    CHECK(sx_vm_act(root, "SYSTEM", "show", "LAB1", "", out, sizeof out) == 0);
    CHECK(strstr(out, "\"memory_kw\": 1024") != NULL && strstr(out, "hdlc") == NULL);
    CHECK(sx_vm_act(root, "SYSTEM", "create", "", "{\"name\":\"LAB2\",\"kind\":\"NDIX-ND500\"}",
                    out, sizeof out) == 0);
    CHECK(sx_vm_act(root, "SYSTEM", "edit", "LAB1", "{\"name\":\"LAB2\",\"kind\":\"NDIX-ND500\"}",
                    out, sizeof out) == -1);
    CHECK(strstr(out, "LAB2 is there already") != NULL);
    CHECK(sx_vm_act(root, "SYSTEM", "edit", "LAB1", "{\"name\":\"LAB3\",\"kind\":\"NDIX-ND500\"}",
                    out, sizeof out) == 0);
    CHECK(sx_vm_act(root, "SYSTEM", "show", "LAB1", "", out, sizeof out) == -1);
    CHECK(sx_vm_act(root, "SYSTEM", "show", "LAB3", "", out, sizeof out) == 0);
    CHECK(sx_vm_act(root, "SYSTEM", "edit", "NOPE", "{\"name\":\"NOPE\",\"kind\":\"NDIX-ND500\"}",
                    out, sizeof out) == -1);
    CHECK(sx_vm_act(root, "SYSTEM", "delete", "LAB3", "", out, sizeof out) == 0);
    CHECK(strstr(out, "LAB3 deleted") != NULL);
    CHECK(sx_vm_act(root, "SYSTEM", "dance", "LAB2", "", out, sizeof out) == -1);
    CHECK(strstr(out, "unknown action") != NULL);
    char rows[4][SX_VM_ROW_MAX];
    CHECK(sx_vm_rows(root, rows, 4) == 1 && strncmp(rows[0], "LAB2", 4) == 0);
    root_down(root);
}

static void test_vm_tool(void)
{
    SxVmDef d;
    char why[256] = "";
    CHECK(parse(FULL, &d, why, sizeof why) == 0);
    char rows[16][SX_VM_LINE_ROW_MAX];
    CHECK(sx_vm_line_rows(&d, rows, 16) == 7);
    CHECK(strstr(rows[0], "line 0") != NULL && strstr(rows[0], "TDV2200") != NULL &&
          strstr(rows[0], "(console)") != NULL);
    CHECK(strstr(rows[1], "VT100") != NULL && strstr(rows[1], "console") == NULL);
    CHECK(strstr(rows[2], "HDLC line 0") != NULL && strstr(rows[2], "VM LAB2.0") != NULL);
    CHECK(strstr(rows[3], "TCP-CLIENT LocalHost:5001") != NULL);
    CHECK(strstr(rows[6], "switch LABNET") != NULL);
    CHECK(sx_vm_line_rows(&d, rows, 2) == 2);
    const SxNativeProgram *p = sx_vm_tool_program();
    CHECK(p != NULL && p->system && p->most == 1 && strcmp(p->name, "Virtual machines") == 0);
}

/* ---- the MCP tools ---- */

typedef struct
{
    const char *root;
    char action[16];
} VmHost;

/* The program's host call does what main.c does: sx_vm_act as the desktop's user. */
static int host_vm(void *ctx, const char *action, const char *name, const char *text, char *out,
                   size_t outn)
{
    VmHost *h = ctx;
    (void)snprintf(h->action, sizeof h->action, "%s", action);
    return sx_vm_act(h->root, "SYSTEM", action, name, text, out, outn);
}

static int connect_to(uint16_t port)
{
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (fd >= 0 && connect(fd, (struct sockaddr *)&a, sizeof a) != 0)
    {
        (void)close(fd);
        return -1;
    }
    return fd;
}

/* One tools/call with args (a JSON object); the whole HTTP answer into out. */
static void call(int fd, const char *tool, const char *args, char *out, size_t outn)
{
    char body[2048];
    (void)snprintf(body, sizeof body,
                   "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{"
                   "\"name\":\"%s\",\"arguments\":%s}}",
                   tool, args);
    char req[3072];
    const int n = snprintf(req, sizeof req,
                           "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: "
                           "application/json\r\nContent-Length: %zu\r\n\r\n%s",
                           strlen(body), body);
    memset(out, 0, outn);
    CHECK(send(fd, req, (size_t)n, 0) == n);
    size_t have = 0;
    for (;;)
    {
        const char *head = strstr(out, "\r\n\r\n");
        const char *cl = strstr(out, "Content-Length: ");
        if (head != NULL && cl != NULL &&
            have >= (size_t)(head - out) + 4 + strtoul(cl + 16, NULL, 10))
        {
            return;
        }
        const ssize_t r = recv(fd, out + have, outn - 1 - have, 0);
        if (r <= 0)
        {
            return;
        }
        have += (size_t)r;
    }
}

static void test_vm_mcp_tools(void)
{
    char root[32];
    root_up(root, sizeof root);
    char why[256] = "";
    SxMcp *m = sx_mcp_start(0, NULL, why, sizeof why);
    CHECK(m != NULL);
    const int fd = connect_to(sx_mcp_port(m));
    static char out[65536];
    call(fd, "vm_list", "{}", out, sizeof out);
    CHECK(strstr(out, "vm_list is not available") != NULL && strstr(out, "isError") != NULL);
    VmHost h = {.root = root};
    const SxMcpHost host = {.vm = host_vm, .ctx = &h};
    sx_mcp_set_host(m, &host);
    /* text: the file's JSON, itself a string inside the call's JSON */
    call(fd, "vm_create",
         "{\"text\":\"{\\\"name\\\":\\\"LAB1\\\",\\\"kind\\\":\\\"SINTRAN-ND100\\\","
         "\\\"cpu_number\\\":7}\"}",
         out, sizeof out);
    CHECK(strstr(out, "LAB1 created") != NULL && strstr(out, "isError") == NULL);
    CHECK(strcmp(h.action, "create") == 0);
    call(fd, "vm_list", "{}", out, sizeof out);
    CHECK(strstr(out, "LAB1") != NULL && strstr(out, "off") != NULL);
    call(fd, "vm_show", "{\"name\":\"LAB1\"}", out, sizeof out);
    CHECK(strstr(out, "cpu_number") != NULL);
    call(fd, "vm_edit",
         "{\"name\":\"LAB1\",\"text\":\"{\\\"name\\\":\\\"LAB1\\\",\\\"kind\\\":\\\"VAX\\\"}\"}",
         out, sizeof out);
    CHECK(strstr(out, "kind: a bad value") != NULL && strstr(out, "isError") != NULL);
    call(fd, "vm_edit",
         "{\"name\":\"LAB1\",\"text\":\"{\\\"name\\\":\\\"LAB1\\\",\\\"kind\\\":"
         "\\\"NDIX-ND500\\\"}\"}",
         out, sizeof out);
    CHECK(strstr(out, "isError") == NULL);
    call(fd, "vm_start", "{\"name\":\"LAB1\"}", out, sizeof out);
    CHECK(strstr(out, SX_VM_NO_ENGINE) != NULL && strstr(out, "isError") != NULL);
    call(fd, "vm_stop", "{\"name\":\"LAB1\"}", out, sizeof out);
    CHECK(strstr(out, SX_VM_NO_ENGINE) != NULL && strstr(out, "isError") != NULL);
    call(fd, "vm_delete", "{\"name\":\"LAB1\"}", out, sizeof out);
    CHECK(strstr(out, "LAB1 deleted") != NULL);
    call(fd, "vm_show", "{\"name\":\"LAB1\"}", out, sizeof out);
    CHECK(strstr(out, "no machine LAB1") != NULL && strstr(out, "isError") != NULL);
    (void)close(fd);
    sx_mcp_stop(m);
    root_down(root);
}

const TestCase vm_tests[] = {
    {"vm_full_file", test_vm_full_file},
    {"vm_defaults", test_vm_defaults},
    {"vm_refusals", test_vm_refusals},
    {"vm_form", test_vm_form},
    {"vm_files", test_vm_files},
    {"vm_actions", test_vm_actions},
    {"vm_tool", test_vm_tool},
    {"vm_mcp_tools", test_vm_mcp_tools},
    {NULL, NULL},
};
