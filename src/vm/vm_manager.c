/*
 * vm_manager.c - what the VM manager does (vm_manager.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "vm_manager.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "vm_file.h"

size_t sx_vm_rows(const char *root, char rows[][SX_VM_ROW_MAX], size_t max)
{
    char (*list)[SX_VM_NAME_MAX + 1] = malloc(SX_VM_COUNT_MAX * sizeof *list);
    if (root == NULL || rows == NULL || list == NULL)
    {
        free(list);
        return 0;
    }
    const size_t n = sx_vm_names(root, list, (max < SX_VM_COUNT_MAX) ? max : SX_VM_COUNT_MAX);
    for (size_t i = 0; i < n; i++)
    {
        SxVmDef d;
        char why[200] = "";
        if (sx_vm_load(root, list[i], &d, why, sizeof why) != 0)
        {
            (void)snprintf(rows[i], SX_VM_ROW_MAX, "%-16.16s refused: %.60s", list[i], why);
            continue;
        }
        char cpu[32] = ""; /* "  CPU " and any long, sign and 19 digits (BUGS S91) */
        char mem[24] = "";
        if (d.cpu_number >= 0)
        {
            (void)snprintf(cpu, sizeof cpu, "  CPU %ld", d.cpu_number);
        }
        if (d.memory != 0u)
        {
            (void)snprintf(mem, sizeof mem, "  %uK words", d.memory);
        }
        /* "off": no machine can run, the VM engine is not built (vm_manager.h). */
        (void)snprintf(rows[i], SX_VM_ROW_MAX, "%-16s %-19s off%s%s", d.name,
                       sx_vm_kind_name(d.kind), cpu, mem);
    }
    free(list);
    return n;
}

/* create and edit: text judged, then written. old is NULL for create. */
static int write_def(const char *root, const char *old, const char *text, char *out, size_t outn)
{
    SxVmDef d;
    char why[256] = "";
    if (sx_vm_text(text, strlen(text), &d, why, sizeof why) != 0)
    {
        (void)snprintf(out, outn, "not saved: %s", why);
        return -1;
    }
    SxVmDef there;
    const bool renamed = old != NULL && strcasecmp(old, d.name) != 0;
    if (old != NULL && sx_vm_load(root, old, &there, why, sizeof why) != 0 &&
        strstr(why, "no machine") != NULL)
    {
        (void)snprintf(out, outn, "not saved: %s", why);
        return -1;
    }
    if ((old == NULL || renamed) && sx_vm_load(root, d.name, &there, why, sizeof why) == 0)
    {
        (void)snprintf(out, outn, "not saved: %s is there already", d.name);
        return -1;
    }
    if ((old == NULL || renamed) && strstr(why, "no machine") == NULL)
    {
        /* a file of that name that is refused is there too */
        (void)snprintf(out, outn, "not saved: %s is there already (%s)", d.name, why);
        return -1;
    }
    if (sx_vm_save(root, &d, why, sizeof why) != 0)
    {
        (void)snprintf(out, outn, "not saved: %s", why);
        return -1;
    }
    if (renamed && sx_vm_remove(root, old, why, sizeof why) != 0)
    {
        (void)snprintf(out, outn, "%s saved, but the old %s was not deleted: %s", d.name, old,
                       why);
        return -1;
    }
    if (renamed)
    {
        (void)snprintf(out, outn, "%s renamed to %s and saved", old, d.name);
    }
    else
    {
        (void)snprintf(out, outn, (old == NULL) ? "%s created" : "%s saved", d.name);
    }
    return 0;
}

int sx_vm_act(const char *root, const char *user, const char *action, const char *name,
              const char *text, char *out, size_t outn)
{
    if (out == NULL || outn == 0)
    {
        return -1;
    }
    out[0] = '\0';
    name = (name != NULL) ? name : "";
    text = (text != NULL) ? text : "";
    if (root == NULL || action == NULL)
    {
        (void)snprintf(out, outn, "no SINTRAN root");
        return -1;
    }
    if (user == NULL || strcasecmp(user, SX_VM_ADMIN) != 0)
    {
        (void)snprintf(out, outn, "only SYSTEM may use the VM manager, not %s",
                       (user != NULL && user[0] != '\0') ? user : "nobody");
        return -1;
    }
    SxVmDef d;
    char why[256] = "";
    if (strcmp(action, "list") == 0)
    {
        char (*rows)[SX_VM_ROW_MAX] = malloc(SX_VM_COUNT_MAX * sizeof *rows);
        const size_t n = (rows != NULL) ? sx_vm_rows(root, rows, SX_VM_COUNT_MAX) : 0;
        size_t used = 0;
        for (size_t i = 0; i < n && used + 1 < outn; i++)
        {
            const int w = snprintf(out + used, outn - used, "%s\n", rows[i]);
            used += (w > 0) ? (size_t)w : 0;
        }
        free(rows);
        if (n == 0)
        {
            (void)snprintf(out, outn, "no machines (%s is empty)", SX_VM_DIR);
        }
        return 0;
    }
    if (strcmp(action, "create") == 0)
    {
        return write_def(root, NULL, text, out, outn);
    }
    if (strcmp(action, "show") != 0 && strcmp(action, "edit") != 0 &&
        strcmp(action, "delete") != 0 && strcmp(action, "start") != 0 &&
        strcmp(action, "stop") != 0)
    {
        (void)snprintf(out, outn, "%s: an unknown action", action);
        return -1;
    }
    if (strcmp(action, "edit") == 0)
    {
        return write_def(root, name, text, out, outn);
    }
    if (strcmp(action, "delete") == 0)
    {
        if (sx_vm_remove(root, name, why, sizeof why) != 0)
        {
            (void)snprintf(out, outn, "not deleted: %s", why);
            return -1;
        }
        (void)snprintf(out, outn, "%s deleted (its disk images are kept)", name);
        return 0;
    }
    if (sx_vm_load(root, name, &d, why, sizeof why) != 0)
    {
        (void)snprintf(out, outn, "%s", why);
        return -1;
    }
    if (strcmp(action, "show") == 0)
    {
        return (sx_vm_format(&d, out, outn) >= 0) ? 0 : -1;
    }
    /* start, stop: there is no engine to hand the machine to. */
    (void)snprintf(out, outn, "%s", SX_VM_NO_ENGINE);
    return -1;
}
