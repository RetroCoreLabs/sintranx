/*
 * tek_gin.h - the crosshair (GIN) report a Tektronix 4014, or a Norsk Data graphic terminal,
 * sends back to the host.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Ported from RetroTerm (TektronixGinEncoder.cs), the owner's own code, under this licence
 * (src/docs/plan-tektronix.md). The layout is pinned to RetroTerm's
 * docs/spec/Tektronix/nd-graphic-terminal-analysis.md, which carries the bit tags and a worked
 * example from a disassembled ND test program; test tek_gin_worked_example reproduces it.
 *
 * A ten-bit coordinate is split into two five-bit halves with tag bits saying which half of
 * which axis a byte is:
 *
 *   Hi Y: 0x20 | top five bits of y      Lo Y: 0x60 | low five bits of y
 *   Hi X: 0x20 | top five bits of x      Lo X: 0x40 | low five bits of x
 *
 * Standard report: lead, Hi Y, Lo Y, Hi X, Lo X. The lead is the key pressed while the
 * crosshair was up, or the status byte when the host asked with ESC ENQ. An ND terminal adds
 * two model bytes, each masked to seven bits (ND-324/Notis, ND-325/Net, ND-246, ND-285, ND-320,
 * ND-322): that is how a host tells an ND from a real 4014. RetroTerm records a conflict in its
 * spec ("CR, EOT optional" against the parsing code at ram:c751-c775 and the worked example);
 * the model-byte reading follows the code and the example. Not confirmed on hardware.
 */
#ifndef TEK_GIN_H
#define TEK_GIN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TEK_GIN_STANDARD_LEN 5 /* a real Tektronix 4014 */
#define TEK_GIN_ND_LEN       7 /* a Norsk Data graphic terminal */

/**
 * @brief Encode a standard report. Coordinates outside 0..1023 are clamped, never wrapped (a
 *        wrapped one would land somewhere else on the screen without any sign).
 * @param dst Gets the bytes.
 * @param cap Size of dst.
 * @param lead The first byte: the key pressed, or the status byte.
 * @param x Crosshair x, terminal space.
 * @param y Crosshair y, terminal space.
 * @return TEK_GIN_STANDARD_LEN, or -1 when dst is NULL or too small.
 */
int tek_gin_encode(uint8_t *dst, size_t cap, uint8_t lead, int x, int y);

/**
 * @brief Encode the Norsk Data form: the standard five bytes and two model bytes, each masked
 *        to seven bits as the receiving end does.
 * @return TEK_GIN_ND_LEN, or -1 when dst is NULL or too small.
 */
int tek_gin_encode_nd(uint8_t *dst, size_t cap, uint8_t lead, int x, int y, uint8_t model1,
                      uint8_t model2);

/**
 * @brief Read the coordinates back out of a report: the host's side of the same bytes.
 * @return False when the report is too short or its tag bits are wrong.
 */
bool tek_gin_decode(const uint8_t *report, size_t len, int *x, int *y);

#endif /* TEK_GIN_H */
