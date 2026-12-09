/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Tag of the PMAC CPU port of the MaxLinear GSWIP 3.2 switch
 *
 * Copyright (C) 2026 John Crispin <john@phrozen.org>
 */

#ifndef _LINUX_DSA_MXL_PMAC_H
#define _LINUX_DSA_MXL_PMAC_H

#include <linux/bitfield.h>
#include <linux/bits.h>
#include <linux/types.h>
#include <linux/unaligned.h>

#define MXL_PMAC_TAG_LEN	4
#define MXL_PMAC_TAG_MAGIC	GENMASK(31, 16)
#define MXL_PMAC_TAG_MAGIC_VALUE	0xa5c3
#define MXL_PMAC_TAG_PORT	GENMASK(3, 0)

static inline void mxl_pmac_tag_port_set(void *tag, unsigned int port)
{
	put_unaligned_be32(FIELD_PREP(MXL_PMAC_TAG_MAGIC,
				      MXL_PMAC_TAG_MAGIC_VALUE) |
			   FIELD_PREP(MXL_PMAC_TAG_PORT, port), tag);
}

static inline bool mxl_pmac_tag_valid(const void *tag)
{
	return FIELD_GET(MXL_PMAC_TAG_MAGIC, get_unaligned_be32(tag)) ==
	       MXL_PMAC_TAG_MAGIC_VALUE;
}

static inline unsigned int mxl_pmac_tag_port_get(const void *tag)
{
	return FIELD_GET(MXL_PMAC_TAG_PORT, get_unaligned_be32(tag));
}

#endif
