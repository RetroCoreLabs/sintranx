/*
 * test_vm.c - unit tests for the VM definition file (vm/vm_file.h), the VM manager's actions
 * (vm/vm_manager.h) and the MCP tools vm_* that call them.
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

static const char FULL[] = "NAME=lab1\r\n"
                           "KIND=SINTRAN-ND100\r\n"
                           "CPU-NUMBER=102\r\n"
                           "MEMORY=1024\r\n"
                           "DISK=smd.0.0,lab1-smd0.img\r\n"
                           "DISK=FLOPPY.0.1,/images/Boot.img\r\n"
                           "BOOT=SMD.0.0\r\n"
                           "TERMINAL=0,TDV2200\r\n"
                           "TERMINAL=1,vt100\r\n"
                           "HDLC=0,VM:LAB2.0\r\n"
                           "HDLC=1,TCP-CLIENT:LocalHost:5001\r\n"
                           "HDLC=2,TCP-SERVER:5002\r\n"
                           "HDLC=3,SERIAL:/dev/ttyUSB0\r\n"
                           "ETHERNET=SWITCH:labnet\r\n"
                           "START=AUTOMATIC\r\n"
                           "STOP=POWER-OFF\r\n"
                           "COMMENT=The first Test machine\r\n";

/* The same, as sx_vm_format writes it back. */
static const char FULL_WRITTEN[] = "NAME=LAB1\r\n"
                                   "KIND=SINTRAN-ND100\r\n"
                                   "CPU-NUMBER=102\r\n"
                                   "MEMORY=1024\r\n"
                                   "DISK=SMD.0.0,lab1-smd0.img\r\n"
                                   "DISK=FLOPPY.0.1,/images/Boot.img\r\n"
                                   "BOOT=SMD.0.0\r\n"
                                   "TERMINAL=0,TDV2200\r\n"
                                   "TERMINAL=1,VT100\r\n"
                                   "HDLC=0,VM:LAB2.0\r\n"
                                   "HDLC=1,TCP-CLIENT:LocalHost:5001\r\n"
                                   "HDLC=2,TCP-SERVER:5002\r\n"
                                   "HDLC=3,SERIAL:/dev/ttyUSB0\r\n"
                                   "ETHERNET=SWITCH:LABNET\r\n"
                                   "START=AUTOMATIC\r\n"
                                   "STOP=POWER-OFF\r\n"
                                   "COMMENT=The first Test machine\r\n";

static int parse(const char *text, SxVmDef *d, char *why, size_t whyn)
{
    return sx_vm_text(text, strlen(text), d, why, whyn);
}

static void test_vm_full_file(void)
{
    SxVmDef d;
    char why[256] = "";
    CHECK(parse(FULL, &d, why, sizeof why) == 0);
    CHECK(strcmp(d.name, "LAB1") == 0);
    CHECK(d.kind == SX_VM_SINTRAN_ND100);
    CHECK(d.cpu_number == 102 && d.memory == 1024u);
    CHECK(d.disk_count == 2 && strcmp(d.disks[0].unit, "SMD.0.0") == 0 &&
          strcmp(d.disks[1].image, "/images/Boot.img") == 0);
    CHECK(strcmp(d.boot, "SMD.0.0") == 0);
    CHECK(d.terminal_count == 2 && d.terminals[0].line == 0 && !d.terminals[0].vt100 &&
          d.terminals[1].vt100);
    CHECK(d.hdlc_count == 4 && d.hdlc[0].cable == SX_VM_CABLE_VM &&
          strcmp(d.hdlc[0].where, "LAB2.0") == 0 && d.hdlc[1].cable == SX_VM_CABLE_TCP_CLIENT &&
          strcmp(d.hdlc[1].where, "LocalHost:5001") == 0 &&
          d.hdlc[2].cable == SX_VM_CABLE_TCP_SERVER && d.hdlc[3].cable == SX_VM_CABLE_SERIAL);
    CHECK(strcmp(d.ethernet, "LABNET") == 0);
    CHECK(d.start == SX_VM_START_AUTOMATIC && d.stop == SX_VM_STOP_POWER_OFF);
    CHECK(strcmp(d.comment, "The first Test machine") == 0);
    char text[SX_VM_FILE_MAX];
    CHECK(sx_vm_format(&d, text, sizeof text) == (int)strlen(FULL_WRITTEN));
    CHECK(strcmp(text, FULL_WRITTEN) == 0);
    CHECK(sx_vm_format(&d, text, 20) == -1); /* does not fit */
}

static void test_vm_defaults(void)
{
    SxVmDef d;
    char why[256] = "";
    CHECK(parse("name=ndix1\n\nkind=ndix-nd500\n", &d, why, sizeof why) == 0);
    CHECK(strcmp(d.name, "NDIX1") == 0 && d.kind == SX_VM_NDIX_ND500);
    CHECK(d.cpu_number == -1 && d.memory == 0u && d.disk_count == 0 && d.boot[0] == '\0');
    CHECK(d.terminal_count == 0 && d.hdlc_count == 0 && d.ethernet[0] == '\0');
    CHECK(d.start == SX_VM_START_MANUAL && d.stop == SX_VM_STOP_ASK && d.comment[0] == '\0');
    char text[512];
    CHECK(sx_vm_format(&d, text, sizeof text) > 0);
    CHECK(strcmp(text, "NAME=NDIX1\r\nKIND=NDIX-ND500\r\nETHERNET=NONE\r\nSTART=MANUAL\r\n"
                       "STOP=ASK\r\n") == 0);
    CHECK(parse("NAME=A\nKIND=SINTRAN-ND100-ND500\nETHERNET=none\nHDLC=2,none\n", &d, why,
                sizeof why) == 0);
    CHECK(d.kind == SX_VM_SINTRAN_ND500 && d.ethernet[0] == '\0' && d.hdlc_count == 1 &&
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

static void test_vm_refusals(void)
{
    refused("KIND=SINTRAN-ND100\n", "NAME is missing");
    refused("NAME=A\n", "KIND is missing");
    refused("NAME=A\nKIND=SINTRAN-ND100\nCOLOUR=RED\n", "an unknown key: COLOUR=RED");
    refused("NAME=A\nNAME=B\nKIND=SINTRAN-ND100\n", "a key twice: NAME=B");
    refused("NAME=A\nKIND=VAX\n", "a bad value: KIND=VAX");
    refused("NAME=A B\nKIND=SINTRAN-ND100\n", "a bad value: NAME=A B");
    refused("NAME=ABCDEFGHIJKLMNOPQ\nKIND=SINTRAN-ND100\n", "a bad value");
    refused("NAME=A\nKIND=SINTRAN-ND100\nCPU-NUMBER=65536\n", "a bad value: CPU-NUMBER=65536");
    refused("NAME=A\nKIND=SINTRAN-ND100\nCPU-NUMBER=12x\n", "a bad value: CPU-NUMBER=12x");
    refused("NAME=A\nKIND=SINTRAN-ND100\nMEMORY=0\n", "a bad value: MEMORY=0");
    refused("NAME=A\nKIND=SINTRAN-ND100\nDISK=SMD.0.0\n", "a bad value: DISK=SMD.0.0");
    refused("NAME=A\nKIND=SINTRAN-ND100\nDISK=SMD0,a.img\n", "a bad value: DISK=SMD0,a.img");
    refused("NAME=A\nKIND=SINTRAN-ND100\nDISK=SMD.0.0,a.img\nDISK=smd.0.0,b.img\n",
            "the unit twice: DISK=smd.0.0,b.img");
    refused("NAME=A\nKIND=SINTRAN-ND100\nDISK=SMD.0.0,a.img\nBOOT=SMD.0.1\n",
            "BOOT=SMD.0.1 is not one of the DISK units");
    refused("NAME=A\nKIND=SINTRAN-ND100\nTERMINAL=64,TDV2200\n", "a bad value: TERMINAL=64");
    refused("NAME=A\nKIND=SINTRAN-ND100\nTERMINAL=1,ADM3A\n", "a bad value: TERMINAL=1,ADM3A");
    refused("NAME=A\nKIND=SINTRAN-ND100\nTERMINAL=1,VT100\nTERMINAL=1,TDV2200\n",
            "the line twice: TERMINAL=1,TDV2200");
    refused("NAME=A\nKIND=SINTRAN-ND100\nHDLC=4,NONE\n", "a bad value: HDLC=4,NONE");
    refused("NAME=A\nKIND=SINTRAN-ND100\nHDLC=0,PIGEON\n", "a bad value: HDLC=0,PIGEON");
    refused("NAME=A\nKIND=SINTRAN-ND100\nHDLC=0,TCP-CLIENT:host\n", "a bad value");
    refused("NAME=A\nKIND=SINTRAN-ND100\nHDLC=0,TCP-SERVER:70000\n", "a bad value");
    refused("NAME=A\nKIND=SINTRAN-ND100\nHDLC=0,VM:B\n", "a bad value: HDLC=0,VM:B");
    refused("NAME=A\nKIND=SINTRAN-ND100\nHDLC=0,NONE\nHDLC=0,NONE\n", "the line twice");
    refused("NAME=A\nKIND=SINTRAN-ND100\nETHERNET=HUB\n", "a bad value: ETHERNET=HUB");
    refused("NAME=A\nKIND=SINTRAN-ND100\nSTART=SOMETIMES\n", "a bad value: START=SOMETIMES");
    refused("NAME=A\nKIND=SINTRAN-ND100\nSTOP=PULL-PLUG\n", "a bad value: STOP=PULL-PLUG");
    refused("NAME=A\nKIND=SINTRAN-ND100\nno equals sign\n", "an unknown key: no equals sign");
    refused("NAME=A\nKIND=SINTRAN-ND100\nCOMMENT=a\001b\n", "not text");
    char many[2048] = "NAME=A\nKIND=SINTRAN-ND100\n";
    for (int i = 0; i < 9; i++)
    {
        char line[64];
        (void)snprintf(line, sizeof line, "DISK=SMD.0.%d,d%d.img\n", i, i);
        (void)strcat(many, line);
    }
    refused(many, "more than 8 DISK lines");
    char big[SX_VM_FILE_MAX + 64];
    memset(big, 'x', sizeof big);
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
    CHECK(strcmp(values[SX_VM_F_ETHERNET], "SWITCH:LABNET") == 0);
    CHECK(strcmp(sx_vm_field_key(SX_VM_F_DISKS), "DISK") == 0);
    char text[SX_VM_FILE_MAX];
    CHECK(sx_vm_form_text(values, text, sizeof text) > 0);
    SxVmDef back;
    CHECK(parse(text, &back, why, sizeof why) == 0);
    char a[SX_VM_FILE_MAX];
    char b[SX_VM_FILE_MAX];
    CHECK(sx_vm_format(&d, a, sizeof a) > 0 && sx_vm_format(&back, b, sizeof b) > 0);
    CHECK(strcmp(a, b) == 0);
    /* Empty fields are left out; a line end in a field is refused. */
    static char empty[SX_VM_F_COUNT][SX_VM_FIELD_MAX];
    memset(empty, 0, sizeof empty);
    (void)snprintf(empty[SX_VM_F_NAME], SX_VM_FIELD_MAX, "B");
    (void)snprintf(empty[SX_VM_F_KIND], SX_VM_FIELD_MAX, "SINTRAN-ND100");
    CHECK(sx_vm_form_text(empty, text, sizeof text) > 0);
    CHECK(strcmp(text, "NAME=B\r\nKIND=SINTRAN-ND100\r\n") == 0);
    (void)snprintf(empty[SX_VM_F_COMMENT], SX_VM_FIELD_MAX, "two\nlines");
    CHECK(sx_vm_form_text(empty, text, sizeof text) == -1);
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
    CHECK(parse("NAME=AAA\nKIND=NDIX-ND500\n", &d, why, sizeof why) == 0);
    CHECK(sx_vm_save(root, &d, why, sizeof why) == 0);
    char path[96];
    (void)snprintf(path, sizeof path, "%s/SINTRANX/vms/LAB1.VM", root);
    struct stat st;
    CHECK(stat(path, &st) == 0 && (size_t)st.st_size == strlen(FULL_WRITTEN));
    CHECK(sx_vm_names(root, names, 4) == 2);
    CHECK(strcmp(names[0], "AAA") == 0 && strcmp(names[1], "LAB1") == 0);
    CHECK(sx_vm_load(root, "lab1", &d, why, sizeof why) == 0 && d.hdlc_count == 4);
    /* A broken file is refused with the file's fault. */
    FILE *f = fopen(path, "w");
    CHECK(f != NULL);
    if (f != NULL)
    {
        (void)fputs("NAME=LAB1\nKIND=PDP11\n", f);
        (void)fclose(f);
    }
    CHECK(sx_vm_load(root, "LAB1", &d, why, sizeof why) == -1);
    CHECK(strstr(why, "LAB1.VM") != NULL && strstr(why, "KIND=PDP11") != NULL);
    /* The file's NAME must be its file name. */
    f = fopen(path, "w");
    if (f != NULL)
    {
        (void)fputs("NAME=OTHER\nKIND=NDIX-ND500\n", f);
        (void)fclose(f);
    }
    CHECK(sx_vm_load(root, "LAB1", &d, why, sizeof why) == -1);
    CHECK(strstr(why, "NAME=OTHER") != NULL);
    CHECK(sx_vm_remove(root, "LAB1", why, sizeof why) == 0);
    CHECK(sx_vm_remove(root, "LAB1", why, sizeof why) == -1);
    CHECK(strstr(why, "no machine LAB1") != NULL);
    CHECK(sx_vm_load(root, "../x", &d, why, sizeof why) == -1);
    CHECK(strstr(why, "not a machine name") != NULL);
    CHECK(sx_vm_names(root, names, 4) == 1);
    root_down(root);
}

static void test_vm_actions(void)
{
    char root[32];
    root_up(root, sizeof root);
    char out[4096] = "";
    CHECK(sx_vm_act(root, "GUEST", "list", "", "", out, sizeof out) == -1);
    CHECK(strstr(out, "only SYSTEM") != NULL);
    CHECK(sx_vm_act(root, "system", "list", "", "", out, sizeof out) == 0);
    CHECK(strstr(out, "no machines") != NULL);
    CHECK(sx_vm_act(root, "SYSTEM", "create", "", FULL, out, sizeof out) == 0);
    CHECK(strstr(out, "LAB1 created") != NULL);
    CHECK(sx_vm_act(root, "SYSTEM", "create", "", FULL, out, sizeof out) == -1);
    CHECK(strstr(out, "LAB1 is there already") != NULL);
    CHECK(sx_vm_act(root, "SYSTEM", "create", "", "NAME=X\n", out, sizeof out) == -1);
    CHECK(strstr(out, "KIND is missing") != NULL);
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
    CHECK(sx_vm_act(root, "SYSTEM", "edit", "LAB1", "NAME=LAB1\nKIND=NDIX-ND500\n", out,
                    sizeof out) == 0);
    CHECK(sx_vm_act(root, "SYSTEM", "show", "LAB1", "", out, sizeof out) == 0);
    CHECK(strstr(out, "KIND=NDIX-ND500") != NULL);
    CHECK(sx_vm_act(root, "SYSTEM", "create", "", "NAME=LAB2\nKIND=NDIX-ND500\n", out,
                    sizeof out) == 0);
    CHECK(sx_vm_act(root, "SYSTEM", "edit", "LAB1", "NAME=LAB2\nKIND=NDIX-ND500\n", out,
                    sizeof out) == -1);
    CHECK(strstr(out, "LAB2 is there already") != NULL);
    CHECK(sx_vm_act(root, "SYSTEM", "edit", "LAB1", "NAME=LAB3\nKIND=NDIX-ND500\n", out,
                    sizeof out) == 0);
    CHECK(sx_vm_act(root, "SYSTEM", "show", "LAB1", "", out, sizeof out) == -1);
    CHECK(sx_vm_act(root, "SYSTEM", "show", "LAB3", "", out, sizeof out) == 0);
    CHECK(sx_vm_act(root, "SYSTEM", "edit", "NOPE", "NAME=NOPE\nKIND=NDIX-ND500\n", out,
                    sizeof out) == -1);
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
    CHECK(strstr(rows[2], "HDLC line 0") != NULL && strstr(rows[2], "VM:LAB2.0") != NULL);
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
    call(fd, "tools/list", "{}", out, sizeof out); /* not a tool: an error, not a crash */
    call(fd, "vm_create", "{\"text\":\"NAME=LAB1\\nKIND=SINTRAN-ND100\\nCPU-NUMBER=7\\n\"}",
         out, sizeof out);
    CHECK(strstr(out, "LAB1 created") != NULL && strstr(out, "isError") == NULL);
    CHECK(strcmp(h.action, "create") == 0);
    call(fd, "vm_list", "{}", out, sizeof out);
    CHECK(strstr(out, "LAB1") != NULL && strstr(out, "off") != NULL);
    call(fd, "vm_show", "{\"name\":\"LAB1\"}", out, sizeof out);
    CHECK(strstr(out, "CPU-NUMBER=7") != NULL);
    call(fd, "vm_edit", "{\"name\":\"LAB1\",\"text\":\"NAME=LAB1\\nKIND=NDIX-ND500\\n\"}", out,
         sizeof out);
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
