/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * MaxLinear Lightning Mountain XPCS
 *
 * Copyright (C) 2026 John Crispin <john@phrozen.org>
 */

#ifndef __LINUX_PCS_MXL_LGM_XPCS_H
#define __LINUX_PCS_MXL_LGM_XPCS_H

struct device;
struct device_node;
struct phylink_pcs;

struct phylink_pcs *lgm_xpcs_pcs_get(struct device *dev,
				     struct device_node *np);

#endif
