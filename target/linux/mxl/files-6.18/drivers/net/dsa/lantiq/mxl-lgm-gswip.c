// SPDX-License-Identifier: GPL-2.0-only
/*
 * MaxLinear Lightning Mountain GSWIP 3.2 switch driver
 *
 * Copyright (C) 2026 John Crispin <john@phrozen.org>
 */

#include <linux/bitfield.h>
#include <linux/bitmap.h>
#include <linux/cleanup.h>
#include <linux/clk.h>
#include <linux/etherdevice.h>
#include <linux/if_bridge.h>
#include <linux/if_vlan.h>
#include <linux/iopoll.h>
#include <linux/minmax.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/of_mdio.h>
#include <linux/pcs/pcs-mxl-lgm-xpcs.h>
#include <linux/phy.h>
#include <linux/phylink.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/string_choices.h>
#include <linux/unaligned.h>
#include <linux/wordpart.h>
#include <net/dsa.h>
#include <net/flow_offload.h>
#include <net/pkt_cls.h>

#include "lantiq_gswip.h"
#include "mxl-lgm-gswip.h"

struct lgm_gswip_priv;

struct lgm_gswip_pcs {
	struct phylink_pcs pcs;
	struct lgm_gswip_priv *priv;
	int port;
};

struct lgm_gswip_table_block {
	u16 first;
	u16 count;
};

struct lgm_gswip_table_pool {
	unsigned long *used;
	unsigned int size;
};

struct lgm_gswip_vlan_blocks {
	struct lgm_gswip_table_block filter;
	struct lgm_gswip_table_block ingress_evlan;
	struct lgm_gswip_table_block egress_evlan;
	u16 pvid;
};

struct lgm_gswip_port_vlans {
	DECLARE_BITMAP(members, VLAN_N_VID);
	DECLARE_BITMAP(untagged, VLAN_N_VID);
	struct lgm_gswip_vlan_blocks blocks;
	u16 pvid;
	bool filtering;
};

enum lgm_gswip_evlan_tag {
	LGM_GSWIP_EVLAN_TAG_NONE,
	LGM_GSWIP_EVLAN_TAG_ANY,
	LGM_GSWIP_EVLAN_TAG_8021Q,
	LGM_GSWIP_EVLAN_TAG_8021Q_VID,
};

enum lgm_gswip_evlan_action {
	LGM_GSWIP_EVLAN_KEEP,
	LGM_GSWIP_EVLAN_POP,
	LGM_GSWIP_EVLAN_PUSH_PVID,
	LGM_GSWIP_EVLAN_REPLACE_BY_PVID,
};

struct lgm_gswip_evlan_rule {
	enum lgm_gswip_evlan_tag outer;
	enum lgm_gswip_evlan_tag inner;
	enum lgm_gswip_evlan_action action;
};

struct lgm_gswip_bridge_port {
	DECLARE_BITMAP(members, LGM_GSWIP_NUM_BRIDGE_PORTS);
	const struct lgm_gswip_vlan_blocks *vlan_blocks;
	u8 state;
	u8 fid;
	u8 dest_port;
	u8 dest_subif;
	bool learning;
	bool locked;
	bool block_unknown_uc;
	bool block_unknown_mc;
	bool block_broadcast;
};

struct lgm_gswip_user_port {
	struct lgm_gswip_port_vlans vlans;
	unsigned int bridge_num;
	unsigned int upper_vlan_fid;
	u8 stp_state;
	bool learning;
	bool locked;
	bool no_flood_uc;
	bool no_flood_mc;
	bool no_flood_bc;
	bool host_flood_uc;
	bool host_flood_mc;
};

enum lgm_gswip_flow_pattern {
	LGM_GSWIP_FLOW_PATTERN_ETHERTYPE,
	LGM_GSWIP_FLOW_PATTERN_PROTOCOL,
	LGM_GSWIP_FLOW_PATTERN_SRC_IP,
	LGM_GSWIP_FLOW_PATTERN_DST_IP,
	LGM_GSWIP_FLOW_PATTERN_DST_MAC,
	LGM_GSWIP_FLOW_PATTERN_SRC_MAC,
	LGM_GSWIP_FLOW_NUM_PATTERNS,
};

struct lgm_gswip_flow_rule {
	struct list_head list;
	unsigned long cookie;
	u32 prio;
	int port;
	unsigned int counter;
	u32 packets;
	int patterns[LGM_GSWIP_FLOW_NUM_PATTERNS];
	struct gswip_pce_table_entry entry;
};

struct lgm_gswip_flow_match {
	bool used[LGM_GSWIP_FLOW_NUM_PATTERNS];
	struct gswip_pce_table_entry patterns[LGM_GSWIP_FLOW_NUM_PATTERNS];
};

struct lgm_gswip_rmon_counter {
	const char *name;
	u8 table;
	u8 offset;
	u8 num_words;
};

enum lgm_gswip_mac_update {
	LGM_GSWIP_MAC_UPDATE_REPLACE,
	LGM_GSWIP_MAC_UPDATE_ADD,
	LGM_GSWIP_MAC_UPDATE_REMOVE,
};

struct lgm_gswip_mac_flush {
	bool whole_fid;
	bool one_vid;
	unsigned int fid;
	unsigned int bridge_port;
	u16 vid;
};

struct lgm_gswip_priv;

struct lgm_gswip_ext_mac {
	struct lgm_gswip_priv *priv;
	struct delayed_work rx_enable;
	int port;
};

struct lgm_gswip_priv {
	struct gswip_priv gswip;
	struct regmap *adaption;
	struct regmap *lmac;
	struct mutex xgmac_lock;
	struct mutex pmac_table_lock;
	struct mutex bm_table_lock;
	struct mutex bridge_lock;
	struct mutex mac_table_lock;
	struct lgm_gswip_user_port user_ports[LGM_GSWIP_NUM_PORTS];
	struct lgm_gswip_pcs pcs[LGM_GSWIP_NUM_PORTS];
	struct phylink_pcs *ext_pcs[LGM_GSWIP_NUM_PORTS];
	struct lgm_gswip_ext_mac ext_mac[LGM_GSWIP_NUM_PORTS];
	struct lgm_gswip_table_pool vlan_filter_pool;
	struct lgm_gswip_table_pool evlan_pool;
	struct work_struct host_flood_work;
	unsigned int drop_meter;
	unsigned int mirror_port;
	u16 mirror_ingress;
	u16 mirror_egress;
	struct mutex flow_lock;
	struct list_head flow_rules;
	DECLARE_BITMAP(flow_counters, LGM_GSWIP_FLOW_NUM_GLOBAL_RULES + 1);
	DECLARE_BITMAP(protocol_patterns, LGM_GSWIP_NUM_PROTOCOL_PATTERNS);
	DECLARE_BITMAP(ip_lsb_patterns, LGM_GSWIP_NUM_IP_LSB_PATTERNS);
	DECLARE_BITMAP(mac_da_patterns, LGM_GSWIP_NUM_MAC_PATTERNS);
	DECLARE_BITMAP(mac_sa_patterns, LGM_GSWIP_NUM_MAC_PATTERNS);
	u16 caps[GSWIP_NUM_CAPS];
	u32 step;
	unsigned int num_logical_ports;
};

#define LGM_GSWIP_PCE_TABLE_SHAPE(_num_key, _num_mask, _num_val)	\
	{ .num_key = _num_key, .num_mask = _num_mask, .num_val = _num_val }

static const struct gswip_pce_table_shape lgm_gswip_pce_table_shapes[] = {
	[LGM_GSWIP_TABLE_PARSER] = LGM_GSWIP_PCE_TABLE_SHAPE(0, 0, 4),
	[0x01] = LGM_GSWIP_PCE_TABLE_SHAPE(2, 0, 0),
	[LGM_GSWIP_TABLE_VLAN_FILTER] = LGM_GSWIP_PCE_TABLE_SHAPE(1, 0, 1),
	[0x03] = LGM_GSWIP_PCE_TABLE_SHAPE(1, 0, 0),
	[0x04] = LGM_GSWIP_PCE_TABLE_SHAPE(1, 1, 0),
	[0x05] = LGM_GSWIP_PCE_TABLE_SHAPE(1, 1, 0),
	[0x06] = LGM_GSWIP_PCE_TABLE_SHAPE(4, 4, 0),
	[0x07] = LGM_GSWIP_PCE_TABLE_SHAPE(4, 4, 0),
	[0x08] = LGM_GSWIP_PCE_TABLE_SHAPE(1, 1, 0),
	[0x09] = LGM_GSWIP_PCE_TABLE_SHAPE(0, 0, 1),
	[0x0a] = LGM_GSWIP_PCE_TABLE_SHAPE(0, 0, 1),
	[LGM_GSWIP_TABLE_MAC_BRIDGE] = LGM_GSWIP_PCE_TABLE_SHAPE(5, 0, 10),
	[0x0c] = LGM_GSWIP_PCE_TABLE_SHAPE(0, 0, 2),
	[LGM_GSWIP_TABLE_MULTICAST] = LGM_GSWIP_PCE_TABLE_SHAPE(20, 0, 10),
	[0x0e] = LGM_GSWIP_PCE_TABLE_SHAPE(2, 0, 5),
	[LGM_GSWIP_TABLE_FLOW] = LGM_GSWIP_PCE_TABLE_SHAPE(34, 0, 31),
	[0x10] = LGM_GSWIP_PCE_TABLE_SHAPE(0, 0, 11),
	[LGM_GSWIP_TABLE_QUEUE_MAP] = LGM_GSWIP_PCE_TABLE_SHAPE(0, 0, 1),
	[LGM_GSWIP_TABLE_CTP_INGRESS] = LGM_GSWIP_PCE_TABLE_SHAPE(0, 0, 9),
	[LGM_GSWIP_TABLE_CTP_EGRESS] = LGM_GSWIP_PCE_TABLE_SHAPE(0, 0, 7),
	[LGM_GSWIP_TABLE_BRIDGE_PORT_INGRESS] =
		LGM_GSWIP_PCE_TABLE_SHAPE(0, 0, 27),
	[LGM_GSWIP_TABLE_BRIDGE_PORT_EGRESS] =
		LGM_GSWIP_PCE_TABLE_SHAPE(0, 0, 14),
	[0x16] = LGM_GSWIP_PCE_TABLE_SHAPE(3, 1, 0),
	[0x17] = LGM_GSWIP_PCE_TABLE_SHAPE(3, 1, 0),
	[0x18] = LGM_GSWIP_PCE_TABLE_SHAPE(1, 1, 0),
	[LGM_GSWIP_TABLE_BRIDGE] = LGM_GSWIP_PCE_TABLE_SHAPE(0, 0, 10),
	[0x1a] = LGM_GSWIP_PCE_TABLE_SHAPE(0, 0, 1),
	[0x1b] = LGM_GSWIP_PCE_TABLE_SHAPE(0, 0, 1),
	[0x1c] = LGM_GSWIP_PCE_TABLE_SHAPE(0, 0, 1),
	[0x1d] = LGM_GSWIP_PCE_TABLE_SHAPE(1, 1, 0),
	[LGM_GSWIP_TABLE_EXTENDED_VLAN] = LGM_GSWIP_PCE_TABLE_SHAPE(4, 0, 6),
	[LGM_GSWIP_TABLE_PMAPPER] = LGM_GSWIP_PCE_TABLE_SHAPE(0, 0, 1),
};

static const u32 lgm_gswip_pmac_reg_base[LGM_GSWIP_NUM_PMACS] = {
	0x000, 0x080, 0x200,
};

static const int lgm_gswip_phy_stat_speeds[] = {
	SPEED_10, SPEED_100, SPEED_1000, SPEED_10000, SPEED_2500, SPEED_5000,
};

static struct lgm_gswip_priv *lgm_gswip_priv_get(struct dsa_switch *ds)
{
	struct gswip_priv *gswip = ds->priv;

	return container_of(gswip, struct lgm_gswip_priv, gswip);
}

static bool lgm_gswip_port_is_qxgmii(int port)
{
	return port >= LGM_GSWIP_FIRST_QXGMII_PORT &&
	       port <= LGM_GSWIP_LAST_QXGMII_PORT;
}

static int lgm_gswip_xgmac_wait(struct lgm_gswip_priv *priv, int port)
{
	u32 ctrl;

	return regmap_read_poll_timeout(priv->adaption,
					LGM_GSWIP_XGMAC_CTRL(port), ctrl,
					!(ctrl & LGM_GSWIP_XGMAC_CTRL_BUSY),
					LGM_GSWIP_XGMAC_ACCESS_SLEEP_US,
					LGM_GSWIP_XGMAC_ACCESS_TIMEOUT_US);
}

static int lgm_gswip_xgmac_read(struct lgm_gswip_priv *priv, int port, u32 reg,
				u32 *val)
{
	u32 low, high;
	int ret;

	lockdep_assert_held(&priv->xgmac_lock);

	ret = regmap_write(priv->adaption, LGM_GSWIP_XGMAC_CTRL(port),
			   LGM_GSWIP_XGMAC_CTRL_BUSY |
			   FIELD_PREP(LGM_GSWIP_XGMAC_CTRL_ADDR, reg));
	if (ret)
		return ret;

	ret = lgm_gswip_xgmac_wait(priv, port);
	if (ret)
		return ret;

	ret = regmap_read(priv->adaption, LGM_GSWIP_XGMAC_DATA1(port), &high);
	if (ret)
		return ret;

	ret = regmap_read(priv->adaption, LGM_GSWIP_XGMAC_DATA0(port), &low);
	if (ret)
		return ret;

	*val = lower_16_bits(high) << 16 | lower_16_bits(low);

	return 0;
}

static int lgm_gswip_xgmac_write(struct lgm_gswip_priv *priv, int port,
				 u32 reg, u32 val)
{
	int ret;

	lockdep_assert_held(&priv->xgmac_lock);

	ret = regmap_write(priv->adaption, LGM_GSWIP_XGMAC_DATA1(port),
			   upper_16_bits(val));
	if (ret)
		return ret;

	ret = regmap_write(priv->adaption, LGM_GSWIP_XGMAC_DATA0(port),
			   lower_16_bits(val));
	if (ret)
		return ret;

	ret = regmap_write(priv->adaption, LGM_GSWIP_XGMAC_CTRL(port),
			   LGM_GSWIP_XGMAC_CTRL_BUSY |
			   LGM_GSWIP_XGMAC_CTRL_WRITE |
			   FIELD_PREP(LGM_GSWIP_XGMAC_CTRL_ADDR, reg));
	if (ret)
		return ret;

	return lgm_gswip_xgmac_wait(priv, port);
}

static int lgm_gswip_xgmac_modify(struct lgm_gswip_priv *priv, int port,
				  u32 reg, u32 mask, u32 set)
{
	u32 val;
	int ret;

	ret = lgm_gswip_xgmac_read(priv, port, reg, &val);
	if (ret)
		return ret;

	return lgm_gswip_xgmac_write(priv, port, reg, (val & ~mask) | set);
}

static int lgm_gswip_mdio_wait(struct lgm_gswip_priv *priv, u32 *sccdr)
{
	int ret, err;

	ret = read_poll_timeout(lgm_gswip_xgmac_read, err,
				err || !(*sccdr & LGM_XGMAC_MDIO_SCCDR_BUSY),
				LGM_GSWIP_MDIO_SLEEP_US,
				LGM_GSWIP_MDIO_TIMEOUT_US, false, priv,
				LGM_GSWIP_MDIO_MAC_PORT, LGM_XGMAC_MDIO_SCCDR,
				sccdr);

	return ret ?: err;
}

static int lgm_gswip_mdio_clause_select(struct lgm_gswip_priv *priv, int addr,
					bool clause22)
{
	u32 clause22_ports, selected;
	int ret;

	ret = lgm_gswip_xgmac_read(priv, LGM_GSWIP_MDIO_MAC_PORT,
				   LGM_XGMAC_MDIO_C22P, &clause22_ports);
	if (ret)
		return ret;

	selected = clause22_ports & ~BIT(addr);
	if (clause22)
		selected |= BIT(addr);

	if (selected == clause22_ports)
		return 0;

	return lgm_gswip_xgmac_write(priv, LGM_GSWIP_MDIO_MAC_PORT,
				     LGM_XGMAC_MDIO_C22P, selected);
}

static int lgm_gswip_mdio_access(struct lgm_gswip_priv *priv, int addr,
				 bool clause22, u32 reg_addr, u32 cmd, u16 val)
{
	u32 sccdr;
	int ret;

	mutex_lock(&priv->xgmac_lock);

	ret = lgm_gswip_mdio_clause_select(priv, addr, clause22);
	if (ret)
		goto unlock;

	ret = lgm_gswip_mdio_wait(priv, &sccdr);
	if (ret)
		goto unlock;

	ret = lgm_gswip_xgmac_write(priv, LGM_GSWIP_MDIO_MAC_PORT,
				    LGM_XGMAC_MDIO_SCAR,
				    FIELD_PREP(LGM_XGMAC_MDIO_SCAR_PHYAD,
					       addr) | reg_addr);
	if (ret)
		goto unlock;

	sccdr &= ~(LGM_XGMAC_MDIO_SCCDR_SADDR | LGM_XGMAC_MDIO_SCCDR_CMD |
		   LGM_XGMAC_MDIO_SCCDR_DATA);
	sccdr |= LGM_XGMAC_MDIO_SCCDR_BUSY |
		 FIELD_PREP(LGM_XGMAC_MDIO_SCCDR_CMD, cmd) |
		 FIELD_PREP(LGM_XGMAC_MDIO_SCCDR_DATA, val);

	ret = lgm_gswip_xgmac_write(priv, LGM_GSWIP_MDIO_MAC_PORT,
				    LGM_XGMAC_MDIO_SCCDR, sccdr);
	if (ret)
		goto unlock;

	ret = lgm_gswip_mdio_wait(priv, &sccdr);
	if (ret)
		goto unlock;

	ret = FIELD_GET(LGM_XGMAC_MDIO_SCCDR_DATA, sccdr);

unlock:
	mutex_unlock(&priv->xgmac_lock);

	return ret;
}

static int lgm_gswip_mdio_read(struct mii_bus *bus, int addr, int regnum)
{
	return lgm_gswip_mdio_access(bus->priv, addr, true,
				     FIELD_PREP(LGM_XGMAC_MDIO_SCAR_REGAD,
						regnum),
				     LGM_XGMAC_MDIO_SCCDR_CMD_READ, 0);
}

static int lgm_gswip_mdio_write(struct mii_bus *bus, int addr, int regnum,
				u16 val)
{
	int ret;

	ret = lgm_gswip_mdio_access(bus->priv, addr, true,
				    FIELD_PREP(LGM_XGMAC_MDIO_SCAR_REGAD,
					       regnum),
				    LGM_XGMAC_MDIO_SCCDR_CMD_WRITE, val);

	return ret < 0 ? ret : 0;
}

static int lgm_gswip_mdio_read_c45(struct mii_bus *bus, int addr, int devad,
				   int regnum)
{
	return lgm_gswip_mdio_access(bus->priv, addr, false,
				     FIELD_PREP(LGM_XGMAC_MDIO_SCAR_DEVAD,
						devad) |
				     FIELD_PREP(LGM_XGMAC_MDIO_SCAR_REGAD,
						regnum),
				     LGM_XGMAC_MDIO_SCCDR_CMD_READ, 0);
}

static int lgm_gswip_mdio_write_c45(struct mii_bus *bus, int addr, int devad,
				    int regnum, u16 val)
{
	int ret;

	ret = lgm_gswip_mdio_access(bus->priv, addr, false,
				    FIELD_PREP(LGM_XGMAC_MDIO_SCAR_DEVAD,
					       devad) |
				    FIELD_PREP(LGM_XGMAC_MDIO_SCAR_REGAD,
					       regnum),
				    LGM_XGMAC_MDIO_SCCDR_CMD_WRITE, val);

	return ret < 0 ? ret : 0;
}

static int lgm_gswip_mdio_register(struct lgm_gswip_priv *priv)
{
	struct device *dev = priv->gswip.dev;
	struct mii_bus *bus;

	struct device_node *np __free(device_node) =
		of_get_available_child_by_name(dev->of_node, "mdio");
	if (!np)
		return 0;

	bus = devm_mdiobus_alloc(dev);
	if (!bus)
		return -ENOMEM;

	bus->priv = priv;
	bus->name = "MaxLinear LGM GSWIP MDIO";
	bus->parent = dev;
	bus->read = lgm_gswip_mdio_read;
	bus->write = lgm_gswip_mdio_write;
	bus->read_c45 = lgm_gswip_mdio_read_c45;
	bus->write_c45 = lgm_gswip_mdio_write_c45;
	snprintf(bus->id, MII_BUS_ID_SIZE, "%s-mii", dev_name(dev));

	return devm_of_mdiobus_register(dev, bus, np);
}

static struct lgm_gswip_pcs *lgm_gswip_pcs_get(struct phylink_pcs *pcs)
{
	return container_of(pcs, struct lgm_gswip_pcs, pcs);
}

static unsigned int lgm_gswip_pcs_inband_caps(struct phylink_pcs *pcs,
					      phy_interface_t interface)
{
	return LINK_INBAND_ENABLE;
}

static void lgm_gswip_pcs_get_state(struct phylink_pcs *pcs,
				    unsigned int neg_mode,
				    struct phylink_link_state *state)
{
	struct lgm_gswip_pcs *port_pcs = lgm_gswip_pcs_get(pcs);
	u32 stat, speed;

	state->link = false;

	if (regmap_read(port_pcs->priv->adaption,
			LGM_GSWIP_PHY_STAT(port_pcs->port), &stat))
		return;

	if (!(stat & LGM_GSWIP_PHY_STAT_LINK))
		return;

	speed = FIELD_GET(LGM_GSWIP_PHY_STAT_SPEED_MSB, stat) << 2 |
		FIELD_GET(LGM_GSWIP_PHY_STAT_SPEED_LSB, stat);
	if (speed >= ARRAY_SIZE(lgm_gswip_phy_stat_speeds))
		return;

	state->link = true;
	state->an_complete = true;
	state->speed = lgm_gswip_phy_stat_speeds[speed];
	state->duplex = stat & LGM_GSWIP_PHY_STAT_FULL_DUPLEX ?
			DUPLEX_FULL : DUPLEX_HALF;

	if (stat & LGM_GSWIP_PHY_STAT_TX_PAUSE)
		state->pause |= MLO_PAUSE_TX;
	if (stat & LGM_GSWIP_PHY_STAT_RX_PAUSE)
		state->pause |= MLO_PAUSE_RX;
}

static int lgm_gswip_pcs_config(struct phylink_pcs *pcs, unsigned int neg_mode,
				phy_interface_t interface,
				const unsigned long *advertising,
				bool permit_pause_to_mac)
{
	return 0;
}

static const struct phylink_pcs_ops lgm_gswip_pcs_ops = {
	.pcs_inband_caps = lgm_gswip_pcs_inband_caps,
	.pcs_get_state = lgm_gswip_pcs_get_state,
	.pcs_config = lgm_gswip_pcs_config,
};

static void lgm_gswip_pcs_init(struct lgm_gswip_priv *priv)
{
	struct lgm_gswip_pcs *port_pcs;
	int port;

	for (port = LGM_GSWIP_FIRST_QXGMII_PORT;
	     port <= LGM_GSWIP_LAST_QXGMII_PORT; port++) {
		port_pcs = &priv->pcs[port];
		port_pcs->priv = priv;
		port_pcs->port = port;
		port_pcs->pcs.ops = &lgm_gswip_pcs_ops;
		port_pcs->pcs.poll = true;
		__set_bit(PHY_INTERFACE_MODE_10G_QXGMII,
			  port_pcs->pcs.supported_interfaces);
	}
}

static struct phylink_pcs *
lgm_gswip_phylink_mac_select_pcs(struct phylink_config *config,
				 phy_interface_t interface)
{
	struct dsa_port *dp = dsa_phylink_to_port(config);
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(dp->ds);

	if (priv->ext_pcs[dp->index])
		return priv->ext_pcs[dp->index];

	if (interface != PHY_INTERFACE_MODE_10G_QXGMII ||
	    !lgm_gswip_port_is_qxgmii(dp->index))
		return NULL;

	return &priv->pcs[dp->index].pcs;
}

static bool lgm_gswip_port_has_mac(u32 port)
{
	return port >= LGM_GSWIP_FIRST_MAC_PORT &&
	       port <= LGM_GSWIP_LAST_MAC_PORT;
}

static int lgm_gswip_ext_pcs_get(struct lgm_gswip_priv *priv)
{
	struct device *dev = priv->gswip.dev;
	struct phylink_pcs *pcs;
	u32 port;

	struct device_node *ports __free(device_node) =
		of_get_child_by_name(dev->of_node, "ethernet-ports");
	if (!ports)
		return 0;

	for_each_available_child_of_node_scoped(ports, np) {
		struct device_node *pcs_np __free(device_node) =
			of_parse_phandle(np, "pcs-handle", 0);

		if (!pcs_np)
			continue;

		if (of_property_read_u32(np, "reg", &port) ||
		    !lgm_gswip_port_has_mac(port) ||
		    lgm_gswip_port_is_qxgmii(port))
			return dev_err_probe(dev, -EINVAL,
					     "no external PCS on %pOF\n", np);

		pcs = lgm_xpcs_pcs_get(dev, pcs_np);
		if (IS_ERR(pcs))
			return dev_err_probe(dev, PTR_ERR(pcs),
					     "failed to get the PCS of port %u\n",
					     port);

		priv->ext_pcs[port] = pcs;
	}

	return 0;
}

static int lgm_gswip_xgmac_tx_set(struct lgm_gswip_priv *priv, int port,
				  bool enable)
{
	int ret;

	mutex_lock(&priv->xgmac_lock);

	ret = lgm_gswip_xgmac_modify(priv, port, LGM_XGMAC_MAC_TX_CFG,
				     LGM_XGMAC_TX_CFG_TE,
				     enable ? LGM_XGMAC_TX_CFG_TE : 0);

	mutex_unlock(&priv->xgmac_lock);

	return ret;
}

static int lgm_gswip_xgmac_rx_set(struct lgm_gswip_priv *priv, int port,
				  bool enable)
{
	int ret;

	mutex_lock(&priv->xgmac_lock);

	ret = lgm_gswip_xgmac_modify(priv, port, LGM_XGMAC_MAC_RX_CFG,
				     LGM_XGMAC_RX_CFG_RE,
				     enable ? LGM_XGMAC_RX_CFG_RE : 0);

	mutex_unlock(&priv->xgmac_lock);

	return ret;
}

static void lgm_gswip_ext_mac_rx_enable(struct work_struct *work)
{
	struct lgm_gswip_ext_mac *mac = container_of(work,
						     struct lgm_gswip_ext_mac,
						     rx_enable.work);

	if (lgm_gswip_xgmac_rx_set(mac->priv, mac->port, true))
		dev_err(mac->priv->gswip.dev,
			"failed to start the receiver of port %d\n", mac->port);
}

static int lgm_gswip_ext_xgmac_init(struct lgm_gswip_priv *priv, int port)
{
	int ret;

	mutex_lock(&priv->xgmac_lock);

	ret = lgm_gswip_xgmac_modify(priv, port, LGM_XGMAC_MAC_RX_CFG,
				     LGM_XGMAC_RX_CFG_JE | LGM_XGMAC_RX_CFG_WD |
				     LGM_XGMAC_RX_CFG_GPSLCE, 0);
	if (ret)
		goto unlock;

	ret = lgm_gswip_xgmac_modify(priv, port, LGM_XGMAC_MAC_TX_CFG,
				     LGM_XGMAC_TX_CFG_JD, 0);
	if (ret)
		goto unlock;

	ret = lgm_gswip_xgmac_modify(priv, port, LGM_XGMAC_MAC_EXTCFG,
				     LGM_XGMAC_EXTCFG_SBDIOEN,
				     LGM_XGMAC_EXTCFG_SBDIOEN);
	if (ret)
		goto unlock;

	ret = lgm_gswip_xgmac_modify(priv, port, LGM_XGMAC_MAC_PKT_FILTER,
				     LGM_XGMAC_PKT_FILTER_RA,
				     LGM_XGMAC_PKT_FILTER_RA);
	if (ret)
		goto unlock;

	ret = lgm_gswip_xgmac_modify(priv, port, LGM_XGMAC_MTL_Q_TQOMR,
				     LGM_XGMAC_TQOMR_TSF, LGM_XGMAC_TQOMR_TSF);
	if (ret)
		goto unlock;

	ret = lgm_gswip_xgmac_modify(priv, port, LGM_XGMAC_MAC_LPI_CSR,
				     LGM_XGMAC_LPI_CSR_LPIATE |
				     LGM_XGMAC_LPI_CSR_LPITXA,
				     LGM_XGMAC_LPI_CSR_LPIATE |
				     LGM_XGMAC_LPI_CSR_LPITXA);

unlock:
	mutex_unlock(&priv->xgmac_lock);

	return ret;
}

static int lgm_gswip_ext_mac_init(struct lgm_gswip_priv *priv, int port)
{
	int ret;

	ret = regmap_update_bits(priv->adaption,
				 LGM_GSWIP_MAC_REG(port, LGM_GSWIP_MAC_MTU_CFG),
				 LGM_GSWIP_MAC_MTU_CFG_LEN,
				 FIELD_PREP(LGM_GSWIP_MAC_MTU_CFG_LEN,
					    LGM_GSWIP_MAX_FRAME_LEN));
	if (ret)
		return ret;

	ret = regmap_update_bits(priv->adaption,
				 LGM_GSWIP_MAC_REG(port, LGM_GSWIP_MAC_ANEG_EEE),
				 LGM_GSWIP_ANEG_EEE_CAPABLE,
				 FIELD_PREP(LGM_GSWIP_ANEG_EEE_CAPABLE,
					    LGM_GSWIP_ANEG_EEE_OFF));
	if (ret)
		return ret;

	ret = regmap_update_bits(priv->adaption,
				 LGM_GSWIP_MAC_REG(port, LGM_GSWIP_MAC_PHY_MODE),
				 LGM_GSWIP_PHY_MODE_LINK,
				 FIELD_PREP(LGM_GSWIP_PHY_MODE_LINK,
					    LGM_GSWIP_PHY_MODE_LINK_DOWN));
	if (ret)
		return ret;

	ret = lgm_gswip_ext_xgmac_init(priv, port);
	if (ret)
		return ret;

	priv->ext_mac[port].priv = priv;
	priv->ext_mac[port].port = port;
	INIT_DELAYED_WORK(&priv->ext_mac[port].rx_enable,
			  lgm_gswip_ext_mac_rx_enable);

	ret = lgm_gswip_xgmac_rx_set(priv, port, false);
	if (ret)
		return ret;

	return lgm_gswip_xgmac_tx_set(priv, port, true);
}

static void lgm_gswip_phylink_mac_config(struct phylink_config *config,
					 unsigned int mode,
					 const struct phylink_link_state *state)
{
	struct dsa_port *dp = dsa_phylink_to_port(config);
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(dp->ds);
	u32 if_cfg = LGM_GSWIP_MAC_IF_CFG_MAC_EN | LGM_GSWIP_MAC_IF_CFG_FE |
		     LGM_GSWIP_MAC_IF_CFG_1G;

	if (!priv->ext_pcs[dp->index])
		return;

	if (state->interface == PHY_INTERFACE_MODE_USXGMII)
		if_cfg |= LGM_GSWIP_MAC_IF_CFG_2G5;

	if (regmap_update_bits(priv->adaption,
			       LGM_GSWIP_MAC_REG(dp->index,
						 LGM_GSWIP_MAC_IF_CFG),
			       LGM_GSWIP_MAC_IF_CFG_MAC_EN |
			       LGM_GSWIP_MAC_IF_CFG_FE |
			       LGM_GSWIP_MAC_IF_CFG_1G |
			       LGM_GSWIP_MAC_IF_CFG_2G5, if_cfg))
		dev_err(dp->ds->dev, "failed to configure the MAC of port %d\n",
			dp->index);
}

static int lgm_gswip_mac_speed_get(int speed, phy_interface_t interface,
				   u32 *phy_mode_speed, u32 *xgmac_speed)
{
	switch (speed) {
	case SPEED_10000:
		*phy_mode_speed = LGM_GSWIP_PHY_MODE_SPEED_10000;
		*xgmac_speed = LGM_XGMAC_SPEED_10000;
		return 0;
	case SPEED_5000:
		*phy_mode_speed = LGM_GSWIP_PHY_MODE_SPEED_5000;
		*xgmac_speed = LGM_XGMAC_SPEED_5000;
		return 0;
	case SPEED_2500:
		*phy_mode_speed = LGM_GSWIP_PHY_MODE_SPEED_2500;
		*xgmac_speed = interface == PHY_INTERFACE_MODE_USXGMII ?
			       LGM_XGMAC_SPEED_2500_XGMII :
			       LGM_XGMAC_SPEED_2500_GMII;
		return 0;
	case SPEED_1000:
		*phy_mode_speed = LGM_GSWIP_PHY_MODE_SPEED_1000;
		break;
	case SPEED_100:
		*phy_mode_speed = LGM_GSWIP_PHY_MODE_SPEED_100;
		break;
	case SPEED_10:
		*phy_mode_speed = LGM_GSWIP_PHY_MODE_SPEED_10;
		break;
	default:
		return -EINVAL;
	}

	*xgmac_speed = LGM_XGMAC_SPEED_GMII;

	return 0;
}

static int lgm_gswip_xgmac_speed_set(struct lgm_gswip_priv *priv, int port,
				     u32 speed)
{
	u32 val;
	int ret;

	lockdep_assert_held(&priv->xgmac_lock);

	ret = lgm_gswip_xgmac_read(priv, port, LGM_XGMAC_MAC_TX_CFG, &val);
	if (ret)
		return ret;

	if (FIELD_GET(LGM_XGMAC_TX_CFG_SPEED, val) == speed)
		return 0;

	val &= ~(LGM_XGMAC_TX_CFG_SPEED | LGM_XGMAC_TX_CFG_TE);
	val |= FIELD_PREP(LGM_XGMAC_TX_CFG_SPEED, speed);

	ret = lgm_gswip_xgmac_write(priv, port, LGM_XGMAC_MAC_TX_CFG, val);
	if (ret)
		return ret;

	return lgm_gswip_xgmac_write(priv, port, LGM_XGMAC_MAC_TX_CFG,
				     val | LGM_XGMAC_TX_CFG_TE);
}

static int lgm_gswip_mac_pause_set(struct lgm_gswip_priv *priv, int port,
				   bool tx_pause, bool rx_pause)
{
	u32 phy_mode;
	int ret;

	phy_mode = FIELD_PREP(LGM_GSWIP_PHY_MODE_TX_PAUSE,
			      tx_pause ? LGM_GSWIP_PHY_MODE_PAUSE_ON :
					 LGM_GSWIP_PHY_MODE_PAUSE_OFF) |
		   FIELD_PREP(LGM_GSWIP_PHY_MODE_RX_PAUSE,
			      rx_pause ? LGM_GSWIP_PHY_MODE_PAUSE_ON :
					 LGM_GSWIP_PHY_MODE_PAUSE_OFF);

	mutex_lock(&priv->xgmac_lock);

	ret = lgm_gswip_xgmac_modify(priv, port, LGM_XGMAC_MAC_TX_FCR,
				     LGM_XGMAC_TX_FCR_PT |
				     LGM_XGMAC_TX_FCR_TFE,
				     tx_pause ? LGM_XGMAC_TX_FCR_PT |
						LGM_XGMAC_TX_FCR_TFE : 0);
	if (!ret)
		ret = lgm_gswip_xgmac_modify(priv, port, LGM_XGMAC_MAC_RX_FCR,
					     LGM_XGMAC_RX_FCR_RFE,
					     rx_pause ? LGM_XGMAC_RX_FCR_RFE : 0);

	mutex_unlock(&priv->xgmac_lock);

	if (ret)
		return ret;

	return regmap_update_bits(priv->adaption,
				  LGM_GSWIP_MAC_REG(port, LGM_GSWIP_MAC_PHY_MODE),
				  LGM_GSWIP_PHY_MODE_TX_PAUSE |
				  LGM_GSWIP_PHY_MODE_RX_PAUSE, phy_mode);
}

static int lgm_gswip_ext_mac_link_up(struct lgm_gswip_priv *priv, int port,
				     phy_interface_t interface, int speed,
				     int duplex, bool tx_pause, bool rx_pause)
{
	u32 phy_mode_speed, xgmac_speed, phy_mode;
	int ret;

	ret = lgm_gswip_mac_speed_get(speed, interface, &phy_mode_speed,
				      &xgmac_speed);
	if (ret)
		return ret;

	phy_mode = FIELD_PREP(LGM_GSWIP_PHY_MODE_SPEED_MSB,
			      phy_mode_speed >> 2) |
		   FIELD_PREP(LGM_GSWIP_PHY_MODE_SPEED_LSB, phy_mode_speed) |
		   FIELD_PREP(LGM_GSWIP_PHY_MODE_DUPLEX,
			      duplex == DUPLEX_FULL ?
			      LGM_GSWIP_PHY_MODE_DUPLEX_FULL :
			      LGM_GSWIP_PHY_MODE_DUPLEX_HALF);

	mutex_lock(&priv->xgmac_lock);
	ret = lgm_gswip_xgmac_speed_set(priv, port, xgmac_speed);
	mutex_unlock(&priv->xgmac_lock);
	if (ret)
		return ret;

	ret = lgm_gswip_mac_pause_set(priv, port, tx_pause, rx_pause);
	if (ret)
		return ret;

	ret = regmap_update_bits(priv->adaption,
				 LGM_GSWIP_MAC_REG(port, LGM_GSWIP_MAC_PHY_MODE),
				 LGM_GSWIP_PHY_MODE_SPEED_MSB |
				 LGM_GSWIP_PHY_MODE_SPEED_LSB |
				 LGM_GSWIP_PHY_MODE_DUPLEX, phy_mode);
	if (ret)
		return ret;

	ret = regmap_update_bits(priv->adaption,
				 LGM_GSWIP_MAC_REG(port, LGM_GSWIP_MAC_PHY_MODE),
				 LGM_GSWIP_PHY_MODE_LINK,
				 FIELD_PREP(LGM_GSWIP_PHY_MODE_LINK,
					    LGM_GSWIP_PHY_MODE_LINK_UP));
	if (ret)
		return ret;

	schedule_delayed_work(&priv->ext_mac[port].rx_enable,
			      msecs_to_jiffies(LGM_GSWIP_EXT_MAC_RX_DELAY_MS));

	return 0;
}

static int lgm_gswip_ext_mac_link_down(struct lgm_gswip_priv *priv, int port)
{
	int ret;

	cancel_delayed_work_sync(&priv->ext_mac[port].rx_enable);

	ret = lgm_gswip_xgmac_rx_set(priv, port, false);
	if (ret)
		return ret;

	return regmap_update_bits(priv->adaption,
				  LGM_GSWIP_MAC_REG(port, LGM_GSWIP_MAC_PHY_MODE),
				  LGM_GSWIP_PHY_MODE_LINK,
				  FIELD_PREP(LGM_GSWIP_PHY_MODE_LINK,
					     LGM_GSWIP_PHY_MODE_LINK_DOWN));
}

static void lgm_gswip_phylink_mac_link_down(struct phylink_config *config,
					    unsigned int mode,
					    phy_interface_t interface)
{
	struct dsa_port *dp = dsa_phylink_to_port(config);
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(dp->ds);

	if (!priv->ext_pcs[dp->index])
		return;

	if (lgm_gswip_ext_mac_link_down(priv, dp->index))
		dev_err(dp->ds->dev, "failed to stop the MAC of port %d\n",
			dp->index);
}

static void lgm_gswip_phylink_mac_link_up(struct phylink_config *config,
					  struct phy_device *phydev,
					  unsigned int mode,
					  phy_interface_t interface, int speed,
					  int duplex, bool tx_pause,
					  bool rx_pause)
{
	struct dsa_port *dp = dsa_phylink_to_port(config);
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(dp->ds);
	int ret;

	if (priv->ext_pcs[dp->index])
		ret = lgm_gswip_ext_mac_link_up(priv, dp->index, interface,
						speed, duplex, tx_pause,
						rx_pause);
	else if (lgm_gswip_port_is_qxgmii(dp->index))
		ret = lgm_gswip_mac_pause_set(priv, dp->index, tx_pause,
					      rx_pause);
	else
		return;

	if (ret)
		dev_err(dp->ds->dev, "failed to start the MAC of port %d\n",
			dp->index);
}

static const struct phylink_mac_ops lgm_gswip_phylink_mac_ops = {
	.mac_select_pcs = lgm_gswip_phylink_mac_select_pcs,
	.mac_config = lgm_gswip_phylink_mac_config,
	.mac_link_down = lgm_gswip_phylink_mac_link_down,
	.mac_link_up = lgm_gswip_phylink_mac_link_up,
};

static enum dsa_tag_protocol
lgm_gswip_get_tag_protocol(struct dsa_switch *ds, int port,
			   enum dsa_tag_protocol mprot)
{
	struct gswip_priv *gswip = ds->priv;

	return gswip->hw_info->tag_protocol;
}

static int lgm_gswip_core_enable(struct lgm_gswip_priv *priv, bool enable)
{
	return regmap_assign_bits(priv->adaption, LGM_GSWIP_ADAPTION_CFG,
				  LGM_GSWIP_ADAPTION_CFG_CORE_SE, enable);
}

static int lgm_gswip_pmac_table_wait(struct lgm_gswip_priv *priv, u32 base)
{
	u32 ctrl;

	return regmap_read_poll_timeout(priv->gswip.gswip,
					LGM_GSWIP_PMAC_TBL_CTRL(base), ctrl,
					!(ctrl & LGM_GSWIP_PMAC_TBL_CTRL_BAS),
					LGM_GSWIP_PMAC_TBL_SLEEP_US,
					LGM_GSWIP_PMAC_TBL_TIMEOUT_US);
}

static int lgm_gswip_pmac_table_write(struct lgm_gswip_priv *priv,
				      unsigned int pmac, unsigned int table,
				      unsigned int index, const u16 *val)
{
	u32 base = lgm_gswip_pmac_reg_base[pmac];
	struct regmap *core = priv->gswip.gswip;
	unsigned int i;
	int ret;

	mutex_lock(&priv->pmac_table_lock);

	ret = lgm_gswip_pmac_table_wait(priv, base);
	if (ret)
		goto unlock;

	ret = regmap_write(core, LGM_GSWIP_PMAC_TBL_ADDR(base), index);
	if (ret)
		goto unlock;

	ret = regmap_write_bits(core, LGM_GSWIP_PMAC_TBL_CTRL(base),
				LGM_GSWIP_PMAC_TBL_CTRL_ADDR |
				LGM_GSWIP_PMAC_TBL_CTRL_OPMOD,
				FIELD_PREP(LGM_GSWIP_PMAC_TBL_CTRL_ADDR,
					   table) |
				LGM_GSWIP_PMAC_TBL_CTRL_OPMOD);
	if (ret)
		goto unlock;

	for (i = 0; i < LGM_GSWIP_PMAC_TBL_VAL_WORDS; i++) {
		ret = regmap_write(core, LGM_GSWIP_PMAC_TBL_VAL(base, i),
				   val[i]);
		if (ret)
			goto unlock;
	}

	ret = regmap_write_bits(core, LGM_GSWIP_PMAC_TBL_CTRL(base),
				LGM_GSWIP_PMAC_TBL_CTRL_BAS,
				LGM_GSWIP_PMAC_TBL_CTRL_BAS);
	if (ret)
		goto unlock;

	ret = lgm_gswip_pmac_table_wait(priv, base);

unlock:
	mutex_unlock(&priv->pmac_table_lock);

	return ret;
}

static int lgm_gswip_bm_table_wait(struct lgm_gswip_priv *priv)
{
	u32 ctrl;

	return regmap_read_poll_timeout(priv->gswip.gswip, GSWIP_BM_RAM_CTRL,
					ctrl, !(ctrl & GSWIP_BM_RAM_CTRL_BAS),
					LGM_GSWIP_BM_TBL_SLEEP_US,
					LGM_GSWIP_BM_TBL_TIMEOUT_US);
}

static int lgm_gswip_bm_table_read(struct lgm_gswip_priv *priv,
				   unsigned int table, unsigned int addr,
				   u32 *val, unsigned int num_val)
{
	u32 ctrl = table | GSWIP_BM_RAM_CTRL_BAS;
	struct regmap *core = priv->gswip.gswip;
	unsigned int i;
	u32 low, high;
	int ret;

	if (num_val > 1)
		ctrl |= LGM_GSWIP_BM_RAM_CTRL_WIDE;

	mutex_lock(&priv->bm_table_lock);

	ret = lgm_gswip_bm_table_wait(priv);
	if (ret)
		goto unlock;

	ret = regmap_write(core, GSWIP_BM_RAM_ADDR, addr);
	if (ret)
		goto unlock;

	ret = regmap_write(core, GSWIP_BM_RAM_CTRL, ctrl);
	if (ret)
		goto unlock;

	ret = lgm_gswip_bm_table_wait(priv);
	if (ret)
		goto unlock;

	for (i = 0; i < num_val; i++) {
		ret = regmap_read(core, GSWIP_BM_RAM_VAL(2 * i), &low);
		if (ret)
			goto unlock;

		ret = regmap_read(core, GSWIP_BM_RAM_VAL(2 * i + 1), &high);
		if (ret)
			goto unlock;

		val[i] = lower_16_bits(high) << 16 | lower_16_bits(low);
	}

unlock:
	mutex_unlock(&priv->bm_table_lock);

	return ret;
}

static int lgm_gswip_bm_table_write(struct lgm_gswip_priv *priv,
				    unsigned int table, unsigned int addr,
				    const u16 *vals, unsigned int count)
{
	struct regmap *core = priv->gswip.gswip;
	unsigned int i;
	int ret;

	mutex_lock(&priv->bm_table_lock);

	ret = lgm_gswip_bm_table_wait(priv);
	if (ret)
		goto unlock;

	ret = regmap_write(core, GSWIP_BM_RAM_ADDR, addr);
	if (ret)
		goto unlock;

	ret = regmap_write(core, GSWIP_BM_RAM_CTRL,
			   table | GSWIP_BM_RAM_CTRL_OPMOD);
	if (ret)
		goto unlock;

	for (i = 0; i < count; i++) {
		ret = regmap_write(core, GSWIP_BM_RAM_VAL(i), vals[i]);
		if (ret)
			goto unlock;
	}

	ret = regmap_write(core, GSWIP_BM_RAM_CTRL,
			   table | GSWIP_BM_RAM_CTRL_OPMOD |
			   GSWIP_BM_RAM_CTRL_BAS);
	if (ret)
		goto unlock;

	ret = lgm_gswip_bm_table_wait(priv);

unlock:
	mutex_unlock(&priv->bm_table_lock);

	return ret;
}

static int lgm_gswip_port_open(struct lgm_gswip_priv *priv, int port)
{
	struct regmap *core = priv->gswip.gswip;
	int ret;

	ret = regmap_set_bits(core, GSWIP_FDMA_PCTRLp(port),
			      GSWIP_FDMA_PCTRL_EN);
	if (ret)
		return ret;

	return regmap_set_bits(core, GSWIP_SDMA_PCTRLp(port),
			       GSWIP_SDMA_PCTRL_EN);
}

static int lgm_gswip_port_close(struct lgm_gswip_priv *priv, int port)
{
	struct regmap *core = priv->gswip.gswip;
	int ret;

	ret = regmap_clear_bits(core, GSWIP_SDMA_PCTRLp(port),
				GSWIP_SDMA_PCTRL_EN);
	if (ret)
		return ret;

	return regmap_clear_bits(core, GSWIP_FDMA_PCTRLp(port),
				 GSWIP_FDMA_PCTRL_EN);
}

static unsigned int lgm_gswip_cpu_ctp(unsigned int subif)
{
	return LGM_GSWIP_CPU_CTP_FIRST + subif;
}

static unsigned int lgm_gswip_cpu_bridge_port(int port)
{
	return LGM_GSWIP_CPU_BRIDGE_PORT_FIRST + port;
}

static bool lgm_gswip_logical_port_is_user(struct dsa_switch *ds,
					   unsigned int port)
{
	return port < ds->num_ports && dsa_is_user_port(ds, port);
}

static int lgm_gswip_bridge_write(struct lgm_gswip_priv *priv,
				  unsigned int fid)
{
	struct gswip_pce_table_entry bridge = {
		.table = LGM_GSWIP_TABLE_BRIDGE,
		.index = fid,
	};

	bridge.val[0] = FIELD_PREP(LGM_GSWIP_BRIDGE_VAL0_LEARNING_LIMIT,
				   LGM_GSWIP_LEARNING_LIMIT_NONE);
	bridge.val[1] = FIELD_PREP(LGM_GSWIP_BRIDGE_VAL1_BROADCAST,
				   LGM_GSWIP_BRIDGE_FORWARD_FLOOD) |
			FIELD_PREP(LGM_GSWIP_BRIDGE_VAL1_UNKNOWN_UNICAST,
				   LGM_GSWIP_BRIDGE_FORWARD_FLOOD) |
			FIELD_PREP(LGM_GSWIP_BRIDGE_VAL1_UNKNOWN_MULTICAST,
				   LGM_GSWIP_BRIDGE_FORWARD_FLOOD) |
			FIELD_PREP(LGM_GSWIP_BRIDGE_VAL1_UNKNOWN_IP_MULTICAST,
				   LGM_GSWIP_BRIDGE_FORWARD_FLOOD);

	return gswip_pce_table_entry_write(&priv->gswip, &bridge);
}

static void lgm_gswip_port_map_words_set(u16 *words,
					 const unsigned long *bridge_ports)
{
	unsigned int bridge_port;

	for_each_set_bit(bridge_port, bridge_ports, LGM_GSWIP_NUM_BRIDGE_PORTS)
		words[bridge_port / BITS_PER_TYPE(u16)] |=
			BIT(bridge_port % BITS_PER_TYPE(u16));
}

static void lgm_gswip_port_map_words_get(const u16 *words,
					 unsigned long *bridge_ports)
{
	unsigned int bridge_port;

	bitmap_zero(bridge_ports, LGM_GSWIP_NUM_BRIDGE_PORTS);

	for (bridge_port = 0; bridge_port < LGM_GSWIP_NUM_BRIDGE_PORTS;
	     bridge_port++)
		if (words[bridge_port / BITS_PER_TYPE(u16)] &
		    BIT(bridge_port % BITS_PER_TYPE(u16)))
			__set_bit(bridge_port, bridge_ports);
}

static void lgm_gswip_bp_evlan_set(u16 *words,
				   const struct lgm_gswip_table_block *block)
{
	if (!block->count)
		return;

	words[0] = FIELD_PREP(LGM_GSWIP_BP_EVLAN_FIRST, block->first) |
		   LGM_GSWIP_BP_EVLAN_ENABLE;
	words[1] = FIELD_PREP(LGM_GSWIP_BP_EVLAN_LAST,
			      block->first + block->count - 1);
}

static void lgm_gswip_bp_filter_set(u16 *words,
				    const struct lgm_gswip_table_block *block,
				    bool discard_untagged)
{
	words[0] = FIELD_PREP(LGM_GSWIP_BP_FILTER_FIRST, block->first) |
		   LGM_GSWIP_BP_FILTER_DISCARD_UNMATCHED |
		   LGM_GSWIP_BP_FILTER_ENABLE;
	if (discard_untagged)
		words[0] |= LGM_GSWIP_BP_FILTER_DISCARD_UNTAGGED;

	words[1] = FIELD_PREP(LGM_GSWIP_BP_FILTER_LAST,
			      block->first + block->count - 1);
}

static void lgm_gswip_bridge_port_vlans_set(struct gswip_pce_table_entry *ingress,
					    struct gswip_pce_table_entry *egress,
					    const struct lgm_gswip_vlan_blocks *blocks)
{
	lgm_gswip_bp_evlan_set(&ingress->val[LGM_GSWIP_BP_EVLAN_VAL],
			       &blocks->ingress_evlan);
	lgm_gswip_bp_filter_set(&ingress->val[LGM_GSWIP_BP_INGRESS_FILTER_VAL],
				&blocks->filter, !blocks->pvid);
	ingress->val[LGM_GSWIP_BP_INGRESS_VID_KEY_VAL] =
		LGM_GSWIP_BP_INGRESS_VID_KEY_SA | LGM_GSWIP_BP_INGRESS_VID_KEY_DA;

	lgm_gswip_bp_evlan_set(&egress->val[LGM_GSWIP_BP_EVLAN_VAL],
			       &blocks->egress_evlan);
	lgm_gswip_bp_filter_set(&egress->val[LGM_GSWIP_BP_EGRESS_FILTER_VAL],
				&blocks->filter, false);
}

static u16 lgm_gswip_drop_meter_word(struct lgm_gswip_priv *priv)
{
	return LGM_GSWIP_BP_EGRESS_METER_ENABLE |
	       FIELD_PREP(LGM_GSWIP_BP_EGRESS_METER_ID, priv->drop_meter);
}

static int lgm_gswip_drop_meter_init(struct lgm_gswip_priv *priv)
{
	unsigned int num_meters = FIELD_GET(LGM_GSWIP_CAP_3_METERS,
					    priv->caps[3]);
	struct regmap *core = priv->gswip.gswip;
	unsigned int reg;
	int ret;

	if (!num_meters)
		return dev_err_probe(priv->gswip.dev, -ENODEV,
				     "the switch reports no meter\n");

	priv->drop_meter = min(num_meters - 1,
			       FIELD_MAX(LGM_GSWIP_BP_EGRESS_METER_ID));

	ret = regmap_write(core, LGM_GSWIP_TCM_INST_SEL, priv->drop_meter);
	if (ret)
		return ret;

	ret = regmap_write(core, LGM_GSWIP_TCM_CTRL, 0);
	if (ret)
		return ret;

	for (reg = LGM_GSWIP_TCM_CBS; reg <= LGM_GSWIP_TCM_PIR_EXP; reg++) {
		ret = regmap_write(core, reg, 0);
		if (ret)
			return ret;
	}

	return regmap_write(core, LGM_GSWIP_TCM_CTRL, LGM_GSWIP_TCM_CTRL_EN);
}

static int lgm_gswip_bridge_port_write(struct lgm_gswip_priv *priv,
				       unsigned int id,
				       const struct lgm_gswip_bridge_port *bp)
{
	struct gswip_pce_table_entry ingress = {
		.table = LGM_GSWIP_TABLE_BRIDGE_PORT_INGRESS,
		.index = id,
	};
	struct gswip_pce_table_entry egress = {
		.table = LGM_GSWIP_TABLE_BRIDGE_PORT_EGRESS,
		.index = id,
	};
	int ret;

	ingress.val[0] = FIELD_PREP(LGM_GSWIP_BP_VAL0_STATE, bp->state);
	if (!bp->learning)
		ingress.val[0] |= LGM_GSWIP_BP_INGRESS_VAL0_LEARNING_DISABLE;

	ingress.val[3] = FIELD_PREP(LGM_GSWIP_BP_INGRESS_VAL3_MARKING,
				    LGM_GSWIP_MARKING_INTERNAL);
	ingress.val[4] = FIELD_PREP(LGM_GSWIP_BP_INGRESS_VAL4_LEARNING_LIMIT,
				    bp->locked ? LGM_GSWIP_LEARNING_LIMIT_LOCKED :
						 LGM_GSWIP_LEARNING_LIMIT_NONE) |
			 FIELD_PREP(LGM_GSWIP_BP_INGRESS_VAL4_FID, bp->fid);

	lgm_gswip_port_map_words_set(&ingress.val[LGM_GSWIP_BP_INGRESS_PORT_MAP_VAL],
				     bp->members);

	egress.val[0] = FIELD_PREP(LGM_GSWIP_BP_VAL0_STATE, bp->state);
	egress.val[4] = FIELD_PREP(LGM_GSWIP_BP_EGRESS_VAL4_DEST_SUBIF,
				   bp->dest_subif) |
			FIELD_PREP(LGM_GSWIP_BP_EGRESS_VAL4_DEST_PORT,
				   bp->dest_port);

	if (bp->block_unknown_uc)
		egress.val[LGM_GSWIP_BP_EGRESS_UNKNOWN_UC_METER_VAL] =
			lgm_gswip_drop_meter_word(priv);

	if (bp->block_unknown_mc) {
		egress.val[LGM_GSWIP_BP_EGRESS_UNKNOWN_MC_METER_VAL] =
			lgm_gswip_drop_meter_word(priv);
		egress.val[LGM_GSWIP_BP_EGRESS_UNKNOWN_IP_MC_METER_VAL] =
			lgm_gswip_drop_meter_word(priv);
	}

	if (bp->block_broadcast)
		egress.val[LGM_GSWIP_BP_EGRESS_BROADCAST_METER_VAL] =
			lgm_gswip_drop_meter_word(priv);

	if (bp->vlan_blocks)
		lgm_gswip_bridge_port_vlans_set(&ingress, &egress,
						bp->vlan_blocks);

	ret = gswip_pce_table_entry_write(&priv->gswip, &ingress);
	if (ret)
		return ret;

	return gswip_pce_table_entry_write(&priv->gswip, &egress);
}

static int lgm_gswip_sink_bridge_port_init(struct lgm_gswip_priv *priv)
{
	struct lgm_gswip_bridge_port sink = {
		.state = LGM_GSWIP_BP_STATE_DISABLED,
	};

	return lgm_gswip_bridge_port_write(priv, LGM_GSWIP_SINK_BRIDGE_PORT,
					   &sink);
}

static unsigned int lgm_gswip_num_fids(struct lgm_gswip_priv *priv)
{
	unsigned int num_fids =
		BIT(FIELD_GET(GSWIP_CAP_17_BRG, priv->caps[17]));

	return clamp(num_fids, LGM_GSWIP_BRIDGE_FID_FIRST,
		     LGM_GSWIP_NUM_FIDS);
}

static unsigned int lgm_gswip_bridge_fid(unsigned int bridge_num)
{
	return LGM_GSWIP_BRIDGE_FID_FIRST + bridge_num - 1;
}

static unsigned int lgm_gswip_user_port_fid(struct lgm_gswip_priv *priv,
					    int port)
{
	unsigned int bridge_num = priv->user_ports[port].bridge_num;

	if (!bridge_num)
		return port;

	return lgm_gswip_bridge_fid(bridge_num);
}

static bool lgm_gswip_bridge_has_member(struct dsa_switch *ds,
					unsigned int bridge_num)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	struct dsa_port *dp;

	dsa_switch_for_each_user_port(dp, ds)
		if (priv->user_ports[dp->index].bridge_num == bridge_num)
			return true;

	return false;
}

static unsigned int lgm_gswip_bridge_port_state(u8 stp_state)
{
	switch (stp_state) {
	case BR_STATE_FORWARDING:
		return LGM_GSWIP_BP_STATE_FORWARDING;
	case BR_STATE_LEARNING:
		return LGM_GSWIP_BP_STATE_LEARNING;
	case BR_STATE_BLOCKING:
	case BR_STATE_LISTENING:
		return LGM_GSWIP_BP_STATE_BLOCKING;
	default:
		return LGM_GSWIP_BP_STATE_DISABLED;
	}
}

static int lgm_gswip_user_bridge_port_write(struct dsa_switch *ds, int port)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	struct lgm_gswip_user_port *user_port = &priv->user_ports[port];
	unsigned int bridge_num = user_port->bridge_num;
	struct lgm_gswip_bridge_port user = {
		.state = lgm_gswip_bridge_port_state(user_port->stp_state),
		.fid = lgm_gswip_user_port_fid(priv, port),
		.dest_port = port,
		.block_unknown_uc = user_port->no_flood_uc,
		.block_unknown_mc = user_port->no_flood_mc,
		.block_broadcast = user_port->no_flood_bc,
	};
	struct dsa_port *dp;

	lockdep_assert_held(&priv->bridge_lock);

	user.locked = user_port->locked;
	user.learning = (user_port->learning || user_port->locked) &&
			(user_port->stp_state == BR_STATE_LEARNING ||
			 user_port->stp_state == BR_STATE_FORWARDING);

	__set_bit(lgm_gswip_cpu_bridge_port(port), user.members);

	if (user_port->vlans.blocks.filter.count)
		user.vlan_blocks = &user_port->vlans.blocks;

	if (!bridge_num)
		return lgm_gswip_bridge_port_write(priv, port, &user);

	dsa_switch_for_each_user_port(dp, ds)
		if (dp->index != port &&
		    priv->user_ports[dp->index].bridge_num == bridge_num)
			__set_bit(dp->index, user.members);

	return lgm_gswip_bridge_port_write(priv, port, &user);
}

static int lgm_gswip_bridge_members_write(struct dsa_switch *ds,
					  unsigned int bridge_num)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	struct dsa_port *dp;
	int ret;

	dsa_switch_for_each_user_port(dp, ds) {
		if (priv->user_ports[dp->index].bridge_num != bridge_num)
			continue;

		ret = lgm_gswip_user_bridge_port_write(ds, dp->index);
		if (ret)
			return ret;
	}

	return 0;
}

static int lgm_gswip_table_pool_init(struct device *dev,
				     struct lgm_gswip_table_pool *pool,
				     unsigned int size)
{
	pool->size = min(size, LGM_GSWIP_VLAN_BLOCK_ENTRIES_MAX);
	pool->used = devm_bitmap_zalloc(dev, pool->size, GFP_KERNEL);

	return pool->used ? 0 : -ENOMEM;
}

static int lgm_gswip_table_block_alloc(struct lgm_gswip_table_pool *pool,
				       unsigned int count,
				       struct lgm_gswip_table_block *block)
{
	unsigned long first;

	first = bitmap_find_next_zero_area(pool->used, pool->size, 0, count, 0);
	if (first + count > pool->size)
		return -ENOSPC;

	bitmap_set(pool->used, first, count);
	block->first = first;
	block->count = count;

	return 0;
}

static void lgm_gswip_table_block_free(struct lgm_gswip_table_pool *pool,
				       struct lgm_gswip_table_block *block)
{
	bitmap_clear(pool->used, block->first, block->count);
	block->count = 0;
}

static int lgm_gswip_vlan_filter_write(struct lgm_gswip_priv *priv,
				       unsigned int index, u16 vid,
				       bool discard)
{
	struct gswip_pce_table_entry entry = {
		.table = LGM_GSWIP_TABLE_VLAN_FILTER,
		.index = index,
	};

	entry.key[0] = FIELD_PREP(LGM_GSWIP_VLAN_FILTER_KEY0_VID, vid);
	if (discard)
		entry.val[0] = LGM_GSWIP_VLAN_FILTER_VAL0_DISCARD;

	return gswip_pce_table_entry_write(&priv->gswip, &entry);
}

static int lgm_gswip_vlan_filter_build(struct lgm_gswip_priv *priv,
				       const struct lgm_gswip_port_vlans *vlans,
				       struct lgm_gswip_table_block *block)
{
	unsigned int num_vids = bitmap_weight(vlans->members, VLAN_N_VID);
	unsigned int index, vid;
	int ret;

	ret = lgm_gswip_table_block_alloc(&priv->vlan_filter_pool,
					  max(num_vids, 1U), block);
	if (ret)
		return ret;

	index = block->first;

	if (!num_vids)
		ret = lgm_gswip_vlan_filter_write(priv, index,
						  LGM_GSWIP_EVLAN_PRIORITY_VID,
						  true);

	for_each_set_bit(vid, vlans->members, VLAN_N_VID) {
		ret = lgm_gswip_vlan_filter_write(priv, index++, vid, false);
		if (ret)
			break;
	}

	if (ret)
		lgm_gswip_table_block_free(&priv->vlan_filter_pool, block);

	return ret;
}

static const struct lgm_gswip_evlan_rule lgm_gswip_evlan_ingress_pvid[] = {
	{ LGM_GSWIP_EVLAN_TAG_8021Q_VID, LGM_GSWIP_EVLAN_TAG_ANY,
	  LGM_GSWIP_EVLAN_REPLACE_BY_PVID },
	{ LGM_GSWIP_EVLAN_TAG_8021Q_VID, LGM_GSWIP_EVLAN_TAG_NONE,
	  LGM_GSWIP_EVLAN_REPLACE_BY_PVID },
	{ LGM_GSWIP_EVLAN_TAG_NONE, LGM_GSWIP_EVLAN_TAG_NONE,
	  LGM_GSWIP_EVLAN_PUSH_PVID },
	{ LGM_GSWIP_EVLAN_TAG_8021Q, LGM_GSWIP_EVLAN_TAG_ANY,
	  LGM_GSWIP_EVLAN_KEEP },
	{ LGM_GSWIP_EVLAN_TAG_8021Q, LGM_GSWIP_EVLAN_TAG_NONE,
	  LGM_GSWIP_EVLAN_KEEP },
	{ LGM_GSWIP_EVLAN_TAG_ANY, LGM_GSWIP_EVLAN_TAG_ANY,
	  LGM_GSWIP_EVLAN_PUSH_PVID },
	{ LGM_GSWIP_EVLAN_TAG_ANY, LGM_GSWIP_EVLAN_TAG_NONE,
	  LGM_GSWIP_EVLAN_PUSH_PVID },
};

static const struct lgm_gswip_evlan_rule lgm_gswip_evlan_ingress_no_pvid[] = {
	{ LGM_GSWIP_EVLAN_TAG_8021Q_VID, LGM_GSWIP_EVLAN_TAG_ANY,
	  LGM_GSWIP_EVLAN_POP },
	{ LGM_GSWIP_EVLAN_TAG_8021Q_VID, LGM_GSWIP_EVLAN_TAG_NONE,
	  LGM_GSWIP_EVLAN_POP },
	{ LGM_GSWIP_EVLAN_TAG_NONE, LGM_GSWIP_EVLAN_TAG_NONE,
	  LGM_GSWIP_EVLAN_KEEP },
	{ LGM_GSWIP_EVLAN_TAG_8021Q, LGM_GSWIP_EVLAN_TAG_ANY,
	  LGM_GSWIP_EVLAN_KEEP },
	{ LGM_GSWIP_EVLAN_TAG_8021Q, LGM_GSWIP_EVLAN_TAG_NONE,
	  LGM_GSWIP_EVLAN_KEEP },
	{ LGM_GSWIP_EVLAN_TAG_ANY, LGM_GSWIP_EVLAN_TAG_ANY,
	  LGM_GSWIP_EVLAN_KEEP },
	{ LGM_GSWIP_EVLAN_TAG_ANY, LGM_GSWIP_EVLAN_TAG_NONE,
	  LGM_GSWIP_EVLAN_KEEP },
};

static_assert(ARRAY_SIZE(lgm_gswip_evlan_ingress_pvid) ==
	      ARRAY_SIZE(lgm_gswip_evlan_ingress_no_pvid));

static const struct lgm_gswip_evlan_rule lgm_gswip_evlan_egress_untag[] = {
	{ LGM_GSWIP_EVLAN_TAG_8021Q_VID, LGM_GSWIP_EVLAN_TAG_ANY,
	  LGM_GSWIP_EVLAN_POP },
	{ LGM_GSWIP_EVLAN_TAG_8021Q_VID, LGM_GSWIP_EVLAN_TAG_NONE,
	  LGM_GSWIP_EVLAN_POP },
};

static void lgm_gswip_evlan_tag_key_set(u16 *key, enum lgm_gswip_evlan_tag tag,
					u16 vid)
{
	unsigned int tpid = LGM_GSWIP_EVLAN_FILTER_TPID_8021Q;

	switch (tag) {
	case LGM_GSWIP_EVLAN_TAG_NONE:
		key[1] = FIELD_PREP(LGM_GSWIP_EVLAN_KEY_TAG_TYPE,
				    LGM_GSWIP_EVLAN_FILTER_NO_TAG);
		return;
	case LGM_GSWIP_EVLAN_TAG_ANY:
		tpid = LGM_GSWIP_EVLAN_FILTER_TPID_ANY;
		fallthrough;
	case LGM_GSWIP_EVLAN_TAG_8021Q:
		vid = LGM_GSWIP_EVLAN_FILTER_VID_ANY;
		break;
	case LGM_GSWIP_EVLAN_TAG_8021Q_VID:
		break;
	}

	key[0] = FIELD_PREP(LGM_GSWIP_EVLAN_KEY_TAG_VID_LSB, vid % 2) |
		 FIELD_PREP(LGM_GSWIP_EVLAN_KEY_TAG_TPID, tpid);
	key[1] = FIELD_PREP(LGM_GSWIP_EVLAN_KEY_TAG_TYPE,
			    LGM_GSWIP_EVLAN_FILTER_ANY_PCP) |
		 FIELD_PREP(LGM_GSWIP_EVLAN_KEY_TAG_VID_MSB, vid / 2);
}

static void lgm_gswip_evlan_treatment_set(u16 *val,
					  enum lgm_gswip_evlan_action action,
					  u16 pvid)
{
	unsigned int remove = LGM_GSWIP_EVLAN_REMOVE_NONE;
	unsigned int pcp = LGM_GSWIP_EVLAN_PCP_NO_TAG;

	switch (action) {
	case LGM_GSWIP_EVLAN_KEEP:
		break;
	case LGM_GSWIP_EVLAN_POP:
		remove = LGM_GSWIP_EVLAN_REMOVE_ONE;
		break;
	case LGM_GSWIP_EVLAN_PUSH_PVID:
		pcp = LGM_GSWIP_EVLAN_PCP_ZERO;
		break;
	case LGM_GSWIP_EVLAN_REPLACE_BY_PVID:
		remove = LGM_GSWIP_EVLAN_REMOVE_ONE;
		pcp = LGM_GSWIP_EVLAN_PCP_COPY_OUTER;
		break;
	}

	val[1] = FIELD_PREP(LGM_GSWIP_EVLAN_VAL1_REMOVE_TAGS, remove) |
		 FIELD_PREP(LGM_GSWIP_EVLAN_VAL1_OUTER_PCP, pcp);
	val[3] = FIELD_PREP(LGM_GSWIP_EVLAN_VAL3_INNER_PCP,
			    LGM_GSWIP_EVLAN_PCP_NO_TAG);

	if (pcp == LGM_GSWIP_EVLAN_PCP_NO_TAG)
		return;

	val[0] = FIELD_PREP(LGM_GSWIP_EVLAN_VAL0_OUTER_VID, pvid) |
		 FIELD_PREP(LGM_GSWIP_EVLAN_VAL0_OUTER_TPID,
			    LGM_GSWIP_EVLAN_TREATMENT_TPID_8021Q);
}

static int lgm_gswip_evlan_rules_write(struct lgm_gswip_priv *priv,
				       unsigned int index,
				       const struct lgm_gswip_evlan_rule *rules,
				       unsigned int num_rules, u16 vid,
				       u16 pvid)
{
	struct gswip_pce_table_entry entry;
	unsigned int i;
	int ret;

	for (i = 0; i < num_rules; i++) {
		memset(&entry, 0, sizeof(entry));
		entry.table = LGM_GSWIP_TABLE_EXTENDED_VLAN;
		entry.index = index + i;

		lgm_gswip_evlan_tag_key_set(&entry.key[LGM_GSWIP_EVLAN_KEY_OUTER],
					    rules[i].outer, vid);
		lgm_gswip_evlan_tag_key_set(&entry.key[LGM_GSWIP_EVLAN_KEY_INNER],
					    rules[i].inner, vid);
		lgm_gswip_evlan_treatment_set(entry.val, rules[i].action, pvid);

		ret = gswip_pce_table_entry_write(&priv->gswip, &entry);
		if (ret)
			return ret;
	}

	return 0;
}

static int lgm_gswip_ingress_evlan_build(struct lgm_gswip_priv *priv,
					 const struct lgm_gswip_port_vlans *vlans,
					 struct lgm_gswip_table_block *block)
{
	const struct lgm_gswip_evlan_rule *rules = lgm_gswip_evlan_ingress_pvid;
	unsigned int num_rules = ARRAY_SIZE(lgm_gswip_evlan_ingress_pvid);
	int ret;

	if (!vlans->pvid)
		rules = lgm_gswip_evlan_ingress_no_pvid;

	ret = lgm_gswip_table_block_alloc(&priv->evlan_pool, num_rules, block);
	if (ret)
		return ret;

	ret = lgm_gswip_evlan_rules_write(priv, block->first, rules, num_rules,
					  LGM_GSWIP_EVLAN_PRIORITY_VID,
					  vlans->pvid);
	if (ret)
		lgm_gswip_table_block_free(&priv->evlan_pool, block);

	return ret;
}

static int lgm_gswip_egress_evlan_build(struct lgm_gswip_priv *priv,
					const struct lgm_gswip_port_vlans *vlans,
					struct lgm_gswip_table_block *block)
{
	unsigned int num_rules = ARRAY_SIZE(lgm_gswip_evlan_egress_untag);
	unsigned int num_vids = bitmap_weight(vlans->untagged, VLAN_N_VID);
	unsigned int index, vid;
	int ret;

	if (!num_vids)
		return 0;

	ret = lgm_gswip_table_block_alloc(&priv->evlan_pool,
					  num_vids * num_rules, block);
	if (ret)
		return ret;

	index = block->first;

	for_each_set_bit(vid, vlans->untagged, VLAN_N_VID) {
		ret = lgm_gswip_evlan_rules_write(priv, index,
						  lgm_gswip_evlan_egress_untag,
						  num_rules, vid, 0);
		if (ret)
			break;

		index += num_rules;
	}

	if (ret)
		lgm_gswip_table_block_free(&priv->evlan_pool, block);

	return ret;
}

static void lgm_gswip_vlan_blocks_free(struct lgm_gswip_priv *priv,
				       struct lgm_gswip_vlan_blocks *blocks)
{
	lgm_gswip_table_block_free(&priv->vlan_filter_pool, &blocks->filter);
	lgm_gswip_table_block_free(&priv->evlan_pool, &blocks->ingress_evlan);
	lgm_gswip_table_block_free(&priv->evlan_pool, &blocks->egress_evlan);
}

static int lgm_gswip_vlan_blocks_build(struct lgm_gswip_priv *priv,
				       const struct lgm_gswip_port_vlans *vlans,
				       struct lgm_gswip_vlan_blocks *blocks)
{
	int ret;

	blocks->pvid = vlans->pvid;

	ret = lgm_gswip_vlan_filter_build(priv, vlans, &blocks->filter);
	if (ret)
		return ret;

	ret = lgm_gswip_ingress_evlan_build(priv, vlans, &blocks->ingress_evlan);
	if (ret)
		goto err_free;

	ret = lgm_gswip_egress_evlan_build(priv, vlans, &blocks->egress_evlan);
	if (!ret)
		return 0;

err_free:
	lgm_gswip_vlan_blocks_free(priv, blocks);

	return ret;
}

static bool lgm_gswip_port_vlans_active(const struct lgm_gswip_user_port *user_port)
{
	return user_port->bridge_num && user_port->vlans.filtering;
}

static int lgm_gswip_port_vlans_write(struct dsa_switch *ds, int port)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	struct lgm_gswip_user_port *user_port = &priv->user_ports[port];
	struct lgm_gswip_port_vlans *vlans = &user_port->vlans;
	struct lgm_gswip_vlan_blocks old = vlans->blocks;
	struct lgm_gswip_vlan_blocks new = {};
	int ret;

	lockdep_assert_held(&priv->bridge_lock);

	if (lgm_gswip_port_vlans_active(user_port)) {
		ret = lgm_gswip_vlan_blocks_build(priv, vlans, &new);
		if (ret)
			return ret;
	}

	vlans->blocks = new;

	ret = lgm_gswip_user_bridge_port_write(ds, port);
	if (ret) {
		vlans->blocks = old;
		lgm_gswip_user_bridge_port_write(ds, port);
		lgm_gswip_vlan_blocks_free(priv, &new);
		return ret;
	}

	lgm_gswip_vlan_blocks_free(priv, &old);

	return 0;
}

static void lgm_gswip_port_vlans_clear(struct lgm_gswip_port_vlans *vlans)
{
	bitmap_zero(vlans->members, VLAN_N_VID);
	bitmap_zero(vlans->untagged, VLAN_N_VID);
	vlans->pvid = 0;
	vlans->filtering = false;
}

static int lgm_gswip_cpu_bridge_port_write(struct dsa_switch *ds, int port)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	struct lgm_gswip_user_port *user_port = &priv->user_ports[port];
	struct lgm_gswip_bridge_port cpu = {
		.state = LGM_GSWIP_BP_STATE_FORWARDING,
		.fid = port,
		.dest_port = LGM_GSWIP_CPU_PORT,
		.dest_subif = port,
		.block_unknown_uc = !READ_ONCE(user_port->host_flood_uc),
		.block_unknown_mc = !READ_ONCE(user_port->host_flood_mc),
	};

	lockdep_assert_held(&priv->bridge_lock);

	__set_bit(port, cpu.members);

	return lgm_gswip_bridge_port_write(priv,
					   lgm_gswip_cpu_bridge_port(port),
					   &cpu);
}

static int lgm_gswip_user_port_bridge_init(struct dsa_switch *ds, int port)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	int ret;

	ret = lgm_gswip_bridge_write(priv, port);
	if (ret)
		return ret;

	mutex_lock(&priv->bridge_lock);

	ret = lgm_gswip_user_bridge_port_write(ds, port);
	if (ret)
		goto unlock;

	ret = lgm_gswip_cpu_bridge_port_write(ds, port);

unlock:
	mutex_unlock(&priv->bridge_lock);

	return ret;
}

static void lgm_gswip_host_flood_work(struct work_struct *work)
{
	struct lgm_gswip_priv *priv = container_of(work, struct lgm_gswip_priv,
						   host_flood_work);
	struct dsa_switch *ds = priv->gswip.ds;
	struct dsa_port *dp;
	int ret;

	mutex_lock(&priv->bridge_lock);

	dsa_switch_for_each_user_port(dp, ds) {
		ret = lgm_gswip_cpu_bridge_port_write(ds, dp->index);
		if (ret)
			dev_err(ds->dev,
				"failed to set the host flooding of port %d: %pe\n",
				dp->index, ERR_PTR(ret));
	}

	mutex_unlock(&priv->bridge_lock);
}

static void lgm_gswip_port_set_host_flood(struct dsa_switch *ds, int port,
					  bool uc, bool mc)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	struct lgm_gswip_user_port *user_port = &priv->user_ports[port];

	WRITE_ONCE(user_port->host_flood_uc, uc);
	WRITE_ONCE(user_port->host_flood_mc, mc);

	schedule_work(&priv->host_flood_work);
}

static int lgm_gswip_ctp_write(struct lgm_gswip_priv *priv, unsigned int ctp,
			       unsigned int bridge_port, u16 bypass,
			       bool ingress_mirror, bool egress_mirror)
{
	struct gswip_pce_table_entry ingress = {
		.table = LGM_GSWIP_TABLE_CTP_INGRESS,
		.index = ctp,
	};
	struct gswip_pce_table_entry egress = {
		.table = LGM_GSWIP_TABLE_CTP_EGRESS,
		.index = ctp,
	};
	int ret;

	ingress.val[0] = FIELD_PREP(LGM_GSWIP_CTP_INGRESS_VAL0_BRIDGE_PORT,
				    bridge_port);
	ingress.val[3] = FIELD_PREP(LGM_GSWIP_CTP_INGRESS_VAL3_EGRESS_MARKING,
				    LGM_GSWIP_MARKING_INTERNAL);
	ingress.val[4] = bypass;
	if (ingress_mirror)
		ingress.val[5] = LGM_GSWIP_CTP_VAL5_MIRROR;
	if (egress_mirror)
		egress.val[5] = LGM_GSWIP_CTP_VAL5_MIRROR;

	ret = gswip_pce_table_entry_write(&priv->gswip, &ingress);
	if (ret)
		return ret;

	return gswip_pce_table_entry_write(&priv->gswip, &egress);
}

static int lgm_gswip_port_ctp_write(struct dsa_switch *ds, unsigned int port)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	unsigned int bridge_port = LGM_GSWIP_SINK_BRIDGE_PORT;

	if (lgm_gswip_logical_port_is_user(ds, port))
		bridge_port = port;

	return lgm_gswip_ctp_write(priv, port, bridge_port, 0,
				   priv->mirror_ingress & BIT(port),
				   priv->mirror_egress & BIT(port));
}

static int lgm_gswip_ctp_range_set(struct lgm_gswip_priv *priv,
				   unsigned int port, unsigned int first,
				   unsigned int count)
{
	struct regmap *core = priv->gswip.gswip;
	int ret;

	ret = regmap_write(core, LGM_GSWIP_CTP_START(port),
			   FIELD_PREP(LGM_GSWIP_CTP_START_MODE,
				      LGM_GSWIP_CTP_MODE_SUBIF_LOW_BYTE) |
			   FIELD_PREP(LGM_GSWIP_CTP_START_FIRST, first));
	if (ret)
		return ret;

	return regmap_write(core, LGM_GSWIP_CTP_END(port),
			    FIELD_PREP(LGM_GSWIP_CTP_END_LAST,
				       first + count - 1));
}

static int lgm_gswip_port_ctp_init(struct dsa_switch *ds, unsigned int port)
{
	int ret;

	ret = lgm_gswip_port_ctp_write(ds, port);
	if (ret)
		return ret;

	return lgm_gswip_ctp_range_set(lgm_gswip_priv_get(ds), port, port, 1);
}

static int lgm_gswip_cpu_ctp_write(struct dsa_switch *ds, unsigned int subif)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	u16 bypass;

	if (!lgm_gswip_logical_port_is_user(ds, subif))
		return lgm_gswip_ctp_write(priv, lgm_gswip_cpu_ctp(subif),
					   LGM_GSWIP_SINK_BRIDGE_PORT, 0,
					   false, false);

	bypass = LGM_GSWIP_CTP_INGRESS_VAL4_BYPASS |
		 FIELD_PREP(LGM_GSWIP_CTP_INGRESS_VAL4_DEST_PORT, subif);

	return lgm_gswip_ctp_write(priv, lgm_gswip_cpu_ctp(subif),
				   lgm_gswip_cpu_bridge_port(subif), bypass,
				   false, false);
}

static int lgm_gswip_ctp_init(struct dsa_switch *ds)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	unsigned int port, subif;
	int ret;

	for (port = 0; port < priv->num_logical_ports; port++) {
		if (port == LGM_GSWIP_CPU_PORT)
			continue;

		ret = lgm_gswip_port_ctp_init(ds, port);
		if (ret)
			return ret;
	}

	for (subif = 0; subif < LGM_GSWIP_CPU_CTP_COUNT; subif++) {
		ret = lgm_gswip_cpu_ctp_write(ds, subif);
		if (ret)
			return ret;
	}

	return lgm_gswip_ctp_range_set(priv, LGM_GSWIP_CPU_PORT,
				       LGM_GSWIP_CPU_CTP_FIRST,
				       LGM_GSWIP_CPU_CTP_COUNT);
}

static void lgm_gswip_mac_key_set(u16 *key, const u8 *addr)
{
	unsigned int i;

	for (i = 0; i < LGM_GSWIP_MAC_KEY_WORDS; i++)
		key[i] = get_unaligned_be16(addr + ETH_ALEN -
					    (i + 1) * sizeof(u16));
}

static void lgm_gswip_mac_key_get(const u16 *key, u8 *addr)
{
	unsigned int i;

	for (i = 0; i < LGM_GSWIP_MAC_KEY_WORDS; i++)
		put_unaligned_be16(key[i], addr + ETH_ALEN -
					   (i + 1) * sizeof(u16));
}

static int lgm_gswip_flow_clear(struct lgm_gswip_priv *priv,
				unsigned int first)
{
	struct gswip_pce_table_entry unused_rule = {
		.table = LGM_GSWIP_TABLE_FLOW,
	};
	int ret;

	for (unused_rule.index = first;
	     unused_rule.index < LGM_GSWIP_FLOW_NUM_GLOBAL_RULES;
	     unused_rule.index++) {
		ret = gswip_pce_table_entry_write(&priv->gswip, &unused_rule);
		if (ret)
			return ret;
	}

	return 0;
}

static int lgm_gswip_flow_init(struct lgm_gswip_priv *priv)
{
	struct regmap *core = priv->gswip.gswip;
	int ret;

	ret = lgm_gswip_flow_clear(priv, 0);
	if (ret)
		return ret;

	ret = regmap_update_bits(core, LGM_GSWIP_PCE_TFCR_ID,
				 LGM_GSWIP_PCE_TFCR_ID_FIRST_BLOCK, 0);
	if (ret)
		return ret;

	ret = regmap_update_bits(core, LGM_GSWIP_PCE_TFCR_NUM,
				 LGM_GSWIP_PCE_TFCR_NUM_BLOCKS,
				 FIELD_PREP(LGM_GSWIP_PCE_TFCR_NUM_BLOCKS,
					    LGM_GSWIP_FLOW_NUM_GLOBAL_RULES /
					    LGM_GSWIP_FLOW_RULES_PER_BLOCK));
	if (ret)
		return ret;

	return regmap_write(core, LGM_GSWIP_BM_RXFLOW_RMON, 0);
}

static unsigned int lgm_gswip_mac_table_size(struct lgm_gswip_priv *priv)
{
	return FIELD_GET(GSWIP_CAP_10_MACBT, priv->caps[10]);
}

static unsigned int
lgm_gswip_mac_entry_fid(const struct gswip_pce_table_entry *entry)
{
	return FIELD_GET(LGM_GSWIP_MAC_KEY3_FID, entry->key[3]);
}

static u16 lgm_gswip_mac_entry_vid(const struct gswip_pce_table_entry *entry)
{
	return FIELD_GET(LGM_GSWIP_MAC_KEY4_VID, entry->key[4]);
}

static bool
lgm_gswip_mac_entry_is_flushed(const struct gswip_pce_table_entry *entry,
			       const struct lgm_gswip_mac_flush *flush)
{
	if (flush->whole_fid)
		return lgm_gswip_mac_entry_fid(entry) == flush->fid;

	if (entry->val[1] & LGM_GSWIP_MAC_VAL1_STATIC)
		return false;

	if (flush->one_vid && lgm_gswip_mac_entry_vid(entry) != flush->vid)
		return false;

	return FIELD_GET(LGM_GSWIP_MAC_VAL2_BRIDGE_PORT, entry->val[2]) ==
	       flush->bridge_port;
}

static int lgm_gswip_mac_entry_clear(struct lgm_gswip_priv *priv,
				     unsigned int index)
{
	struct gswip_pce_table_entry unused = {
		.table = LGM_GSWIP_TABLE_MAC_BRIDGE,
		.index = index,
	};

	return gswip_pce_table_entry_write(&priv->gswip, &unused);
}

static int lgm_gswip_mac_table_flush(struct lgm_gswip_priv *priv,
				     const struct lgm_gswip_mac_flush *flush)
{
	unsigned int size = lgm_gswip_mac_table_size(priv);
	struct gswip_pce_table_entry entry;
	unsigned int index;
	int ret = 0;

	mutex_lock(&priv->mac_table_lock);

	for (index = 0; index < size; index++) {
		memset(&entry, 0, sizeof(entry));
		entry.table = LGM_GSWIP_TABLE_MAC_BRIDGE;
		entry.index = index;

		ret = gswip_pce_table_entry_read(&priv->gswip, &entry);
		if (ret)
			goto unlock;

		if (!entry.valid ||
		    !lgm_gswip_mac_entry_is_flushed(&entry, flush))
			continue;

		ret = lgm_gswip_mac_entry_clear(priv, index);
		if (ret)
			goto unlock;
	}

unlock:
	mutex_unlock(&priv->mac_table_lock);

	return ret;
}

static int lgm_gswip_mac_table_clear(struct lgm_gswip_priv *priv)
{
	struct regmap *core = priv->gswip.gswip;
	u32 ctrl;
	int ret;

	mutex_lock(&priv->mac_table_lock);

	ret = regmap_set_bits(core, GSWIP_PCE_GCTRL_0, GSWIP_PCE_GCTRL_0_MTFL);
	if (ret)
		goto unlock;

	ret = regmap_read_poll_timeout(core, GSWIP_PCE_GCTRL_0, ctrl,
				       !(ctrl & GSWIP_PCE_GCTRL_0_MTFL),
				       LGM_GSWIP_MAC_FLUSH_SLEEP_US,
				       LGM_GSWIP_MAC_FLUSH_TIMEOUT_US);

unlock:
	mutex_unlock(&priv->mac_table_lock);

	return ret;
}

static void lgm_gswip_bridge_port_flush(struct dsa_switch *ds, int port)
{
	struct lgm_gswip_mac_flush flush = {
		.bridge_port = port,
	};
	int ret;

	ret = lgm_gswip_mac_table_flush(lgm_gswip_priv_get(ds), &flush);
	if (ret)
		dev_err(ds->dev,
			"failed to remove the learned addresses of port %d: %pe\n",
			port, ERR_PTR(ret));
}

static void lgm_gswip_bridge_port_vid_flush(struct dsa_switch *ds, int port,
					    u16 vid)
{
	struct lgm_gswip_mac_flush flush = {
		.one_vid = true,
		.bridge_port = port,
		.vid = vid,
	};
	int ret;

	ret = lgm_gswip_mac_table_flush(lgm_gswip_priv_get(ds), &flush);
	if (ret)
		dev_err(ds->dev,
			"failed to remove the learned addresses of port %d in VLAN %u: %pe\n",
			port, vid, ERR_PTR(ret));
}

static void lgm_gswip_fid_flush(struct dsa_switch *ds, unsigned int fid)
{
	struct lgm_gswip_mac_flush flush = {
		.whole_fid = true,
		.fid = fid,
	};
	int ret;

	ret = lgm_gswip_mac_table_flush(lgm_gswip_priv_get(ds), &flush);
	if (ret)
		dev_err(ds->dev,
			"failed to remove the addresses of FID %u: %pe\n", fid,
			ERR_PTR(ret));
}

static int lgm_gswip_set_ageing_time(struct dsa_switch *ds, unsigned int msecs)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	unsigned int size = lgm_gswip_mac_table_size(priv);
	struct regmap *core = priv->gswip.gswip;
	unsigned int exp;
	u64 ticks;
	int ret;

	if (!size)
		return -EOPNOTSUPP;

	ticks = DIV_ROUND_CLOSEST_ULL((u64)msecs * LGM_GSWIP_AGE_CLOCK_KHZ,
				      size * LGM_GSWIP_AGE_STEPS) - 1;
	exp = fls(ticks >> BITS_PER_TYPE(u16));

	ret = regmap_update_bits(core, LGM_GSWIP_PCE_AGE_1,
				 LGM_GSWIP_PCE_AGE_1_MANT,
				 FIELD_PREP(LGM_GSWIP_PCE_AGE_1_MANT,
					    ticks >> exp));
	if (ret)
		return ret;

	return regmap_update_bits(core, LGM_GSWIP_PCE_AGE_0,
				  LGM_GSWIP_PCE_AGE_0_EXP,
				  FIELD_PREP(LGM_GSWIP_PCE_AGE_0_EXP, exp));
}

static int lgm_gswip_ageing_init(struct dsa_switch *ds)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	unsigned int size = lgm_gswip_mac_table_size(priv);
	u64 max_msecs;

	if (!size) {
		dev_warn(ds->dev, "the switch reports no MAC table\n");
		return 0;
	}

	max_msecs = div_u64(((u64)LGM_GSWIP_AGE_MAX_TICKS + 1) * size *
			    LGM_GSWIP_AGE_STEPS, LGM_GSWIP_AGE_CLOCK_KHZ);

	ds->ageing_time_min = LGM_GSWIP_AGEING_TIME_MIN_MS;
	ds->ageing_time_max = min(max_msecs, U32_MAX);

	return lgm_gswip_set_ageing_time(ds, LGM_GSWIP_AGEING_TIME_DEFAULT_MS);
}

static void lgm_gswip_mac_entry_key_init(struct gswip_pce_table_entry *entry,
					 const u8 *addr, unsigned int fid,
					 u16 vid)
{
	memset(entry, 0, sizeof(*entry));
	entry->table = LGM_GSWIP_TABLE_MAC_BRIDGE;
	entry->key_mode = true;
	lgm_gswip_mac_key_set(entry->key, addr);
	entry->key[3] = FIELD_PREP(LGM_GSWIP_MAC_KEY3_FID, fid);
	entry->key[4] = FIELD_PREP(LGM_GSWIP_MAC_KEY4_VID, vid);
}

static void lgm_gswip_mac_entry_port_map_get(const struct gswip_pce_table_entry *entry,
					     unsigned long *bridge_ports)
{
	lgm_gswip_port_map_words_get(&entry->val[LGM_GSWIP_MAC_PORT_MAP_VAL],
				     bridge_ports);
	__clear_bit(LGM_GSWIP_MAC_HIT_BRIDGE_PORT, bridge_ports);
}

static int lgm_gswip_mac_static_write(struct lgm_gswip_priv *priv,
				      const u8 *addr, unsigned int fid,
				      u16 vid,
				      const unsigned long *bridge_ports)
{
	struct gswip_pce_table_entry entry;
	int ret;

	lgm_gswip_mac_entry_key_init(&entry, addr, fid, vid);
	entry.val[1] = LGM_GSWIP_MAC_VAL1_STATIC | LGM_GSWIP_MAC_VAL1_VALID;
	lgm_gswip_port_map_words_set(&entry.val[LGM_GSWIP_MAC_PORT_MAP_VAL],
				     bridge_ports);
	entry.valid = true;

	ret = gswip_pce_table_entry_write(&priv->gswip, &entry);
	if (ret)
		return ret;

	lgm_gswip_mac_entry_key_init(&entry, addr, fid, vid);

	ret = gswip_pce_table_entry_read(&priv->gswip, &entry);
	if (ret)
		return ret;

	if (!entry.valid)
		return -ENOSPC;

	return 0;
}

static int lgm_gswip_mac_static_update(struct lgm_gswip_priv *priv,
				       const u8 *addr, unsigned int fid,
				       u16 vid,
				       const unsigned long *bridge_ports,
				       enum lgm_gswip_mac_update update)
{
	DECLARE_BITMAP(port_map, LGM_GSWIP_NUM_BRIDGE_PORTS) = {};
	struct gswip_pce_table_entry entry;
	bool is_static;
	int ret;

	mutex_lock(&priv->mac_table_lock);

	lgm_gswip_mac_entry_key_init(&entry, addr, fid, vid);

	ret = gswip_pce_table_entry_read(&priv->gswip, &entry);
	if (ret)
		goto unlock;

	is_static = entry.valid && (entry.val[1] & LGM_GSWIP_MAC_VAL1_STATIC);

	if (is_static && update != LGM_GSWIP_MAC_UPDATE_REPLACE)
		lgm_gswip_mac_entry_port_map_get(&entry, port_map);

	if (update == LGM_GSWIP_MAC_UPDATE_REMOVE)
		bitmap_andnot(port_map, port_map, bridge_ports,
			      LGM_GSWIP_NUM_BRIDGE_PORTS);
	else
		bitmap_or(port_map, port_map, bridge_ports,
			  LGM_GSWIP_NUM_BRIDGE_PORTS);

	if (!bitmap_empty(port_map, LGM_GSWIP_NUM_BRIDGE_PORTS)) {
		ret = lgm_gswip_mac_static_write(priv, addr, fid, vid,
						 port_map);
		goto unlock;
	}

	if (!is_static)
		goto unlock;

	ret = lgm_gswip_mac_entry_clear(priv, entry.index);

unlock:
	mutex_unlock(&priv->mac_table_lock);

	return ret;
}

static void lgm_gswip_fdb_bridge_ports(struct dsa_switch *ds, int port,
				       unsigned long *bridge_ports)
{
	struct dsa_port *dp;

	bitmap_zero(bridge_ports, LGM_GSWIP_NUM_BRIDGE_PORTS);

	if (!dsa_is_cpu_port(ds, port)) {
		__set_bit(port, bridge_ports);
		return;
	}

	dsa_switch_for_each_user_port(dp, ds)
		__set_bit(lgm_gswip_cpu_bridge_port(dp->index), bridge_ports);
}

static unsigned int lgm_gswip_port_db_fid(struct lgm_gswip_priv *priv,
					  int port, u16 vid)
{
	unsigned int fid = port;

	mutex_lock(&priv->bridge_lock);

	if (vid)
		fid = priv->user_ports[port].upper_vlan_fid;

	mutex_unlock(&priv->bridge_lock);

	return fid;
}

static int lgm_gswip_port_db_update(struct dsa_switch *ds,
				    const unsigned char *addr, u16 vid,
				    const struct dsa_port *dp,
				    enum lgm_gswip_mac_update update)
{
	DECLARE_BITMAP(bridge_ports, LGM_GSWIP_NUM_BRIDGE_PORTS) = {};
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	unsigned int fid;

	if (!dsa_is_user_port(ds, dp->index))
		return -EOPNOTSUPP;

	if (update == LGM_GSWIP_MAC_UPDATE_REPLACE)
		update = LGM_GSWIP_MAC_UPDATE_ADD;

	fid = lgm_gswip_port_db_fid(priv, dp->index, vid);
	__set_bit(lgm_gswip_cpu_bridge_port(dp->index), bridge_ports);

	return lgm_gswip_mac_static_update(priv, addr, fid, vid, bridge_ports,
					   update);
}

static int lgm_gswip_fdb_update(struct dsa_switch *ds, int port,
				const unsigned char *addr, u16 vid,
				struct dsa_db db,
				enum lgm_gswip_mac_update update)
{
	DECLARE_BITMAP(bridge_ports, LGM_GSWIP_NUM_BRIDGE_PORTS);

	if (db.type == DSA_DB_PORT)
		return lgm_gswip_port_db_update(ds, addr, vid, db.dp, update);

	if (db.type != DSA_DB_BRIDGE)
		return -EOPNOTSUPP;

	lgm_gswip_fdb_bridge_ports(ds, port, bridge_ports);

	return lgm_gswip_mac_static_update(lgm_gswip_priv_get(ds), addr,
					   lgm_gswip_bridge_fid(db.bridge.num),
					   vid, bridge_ports, update);
}

static int lgm_gswip_port_fdb_add(struct dsa_switch *ds, int port,
				  const unsigned char *addr, u16 vid,
				  struct dsa_db db)
{
	return lgm_gswip_fdb_update(ds, port, addr, vid, db,
				    LGM_GSWIP_MAC_UPDATE_REPLACE);
}

static int lgm_gswip_port_fdb_del(struct dsa_switch *ds, int port,
				  const unsigned char *addr, u16 vid,
				  struct dsa_db db)
{
	return lgm_gswip_fdb_update(ds, port, addr, vid, db,
				    LGM_GSWIP_MAC_UPDATE_REMOVE);
}

static int lgm_gswip_port_mdb_add(struct dsa_switch *ds, int port,
				  const struct switchdev_obj_port_mdb *mdb,
				  struct dsa_db db)
{
	return lgm_gswip_fdb_update(ds, port, mdb->addr, mdb->vid, db,
				    LGM_GSWIP_MAC_UPDATE_ADD);
}

static int lgm_gswip_port_mdb_del(struct dsa_switch *ds, int port,
				  const struct switchdev_obj_port_mdb *mdb,
				  struct dsa_db db)
{
	return lgm_gswip_fdb_update(ds, port, mdb->addr, mdb->vid, db,
				    LGM_GSWIP_MAC_UPDATE_REMOVE);
}

static bool lgm_gswip_mac_entry_is_on_port(struct dsa_switch *ds, int port,
					   const struct gswip_pce_table_entry *entry)
{
	DECLARE_BITMAP(bridge_ports, LGM_GSWIP_NUM_BRIDGE_PORTS);
	DECLARE_BITMAP(port_map, LGM_GSWIP_NUM_BRIDGE_PORTS);

	if (!(entry->val[1] & LGM_GSWIP_MAC_VAL1_STATIC))
		return FIELD_GET(LGM_GSWIP_MAC_VAL2_BRIDGE_PORT,
				 entry->val[2]) == port;

	lgm_gswip_fdb_bridge_ports(ds, port, bridge_ports);
	lgm_gswip_mac_entry_port_map_get(entry, port_map);

	return bitmap_intersects(port_map, bridge_ports,
				 LGM_GSWIP_NUM_BRIDGE_PORTS);
}

static int lgm_gswip_port_fdb_dump(struct dsa_switch *ds, int port,
				   dsa_fdb_dump_cb_t *cb, void *data)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	unsigned int size = lgm_gswip_mac_table_size(priv);
	struct gswip_pce_table_entry entry;
	unsigned char addr[ETH_ALEN];
	unsigned int index, fid;
	int ret;

	mutex_lock(&priv->bridge_lock);
	fid = lgm_gswip_user_port_fid(priv, port);
	mutex_unlock(&priv->bridge_lock);

	for (index = 0; index < size; index++) {
		memset(&entry, 0, sizeof(entry));
		entry.table = LGM_GSWIP_TABLE_MAC_BRIDGE;
		entry.index = index;

		ret = gswip_pce_table_entry_read(&priv->gswip, &entry);
		if (ret)
			return ret;

		if (!entry.valid || lgm_gswip_mac_entry_fid(&entry) != fid ||
		    !lgm_gswip_mac_entry_is_on_port(ds, port, &entry))
			continue;

		lgm_gswip_mac_key_get(entry.key, addr);

		ret = cb(addr, lgm_gswip_mac_entry_vid(&entry),
			 entry.val[1] & LGM_GSWIP_MAC_VAL1_STATIC, data);
		if (ret)
			return ret;
	}

	return 0;
}

static int lgm_gswip_queue_map_write(struct lgm_gswip_priv *priv, int port,
				     unsigned int queue, bool extract)
{
	struct gswip_pce_table_entry map = {
		.table = LGM_GSWIP_TABLE_QUEUE_MAP,
	};
	unsigned int tc;
	int ret;

	map.val[0] = queue;

	for (tc = 0; tc < LGM_GSWIP_NUM_TRAFFIC_CLASSES; tc++) {
		map.index = FIELD_PREP(LGM_GSWIP_QUEUE_MAP_TC, tc) |
			    FIELD_PREP(LGM_GSWIP_QUEUE_MAP_PORT, port) |
			    FIELD_PREP(LGM_GSWIP_QUEUE_MAP_EXTRACT, extract);

		ret = gswip_pce_table_entry_write(&priv->gswip, &map);
		if (ret)
			return ret;
	}

	return 0;
}

static int lgm_gswip_port_segments_set(struct lgm_gswip_priv *priv, int port,
				       u16 segments)
{
	const u16 threshold[] = { segments, segments };
	struct regmap *core = priv->gswip.gswip;
	unsigned int queue = port;
	int ret;

	ret = regmap_update_bits(core, LGM_GSWIP_BM_PWRED_GREEN_MIN(port),
				 LGM_GSWIP_BM_PWRED_SEGMENTS, segments);
	if (ret)
		return ret;

	ret = regmap_update_bits(core, LGM_GSWIP_BM_PWRED_GREEN_MAX(port),
				 LGM_GSWIP_BM_PWRED_SEGMENTS, segments);
	if (ret)
		return ret;

	return lgm_gswip_bm_table_write(priv,
					LGM_GSWIP_BM_TABLE_QUEUE_THRESHOLD,
					FIELD_PREP(LGM_GSWIP_BM_QUEUE_THRESHOLD_QUEUE,
						   queue) |
					FIELD_PREP(LGM_GSWIP_BM_QUEUE_THRESHOLD_COLOR,
						   LGM_GSWIP_BM_COLOR_GREEN),
					threshold, ARRAY_SIZE(threshold));
}

static int lgm_gswip_port_queue_init(struct lgm_gswip_priv *priv, int port)
{
	unsigned int port_low_max = FIELD_MAX(LGM_GSWIP_BM_QUEUE_MAP_PORT_LOW);
	unsigned int queue = port;
	u16 egress_port;
	u32 bypass;
	int ret;

	egress_port = FIELD_PREP(LGM_GSWIP_BM_QUEUE_MAP_PORT_LOW,
				 port & port_low_max) |
		      FIELD_PREP(LGM_GSWIP_BM_QUEUE_MAP_PORT_HIGH,
				 port >> fls(port_low_max));

	ret = lgm_gswip_bm_table_write(priv, LGM_GSWIP_BM_TABLE_QUEUE_MAP,
				       queue, &egress_port, 1);
	if (ret)
		return ret;

	ret = lgm_gswip_queue_map_write(priv, port, queue, false);
	if (ret)
		return ret;

	ret = lgm_gswip_queue_map_write(priv, port, queue, true);
	if (ret)
		return ret;

	bypass = FIELD_PREP(LGM_GSWIP_SDMA_BYPASS_PCE_EXTRACT_QUEUE, queue) |
		 FIELD_PREP(LGM_GSWIP_SDMA_BYPASS_PCE_QUEUE, queue) |
		 LGM_GSWIP_SDMA_BYPASS_PCE_SINGLE_QUEUE;

	return regmap_update_bits(priv->gswip.gswip,
				  LGM_GSWIP_SDMA_BYPASS_PCE(port),
				  LGM_GSWIP_SDMA_BYPASS_PCE_INGRESS |
				  LGM_GSWIP_SDMA_BYPASS_PCE_EXTRACT_QUEUE |
				  LGM_GSWIP_SDMA_BYPASS_PCE_QUEUE |
				  LGM_GSWIP_SDMA_BYPASS_PCE_SINGLE_QUEUE,
				  bypass);
}

static int lgm_gswip_cpu_pmac_ingress_write(struct lgm_gswip_priv *priv)
{
	u16 val[LGM_GSWIP_PMAC_TBL_VAL_WORDS] = {};
	unsigned int channel;
	int ret;

	val[1] = LGM_GSWIP_PMAC_INGRESS_VAL1_DEFAULT_HDR;
	val[4] = LGM_GSWIP_PMAC_INGRESS_VAL4_CLASS_EN_DEFAULT |
		 LGM_GSWIP_PMAC_INGRESS_VAL4_DISCARD_ERRORS;

	for (channel = 0; channel < LGM_GSWIP_PMAC_INGRESS_NUM_CHANNELS;
	     channel++) {
		ret = lgm_gswip_pmac_table_write(priv, LGM_GSWIP_CPU_PMAC,
						 LGM_GSWIP_PMAC_TABLE_INGRESS,
						 channel, val);
		if (ret)
			return ret;
	}

	return 0;
}

static int lgm_gswip_cpu_pmac_egress_write(struct lgm_gswip_priv *priv)
{
	u16 val[LGM_GSWIP_PMAC_TBL_VAL_WORDS] = {};
	unsigned int row;
	int ret;

	val[0] = LGM_GSWIP_PMAC_EGRESS_VAL0_NO_SEGMENT;
	val[1] = FIELD_PREP(LGM_GSWIP_PMAC_EGRESS_VAL1_RX_CHANNEL,
			    LGM_GSWIP_CPU_RX_DMA_CHANNEL);

	for (row = 0; row < LGM_GSWIP_PMAC_EGRESS_NUM_ROWS; row++) {
		ret = lgm_gswip_pmac_table_write(priv, LGM_GSWIP_CPU_PMAC,
						 LGM_GSWIP_PMAC_TABLE_EGRESS,
						 row, val);
		if (ret)
			return ret;
	}

	return 0;
}

static int lgm_gswip_cpu_pmac_backpressure_clear(struct lgm_gswip_priv *priv)
{
	u16 val[LGM_GSWIP_PMAC_TBL_VAL_WORDS] = {};
	unsigned int channel;
	int ret;

	for (channel = 0; channel < LGM_GSWIP_PMAC_INGRESS_NUM_CHANNELS;
	     channel++) {
		ret = lgm_gswip_pmac_table_write(priv, LGM_GSWIP_CPU_PMAC,
						 LGM_GSWIP_PMAC_TABLE_BACKPRESSURE,
						 channel, val);
		if (ret)
			return ret;
	}

	return 0;
}

static int lgm_gswip_cpu_pmac_init(struct lgm_gswip_priv *priv)
{
	u32 base = lgm_gswip_pmac_reg_base[LGM_GSWIP_CPU_PMAC];
	struct regmap *core = priv->gswip.gswip;
	int ret;

	ret = regmap_update_bits(core, LGM_GSWIP_PMAC_CTRL_1(base),
				 LGM_GSWIP_PMAC_CTRL_1_MAX_LEN,
				 FIELD_PREP(LGM_GSWIP_PMAC_CTRL_1_MAX_LEN,
					    LGM_GSWIP_MAX_FRAME_LEN));
	if (ret)
		return ret;

	ret = regmap_set_bits(core, LGM_GSWIP_PMAC_CTRL_2(base),
			      LGM_GSWIP_PMAC_CTRL_2_JUMBO);
	if (ret)
		return ret;

	ret = lgm_gswip_cpu_pmac_backpressure_clear(priv);
	if (ret)
		return ret;

	ret = lgm_gswip_cpu_pmac_ingress_write(priv);
	if (ret)
		return ret;

	return lgm_gswip_cpu_pmac_egress_write(priv);
}

static int lgm_gswip_tables_init(struct dsa_switch *ds)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	struct dsa_port *dp;
	int ret;

	dsa_switch_for_each_port(dp, ds) {
		if (dsa_port_is_cpu(dp))
			continue;

		ret = lgm_gswip_port_close(priv, dp->index);
		if (ret)
			return ret;
	}

	ret = lgm_gswip_drop_meter_init(priv);
	if (ret)
		return ret;

	ret = lgm_gswip_sink_bridge_port_init(priv);
	if (ret)
		return ret;

	dsa_switch_for_each_user_port(dp, ds) {
		ret = lgm_gswip_user_port_bridge_init(ds, dp->index);
		if (ret)
			return ret;

		ret = lgm_gswip_port_queue_init(priv, dp->index);
		if (ret)
			return ret;

		ret = lgm_gswip_port_segments_set(priv, dp->index,
						  LGM_GSWIP_USER_PORT_SEGMENTS);
		if (ret)
			return ret;

		ret = regmap_set_bits(priv->gswip.gswip,
				      LGM_GSWIP_SDMA_PRIO(dp->index),
				      LGM_GSWIP_SDMA_PRIO_UNDERSIZE_IGNORE);
		if (ret)
			return ret;
	}

	ret = lgm_gswip_flow_init(priv);
	if (ret)
		return ret;

	ret = lgm_gswip_port_queue_init(priv, LGM_GSWIP_CPU_PORT);
	if (ret)
		return ret;

	ret = lgm_gswip_port_segments_set(priv, LGM_GSWIP_CPU_PORT,
					  LGM_GSWIP_CPU_PORT_SEGMENTS);
	if (ret)
		return ret;

	ret = lgm_gswip_ctp_init(ds);
	if (ret)
		return ret;

	return lgm_gswip_cpu_pmac_init(priv);
}

static int lgm_gswip_port_enable(struct dsa_switch *ds, int port,
				 struct phy_device *phydev)
{
	return lgm_gswip_port_open(lgm_gswip_priv_get(ds), port);
}

static void lgm_gswip_port_disable(struct dsa_switch *ds, int port)
{
	if (lgm_gswip_port_close(lgm_gswip_priv_get(ds), port))
		dev_err(ds->dev, "failed to disable port %d\n", port);
}

static int lgm_gswip_port_mirror_write(struct dsa_switch *ds, int port)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	int ret;

	ret = lgm_gswip_port_ctp_write(ds, port);
	if (ret)
		return ret;

	return regmap_assign_bits(priv->gswip.gswip,
				  LGM_GSWIP_SDMA_BYPASS_PCE(port),
				  LGM_GSWIP_SDMA_BYPASS_PCE_EGRESS_MIRROR,
				  priv->mirror_egress & BIT(port));
}

static int lgm_gswip_monitor_port_write(struct lgm_gswip_priv *priv,
					unsigned int port)
{
	struct regmap *core = priv->gswip.gswip;
	int ret;

	ret = regmap_write(core, GSWIP_PCE_PMAP1,
			   FIELD_PREP(LGM_GSWIP_PCE_PMAP_1_PID, port));
	if (ret)
		return ret;

	return regmap_write(core, GSWIP_PCE_PMAP2,
			    FIELD_PREP(LGM_GSWIP_PCE_PMAP_2_QID, port));
}

static int lgm_gswip_port_mirror_add(struct dsa_switch *ds, int port,
				     struct dsa_mall_mirror_tc_entry *mirror,
				     bool ingress, struct netlink_ext_ack *extack)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	u16 *mirror_ports = ingress ? &priv->mirror_ingress :
				      &priv->mirror_egress;
	int ret;

	mutex_lock(&priv->bridge_lock);

	if (*mirror_ports & BIT(port)) {
		ret = -EEXIST;
		goto unlock;
	}

	if ((priv->mirror_ingress || priv->mirror_egress) &&
	    priv->mirror_port != mirror->to_local_port) {
		NL_SET_ERR_MSG_MOD(extack,
				   "The switch supports only one mirror port");
		ret = -EBUSY;
		goto unlock;
	}

	ret = lgm_gswip_monitor_port_write(priv, mirror->to_local_port);
	if (ret)
		goto unlock;

	priv->mirror_port = mirror->to_local_port;
	*mirror_ports |= BIT(port);

	ret = lgm_gswip_port_mirror_write(ds, port);
	if (ret)
		*mirror_ports &= ~BIT(port);

unlock:
	mutex_unlock(&priv->bridge_lock);

	return ret;
}

static void lgm_gswip_port_mirror_del(struct dsa_switch *ds, int port,
				      struct dsa_mall_mirror_tc_entry *mirror)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	u16 *mirror_ports = mirror->ingress ? &priv->mirror_ingress :
					      &priv->mirror_egress;
	int ret;

	mutex_lock(&priv->bridge_lock);

	*mirror_ports &= ~BIT(port);

	ret = lgm_gswip_port_mirror_write(ds, port);
	if (ret)
		dev_err(ds->dev, "failed to stop the mirror of port %d: %pe\n",
			port, ERR_PTR(ret));

	mutex_unlock(&priv->bridge_lock);
}

static const u16 lgm_gswip_flow_key_any[GSWIP_PCE_TBL_KEY_WORDS] = {
	[0] = LGM_GSWIP_FLOW_KEY0_ANY,
	[1 ... 5] = LGM_GSWIP_FLOW_KEY_ANY,
	[6] = LGM_GSWIP_FLOW_KEY6_ANY,
	[7] = LGM_GSWIP_FLOW_KEY_ANY,
	[8] = LGM_GSWIP_FLOW_KEY8_ANY,
	[9] = LGM_GSWIP_FLOW_KEY9_ANY,
	[10 ... 13] = LGM_GSWIP_FLOW_KEY_ANY,
	[16] = LGM_GSWIP_FLOW_KEY_ANY,
	[17] = LGM_GSWIP_FLOW_KEY17_ANY,
	[18] = LGM_GSWIP_FLOW_KEY_VID_ANY,
	[20] = LGM_GSWIP_FLOW_KEY_VID_ANY,
	[24] = LGM_GSWIP_FLOW_KEY_FLEX_ANY,
	[27] = LGM_GSWIP_FLOW_KEY_FLEX_ANY,
	[30] = LGM_GSWIP_FLOW_KEY_FLEX_ANY,
	[33] = LGM_GSWIP_FLOW_KEY_FLEX_ANY,
};

static u16 lgm_gswip_flow_pattern_table(enum lgm_gswip_flow_pattern pattern)
{
	switch (pattern) {
	case LGM_GSWIP_FLOW_PATTERN_SRC_IP:
	case LGM_GSWIP_FLOW_PATTERN_DST_IP:
		return LGM_GSWIP_TABLE_IP_LSB;
	case LGM_GSWIP_FLOW_PATTERN_DST_MAC:
		return LGM_GSWIP_TABLE_MAC_DA;
	case LGM_GSWIP_FLOW_PATTERN_SRC_MAC:
		return LGM_GSWIP_TABLE_MAC_SA;
	default:
		return LGM_GSWIP_TABLE_PROTOCOL;
	}
}

static unsigned long *
lgm_gswip_flow_pattern_map(struct lgm_gswip_priv *priv,
			   enum lgm_gswip_flow_pattern pattern,
			   unsigned int *size)
{
	switch (lgm_gswip_flow_pattern_table(pattern)) {
	case LGM_GSWIP_TABLE_IP_LSB:
		*size = LGM_GSWIP_NUM_IP_LSB_PATTERNS;
		return priv->ip_lsb_patterns;
	case LGM_GSWIP_TABLE_MAC_DA:
		*size = LGM_GSWIP_NUM_MAC_PATTERNS;
		return priv->mac_da_patterns;
	case LGM_GSWIP_TABLE_MAC_SA:
		*size = LGM_GSWIP_NUM_MAC_PATTERNS;
		return priv->mac_sa_patterns;
	default:
		*size = LGM_GSWIP_NUM_PROTOCOL_PATTERNS;
		return priv->protocol_patterns;
	}
}

static int lgm_gswip_flow_pattern_add(struct lgm_gswip_priv *priv,
				      enum lgm_gswip_flow_pattern pattern,
				      struct gswip_pce_table_entry *entry)
{
	unsigned int index, size;
	unsigned long *map;
	int ret;

	map = lgm_gswip_flow_pattern_map(priv, pattern, &size);
	index = find_first_zero_bit(map, size);
	if (index >= size)
		return -ENOSPC;

	entry->index = index;
	entry->valid = true;

	ret = gswip_pce_table_entry_write(&priv->gswip, entry);
	if (ret)
		return ret;

	__set_bit(index, map);

	return index;
}

static void lgm_gswip_flow_pattern_del(struct lgm_gswip_priv *priv,
				       enum lgm_gswip_flow_pattern pattern,
				       int index)
{
	struct gswip_pce_table_entry entry = {
		.index = index,
	};
	unsigned int size;
	unsigned long *map;

	if (index < 0)
		return;

	entry.table = lgm_gswip_flow_pattern_table(pattern);

	if (gswip_pce_table_entry_write(&priv->gswip, &entry))
		dev_err(priv->gswip.dev, "failed to clear flow pattern %u/%d\n",
			entry.table, index);

	map = lgm_gswip_flow_pattern_map(priv, pattern, &size);
	__clear_bit(index, map);
}

static void lgm_gswip_flow_rule_free(struct lgm_gswip_priv *priv,
				     struct lgm_gswip_flow_rule *rule)
{
	enum lgm_gswip_flow_pattern pattern;

	for (pattern = 0; pattern < LGM_GSWIP_FLOW_NUM_PATTERNS; pattern++)
		lgm_gswip_flow_pattern_del(priv, pattern,
					   rule->patterns[pattern]);

	if (rule->counter)
		__clear_bit(rule->counter, priv->flow_counters);

	kfree(rule);
}

static bool lgm_gswip_mask_is_nibbles(u32 mask)
{
	unsigned int shift;
	u32 nibble;

	for (shift = 0; shift < BITS_PER_TYPE(u32); shift += 4) {
		nibble = (mask >> shift) & 0xf;
		if (nibble && nibble != 0xf)
			return false;
	}

	return true;
}

static int lgm_gswip_flow_mac_pattern_set(struct gswip_pce_table_entry *entry,
					  u16 table, const u8 *addr,
					  const u8 *mask)
{
	unsigned int nibble;
	u8 bits;

	entry->table = table;
	entry->key[0] = addr[4] << 8 | addr[5];
	entry->key[1] = addr[2] << 8 | addr[3];
	entry->key[2] = addr[0] << 8 | addr[1];

	for (nibble = 0; nibble < 2 * ETH_ALEN; nibble++) {
		bits = mask[ETH_ALEN - 1 - nibble / 2] >> (nibble % 2 * 4) & 0xf;
		if (bits == 0xf)
			continue;
		if (bits)
			return -EOPNOTSUPP;

		entry->mask[0] |= BIT(nibble);
	}

	return 0;
}

static void lgm_gswip_flow_ip_pattern_set(struct gswip_pce_table_entry *entry,
					  __be32 addr, __be32 mask)
{
	u32 host_addr = be32_to_cpu(addr);
	u32 host_mask = be32_to_cpu(mask);

	entry->table = LGM_GSWIP_TABLE_IP_LSB;
	entry->key[0] = lower_16_bits(host_addr);
	entry->key[1] = upper_16_bits(host_addr);
	entry->mask[0] = ~lower_16_bits(host_mask);
	entry->mask[1] = ~upper_16_bits(host_mask);
	entry->mask[2] = LGM_GSWIP_IP_LSB_IPV4_HIGH_ANY;
	entry->mask[3] = LGM_GSWIP_IP_LSB_IPV4_HIGH_ANY;
}

static int lgm_gswip_flow_match_parse(struct flow_rule *frule,
				      struct lgm_gswip_flow_match *match,
				      struct netlink_ext_ack *extack)
{
	struct gswip_pce_table_entry *patterns = match->patterns;
	u64 unsupported_keys;
	u16 addr_type = 0;

	unsupported_keys = frule->match.dissector->used_keys &
			   ~(BIT_ULL(FLOW_DISSECTOR_KEY_CONTROL) |
			     BIT_ULL(FLOW_DISSECTOR_KEY_BASIC) |
			     BIT_ULL(FLOW_DISSECTOR_KEY_IPV4_ADDRS) |
			     BIT_ULL(FLOW_DISSECTOR_KEY_IPV6_ADDRS) |
			     BIT_ULL(FLOW_DISSECTOR_KEY_ETH_ADDRS));
	if (unsupported_keys) {
		NL_SET_ERR_MSG_FMT_MOD(extack, "Unsupported keys used: 0x%llx",
				       unsupported_keys);
		return -EOPNOTSUPP;
	}

	if (flow_rule_match_key(frule, FLOW_DISSECTOR_KEY_CONTROL)) {
		struct flow_match_control control;

		flow_rule_match_control(frule, &control);
		if (control.mask->flags) {
			NL_SET_ERR_MSG_MOD(extack, "Unsupported control flags");
			return -EOPNOTSUPP;
		}

		addr_type = control.key->addr_type;
	}

	if (addr_type == FLOW_DISSECTOR_KEY_IPV6_ADDRS) {
		NL_SET_ERR_MSG_MOD(extack, "IPv6 addresses are not supported");
		return -EOPNOTSUPP;
	}

	if (flow_rule_match_key(frule, FLOW_DISSECTOR_KEY_BASIC)) {
		struct flow_match_basic basic;

		flow_rule_match_basic(frule, &basic);

		if (basic.mask->n_proto) {
			if (basic.mask->n_proto != htons(0xffff)) {
				NL_SET_ERR_MSG_MOD(extack,
						   "Only an exact EtherType is supported");
				return -EOPNOTSUPP;
			}

			match->used[LGM_GSWIP_FLOW_PATTERN_ETHERTYPE] = true;
			patterns[LGM_GSWIP_FLOW_PATTERN_ETHERTYPE].table =
				LGM_GSWIP_TABLE_PROTOCOL;
			patterns[LGM_GSWIP_FLOW_PATTERN_ETHERTYPE].key[0] =
				ntohs(basic.key->n_proto);
		}

		if (basic.mask->ip_proto) {
			if (basic.mask->ip_proto != 0xff) {
				NL_SET_ERR_MSG_MOD(extack,
						   "Only an exact IP protocol is supported");
				return -EOPNOTSUPP;
			}

			match->used[LGM_GSWIP_FLOW_PATTERN_PROTOCOL] = true;
			patterns[LGM_GSWIP_FLOW_PATTERN_PROTOCOL].table =
				LGM_GSWIP_TABLE_PROTOCOL;
			patterns[LGM_GSWIP_FLOW_PATTERN_PROTOCOL].key[0] =
				LGM_GSWIP_PROTOCOL_IP_INNER_ANY | basic.key->ip_proto;
			patterns[LGM_GSWIP_FLOW_PATTERN_PROTOCOL].mask[0] =
				LGM_GSWIP_PROTOCOL_IP_OUTER_ONLY_MASK;
		}
	}

	if (flow_rule_match_key(frule, FLOW_DISSECTOR_KEY_ETH_ADDRS)) {
		enum lgm_gswip_flow_pattern dst = LGM_GSWIP_FLOW_PATTERN_DST_MAC;
		enum lgm_gswip_flow_pattern src = LGM_GSWIP_FLOW_PATTERN_SRC_MAC;
		struct flow_match_eth_addrs eth;
		int ret = 0;

		flow_rule_match_eth_addrs(frule, &eth);

		if (!is_zero_ether_addr(eth.mask->dst)) {
			match->used[dst] = true;
			ret = lgm_gswip_flow_mac_pattern_set(&patterns[dst],
							     LGM_GSWIP_TABLE_MAC_DA,
							     eth.key->dst,
							     eth.mask->dst);
		}

		if (!ret && !is_zero_ether_addr(eth.mask->src)) {
			match->used[src] = true;
			ret = lgm_gswip_flow_mac_pattern_set(&patterns[src],
							     LGM_GSWIP_TABLE_MAC_SA,
							     eth.key->src,
							     eth.mask->src);
		}

		if (ret) {
			NL_SET_ERR_MSG_MOD(extack,
					   "MAC masks must cover whole nibbles");
			return ret;
		}
	}

	if (addr_type == FLOW_DISSECTOR_KEY_IPV4_ADDRS) {
		struct flow_match_ipv4_addrs addrs;

		flow_rule_match_ipv4_addrs(frule, &addrs);

		if (!lgm_gswip_mask_is_nibbles(be32_to_cpu(addrs.mask->src)) ||
		    !lgm_gswip_mask_is_nibbles(be32_to_cpu(addrs.mask->dst))) {
			NL_SET_ERR_MSG_MOD(extack,
					   "IPv4 masks must cover whole nibbles");
			return -EOPNOTSUPP;
		}

		if (addrs.mask->src) {
			match->used[LGM_GSWIP_FLOW_PATTERN_SRC_IP] = true;
			lgm_gswip_flow_ip_pattern_set(&patterns[LGM_GSWIP_FLOW_PATTERN_SRC_IP],
						      addrs.key->src,
						      addrs.mask->src);
		}

		if (addrs.mask->dst) {
			match->used[LGM_GSWIP_FLOW_PATTERN_DST_IP] = true;
			lgm_gswip_flow_ip_pattern_set(&patterns[LGM_GSWIP_FLOW_PATTERN_DST_IP],
						      addrs.key->dst,
						      addrs.mask->dst);
		}
	}

	return 0;
}

static void lgm_gswip_flow_port_map_set(struct gswip_pce_table_entry *entry,
					const unsigned long *bridge_ports)
{
	entry->val[0] |= LGM_GSWIP_FLOW_VAL0_PORT_MAP;
	entry->val[4] |= FIELD_PREP(LGM_GSWIP_FLOW_VAL4_PORT_MAP_SOURCE,
				    LGM_GSWIP_FLOW_PORT_MAP_OF_RULE);
	lgm_gswip_port_map_words_set(&entry->val[LGM_GSWIP_FLOW_PORT_MAP_VAL],
				     bridge_ports);
}

static void lgm_gswip_flow_trap_set(struct gswip_pce_table_entry *entry,
				    int port)
{
	DECLARE_BITMAP(bridge_ports, LGM_GSWIP_NUM_BRIDGE_PORTS) = {};

	__set_bit(lgm_gswip_cpu_bridge_port(port), bridge_ports);
	entry->val[0] |= LGM_GSWIP_FLOW_VAL0_CROSS_VLAN |
			 LGM_GSWIP_FLOW_VAL0_CROSS_STATE;
	entry->val[3] |= LGM_GSWIP_FLOW_VAL3_CROSS_VLAN;
	entry->val[4] |= LGM_GSWIP_FLOW_VAL4_CROSS_STATE;
	lgm_gswip_flow_port_map_set(entry, bridge_ports);
}

static int lgm_gswip_flow_action_parse(struct dsa_switch *ds, int port,
				       struct flow_rule *frule,
				       struct gswip_pce_table_entry *entry,
				       struct netlink_ext_ack *extack)
{
	DECLARE_BITMAP(bridge_ports, LGM_GSWIP_NUM_BRIDGE_PORTS) = {};
	const struct flow_action_entry *act;
	struct dsa_port *to_dp;
	unsigned int i;

	if (!flow_action_basic_hw_stats_check(&frule->action, extack))
		return -EOPNOTSUPP;

	if (frule->action.num_entries != 1) {
		NL_SET_ERR_MSG_MOD(extack, "Only one action is supported");
		return -EOPNOTSUPP;
	}

	act = &frule->action.entries[0];

	switch (act->id) {
	case FLOW_ACTION_ACCEPT:
		for (i = 0; i < LGM_GSWIP_FLOW_PORT_MAP_WORDS; i++)
			entry->val[LGM_GSWIP_FLOW_PORT_MAP_VAL + i] = U16_MAX;
		return 0;
	case FLOW_ACTION_DROP:
		break;
	case FLOW_ACTION_TRAP:
		lgm_gswip_flow_trap_set(entry, port);
		return 0;
	case FLOW_ACTION_REDIRECT:
		to_dp = dsa_port_from_netdev(act->dev);
		if (IS_ERR(to_dp) || to_dp->ds != ds || !dsa_port_is_user(to_dp)) {
			NL_SET_ERR_MSG_MOD(extack,
					   "Can only redirect to a port of this switch");
			return -EOPNOTSUPP;
		}

		__set_bit(to_dp->index, bridge_ports);
		break;
	default:
		NL_SET_ERR_MSG_MOD(extack, "Unsupported action");
		return -EOPNOTSUPP;
	}

	lgm_gswip_flow_port_map_set(entry, bridge_ports);

	return 0;
}

static u16 lgm_gswip_flow_key_pattern(const struct lgm_gswip_flow_rule *rule,
				      enum lgm_gswip_flow_pattern pattern)
{
	if (rule->patterns[pattern] < 0)
		return LGM_GSWIP_FLOW_PATTERN_ANY;

	return rule->patterns[pattern];
}

static void lgm_gswip_flow_key_set(struct lgm_gswip_flow_rule *rule)
{
	u16 *key = rule->entry.key;

	memcpy(key, lgm_gswip_flow_key_any, sizeof(rule->entry.key));

	key[0] = FIELD_PREP(LGM_GSWIP_FLOW_KEY0_PORT, rule->port);
	key[LGM_GSWIP_FLOW_MAC_KEY] =
		FIELD_PREP(LGM_GSWIP_FLOW_KEY_MAC_DA,
			   lgm_gswip_flow_key_pattern(rule,
						      LGM_GSWIP_FLOW_PATTERN_DST_MAC)) |
		FIELD_PREP(LGM_GSWIP_FLOW_KEY_MAC_SA,
			   lgm_gswip_flow_key_pattern(rule,
						      LGM_GSWIP_FLOW_PATTERN_SRC_MAC));
	key[1] = FIELD_PREP(LGM_GSWIP_FLOW_KEY1_PROTOCOL,
			    lgm_gswip_flow_key_pattern(rule,
						       LGM_GSWIP_FLOW_PATTERN_PROTOCOL)) |
		 FIELD_PREP(LGM_GSWIP_FLOW_KEY1_ETHERTYPE,
			    lgm_gswip_flow_key_pattern(rule,
						       LGM_GSWIP_FLOW_PATTERN_ETHERTYPE));
	key[LGM_GSWIP_FLOW_SRC_IP_KEY] =
		FIELD_PREP(LGM_GSWIP_FLOW_KEY_IP_MSB,
			   LGM_GSWIP_FLOW_PATTERN_ANY) |
		FIELD_PREP(LGM_GSWIP_FLOW_KEY_IP_LSB,
			   lgm_gswip_flow_key_pattern(rule,
						      LGM_GSWIP_FLOW_PATTERN_SRC_IP));
	key[LGM_GSWIP_FLOW_DST_IP_KEY] =
		FIELD_PREP(LGM_GSWIP_FLOW_KEY_IP_MSB,
			   LGM_GSWIP_FLOW_PATTERN_ANY) |
		FIELD_PREP(LGM_GSWIP_FLOW_KEY_IP_LSB,
			   lgm_gswip_flow_key_pattern(rule,
						      LGM_GSWIP_FLOW_PATTERN_DST_IP));
}

static int lgm_gswip_flow_counter_read(struct lgm_gswip_priv *priv,
				       unsigned int counter, u32 *packets)
{
	return lgm_gswip_bm_table_read(priv, LGM_GSWIP_BM_TABLE_FLOW_RX,
				       FIELD_PREP(LGM_GSWIP_BM_RMON_INDEX,
						  counter),
				       packets, 1);
}

static int lgm_gswip_flow_rules_write(struct lgm_gswip_priv *priv)
{
	struct lgm_gswip_flow_rule *rule;
	unsigned int index = 0;
	int ret;

	lockdep_assert_held(&priv->flow_lock);

	list_for_each_entry(rule, &priv->flow_rules, list) {
		rule->entry.index = index++;

		ret = gswip_pce_table_entry_write(&priv->gswip, &rule->entry);
		if (ret)
			return ret;
	}

	return lgm_gswip_flow_clear(priv, index);
}

static struct lgm_gswip_flow_rule *
lgm_gswip_flow_rule_find(struct lgm_gswip_priv *priv, int port,
			 unsigned long cookie)
{
	struct lgm_gswip_flow_rule *rule;

	list_for_each_entry(rule, &priv->flow_rules, list)
		if (rule->port == port && rule->cookie == cookie)
			return rule;

	return NULL;
}

static void lgm_gswip_flow_rule_insert(struct lgm_gswip_priv *priv,
				       struct lgm_gswip_flow_rule *rule)
{
	struct lgm_gswip_flow_rule *pos;

	list_for_each_entry(pos, &priv->flow_rules, list) {
		if (pos->prio > rule->prio) {
			list_add_tail(&rule->list, &pos->list);
			return;
		}
	}

	list_add_tail(&rule->list, &priv->flow_rules);
}

static int lgm_gswip_flow_rule_prepare(struct lgm_gswip_priv *priv,
				       struct lgm_gswip_flow_rule *rule,
				       struct lgm_gswip_flow_match *match)
{
	enum lgm_gswip_flow_pattern pattern;
	int ret;

	for (pattern = 0; pattern < LGM_GSWIP_FLOW_NUM_PATTERNS; pattern++) {
		if (!match->used[pattern])
			continue;

		ret = lgm_gswip_flow_pattern_add(priv, pattern,
						 &match->patterns[pattern]);
		if (ret < 0)
			return ret;

		rule->patterns[pattern] = ret;
	}

	rule->counter = find_next_zero_bit(priv->flow_counters,
					   LGM_GSWIP_FLOW_NUM_GLOBAL_RULES + 1,
					   1);
	if (rule->counter > LGM_GSWIP_FLOW_NUM_GLOBAL_RULES) {
		rule->counter = 0;
		return -ENOSPC;
	}

	__set_bit(rule->counter, priv->flow_counters);

	ret = lgm_gswip_flow_counter_read(priv, rule->counter, &rule->packets);
	if (ret)
		return ret;

	rule->entry.val[1] |= FIELD_PREP(LGM_GSWIP_FLOW_VAL1_COUNTER,
					 rule->counter);
	rule->entry.val[4] |= LGM_GSWIP_FLOW_VAL4_COUNTER;
	lgm_gswip_flow_key_set(rule);

	return 0;
}

static int lgm_gswip_cls_flower_add(struct dsa_switch *ds, int port,
				    struct flow_cls_offload *cls, bool ingress)
{
	struct flow_rule *frule = flow_cls_offload_flow_rule(cls);
	struct netlink_ext_ack *extack = cls->common.extack;
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	struct lgm_gswip_flow_match match = {};
	struct lgm_gswip_flow_rule *rule;
	enum lgm_gswip_flow_pattern pattern;
	int ret;

	if (!ingress) {
		NL_SET_ERR_MSG_MOD(extack, "Only ingress rules are supported");
		return -EOPNOTSUPP;
	}

	rule = kzalloc(sizeof(*rule), GFP_KERNEL);
	if (!rule)
		return -ENOMEM;

	rule->cookie = cls->cookie;
	rule->prio = cls->common.prio;
	rule->port = port;
	rule->entry.table = LGM_GSWIP_TABLE_FLOW;
	rule->entry.valid = true;
	for (pattern = 0; pattern < LGM_GSWIP_FLOW_NUM_PATTERNS; pattern++)
		rule->patterns[pattern] = -1;

	ret = lgm_gswip_flow_match_parse(frule, &match, extack);
	if (!ret)
		ret = lgm_gswip_flow_action_parse(ds, port, frule,
						  &rule->entry, extack);
	if (ret) {
		kfree(rule);
		return ret;
	}

	mutex_lock(&priv->flow_lock);

	if (list_count_nodes(&priv->flow_rules) >=
	    LGM_GSWIP_FLOW_NUM_GLOBAL_RULES) {
		NL_SET_ERR_MSG_MOD(extack, "The flow table is full");
		kfree(rule);
		ret = -ENOSPC;
		goto unlock;
	}

	ret = lgm_gswip_flow_rule_prepare(priv, rule, &match);
	if (ret) {
		lgm_gswip_flow_rule_free(priv, rule);
		goto unlock;
	}

	lgm_gswip_flow_rule_insert(priv, rule);

	ret = lgm_gswip_flow_rules_write(priv);
	if (!ret)
		goto unlock;

	list_del(&rule->list);
	lgm_gswip_flow_rules_write(priv);
	lgm_gswip_flow_rule_free(priv, rule);

unlock:
	mutex_unlock(&priv->flow_lock);

	return ret;
}

static int lgm_gswip_cls_flower_del(struct dsa_switch *ds, int port,
				    struct flow_cls_offload *cls, bool ingress)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	struct lgm_gswip_flow_rule *rule;
	int ret;

	mutex_lock(&priv->flow_lock);

	rule = lgm_gswip_flow_rule_find(priv, port, cls->cookie);
	if (!rule) {
		ret = -ENOENT;
		goto unlock;
	}

	list_del(&rule->list);
	ret = lgm_gswip_flow_rules_write(priv);
	lgm_gswip_flow_rule_free(priv, rule);

unlock:
	mutex_unlock(&priv->flow_lock);

	return ret;
}

static int lgm_gswip_cls_flower_stats(struct dsa_switch *ds, int port,
				      struct flow_cls_offload *cls,
				      bool ingress)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	struct lgm_gswip_flow_rule *rule;
	u32 packets;
	int ret;

	mutex_lock(&priv->flow_lock);

	rule = lgm_gswip_flow_rule_find(priv, port, cls->cookie);
	if (!rule) {
		ret = -ENOENT;
		goto unlock;
	}

	ret = lgm_gswip_flow_counter_read(priv, rule->counter, &packets);
	if (ret)
		goto unlock;

	flow_stats_update(&cls->stats, 0, packets - rule->packets, 0, 0,
			  FLOW_ACTION_HW_STATS_IMMEDIATE);
	rule->packets = packets;

unlock:
	mutex_unlock(&priv->flow_lock);

	return ret;
}

static int lgm_gswip_link_local_trap_add(struct dsa_switch *ds, int port)
{
	static const u8 link_local_mask[ETH_ALEN] = {
		0xff, 0xff, 0xff, 0xff, 0xff, 0xf0
	};
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	struct lgm_gswip_flow_match match = {};
	enum lgm_gswip_flow_pattern pattern;
	struct lgm_gswip_flow_rule *rule;
	int ret;

	lockdep_assert_held(&priv->flow_lock);

	rule = kzalloc(sizeof(*rule), GFP_KERNEL);
	if (!rule)
		return -ENOMEM;

	rule->port = port;
	rule->entry.table = LGM_GSWIP_TABLE_FLOW;
	rule->entry.valid = true;
	for (pattern = 0; pattern < LGM_GSWIP_FLOW_NUM_PATTERNS; pattern++)
		rule->patterns[pattern] = -1;

	match.used[LGM_GSWIP_FLOW_PATTERN_DST_MAC] = true;
	ret = lgm_gswip_flow_mac_pattern_set(&match.patterns[LGM_GSWIP_FLOW_PATTERN_DST_MAC],
					     LGM_GSWIP_TABLE_MAC_DA,
					     eth_reserved_addr_base,
					     link_local_mask);
	if (ret) {
		kfree(rule);
		return ret;
	}

	lgm_gswip_flow_trap_set(&rule->entry, port);

	ret = lgm_gswip_flow_rule_prepare(priv, rule, &match);
	if (ret) {
		lgm_gswip_flow_rule_free(priv, rule);
		return ret;
	}

	lgm_gswip_flow_rule_insert(priv, rule);

	return 0;
}

static int lgm_gswip_link_local_traps_init(struct dsa_switch *ds)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	struct dsa_port *dp;
	int ret;

	mutex_lock(&priv->flow_lock);

	dsa_switch_for_each_user_port(dp, ds) {
		ret = lgm_gswip_link_local_trap_add(ds, dp->index);
		if (ret)
			goto unlock;
	}

	ret = lgm_gswip_flow_rules_write(priv);

unlock:
	mutex_unlock(&priv->flow_lock);

	return ret;
}

static void lgm_gswip_flow_rules_free(struct lgm_gswip_priv *priv)
{
	struct lgm_gswip_flow_rule *rule, *tmp;

	mutex_lock(&priv->flow_lock);

	list_for_each_entry_safe(rule, tmp, &priv->flow_rules, list) {
		list_del(&rule->list);
		lgm_gswip_flow_rule_free(priv, rule);
	}

	mutex_unlock(&priv->flow_lock);
}

static int lgm_gswip_setup(struct dsa_switch *ds)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	struct dsa_port *dp;
	int ret, err;

	if (!dsa_is_cpu_port(ds, LGM_GSWIP_CPU_PORT))
		return dev_err_probe(ds->dev, -EINVAL,
				     "the CPU port must be port %d\n",
				     LGM_GSWIP_CPU_PORT);

	ds->max_num_bridges = lgm_gswip_num_fids(priv) -
			      LGM_GSWIP_BRIDGE_FID_FIRST;
	ds->fdb_isolation = true;
	ds->assisted_learning_on_cpu_port = true;
	ds->untag_vlan_aware_bridge_pvid = true;

	ret = lgm_gswip_ageing_init(ds);
	if (ret)
		return ret;

	dsa_switch_for_each_user_port(dp, ds) {
		if (!priv->ext_pcs[dp->index])
			continue;

		ret = lgm_gswip_ext_mac_init(priv, dp->index);
		if (ret)
			return ret;
	}

	ret = lgm_gswip_core_enable(priv, false);
	if (ret)
		return ret;

	ret = lgm_gswip_tables_init(ds);
	err = lgm_gswip_core_enable(priv, true);
	if (ret || err)
		return ret ?: err;

	ret = lgm_gswip_mac_table_clear(priv);
	if (ret)
		return dev_err_probe(ds->dev, ret,
				     "failed to flush the MAC table\n");

	ret = regmap_clear_bits(priv->gswip.gswip, GSWIP_PCE_GCTRL_0,
				LGM_GSWIP_PCE_GCTRL_0_PLIMMOD);
	if (ret)
		return ret;

	ret = lgm_gswip_link_local_traps_init(ds);
	if (ret) {
		lgm_gswip_flow_rules_free(priv);
		return dev_err_probe(ds->dev, ret,
				     "failed to install the link-local traps\n");
	}

	return 0;
}

static void lgm_gswip_teardown(struct dsa_switch *ds)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);

	struct dsa_port *dp;

	dsa_switch_for_each_user_port(dp, ds) {
		if (priv->ext_pcs[dp->index])
			cancel_delayed_work_sync(&priv->ext_mac[dp->index].rx_enable);
	}

	cancel_work_sync(&priv->host_flood_work);
	lgm_gswip_flow_rules_free(priv);
}

static void lgm_gswip_port_bridge_remove(struct dsa_switch *ds, int port,
					 unsigned int bridge_num)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	int ret;

	lockdep_assert_held(&priv->bridge_lock);

	priv->user_ports[port].bridge_num = 0;
	priv->user_ports[port].learning = false;
	priv->user_ports[port].locked = false;
	priv->user_ports[port].no_flood_uc = false;
	priv->user_ports[port].no_flood_mc = false;
	priv->user_ports[port].no_flood_bc = false;
	lgm_gswip_port_vlans_clear(&priv->user_ports[port].vlans);

	ret = lgm_gswip_port_vlans_write(ds, port);
	if (ret)
		dev_err(ds->dev, "failed to isolate port %d: %pe\n", port,
			ERR_PTR(ret));

	ret = lgm_gswip_bridge_members_write(ds, bridge_num);
	if (ret)
		dev_err(ds->dev,
			"failed to remove port %d from its bridge: %pe\n", port,
			ERR_PTR(ret));

	if (lgm_gswip_bridge_has_member(ds, bridge_num))
		lgm_gswip_bridge_port_flush(ds, port);
	else
		lgm_gswip_fid_flush(ds, lgm_gswip_bridge_fid(bridge_num));
}

static int lgm_gswip_port_bridge_join(struct dsa_switch *ds, int port,
				      struct dsa_bridge bridge,
				      bool *tx_fwd_offload,
				      struct netlink_ext_ack *extack)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	int ret;

	mutex_lock(&priv->bridge_lock);

	if (!lgm_gswip_bridge_has_member(ds, bridge.num)) {
		ret = lgm_gswip_bridge_write(priv,
					     lgm_gswip_bridge_fid(bridge.num));
		if (ret)
			goto unlock;
	}

	priv->user_ports[port].bridge_num = bridge.num;
	priv->user_ports[port].upper_vlan_fid = lgm_gswip_bridge_fid(bridge.num);

	ret = lgm_gswip_bridge_members_write(ds, bridge.num);
	if (!ret)
		goto unlock;

	NL_SET_ERR_MSG_MOD(extack, "Failed to write the bridge ports");
	lgm_gswip_port_bridge_remove(ds, port, bridge.num);

unlock:
	mutex_unlock(&priv->bridge_lock);

	return ret;
}

static void lgm_gswip_port_bridge_leave(struct dsa_switch *ds, int port,
					struct dsa_bridge bridge)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);

	mutex_lock(&priv->bridge_lock);

	lgm_gswip_port_bridge_remove(ds, port, bridge.num);

	mutex_unlock(&priv->bridge_lock);
}

static void lgm_gswip_port_stp_state_set(struct dsa_switch *ds, int port,
					 u8 state)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	int ret;

	if (!dsa_is_user_port(ds, port))
		return;

	mutex_lock(&priv->bridge_lock);

	priv->user_ports[port].stp_state = state;

	ret = lgm_gswip_user_bridge_port_write(ds, port);
	if (ret)
		dev_err(ds->dev, "failed to set the state of port %d: %pe\n",
			port, ERR_PTR(ret));

	mutex_unlock(&priv->bridge_lock);
}

static int lgm_gswip_port_vlan_filtering(struct dsa_switch *ds, int port,
					 bool vlan_filtering,
					 struct netlink_ext_ack *extack)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	struct lgm_gswip_port_vlans *vlans;
	int ret = 0;

	if (!dsa_is_user_port(ds, port))
		return 0;

	mutex_lock(&priv->bridge_lock);

	vlans = &priv->user_ports[port].vlans;
	if (vlans->filtering == vlan_filtering)
		goto unlock;

	vlans->filtering = vlan_filtering;

	ret = lgm_gswip_port_vlans_write(ds, port);
	if (ret) {
		vlans->filtering = !vlan_filtering;
		NL_SET_ERR_MSG_MOD(extack, "Failed to write the VLAN tables");
		goto unlock;
	}

	lgm_gswip_bridge_port_flush(ds, port);

unlock:
	mutex_unlock(&priv->bridge_lock);

	return ret;
}

static int lgm_gswip_port_vlan_add(struct dsa_switch *ds, int port,
				   const struct switchdev_obj_port_vlan *vlan,
				   struct netlink_ext_ack *extack)
{
	bool untagged = vlan->flags & BRIDGE_VLAN_INFO_UNTAGGED;
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	bool pvid = vlan->flags & BRIDGE_VLAN_INFO_PVID;
	bool was_member, was_untagged;
	struct lgm_gswip_port_vlans *vlans;
	u16 old_pvid;
	int ret = 0;

	if (!dsa_is_user_port(ds, port))
		return 0;

	mutex_lock(&priv->bridge_lock);

	vlans = &priv->user_ports[port].vlans;
	was_member = test_bit(vlan->vid, vlans->members);
	was_untagged = test_bit(vlan->vid, vlans->untagged);
	old_pvid = vlans->pvid;

	__set_bit(vlan->vid, vlans->members);
	__assign_bit(vlan->vid, vlans->untagged, untagged);
	if (pvid)
		vlans->pvid = vlan->vid;
	else if (vlans->pvid == vlan->vid)
		vlans->pvid = 0;

	if (!lgm_gswip_port_vlans_active(&priv->user_ports[port]))
		goto unlock;

	ret = lgm_gswip_port_vlans_write(ds, port);
	if (!ret)
		goto unlock;

	__assign_bit(vlan->vid, vlans->members, was_member);
	__assign_bit(vlan->vid, vlans->untagged, was_untagged);
	vlans->pvid = old_pvid;
	NL_SET_ERR_MSG_MOD(extack, "Failed to write the VLAN tables");

unlock:
	mutex_unlock(&priv->bridge_lock);

	return ret;
}

static int lgm_gswip_port_vlan_del(struct dsa_switch *ds, int port,
				   const struct switchdev_obj_port_vlan *vlan)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	struct lgm_gswip_port_vlans *vlans;
	bool was_untagged;
	u16 old_pvid;
	int ret = 0;

	if (!dsa_is_user_port(ds, port))
		return 0;

	mutex_lock(&priv->bridge_lock);

	vlans = &priv->user_ports[port].vlans;
	if (!test_bit(vlan->vid, vlans->members))
		goto unlock;

	was_untagged = test_bit(vlan->vid, vlans->untagged);
	old_pvid = vlans->pvid;

	__clear_bit(vlan->vid, vlans->members);
	__clear_bit(vlan->vid, vlans->untagged);
	if (vlans->pvid == vlan->vid)
		vlans->pvid = 0;

	if (!lgm_gswip_port_vlans_active(&priv->user_ports[port]))
		goto unlock;

	ret = lgm_gswip_port_vlans_write(ds, port);
	if (!ret) {
		lgm_gswip_bridge_port_vid_flush(ds, port, vlan->vid);
		goto unlock;
	}

	__set_bit(vlan->vid, vlans->members);
	__assign_bit(vlan->vid, vlans->untagged, was_untagged);
	vlans->pvid = old_pvid;

unlock:
	mutex_unlock(&priv->bridge_lock);

	return ret;
}

static void lgm_gswip_port_fast_age(struct dsa_switch *ds, int port)
{
	if (dsa_is_user_port(ds, port))
		lgm_gswip_bridge_port_flush(ds, port);
}

static int lgm_gswip_port_pre_bridge_flags(struct dsa_switch *ds, int port,
					   struct switchdev_brport_flags flags,
					   struct netlink_ext_ack *extack)
{
	const unsigned long flood = BR_FLOOD | BR_MCAST_FLOOD | BR_BCAST_FLOOD;

	if (flags.mask & ~(BR_LEARNING | BR_PORT_LOCKED | flood))
		return -EINVAL;

	return 0;
}

static int lgm_gswip_port_bridge_flags(struct dsa_switch *ds, int port,
				       struct switchdev_brport_flags flags,
				       struct netlink_ext_ack *extack)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	struct lgm_gswip_user_port *user_port = &priv->user_ports[port];
	int ret;

	ret = lgm_gswip_port_pre_bridge_flags(ds, port, flags, extack);
	if (ret)
		return ret;

	mutex_lock(&priv->bridge_lock);

	if (flags.mask & BR_LEARNING)
		user_port->learning = flags.val & BR_LEARNING;
	if (flags.mask & BR_FLOOD)
		user_port->no_flood_uc = !(flags.val & BR_FLOOD);
	if (flags.mask & BR_MCAST_FLOOD)
		user_port->no_flood_mc = !(flags.val & BR_MCAST_FLOOD);
	if (flags.mask & BR_BCAST_FLOOD)
		user_port->no_flood_bc = !(flags.val & BR_BCAST_FLOOD);
	if (flags.mask & BR_PORT_LOCKED)
		user_port->locked = flags.val & BR_PORT_LOCKED;

	ret = lgm_gswip_user_bridge_port_write(ds, port);
	if (ret || !(flags.mask & flags.val & BR_PORT_LOCKED))
		goto unlock;

	lgm_gswip_bridge_port_flush(ds, port);

unlock:
	mutex_unlock(&priv->bridge_lock);

	return ret;
}

static int lgm_gswip_port_max_frame_len(struct lgm_gswip_priv *priv, int port,
					unsigned int *len)
{
	u32 val;
	int ret;

	if (port == LGM_GSWIP_CPU_PORT) {
		u32 base = lgm_gswip_pmac_reg_base[LGM_GSWIP_CPU_PMAC];

		ret = regmap_read(priv->gswip.gswip,
				  LGM_GSWIP_PMAC_CTRL_1(base), &val);
		if (ret)
			return ret;

		*len = FIELD_GET(LGM_GSWIP_PMAC_CTRL_1_MAX_LEN, val);

		return 0;
	}

	ret = regmap_read(priv->adaption,
			  LGM_GSWIP_MAC_REG(port, LGM_GSWIP_MAC_MTU_CFG), &val);
	if (ret)
		return ret;

	*len = FIELD_GET(LGM_GSWIP_MAC_MTU_CFG_LEN, val);

	return 0;
}

static int lgm_gswip_port_change_mtu(struct dsa_switch *ds, int port,
				     int new_mtu)
{
	unsigned int frame_len = new_mtu + VLAN_ETH_HLEN + VLAN_HLEN +
				 ETH_FCS_LEN;
	unsigned int max_frame_len;
	int ret;

	ret = lgm_gswip_port_max_frame_len(lgm_gswip_priv_get(ds), port,
					   &max_frame_len);
	if (ret)
		return ret;

	if (frame_len > max_frame_len)
		return -ERANGE;

	return 0;
}

static int lgm_gswip_port_max_mtu(struct dsa_switch *ds, int port)
{
	return LGM_GSWIP_MAX_FRAME_LEN - VLAN_ETH_HLEN - VLAN_HLEN -
	       ETH_FCS_LEN;
}

#define LGM_GSWIP_RMON_COUNTER(_name, _table, _offset, _num_words)	\
	{ .name = _name, .table = _table, .offset = _offset,		\
	  .num_words = _num_words }

static const struct lgm_gswip_rmon_counter lgm_gswip_rmon_counters[] = {
	LGM_GSWIP_RMON_COUNTER("rx_size_64_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_RX, 0x00, 1),
	LGM_GSWIP_RMON_COUNTER("rx_size_65_127_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_RX, 0x01, 1),
	LGM_GSWIP_RMON_COUNTER("rx_size_128_255_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_RX, 0x02, 1),
	LGM_GSWIP_RMON_COUNTER("rx_size_256_511_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_RX, 0x03, 1),
	LGM_GSWIP_RMON_COUNTER("rx_size_512_1023_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_RX, 0x04, 1),
	LGM_GSWIP_RMON_COUNTER("rx_size_1024_max_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_RX, 0x05, 1),
	LGM_GSWIP_RMON_COUNTER("rx_unicast_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_RX,
			       LGM_GSWIP_RMON_UNICAST, 1),
	LGM_GSWIP_RMON_COUNTER("rx_multicast_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_RX, 0x07, 1),
	LGM_GSWIP_RMON_COUNTER("rx_broadcast_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_RX,
			       LGM_GSWIP_RMON_BROADCAST, 1),
	LGM_GSWIP_RMON_COUNTER("rx_good_bytes",
			       LGM_GSWIP_BM_TABLE_CTP_RX, 0x0a, 2),
	LGM_GSWIP_RMON_COUNTER("rx_undersize_good_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_RX, 0x08, 1),
	LGM_GSWIP_RMON_COUNTER("rx_oversize_good_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_RX, 0x09, 1),
	LGM_GSWIP_RMON_COUNTER("rx_filtered_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_RX, 0x0d, 1),
	LGM_GSWIP_RMON_COUNTER("rx_extended_vlan_discard_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_RX, 0x0e, 1),
	LGM_GSWIP_RMON_COUNTER("rx_fcs_error_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_RX, 0x0f, 1),
	LGM_GSWIP_RMON_COUNTER("rx_undersize_error_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_RX, 0x10, 1),
	LGM_GSWIP_RMON_COUNTER("rx_oversize_error_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_RX, 0x11, 1),
	LGM_GSWIP_RMON_COUNTER("rx_mtu_exceed_discard_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_RX, 0x12, 1),
	LGM_GSWIP_RMON_COUNTER("rx_tail_drop_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_RX, 0x13, 1),
	LGM_GSWIP_RMON_COUNTER("rx_bad_bytes",
			       LGM_GSWIP_BM_TABLE_CTP_RX, 0x14, 2),
	LGM_GSWIP_RMON_COUNTER("rx_yellow_red_good_bytes",
			       LGM_GSWIP_BM_TABLE_CTP_RX, 0x16, 2),
	LGM_GSWIP_RMON_COUNTER("rx_yellow_red_unicast_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_RX, 0x18, 1),
	LGM_GSWIP_RMON_COUNTER("rx_yellow_red_multicast_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_RX, 0x19, 1),
	LGM_GSWIP_RMON_COUNTER("rx_yellow_red_broadcast_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_RX, 0x1a, 1),
	LGM_GSWIP_RMON_COUNTER("tx_size_64_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_TX, 0x00, 1),
	LGM_GSWIP_RMON_COUNTER("tx_size_65_127_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_TX, 0x01, 1),
	LGM_GSWIP_RMON_COUNTER("tx_size_128_255_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_TX, 0x02, 1),
	LGM_GSWIP_RMON_COUNTER("tx_size_256_511_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_TX, 0x03, 1),
	LGM_GSWIP_RMON_COUNTER("tx_size_512_1023_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_TX, 0x04, 1),
	LGM_GSWIP_RMON_COUNTER("tx_size_1024_max_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_TX, 0x05, 1),
	LGM_GSWIP_RMON_COUNTER("tx_unicast_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_TX,
			       LGM_GSWIP_RMON_UNICAST, 1),
	LGM_GSWIP_RMON_COUNTER("tx_multicast_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_TX, 0x07, 1),
	LGM_GSWIP_RMON_COUNTER("tx_broadcast_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_TX,
			       LGM_GSWIP_RMON_BROADCAST, 1),
	LGM_GSWIP_RMON_COUNTER("tx_good_bytes",
			       LGM_GSWIP_BM_TABLE_CTP_TX, 0x0a, 2),
	LGM_GSWIP_RMON_COUNTER("tx_undersize_good_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_TX, 0x08, 1),
	LGM_GSWIP_RMON_COUNTER("tx_oversize_good_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_TX, 0x09, 1),
	LGM_GSWIP_RMON_COUNTER("tx_queue_discard_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_TX, 0x0d, 1),
	LGM_GSWIP_RMON_COUNTER("tx_yellow_red_good_bytes",
			       LGM_GSWIP_BM_TABLE_CTP_TX, 0x0e, 2),
	LGM_GSWIP_RMON_COUNTER("tx_yellow_red_unicast_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_TX, 0x10, 1),
	LGM_GSWIP_RMON_COUNTER("tx_yellow_red_multicast_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_TX, 0x11, 1),
	LGM_GSWIP_RMON_COUNTER("tx_yellow_red_broadcast_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_TX, 0x12, 1),
	LGM_GSWIP_RMON_COUNTER("tx_pce_bypass_unicast_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_TX_BYPASS,
			       LGM_GSWIP_RMON_UNICAST, 1),
	LGM_GSWIP_RMON_COUNTER("tx_pce_bypass_multicast_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_TX_BYPASS, 0x07, 1),
	LGM_GSWIP_RMON_COUNTER("tx_pce_bypass_broadcast_pkts",
			       LGM_GSWIP_BM_TABLE_CTP_TX_BYPASS,
			       LGM_GSWIP_RMON_BROADCAST, 1),
	LGM_GSWIP_RMON_COUNTER("tx_pce_bypass_good_bytes",
			       LGM_GSWIP_BM_TABLE_CTP_TX_BYPASS, 0x0a, 2),
};

static int lgm_gswip_get_sset_count(struct dsa_switch *ds, int port, int sset)
{
	if (sset != ETH_SS_STATS || !dsa_is_user_port(ds, port))
		return 0;

	return ARRAY_SIZE(lgm_gswip_rmon_counters);
}

static void lgm_gswip_get_strings(struct dsa_switch *ds, int port,
				  u32 stringset, uint8_t *data)
{
	unsigned int i;

	if (stringset != ETH_SS_STATS || !dsa_is_user_port(ds, port))
		return;

	for (i = 0; i < ARRAY_SIZE(lgm_gswip_rmon_counters); i++)
		ethtool_puts(&data, lgm_gswip_rmon_counters[i].name);
}

static u64 lgm_gswip_rmon_counter_read(struct lgm_gswip_priv *priv,
				       unsigned int ctp,
				       const struct lgm_gswip_rmon_counter *counter)
{
	u32 addr = FIELD_PREP(LGM_GSWIP_BM_RMON_INDEX, ctp) | counter->offset;
	u32 words[LGM_GSWIP_RMON_PAIR] = {};
	u64 high;

	if (lgm_gswip_bm_table_read(priv, counter->table, addr, words,
				    counter->num_words))
		return 0;

	high = words[1];

	return high << BITS_PER_TYPE(words[0]) | words[0];
}

static void lgm_gswip_get_ethtool_stats(struct dsa_switch *ds, int port,
					uint64_t *data)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);
	unsigned int i;

	if (!dsa_is_user_port(ds, port))
		return;

	for (i = 0; i < ARRAY_SIZE(lgm_gswip_rmon_counters); i++)
		data[i] = lgm_gswip_rmon_counter_read(priv, port,
						      &lgm_gswip_rmon_counters[i]);
}

static void lgm_gswip_phylink_get_caps(struct dsa_switch *ds, int port,
				       struct phylink_config *config)
{
	struct lgm_gswip_priv *priv = lgm_gswip_priv_get(ds);

	if (priv->ext_pcs[port]) {
		phy_interface_copy(config->supported_interfaces,
				   priv->ext_pcs[port]->supported_interfaces);
		config->mac_capabilities = MAC_10FD | MAC_100FD | MAC_1000FD |
					   MAC_2500FD | MAC_5000FD |
					   MAC_10000FD | MAC_SYM_PAUSE |
					   MAC_ASYM_PAUSE;
		return;
	}

	if (dsa_is_cpu_port(ds, port)) {
		__set_bit(PHY_INTERFACE_MODE_INTERNAL,
			  config->supported_interfaces);
		config->mac_capabilities = MAC_10000FD;
		return;
	}

	if (!lgm_gswip_port_is_qxgmii(port))
		return;

	__set_bit(PHY_INTERFACE_MODE_10G_QXGMII, config->supported_interfaces);
	config->mac_capabilities = MAC_10FD | MAC_100FD | MAC_1000FD |
				   MAC_2500FD | MAC_SYM_PAUSE | MAC_ASYM_PAUSE;
}

static const struct dsa_switch_ops lgm_gswip_switch_ops = {
	.get_tag_protocol = lgm_gswip_get_tag_protocol,
	.setup = lgm_gswip_setup,
	.teardown = lgm_gswip_teardown,
	.port_enable = lgm_gswip_port_enable,
	.port_disable = lgm_gswip_port_disable,
	.port_bridge_join = lgm_gswip_port_bridge_join,
	.port_bridge_leave = lgm_gswip_port_bridge_leave,
	.port_stp_state_set = lgm_gswip_port_stp_state_set,
	.port_fast_age = lgm_gswip_port_fast_age,
	.port_vlan_filtering = lgm_gswip_port_vlan_filtering,
	.port_vlan_add = lgm_gswip_port_vlan_add,
	.port_vlan_del = lgm_gswip_port_vlan_del,
	.port_pre_bridge_flags = lgm_gswip_port_pre_bridge_flags,
	.port_bridge_flags = lgm_gswip_port_bridge_flags,
	.set_ageing_time = lgm_gswip_set_ageing_time,
	.port_fdb_add = lgm_gswip_port_fdb_add,
	.port_fdb_del = lgm_gswip_port_fdb_del,
	.port_fdb_dump = lgm_gswip_port_fdb_dump,
	.port_mdb_add = lgm_gswip_port_mdb_add,
	.port_mdb_del = lgm_gswip_port_mdb_del,
	.port_set_host_flood = lgm_gswip_port_set_host_flood,
	.port_mirror_add = lgm_gswip_port_mirror_add,
	.port_mirror_del = lgm_gswip_port_mirror_del,
	.cls_flower_add = lgm_gswip_cls_flower_add,
	.cls_flower_del = lgm_gswip_cls_flower_del,
	.cls_flower_stats = lgm_gswip_cls_flower_stats,
	.port_change_mtu = lgm_gswip_port_change_mtu,
	.port_max_mtu = lgm_gswip_port_max_mtu,
	.phylink_get_caps = lgm_gswip_phylink_get_caps,
	.get_strings = lgm_gswip_get_strings,
	.get_ethtool_stats = lgm_gswip_get_ethtool_stats,
	.get_sset_count = lgm_gswip_get_sset_count,
};

static const struct gswip_hw_info lgm_gswip_hw_info = {
	.max_ports = LGM_GSWIP_NUM_PORTS,
	.allowed_cpu_ports = BIT(LGM_GSWIP_CPU_PORT),
	.tag_protocol = DSA_TAG_PROTO_MXL_PMAC,
	.pce_table_shapes = lgm_gswip_pce_table_shapes,
	.num_pce_tables = ARRAY_SIZE(lgm_gswip_pce_table_shapes),
	.switch_ops = &lgm_gswip_switch_ops,
	.phylink_mac_ops = &lgm_gswip_phylink_mac_ops,
};

static u32 lgm_gswip_cap_reg(unsigned int cap)
{
	if (cap < 13)
		return GSWIP_CAP_0_12(cap);

	return GSWIP_CAP_13_18(cap);
}

static int lgm_gswip_identify(struct lgm_gswip_priv *priv, u32 *version)
{
	struct device *dev = priv->gswip.dev;
	unsigned int i;
	u32 val;
	int ret;

	ret = regmap_read(priv->gswip.gswip, GSWIP_VERSION, version);
	if (ret)
		return ret;

	ret = regmap_read(priv->adaption, LGM_GSWIP_ADAPTION_STEP,
			  &priv->step);
	if (ret)
		return ret;

	dev_info(dev, "version register 0x%04x\n", *version);
	dev_info(dev, "step register 0x%04x\n", priv->step);

	if (*version != GSWIP_VERSION_3_2 || !priv->step)
		return dev_err_probe(dev, -ENODEV,
				     "unsupported switch version\n");

	for (i = 0; i < ARRAY_SIZE(priv->caps); i++) {
		ret = regmap_read(priv->gswip.gswip, lgm_gswip_cap_reg(i),
				  &val);
		if (ret)
			return ret;

		priv->caps[i] = val;
		dev_info(dev, "capability register %u 0x%04x\n", i, val);
	}

	priv->num_logical_ports =
		clamp(FIELD_GET(GSWIP_CAP_1_PPORTS, priv->caps[1]) +
		      FIELD_GET(GSWIP_CAP_1_VPORTS, priv->caps[1]),
		      LGM_GSWIP_NUM_PORTS, LGM_GSWIP_NUM_LOGICAL_PORTS);

	return 0;
}

static struct regmap *lgm_gswip_regmap_init(struct platform_device *pdev,
					    const struct regmap_config *config)
{
	void __iomem *base;

	base = devm_platform_ioremap_resource_byname(pdev, config->name);
	if (IS_ERR(base))
		return ERR_CAST(base);

	return devm_regmap_init_mmio(&pdev->dev, base, config);
}

static const struct regmap_config lgm_gswip_core_regmap_config = {
	.name = "core",
	.reg_bits = 32,
	.val_bits = 32,
	.reg_shift = REGMAP_UPSHIFT(2),
	.val_format_endian = REGMAP_ENDIAN_NATIVE,
	.max_register = LGM_GSWIP_CORE_MAX_REG,
};

static const struct regmap_config lgm_gswip_adaption_regmap_config = {
	.name = "adaption",
	.reg_bits = 32,
	.val_bits = 32,
	.reg_stride = 4,
	.val_format_endian = REGMAP_ENDIAN_NATIVE,
	.max_register = LGM_GSWIP_ADAPTION_MAX_REG,
};

static const struct regmap_config lgm_gswip_lmac_regmap_config = {
	.name = "lmac",
	.reg_bits = 32,
	.val_bits = 32,
	.reg_stride = 4,
	.val_format_endian = REGMAP_ENDIAN_NATIVE,
	.max_register = LGM_GSWIP_LMAC_MAX_REG,
};

static int lgm_gswip_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct lgm_gswip_priv *priv;
	struct clk_bulk_data *clks;
	u32 version;
	int ret;

	priv = devm_kzalloc(dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	priv->gswip.dev = dev;
	priv->gswip.hw_info = &lgm_gswip_hw_info;

	ret = devm_mutex_init(dev, &priv->xgmac_lock);
	if (ret)
		return ret;

	ret = devm_mutex_init(dev, &priv->pmac_table_lock);
	if (ret)
		return ret;

	ret = devm_mutex_init(dev, &priv->bm_table_lock);
	if (ret)
		return ret;

	ret = devm_mutex_init(dev, &priv->bridge_lock);
	if (ret)
		return ret;

	ret = devm_mutex_init(dev, &priv->mac_table_lock);
	if (ret)
		return ret;

	ret = devm_mutex_init(dev, &priv->flow_lock);
	if (ret)
		return ret;

	INIT_LIST_HEAD(&priv->flow_rules);
	INIT_WORK(&priv->host_flood_work, lgm_gswip_host_flood_work);

	ret = devm_clk_bulk_get_all_enabled(dev, &clks);
	if (ret < 0)
		return dev_err_probe(dev, ret, "failed to enable the clocks\n");

	priv->gswip.gswip =
		lgm_gswip_regmap_init(pdev, &lgm_gswip_core_regmap_config);
	if (IS_ERR(priv->gswip.gswip))
		return PTR_ERR(priv->gswip.gswip);

	priv->adaption =
		lgm_gswip_regmap_init(pdev, &lgm_gswip_adaption_regmap_config);
	if (IS_ERR(priv->adaption))
		return PTR_ERR(priv->adaption);

	priv->lmac = lgm_gswip_regmap_init(pdev,
					   &lgm_gswip_lmac_regmap_config);
	if (IS_ERR(priv->lmac))
		return PTR_ERR(priv->lmac);

	ret = lgm_gswip_identify(priv, &version);
	if (ret)
		return ret;

	ret = lgm_gswip_table_pool_init(dev, &priv->vlan_filter_pool,
					BIT(FIELD_GET(GSWIP_CAP_16_VLANMAP,
						      priv->caps[16])));
	if (ret)
		return ret;

	ret = lgm_gswip_table_pool_init(dev, &priv->evlan_pool,
					BIT(FIELD_GET(GSWIP_CAP_13_EVLAN,
						      priv->caps[13])));
	if (ret)
		return ret;

	lgm_gswip_pcs_init(priv);

	ret = lgm_gswip_ext_pcs_get(priv);
	if (ret)
		return ret;

	ret = lgm_gswip_mdio_register(priv);
	if (ret)
		return dev_err_probe(dev, ret,
				     "failed to register the MDIO bus\n");

	ret = gswip_probe_common(&priv->gswip, version);
	if (ret)
		return ret;

	platform_set_drvdata(pdev, priv);

	return 0;
}

static void lgm_gswip_remove(struct platform_device *pdev)
{
	struct lgm_gswip_priv *priv = platform_get_drvdata(pdev);

	if (!priv)
		return;

	dsa_unregister_switch(priv->gswip.ds);
}

static void lgm_gswip_shutdown(struct platform_device *pdev)
{
	struct lgm_gswip_priv *priv = platform_get_drvdata(pdev);

	if (!priv)
		return;

	dsa_switch_shutdown(priv->gswip.ds);
	platform_set_drvdata(pdev, NULL);
}

static const struct of_device_id lgm_gswip_of_match[] = {
	{ .compatible = "maxlinear,lgm-gswip" },
	{ }
};
MODULE_DEVICE_TABLE(of, lgm_gswip_of_match);

static struct platform_driver lgm_gswip_driver = {
	.probe = lgm_gswip_probe,
	.remove = lgm_gswip_remove,
	.shutdown = lgm_gswip_shutdown,
	.driver = {
		.name = "mxl-lgm-gswip",
		.of_match_table = lgm_gswip_of_match,
	},
};
module_platform_driver(lgm_gswip_driver);

MODULE_AUTHOR("John Crispin <john@phrozen.org>");
MODULE_DESCRIPTION("MaxLinear Lightning Mountain GSWIP 3.2 switch driver");
MODULE_LICENSE("GPL");
