// SPDX-License-Identifier: GPL-2.0-only
/*
 * DSA tag driver for the PMAC CPU port of the MaxLinear GSWIP 3.2 switch
 *
 * Copyright (C) 2026 John Crispin <john@phrozen.org>
 */

#include <linux/dsa/mxl_pmac.h>
#include <linux/module.h>
#include <linux/skbuff.h>
#include <net/dsa.h>

#include "tag.h"

#define MXL_PMAC_NAME	"mxl-pmac"

static struct sk_buff *mxl_pmac_tag_xmit(struct sk_buff *skb,
					 struct net_device *dev)
{
	struct dsa_port *dp = dsa_user_to_port(dev);

	mxl_pmac_tag_port_set(skb_push(skb, MXL_PMAC_TAG_LEN), dp->index);

	return skb;
}

static struct sk_buff *mxl_pmac_tag_rcv(struct sk_buff *skb,
					struct net_device *dev)
{
	return NULL;
}

static const struct dsa_device_ops mxl_pmac_netdev_ops = {
	.name = MXL_PMAC_NAME,
	.proto = DSA_TAG_PROTO_MXL_PMAC,
	.xmit = mxl_pmac_tag_xmit,
	.rcv = mxl_pmac_tag_rcv,
	.needed_headroom = MXL_PMAC_TAG_LEN,
};

MODULE_AUTHOR("John Crispin <john@phrozen.org>");
MODULE_DESCRIPTION("DSA tag driver for the MaxLinear GSWIP 3.2 PMAC CPU port");
MODULE_LICENSE("GPL");
MODULE_ALIAS_DSA_TAG_DRIVER(DSA_TAG_PROTO_MXL_PMAC, MXL_PMAC_NAME);

module_dsa_tag_driver(mxl_pmac_netdev_ops);
