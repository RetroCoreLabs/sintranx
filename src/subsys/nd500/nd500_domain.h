/*
 * nd500_domain.h - the place, run and poll calls ndmonlib's 60B (N500M) uses to place and run an ND-500
 * domain for an ND-100 program (ND-500-MON-J, `ND name`): ndmonlib include/ndmon/mon_nd500_domain.h.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Why it is here: sintranx runs no ND-500 monitor of its own (the owner's answer to question 42 on the
 * nd-lang plan page, 2026-12-22: make `ND name` work as SINTRAN does). The domain is staged and placed
 * with nd500x's run library, the same steps a bare name uses (nd500.c run_nd500), and run on a thread of
 * its own while the ND-100 program waits in 60B 12B.
 */
#ifndef SX_SUBSYS_ND500_DOMAIN_H
#define SX_SUBSYS_ND500_DOMAIN_H

#include "kernel.h"
#include "mon_nd500_domain.h"
#include "mon_config.h" /* MonDomainInfo */

/**
 * @brief The table for MonHostServices.nd500_domain. It is set once with the other host services
 *        (core/core.c), before the kernel is known; a place before sx_nd500_domain_set_kernel stops
 *        by name.
 */
const MonNd500DomainHost *sx_nd500_domain_host(void);

/**
 * @brief The kernel the domains' monitor calls are made on (the ND-500 subsystem's bring-up).
 *        NULL: none (take-down); a domain that still runs keeps the kernel it was started with.
 */
void sx_nd500_domain_set_kernel(SxKernel *k);

/**
 * @brief The domain information of the domain placed for session s (owner, name, old_format):
 *        what ndmonlib counts the domain's files through. 0 given; -1 no domain placed for s.
 */
int sx_nd500_domain_info(const struct MonSession *s, MonDomainInfo *info);

#endif /* SX_SUBSYS_ND500_DOMAIN_H */
