/*
 * test_tek.c - Tektronix 4010/4014 graphics in the terminal window (src/tek).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Ported from RetroTerm's tests (GinRoutingTests.cs and the others named at each test); the
 * expected values are RetroTerm's, which are pinned to its sources.
 */
#include <string.h>

#include "tek_gin.h"
#include "test.h"

/* ---- GIN report (RetroTerm GinRoutingTests.cs) ---- */

/* From the spec: crosshair at X=512, Y=390, status byte 0x68, the ND's two extension bytes
 * both 0x40. Response: 68 2C 66 30 40 40 40. */
static void test_gin_worked_example(void)
{
    uint8_t r[TEK_GIN_ND_LEN];
    CHECK(tek_gin_encode_nd(r, sizeof r, 0x68, 512, 390, 0x40, 0x40) == 7);
    static const uint8_t WANT[7] = {0x68, 0x2C, 0x66, 0x30, 0x40, 0x40, 0x40};
    CHECK(memcmp(r, WANT, sizeof WANT) == 0);
}

static void test_gin_five_and_seven(void)
{
    uint8_t tek[TEK_GIN_STANDARD_LEN];
    uint8_t nd[TEK_GIN_ND_LEN];
    CHECK(tek_gin_encode(tek, sizeof tek, 0x68, 512, 390) == 5);
    CHECK(tek_gin_encode_nd(nd, sizeof nd, 0x68, 512, 390, 0x41, 0x42) == 7);
    CHECK(memcmp(tek, nd, sizeof tek) == 0); /* the first five are the same */
}

static void test_gin_model_masked(void)
{
    uint8_t r[TEK_GIN_ND_LEN];
    (void)tek_gin_encode_nd(r, sizeof r, 0x68, 0, 0, 0xC1, 0xFF);
    CHECK(r[5] == 0x41 && r[6] == 0x7F);
}

static void test_gin_round_trip(void)
{
    uint8_t r[TEK_GIN_STANDARD_LEN];
    bool all = true;
    for (int x = 0; x < 1024; x++)
    {
        for (int y = 0; y < 1024; y++)
        {
            int bx = -1;
            int by = -1;
            (void)tek_gin_encode(r, sizeof r, 0x68, x, y);
            all = all && tek_gin_decode(r, sizeof r, &bx, &by) && bx == x && by == y;
        }
    }
    CHECK(all);
}

static void test_gin_tags(void)
{
    uint8_t r[TEK_GIN_STANDARD_LEN];
    (void)tek_gin_encode(r, sizeof r, 0x68, 512, 390);
    CHECK((r[1] & 0xE0) == 0x20 && (r[2] & 0xE0) == 0x60);
    CHECK((r[3] & 0xE0) == 0x20 && (r[4] & 0xE0) == 0x40);
}

static void test_gin_rejects(void)
{
    int x = 0;
    int y = 0;
    static const uint8_t SHORT_R[2] = {0x68, 0x2C};
    static const uint8_t ZEROS[5] = {0x68, 0, 0, 0, 0};
    CHECK(!tek_gin_decode(SHORT_R, sizeof SHORT_R, &x, &y));
    CHECK(!tek_gin_decode(ZEROS, sizeof ZEROS, &x, &y));
}

static void test_gin_clamp(void)
{
    uint8_t r[TEK_GIN_STANDARD_LEN];
    int x = 0;
    int y = 0;
    (void)tek_gin_encode(r, sizeof r, 0x68, 5000, -3);
    CHECK(tek_gin_decode(r, sizeof r, &x, &y) && x == 1023 && y == 0);
}

static void test_gin_small_buffer(void)
{
    uint8_t r[4];
    uint8_t r6[6];
    CHECK(tek_gin_encode(r, sizeof r, 0x68, 0, 0) == -1);
    CHECK(tek_gin_encode_nd(r6, sizeof r6, 0x68, 0, 0, 0, 0) == -1);
    CHECK(tek_gin_encode(NULL, 5, 0x68, 0, 0) == -1);
}

const TestCase tek_tests[] = {
    {"tek_gin_worked_example", test_gin_worked_example},
    {"tek_gin_five_and_seven", test_gin_five_and_seven},
    {"tek_gin_model_masked", test_gin_model_masked},
    {"tek_gin_round_trip", test_gin_round_trip},
    {"tek_gin_tags", test_gin_tags},
    {"tek_gin_rejects", test_gin_rejects},
    {"tek_gin_clamp", test_gin_clamp},
    {"tek_gin_small_buffer", test_gin_small_buffer},
    {NULL, NULL},
};
