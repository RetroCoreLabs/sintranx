/*
 * test_xlink.c - the "link" setting of SINTRANX/settings/XMSG.json (net/xlink.h), the "hub" mode
 *                on the ND Ethernet link included.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 */
#include "test.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "xlink.h"

/* A root folder of its own with XMSG.json holding `json`; the folder name in root. */
static void write_setting(char *root, size_t n, const char *json)
{
    char path[512];
    (void)snprintf(root, n, "/tmp/sx-xlink-test-%ld", (long)getpid());
    (void)snprintf(path, sizeof path, "%s/SINTRANX", root);
    (void)mkdir(root, 0700);
    (void)mkdir(path, 0700);
    (void)snprintf(path, sizeof path, "%s/SINTRANX/settings", root);
    (void)mkdir(path, 0700);
    (void)snprintf(path, sizeof path, "%s/SINTRANX/settings/XMSG.json", root);
    FILE *f = fopen(path, "w");
    CHECK(f != NULL);
    if (f != NULL)
    {
        (void)fputs(json, f);
        (void)fclose(f);
    }
}

static void remove_setting(const char *root)
{
    char path[512];
    (void)snprintf(path, sizeof path, "%s/SINTRANX/settings/XMSG.json", root);
    (void)remove(path);
    (void)snprintf(path, sizeof path, "%s/SINTRANX/settings", root);
    (void)rmdir(path);
    (void)snprintf(path, sizeof path, "%s/SINTRANX", root);
    (void)rmdir(path);
    (void)rmdir(root);
}

/* "hub": the ND Ethernet link through a hub (RetroServer, nd100x [controller.eth.0]). */
static void test_hub_setting(void)
{
    char root[256];
    char why[512] = "";
    SxXlinkSetting s;
    write_setting(root, sizeof root,
                  "{\"system_number\": 102, \"link\": {\"mode\": \"hub\", \"address\": \"127.0.0.1\", "
                  "\"port\": 21000, \"logical_unit\": 752, \"remote_number\": 100, "
                  "\"remote_name\": \"K100\", \"link_id\": 8515}}");
    CHECK(sx_xlink_setting_read(root, &s, why, sizeof why) == 0);
    CHECK(s.mode == SX_XLINK_HUB);
    CHECK(strcmp(s.address, "127.0.0.1") == 0);
    CHECK(s.port == 21000u);
    CHECK(s.logical_unit == 752u);
    CHECK(s.remote_number == 100u);
    CHECK(strcmp(s.remote_name, "K100") == 0);
    CHECK(s.link_id == 8515u);
    remove_setting(root);
}

/* Without "link_id" a hub link takes the default (SX_XLINK_DEFAULT_LINK_ID). */
static void test_hub_setting_default_link_id(void)
{
    char root[256];
    char why[512] = "";
    SxXlinkSetting s;
    write_setting(root, sizeof root,
                  "{\"link\": {\"mode\": \"hub\", \"address\": \"127.0.0.1\", \"port\": 21000, "
                  "\"logical_unit\": 752, \"remote_number\": 100, \"remote_name\": \"K100\"}}");
    CHECK(sx_xlink_setting_read(root, &s, why, sizeof why) == 0);
    CHECK(s.mode == SX_XLINK_HUB);
    CHECK(s.link_id == SX_XLINK_DEFAULT_LINK_ID);
    remove_setting(root);
}

/* A wrong link id is refused by name: 0 is no link id (libxmsg), and it is a 16-bit number. */
static void test_hub_setting_bad_link_id(void)
{
    char root[256];
    char why[512] = "";
    SxXlinkSetting s;
    write_setting(root, sizeof root,
                  "{\"link\": {\"mode\": \"hub\", \"address\": \"127.0.0.1\", \"port\": 21000, "
                  "\"logical_unit\": 752, \"remote_number\": 100, \"remote_name\": \"K100\", \"link_id\": 0}}");
    CHECK(sx_xlink_setting_read(root, &s, why, sizeof why) == -1);
    CHECK(strstr(why, "\"link_id\"") != NULL);
    CHECK(s.mode == SX_XLINK_NONE);
    remove_setting(root);
}

/* The HDLC modes read as before, and the mode message names all three. */
static void test_modes_as_before(void)
{
    char root[256];
    char why[512] = "";
    SxXlinkSetting s;
    write_setting(root, sizeof root,
                  "{\"link\": {\"mode\": \"connect\", \"address\": \"127.0.0.1\", \"port\": 1362, "
                  "\"logical_unit\": 752, \"remote_number\": 901, \"remote_name\": \"B\"}}");
    CHECK(sx_xlink_setting_read(root, &s, why, sizeof why) == 0);
    CHECK(s.mode == SX_XLINK_CONNECT);
    remove_setting(root);
    write_setting(root, sizeof root,
                  "{\"link\": {\"mode\": \"ethernet\", \"address\": \"127.0.0.1\", \"port\": 1362, "
                  "\"logical_unit\": 752, \"remote_number\": 901, \"remote_name\": \"B\"}}");
    CHECK(sx_xlink_setting_read(root, &s, why, sizeof why) == -1);
    CHECK(strstr(why, "\"hub\"") != NULL);
    remove_setting(root);
}

const TestCase xlink_tests[] = {
    {"hub_setting", test_hub_setting},
    {"hub_setting_default_link_id", test_hub_setting_default_link_id},
    {"hub_setting_bad_link_id", test_hub_setting_bad_link_id},
    {"modes_as_before", test_modes_as_before},
    {NULL, NULL},
};
