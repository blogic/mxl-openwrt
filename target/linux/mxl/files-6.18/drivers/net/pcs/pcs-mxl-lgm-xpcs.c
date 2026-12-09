// SPDX-License-Identifier: GPL-2.0-only
/*
 * MaxLinear Lightning Mountain XPCS with the Synopsys E16 PMA
 *
 * Copyright (C) 2026 John Crispin <john@phrozen.org>
 */

#include <linux/bitfield.h>
#include <linux/clk.h>
#include <linux/device.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/mdio.h>
#include <linux/mfd/syscon.h>
#include <linux/mii.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/pcs/pcs-mxl-lgm-xpcs.h>
#include <linux/phy.h>
#include <linux/phy/phy.h>
#include <linux/phylink.h>
#include <linux/platform_device.h>
#include <linux/property.h>
#include <linux/regmap.h>

#define LGM_XPCS_PAGE			0x3fc
#define LGM_XPCS_ADDR_MMD		GENMASK(20, 16)
#define LGM_XPCS_ADDR_REG		GENMASK(15, 0)
#define LGM_XPCS_ADDR_PAGE		GENMASK(20, 8)
#define LGM_XPCS_ADDR_OFFSET		GENMASK(7, 0)

#define LGM_XPCS_PMA_TX_GENCTRL1	0x8031
#define  LGM_XPCS_TX_CLK_RDY		BIT(12)
#define  LGM_XPCS_TX_VBOOST_LVL		GENMASK(10, 8)
#define  LGM_XPCS_TX_VBOOST_EN		BIT(4)
#define LGM_XPCS_PMA_TX_GENCTRL2	0x8032
#define  LGM_XPCS_TX_WIDTH		GENMASK(9, 8)
#define LGM_XPCS_PMA_TX_BOOST_CTRL	0x8033
#define  LGM_XPCS_TX_IBOOST		GENMASK(3, 0)
#define LGM_XPCS_PMA_TX_RATE_CTRL	0x8034
#define  LGM_XPCS_TX_RATE		GENMASK(2, 0)
#define LGM_XPCS_PMA_TX_EQ_C0		0x8036
#define  LGM_XPCS_TX_EQ_MAIN		GENMASK(13, 8)
#define  LGM_XPCS_TX_EQ_PRE		GENMASK(5, 0)
#define LGM_XPCS_PMA_TX_EQ_C1		0x8037
#define  LGM_XPCS_TX_EQ_OVERRIDE	BIT(6)
#define  LGM_XPCS_TX_EQ_POST		GENMASK(5, 0)
#define LGM_XPCS_PMA_RX_GENCTRL1	0x8051
#define  LGM_XPCS_RX_DIV16P5_CLK_EN	BIT(12)
#define LGM_XPCS_PMA_RX_GENCTRL2	0x8052
#define  LGM_XPCS_RX_WIDTH		GENMASK(9, 8)
#define LGM_XPCS_PMA_RX_GENCTRL3	0x8053
#define  LGM_XPCS_RX_LOS_THRESHOLD	GENMASK(2, 0)
#define LGM_XPCS_PMA_RX_RATE_CTRL	0x8054
#define  LGM_XPCS_RX_RATE		GENMASK(1, 0)
#define LGM_XPCS_PMA_RX_ATTN_CTRL	0x8057
#define  LGM_XPCS_RX_ATTN_LVL		GENMASK(2, 0)
#define LGM_XPCS_PMA_RX_EQ_CTRL0	0x8058
#define  LGM_XPCS_RX_VGA1_GAIN		GENMASK(15, 12)
#define  LGM_XPCS_RX_VGA2_GAIN		GENMASK(11, 8)
#define  LGM_XPCS_RX_CTLE_POLE		GENMASK(7, 5)
#define  LGM_XPCS_RX_CTLE_BOOST		GENMASK(4, 0)
#define LGM_XPCS_PMA_RX_EQ_CTRL4	0x805c
#define  LGM_XPCS_RX_CONT_ADAPT		BIT(0)
#define LGM_XPCS_PMA_RX_EQ_CTRL5	0x805d
#define  LGM_XPCS_RX_ADAPT_MODE		GENMASK(5, 4)
#define  LGM_XPCS_RX_ADAPT_SEL		BIT(0)
#define LGM_XPCS_PMA_DFE_TAP_CTRL0	0x805e
#define  LGM_XPCS_RX_DFE_TAP1		GENMASK(7, 0)
#define LGM_XPCS_PMA_RX_CDR_CTRL1	0x8064
#define  LGM_XPCS_RX_VCO_FRQBAND	GENMASK(9, 8)
#define  LGM_XPCS_RX_VCO_STEP_CTRL	BIT(4)
#define  LGM_XPCS_RX_VCO_TEMP_COMP_EN	BIT(0)
#define LGM_XPCS_PMA_RX_PPM_CTRL0	0x8065
#define  LGM_XPCS_RX_CDR_PPM_MAX	GENMASK(4, 0)
#define LGM_XPCS_PMA_RX_GEN_CTRL4	0x8068
#define  LGM_XPCS_RX_DFE_BYPASS		BIT(8)
#define LGM_XPCS_PMA_RX_MISC_CTRL0	0x8069
#define  LGM_XPCS_RX_MISC		GENMASK(7, 0)
#define LGM_XPCS_PMA_RX_IQ_CTRL		0x806b
#define  LGM_XPCS_RX_DELTA_IQ		GENMASK(11, 8)
#define  LGM_XPCS_RX_MARGIN_IQ		GENMASK(6, 0)
#define LGM_XPCS_PMA_MPLL_CMN_CTRL	0x8070
#define  LGM_XPCS_MPLLB_SEL		BIT(4)
#define  LGM_XPCS_MPLL_EN		BIT(0)
#define LGM_XPCS_PMA_MPLLA_C0		0x8071
#define  LGM_XPCS_MPLLA_CAL_DISABLE	BIT(15)
#define  LGM_XPCS_MPLLA_MULTIPLIER	GENMASK(7, 0)
#define LGM_XPCS_PMA_MPLLA_C2		0x8073
#define  LGM_XPCS_MPLLA_DIV16P5_CLK_EN	BIT(10)
#define  LGM_XPCS_MPLLA_DIV10_CLK_EN	BIT(9)
#define  LGM_XPCS_MPLLA_DIV8_CLK_EN	BIT(8)
#define LGM_XPCS_PMA_MPLLA_C3		0x8077
#define LGM_XPCS_PMA_MISC_C0		0x8090
#define  LGM_XPCS_RX_VREF_CTRL		GENMASK(12, 8)
#define LGM_XPCS_PMA_REF_CLK_CTRL	0x8091
#define LGM_XPCS_PMA_VCO_CAL_LD0	0x8092
#define  LGM_XPCS_VCO_LD_VAL		GENMASK(12, 0)
#define LGM_XPCS_PMA_VCO_CAL_REF0	0x8096
#define  LGM_XPCS_VCO_REF_LD		GENMASK(5, 0)
#define LGM_XPCS_PMA_VCO_CAL_REF1	0x8097
#define LGM_XPCS_PMA_SRAM		0x809b
#define  LGM_XPCS_SRAM_EXT_LD_DONE	BIT(1)
#define  LGM_XPCS_SRAM_INIT_DONE	BIT(0)
#define LGM_XPCS_PMA_MISC_CTRL2		0x809c
#define  LGM_XPCS_SUP_MISC		GENMASK(7, 0)

#define LGM_XPCS_CTRL1_SS13		BIT(13)
#define LGM_XPCS_PMA_CTRL2_TYPE		GENMASK(3, 0)
#define  LGM_XPCS_PMA_TYPE_1000BASE_KX	13

#define LGM_XPCS_PCS_CTRL2_TYPE		GENMASK(3, 0)
#define  LGM_XPCS_PCS_TYPE_10GBASE_R	0
#define  LGM_XPCS_PCS_TYPE_10GBASE_X	1
#define LGM_XPCS_PCS_DIG_CTRL1		0x8000
#define  LGM_XPCS_VR_RST		BIT(15)
#define  LGM_XPCS_CL37_BP		BIT(12)
#define  LGM_XPCS_USRA_RST		BIT(10)
#define  LGM_XPCS_USXG_EN		BIT(9)
#define LGM_XPCS_PCS_XAUI_CTRL		0x8004
#define  LGM_XPCS_XAUI_MODE		BIT(0)
#define LGM_XPCS_PCS_DBG_CTRL		0x8005
#define  LGM_XPCS_RX_DT_EN		BIT(6)
#define  LGM_XPCS_SUPPRESS_LOS_DET	BIT(4)
#define LGM_XPCS_PCS_KR_CTRL		0x8007
#define  LGM_XPCS_USXG_MODE		GENMASK(12, 10)
#define   LGM_XPCS_USXG_MODE_10G_SXGMII	0
#define LGM_XPCS_PCS_DIG_STS		0x8010
#define  LGM_XPCS_PSEQ_STATE		GENMASK(4, 2)
#define   LGM_XPCS_PSEQ_POWER_GOOD	4
#define LGM_XPCS_PCS_GPIO		0x8015
#define  LGM_XPCS_SRAM_BYPASS_DISABLE	BIT(14)

#define LGM_XPCS_AN_CTRL_EXP_NP		BIT(13)
#define LGM_XPCS_AN_CTRL_EN		BIT(12)

#define LGM_XPCS_MII_SPEED_MASK		(BMCR_SPEED100 | BMCR_SPEED1000 | BIT(5))
#define LGM_XPCS_MII_SPEED_10000	(BMCR_SPEED100 | BMCR_SPEED1000)
#define LGM_XPCS_MII_SPEED_1000		BMCR_SPEED1000
#define LGM_XPCS_MII_ADV_MASK						\
	(ADVERTISE_1000XFULL | ADVERTISE_1000XHALF | ADVERTISE_1000XPAUSE | \
	 ADVERTISE_1000XPSE_ASYM | LGM_XPCS_MII_ADV_RFAULT)
#define LGM_XPCS_MII_ADV_RFAULT		GENMASK(13, 12)
#define LGM_XPCS_MII_DIG_CTRL1		0x8000
#define  LGM_XPCS_MAC_AUTO_SW		BIT(9)
#define  LGM_XPCS_CL37_TMR_OVERRIDE	BIT(3)
#define  LGM_XPCS_EN_2G5_MODE		BIT(2)
#define LGM_XPCS_MII_AN_CTRL		0x8001
#define  LGM_XPCS_MII_CONTROL		BIT(8)
#define  LGM_XPCS_SGMII_LINK_STS	BIT(4)
#define  LGM_XPCS_TX_CONFIG		BIT(3)
#define  LGM_XPCS_PCS_MODE		GENMASK(2, 1)
#define   LGM_XPCS_PCS_MODE_BASEX	0
#define   LGM_XPCS_PCS_MODE_SGMII	2
#define  LGM_XPCS_MII_AN_INTR_EN	BIT(0)
#define LGM_XPCS_MII_AN_INTR_STS	0x8002
#define  LGM_XPCS_SGMII_LINK		BIT(4)
#define  LGM_XPCS_SGMII_SPEED		GENMASK(3, 2)
#define  LGM_XPCS_SGMII_FULL_DUPLEX	BIT(1)
#define  LGM_XPCS_USXGMII_LINK		BIT(14)
#define  LGM_XPCS_USXGMII_FULL_DUPLEX	BIT(13)
#define  LGM_XPCS_USXGMII_SPEED		GENMASK(12, 10)
#define LGM_XPCS_MII_LINK_TIMER_CTRL	0x800a
#define  LGM_XPCS_USXGMII_LINK_TIMER	0x3d1

#define LGM_XPCS_POLL_SLEEP_US		10
#define LGM_XPCS_POLL_TIMEOUT_US	40000
#define LGM_XPCS_USRA_TIMEOUT_US	20000

struct lgm_xpcs_serdes {
	u16 ref_clk_ctrl;
	u8 mpll_multiplier;
	u16 mpll_bandwidth;
	bool mpll_div16p5_clk;
	bool mpll_div10_clk;
	bool mpll_div8_clk;
	u16 vco_ld;
	u8 vco_ref_ld;
	bool vco_temp_comp;
	bool vco_step_ctrl;
	u8 vco_frqband;
	u8 adapt_mode;
	u8 tx_rate;
	u8 rx_rate;
	u8 tx_width;
	u8 rx_width;
	u8 rx_misc;
	u8 los_threshold;
	u8 cdr_ppm_max;
	bool rx_div16p5_clk;
	u8 rx_vref_ctrl;
	u8 rx_attn;
	u8 ctle_boost;
	u8 ctle_pole;
	u8 vga1_gain;
	u8 vga2_gain;
	bool dfe_bypass;
	bool cont_adapt;
	bool tx_vboost;
	u8 tx_vboost_lvl;
	u8 tx_iboost_lvl;
	u8 tx_eq_main;
	u8 tx_eq_pre;
	u8 tx_eq_post;
};

static const struct lgm_xpcs_serdes lgm_xpcs_serdes_10g = {
	.ref_clk_ctrl = 0x00f1,
	.mpll_multiplier = 0x21,
	.mpll_bandwidth = 0xa016,
	.mpll_div16p5_clk = true,
	.mpll_div8_clk = true,
	.vco_ld = 0x549,
	.vco_ref_ld = 0x29,
	.vco_temp_comp = true,
	.vco_step_ctrl = true,
	.vco_frqband = 1,
	.adapt_mode = 3,
	.tx_width = 2,
	.rx_width = 2,
	.rx_misc = 18,
	.los_threshold = 7,
	.cdr_ppm_max = 18,
	.rx_div16p5_clk = true,
	.rx_vref_ctrl = 17,
	.ctle_boost = 16,
	.ctle_pole = 2,
	.vga1_gain = 5,
	.vga2_gain = 5,
	.cont_adapt = true,
	.tx_vboost = true,
	.tx_vboost_lvl = 5,
	.tx_iboost_lvl = 15,
	.tx_eq_main = 28,
	.tx_eq_pre = 16,
	.tx_eq_post = 32,
};

static const struct lgm_xpcs_serdes lgm_xpcs_serdes_1g = {
	.ref_clk_ctrl = 0x00f1,
	.mpll_multiplier = 0x20,
	.mpll_bandwidth = 0xa035,
	.mpll_div10_clk = true,
	.vco_ld = 0x540,
	.vco_ref_ld = 0x2a,
	.vco_temp_comp = true,
	.vco_step_ctrl = true,
	.vco_frqband = 1,
	.tx_rate = 3,
	.rx_rate = 3,
	.tx_width = 1,
	.rx_width = 1,
	.rx_misc = 22,
	.los_threshold = 4,
	.cdr_ppm_max = 18,
	.rx_div16p5_clk = true,
	.rx_vref_ctrl = 17,
	.ctle_boost = 18,
	.vga1_gain = 4,
	.vga2_gain = 4,
	.dfe_bypass = true,
	.tx_vboost = true,
	.tx_vboost_lvl = 5,
	.tx_iboost_lvl = 15,
	.tx_eq_main = 16,
	.tx_eq_pre = 4,
	.tx_eq_post = 4,
};

static const int lgm_xpcs_usxgmii_speeds[] = {
	SPEED_10, SPEED_100, SPEED_1000, SPEED_10000, SPEED_2500, SPEED_5000,
};

static const int lgm_xpcs_sgmii_speeds[] = {
	SPEED_10, SPEED_100, SPEED_1000,
};

struct lgm_xpcs_info {
	bool sram_bypass_disable;
	bool rx_calibrate;
};

static const struct lgm_xpcs_info lgm_xpcs_info = {
	.rx_calibrate = true,
};

static const struct lgm_xpcs_info lgm_xpcs_wan_info = {
	.sram_bypass_disable = true,
};

struct lgm_xpcs {
	const struct lgm_xpcs_info *info;
	struct device *dev;
	void __iomem *base;
	struct mutex lock;
	struct mutex power_lock;
	struct phy *serdes;
	struct regmap *xgmii_clk;
	u32 xgmii_clk_reg;
	u32 xgmii_clk_mask;
	struct phylink_pcs pcs;
	phy_interface_t interface;
};

static struct lgm_xpcs *lgm_xpcs_from_pcs(struct phylink_pcs *pcs)
{
	return container_of(pcs, struct lgm_xpcs, pcs);
}

static void __iomem *lgm_xpcs_select(struct lgm_xpcs *xpcs, int mmd, u16 reg)
{
	u32 addr = FIELD_PREP(LGM_XPCS_ADDR_MMD, mmd) |
		   FIELD_PREP(LGM_XPCS_ADDR_REG, reg);

	writel(FIELD_GET(LGM_XPCS_ADDR_PAGE, addr), xpcs->base + LGM_XPCS_PAGE);

	return xpcs->base + FIELD_GET(LGM_XPCS_ADDR_OFFSET, addr) * 4;
}

static u16 lgm_xpcs_read(struct lgm_xpcs *xpcs, int mmd, u16 reg)
{
	u16 val;

	mutex_lock(&xpcs->lock);

	readl(lgm_xpcs_select(xpcs, mmd, reg));
	val = readl(lgm_xpcs_select(xpcs, mmd, reg));

	mutex_unlock(&xpcs->lock);

	return val;
}

static void lgm_xpcs_write(struct lgm_xpcs *xpcs, int mmd, u16 reg, u16 val)
{
	mutex_lock(&xpcs->lock);

	writel(val, lgm_xpcs_select(xpcs, mmd, reg));
	readl(lgm_xpcs_select(xpcs, mmd, reg));

	mutex_unlock(&xpcs->lock);
}

static void lgm_xpcs_modify(struct lgm_xpcs *xpcs, int mmd, u16 reg, u16 mask,
			    u16 set)
{
	u16 val = lgm_xpcs_read(xpcs, mmd, reg);

	lgm_xpcs_write(xpcs, mmd, reg, (val & ~mask) | set);
}

static void lgm_xpcs_pma_modify(struct lgm_xpcs *xpcs, u16 reg, u16 mask,
				u16 set)
{
	lgm_xpcs_modify(xpcs, MDIO_MMD_PMAPMD, reg, mask, set);
}

static int lgm_xpcs_poll(struct lgm_xpcs *xpcs, int mmd, u16 reg, u16 mask,
			 u16 expected, unsigned int timeout_us)
{
	u16 val;

	return read_poll_timeout(lgm_xpcs_read, val, (val & mask) == expected,
				 LGM_XPCS_POLL_SLEEP_US, timeout_us, false,
				 xpcs, mmd, reg);
}

static int lgm_xpcs_xgmii_clk_set(struct lgm_xpcs *xpcs, bool enable)
{
	if (!xpcs->xgmii_clk)
		return 0;

	return regmap_assign_bits(xpcs->xgmii_clk, xpcs->xgmii_clk_reg,
				  xpcs->xgmii_clk_mask, enable);
}

static int lgm_xpcs_sram_wait(struct lgm_xpcs *xpcs)
{
	int ret;

	ret = lgm_xpcs_poll(xpcs, MDIO_MMD_PMAPMD, LGM_XPCS_PMA_SRAM,
			    LGM_XPCS_SRAM_INIT_DONE, LGM_XPCS_SRAM_INIT_DONE,
			    LGM_XPCS_POLL_TIMEOUT_US);
	if (ret) {
		dev_err(xpcs->dev, "PMA SRAM initialization timed out\n");
		return ret;
	}

	lgm_xpcs_pma_modify(xpcs, LGM_XPCS_PMA_SRAM, LGM_XPCS_SRAM_EXT_LD_DONE,
			    LGM_XPCS_SRAM_EXT_LD_DONE);

	return 0;
}

static bool lgm_xpcs_power_good(struct lgm_xpcs *xpcs)
{
	u16 ctrl, sts;

	ctrl = lgm_xpcs_read(xpcs, MDIO_MMD_PCS, LGM_XPCS_PCS_DIG_CTRL1);
	if (ctrl & LGM_XPCS_VR_RST)
		return false;

	sts = lgm_xpcs_read(xpcs, MDIO_MMD_PCS, LGM_XPCS_PCS_DIG_STS);

	return FIELD_GET(LGM_XPCS_PSEQ_STATE, sts) >= LGM_XPCS_PSEQ_POWER_GOOD;
}

static int lgm_xpcs_power_good_wait(struct lgm_xpcs *xpcs)
{
	bool good;
	int ret;

	ret = read_poll_timeout(lgm_xpcs_power_good, good, good,
				LGM_XPCS_POLL_SLEEP_US,
				LGM_XPCS_POLL_TIMEOUT_US, false, xpcs);
	if (ret)
		dev_err(xpcs->dev, "power-up sequence timed out\n");

	return ret;
}

static void lgm_xpcs_serdes_reset(struct lgm_xpcs *xpcs)
{
	int ret;

	ret = phy_reset(xpcs->serdes);
	if (ret)
		dev_warn(xpcs->dev, "SerDes reset failed: %d\n", ret);
}

static int lgm_xpcs_vendor_reset(struct lgm_xpcs *xpcs)
{
	int ret;

	lgm_xpcs_pma_modify(xpcs, LGM_XPCS_PMA_SRAM, LGM_XPCS_SRAM_EXT_LD_DONE,
			    0);

	if (xpcs->info->sram_bypass_disable)
		lgm_xpcs_modify(xpcs, MDIO_MMD_PCS, LGM_XPCS_PCS_GPIO,
				LGM_XPCS_SRAM_BYPASS_DISABLE,
				LGM_XPCS_SRAM_BYPASS_DISABLE);

	lgm_xpcs_modify(xpcs, MDIO_MMD_PCS, LGM_XPCS_PCS_DIG_CTRL1,
			LGM_XPCS_VR_RST, LGM_XPCS_VR_RST);

	ret = lgm_xpcs_sram_wait(xpcs);
	if (ret)
		return ret;

	lgm_xpcs_serdes_reset(xpcs);

	ret = lgm_xpcs_poll(xpcs, MDIO_MMD_PCS, LGM_XPCS_PCS_DIG_CTRL1,
			    LGM_XPCS_VR_RST, 0, LGM_XPCS_POLL_TIMEOUT_US);
	if (ret) {
		dev_err(xpcs->dev, "vendor reset timed out\n");
		return ret;
	}

	return lgm_xpcs_power_good_wait(xpcs);
}

static void lgm_xpcs_an_disable(struct lgm_xpcs *xpcs)
{
	lgm_xpcs_modify(xpcs, MDIO_MMD_AN, MDIO_CTRL1,
			LGM_XPCS_AN_CTRL_EN | LGM_XPCS_AN_CTRL_EXP_NP, 0);
	lgm_xpcs_modify(xpcs, MDIO_MMD_PCS, LGM_XPCS_PCS_DIG_CTRL1,
			LGM_XPCS_CL37_BP, 0);
	lgm_xpcs_modify(xpcs, MDIO_MMD_VEND2, MII_BMCR, BMCR_ANENABLE, 0);
	lgm_xpcs_modify(xpcs, MDIO_MMD_VEND2, LGM_XPCS_MII_DIG_CTRL1,
			LGM_XPCS_MAC_AUTO_SW, 0);
	lgm_xpcs_modify(xpcs, MDIO_MMD_VEND2, LGM_XPCS_MII_AN_CTRL,
			LGM_XPCS_PCS_MODE | LGM_XPCS_TX_CONFIG |
			LGM_XPCS_MII_AN_INTR_EN | LGM_XPCS_MII_CONTROL,
			LGM_XPCS_MII_CONTROL);
}

static void lgm_xpcs_usxgmii_mode_set(struct lgm_xpcs *xpcs)
{
	lgm_xpcs_modify(xpcs, MDIO_MMD_PCS, MDIO_CTRL2, LGM_XPCS_PCS_CTRL2_TYPE,
			FIELD_PREP(LGM_XPCS_PCS_CTRL2_TYPE,
				   LGM_XPCS_PCS_TYPE_10GBASE_R));
	lgm_xpcs_modify(xpcs, MDIO_MMD_PCS, LGM_XPCS_PCS_DIG_CTRL1,
			LGM_XPCS_USXG_EN, LGM_XPCS_USXG_EN);
	lgm_xpcs_modify(xpcs, MDIO_MMD_PCS, LGM_XPCS_PCS_KR_CTRL,
			LGM_XPCS_USXG_MODE,
			FIELD_PREP(LGM_XPCS_USXG_MODE,
				   LGM_XPCS_USXG_MODE_10G_SXGMII));
	lgm_xpcs_pma_modify(xpcs, LGM_XPCS_PMA_TX_GENCTRL1, LGM_XPCS_TX_CLK_RDY,
			    0);
}

static void lgm_xpcs_10gbaser_mode_set(struct lgm_xpcs *xpcs)
{
	lgm_xpcs_modify(xpcs, MDIO_MMD_PCS, MDIO_CTRL2, LGM_XPCS_PCS_CTRL2_TYPE,
			FIELD_PREP(LGM_XPCS_PCS_CTRL2_TYPE,
				   LGM_XPCS_PCS_TYPE_10GBASE_R));
	lgm_xpcs_modify(xpcs, MDIO_MMD_PCS, LGM_XPCS_PCS_DIG_CTRL1,
			LGM_XPCS_USXG_EN, 0);
}

static void lgm_xpcs_1g_mode_set(struct lgm_xpcs *xpcs)
{
	lgm_xpcs_pma_modify(xpcs, MDIO_CTRL1, LGM_XPCS_CTRL1_SS13, 0);
	lgm_xpcs_pma_modify(xpcs, MDIO_CTRL2, LGM_XPCS_PMA_CTRL2_TYPE,
			    FIELD_PREP(LGM_XPCS_PMA_CTRL2_TYPE,
				       LGM_XPCS_PMA_TYPE_1000BASE_KX));
	lgm_xpcs_modify(xpcs, MDIO_MMD_PCS, MDIO_CTRL2, LGM_XPCS_PCS_CTRL2_TYPE,
			FIELD_PREP(LGM_XPCS_PCS_CTRL2_TYPE,
				   LGM_XPCS_PCS_TYPE_10GBASE_X));
	lgm_xpcs_modify(xpcs, MDIO_MMD_PCS, LGM_XPCS_PCS_XAUI_CTRL,
			LGM_XPCS_XAUI_MODE, 0);
	lgm_xpcs_modify(xpcs, MDIO_MMD_PCS, MDIO_CTRL1, LGM_XPCS_CTRL1_SS13, 0);
	lgm_xpcs_modify(xpcs, MDIO_MMD_PCS, LGM_XPCS_PCS_DIG_CTRL1,
			LGM_XPCS_USXG_EN, 0);
	lgm_xpcs_modify(xpcs, MDIO_MMD_VEND2, LGM_XPCS_MII_DIG_CTRL1,
			LGM_XPCS_EN_2G5_MODE, 0);
	lgm_xpcs_modify(xpcs, MDIO_MMD_VEND2, MII_BMCR,
			BMCR_FULLDPLX | LGM_XPCS_MII_SPEED_MASK,
			BMCR_FULLDPLX | LGM_XPCS_MII_SPEED_1000);
}

static void lgm_xpcs_pll_config(struct lgm_xpcs *xpcs,
				const struct lgm_xpcs_serdes *serdes)
{
	u16 div = 0;

	if (serdes->mpll_div16p5_clk)
		div |= LGM_XPCS_MPLLA_DIV16P5_CLK_EN;
	if (serdes->mpll_div10_clk)
		div |= LGM_XPCS_MPLLA_DIV10_CLK_EN;
	if (serdes->mpll_div8_clk)
		div |= LGM_XPCS_MPLLA_DIV8_CLK_EN;

	lgm_xpcs_write(xpcs, MDIO_MMD_PMAPMD, LGM_XPCS_PMA_REF_CLK_CTRL,
		       serdes->ref_clk_ctrl);
	lgm_xpcs_pma_modify(xpcs, LGM_XPCS_PMA_MPLLA_C0,
			    LGM_XPCS_MPLLA_CAL_DISABLE |
			    LGM_XPCS_MPLLA_MULTIPLIER,
			    FIELD_PREP(LGM_XPCS_MPLLA_MULTIPLIER,
				       serdes->mpll_multiplier));
	lgm_xpcs_write(xpcs, MDIO_MMD_PMAPMD, LGM_XPCS_PMA_MPLLA_C3,
		       serdes->mpll_bandwidth);
	lgm_xpcs_pma_modify(xpcs, LGM_XPCS_PMA_MPLLA_C2,
			    LGM_XPCS_MPLLA_DIV16P5_CLK_EN |
			    LGM_XPCS_MPLLA_DIV10_CLK_EN |
			    LGM_XPCS_MPLLA_DIV8_CLK_EN, div);
	lgm_xpcs_pma_modify(xpcs, LGM_XPCS_PMA_TX_GENCTRL1,
			    LGM_XPCS_TX_VBOOST_LVL,
			    FIELD_PREP(LGM_XPCS_TX_VBOOST_LVL,
				       serdes->tx_vboost_lvl));
}

static void lgm_xpcs_lane_rate_config(struct lgm_xpcs *xpcs,
				      const struct lgm_xpcs_serdes *serdes)
{
	lgm_xpcs_write(xpcs, MDIO_MMD_PMAPMD, LGM_XPCS_PMA_MPLL_CMN_CTRL,
		       LGM_XPCS_MPLL_EN);
	lgm_xpcs_pma_modify(xpcs, LGM_XPCS_PMA_VCO_CAL_LD0,
			    LGM_XPCS_VCO_LD_VAL,
			    FIELD_PREP(LGM_XPCS_VCO_LD_VAL, serdes->vco_ld));
	lgm_xpcs_write(xpcs, MDIO_MMD_PMAPMD, LGM_XPCS_PMA_VCO_CAL_REF0,
		       FIELD_PREP(LGM_XPCS_VCO_REF_LD, serdes->vco_ref_ld));
	lgm_xpcs_pma_modify(xpcs, LGM_XPCS_PMA_RX_EQ_CTRL4,
			    LGM_XPCS_RX_CONT_ADAPT,
			    serdes->cont_adapt ? LGM_XPCS_RX_CONT_ADAPT : 0);
	lgm_xpcs_pma_modify(xpcs, LGM_XPCS_PMA_TX_RATE_CTRL, LGM_XPCS_TX_RATE,
			    FIELD_PREP(LGM_XPCS_TX_RATE, serdes->tx_rate));
	lgm_xpcs_pma_modify(xpcs, LGM_XPCS_PMA_RX_RATE_CTRL, LGM_XPCS_RX_RATE,
			    FIELD_PREP(LGM_XPCS_RX_RATE, serdes->rx_rate));
	lgm_xpcs_pma_modify(xpcs, LGM_XPCS_PMA_TX_GENCTRL2, LGM_XPCS_TX_WIDTH,
			    FIELD_PREP(LGM_XPCS_TX_WIDTH, serdes->tx_width));
	lgm_xpcs_pma_modify(xpcs, LGM_XPCS_PMA_RX_GENCTRL2, LGM_XPCS_RX_WIDTH,
			    FIELD_PREP(LGM_XPCS_RX_WIDTH, serdes->rx_width));
	lgm_xpcs_pma_modify(xpcs, LGM_XPCS_PMA_TX_GENCTRL1,
			    LGM_XPCS_TX_VBOOST_EN,
			    serdes->tx_vboost ? LGM_XPCS_TX_VBOOST_EN : 0);
}

static void lgm_xpcs_lane_rx_config(struct lgm_xpcs *xpcs,
				    const struct lgm_xpcs_serdes *serdes)
{
	u16 cdr = FIELD_PREP(LGM_XPCS_RX_VCO_FRQBAND, serdes->vco_frqband);

	if (serdes->vco_temp_comp)
		cdr |= LGM_XPCS_RX_VCO_TEMP_COMP_EN;
	if (serdes->vco_step_ctrl)
		cdr |= LGM_XPCS_RX_VCO_STEP_CTRL;

	lgm_xpcs_pma_modify(xpcs, LGM_XPCS_PMA_RX_ATTN_CTRL,
			    LGM_XPCS_RX_ATTN_LVL,
			    FIELD_PREP(LGM_XPCS_RX_ATTN_LVL, serdes->rx_attn));
	lgm_xpcs_write(xpcs, MDIO_MMD_PMAPMD, LGM_XPCS_PMA_RX_EQ_CTRL0,
		       FIELD_PREP(LGM_XPCS_RX_VGA1_GAIN, serdes->vga1_gain) |
		       FIELD_PREP(LGM_XPCS_RX_VGA2_GAIN, serdes->vga2_gain) |
		       FIELD_PREP(LGM_XPCS_RX_CTLE_POLE, serdes->ctle_pole) |
		       FIELD_PREP(LGM_XPCS_RX_CTLE_BOOST, serdes->ctle_boost));
	lgm_xpcs_pma_modify(xpcs, LGM_XPCS_PMA_RX_PPM_CTRL0,
			    LGM_XPCS_RX_CDR_PPM_MAX,
			    FIELD_PREP(LGM_XPCS_RX_CDR_PPM_MAX,
				       serdes->cdr_ppm_max));
	lgm_xpcs_pma_modify(xpcs, LGM_XPCS_PMA_RX_CDR_CTRL1,
			    LGM_XPCS_RX_VCO_FRQBAND | LGM_XPCS_RX_VCO_STEP_CTRL |
			    LGM_XPCS_RX_VCO_TEMP_COMP_EN, cdr);
	lgm_xpcs_pma_modify(xpcs, LGM_XPCS_PMA_RX_MISC_CTRL0, LGM_XPCS_RX_MISC,
			    FIELD_PREP(LGM_XPCS_RX_MISC, serdes->rx_misc));
	lgm_xpcs_pma_modify(xpcs, LGM_XPCS_PMA_RX_GEN_CTRL4,
			    LGM_XPCS_RX_DFE_BYPASS,
			    serdes->dfe_bypass ? LGM_XPCS_RX_DFE_BYPASS : 0);
	lgm_xpcs_pma_modify(xpcs, LGM_XPCS_PMA_DFE_TAP_CTRL0,
			    LGM_XPCS_RX_DFE_TAP1, 0);
	lgm_xpcs_pma_modify(xpcs, LGM_XPCS_PMA_RX_IQ_CTRL,
			    LGM_XPCS_RX_DELTA_IQ | LGM_XPCS_RX_MARGIN_IQ, 0);
	lgm_xpcs_pma_modify(xpcs, LGM_XPCS_PMA_RX_EQ_CTRL5,
			    LGM_XPCS_RX_ADAPT_MODE | LGM_XPCS_RX_ADAPT_SEL,
			    FIELD_PREP(LGM_XPCS_RX_ADAPT_MODE,
				       serdes->adapt_mode));
}

static void lgm_xpcs_lane_config(struct lgm_xpcs *xpcs,
				 const struct lgm_xpcs_serdes *serdes)
{
	lgm_xpcs_write(xpcs, MDIO_MMD_PMAPMD, LGM_XPCS_PMA_MPLL_CMN_CTRL, 0);
	lgm_xpcs_write(xpcs, MDIO_MMD_PMAPMD, LGM_XPCS_PMA_VCO_CAL_REF0, 0);
	lgm_xpcs_write(xpcs, MDIO_MMD_PMAPMD, LGM_XPCS_PMA_VCO_CAL_REF1, 0);
	lgm_xpcs_write(xpcs, MDIO_MMD_PMAPMD, LGM_XPCS_PMA_RX_PPM_CTRL0, 0);
	lgm_xpcs_write(xpcs, MDIO_MMD_PMAPMD, LGM_XPCS_PMA_RX_GENCTRL3, 0);

	lgm_xpcs_lane_rate_config(xpcs, serdes);
	lgm_xpcs_lane_rx_config(xpcs, serdes);

	lgm_xpcs_pma_modify(xpcs, LGM_XPCS_PMA_TX_BOOST_CTRL,
			    LGM_XPCS_TX_IBOOST,
			    FIELD_PREP(LGM_XPCS_TX_IBOOST,
				       serdes->tx_iboost_lvl));
	lgm_xpcs_pma_modify(xpcs, LGM_XPCS_PMA_RX_GENCTRL3,
			    LGM_XPCS_RX_LOS_THRESHOLD,
			    FIELD_PREP(LGM_XPCS_RX_LOS_THRESHOLD,
				       serdes->los_threshold));
	lgm_xpcs_pma_modify(xpcs, LGM_XPCS_PMA_MISC_C0, LGM_XPCS_RX_VREF_CTRL,
			    FIELD_PREP(LGM_XPCS_RX_VREF_CTRL,
				       serdes->rx_vref_ctrl));
	lgm_xpcs_pma_modify(xpcs, LGM_XPCS_PMA_RX_GENCTRL1,
			    LGM_XPCS_RX_DIV16P5_CLK_EN,
			    serdes->rx_div16p5_clk ?
			    LGM_XPCS_RX_DIV16P5_CLK_EN : 0);
	lgm_xpcs_pma_modify(xpcs, LGM_XPCS_PMA_MISC_CTRL2, LGM_XPCS_SUP_MISC,
			    FIELD_PREP(LGM_XPCS_SUP_MISC, 1));
}

static void lgm_xpcs_tx_eq_config(struct lgm_xpcs *xpcs,
				  const struct lgm_xpcs_serdes *serdes)
{
	lgm_xpcs_pma_modify(xpcs, LGM_XPCS_PMA_TX_EQ_C0,
			    LGM_XPCS_TX_EQ_MAIN | LGM_XPCS_TX_EQ_PRE,
			    FIELD_PREP(LGM_XPCS_TX_EQ_MAIN, serdes->tx_eq_main) |
			    FIELD_PREP(LGM_XPCS_TX_EQ_PRE, serdes->tx_eq_pre));
	lgm_xpcs_pma_modify(xpcs, LGM_XPCS_PMA_TX_EQ_C1,
			    LGM_XPCS_TX_EQ_OVERRIDE | LGM_XPCS_TX_EQ_POST,
			    LGM_XPCS_TX_EQ_OVERRIDE |
			    FIELD_PREP(LGM_XPCS_TX_EQ_POST, serdes->tx_eq_post));
}

static void lgm_xpcs_10g_rx_config(struct lgm_xpcs *xpcs)
{
	lgm_xpcs_pma_modify(xpcs, LGM_XPCS_PMA_TX_GENCTRL1, LGM_XPCS_TX_CLK_RDY,
			    LGM_XPCS_TX_CLK_RDY);
	lgm_xpcs_modify(xpcs, MDIO_MMD_PCS, LGM_XPCS_PCS_DBG_CTRL,
			LGM_XPCS_RX_DT_EN | LGM_XPCS_SUPPRESS_LOS_DET,
			LGM_XPCS_RX_DT_EN | LGM_XPCS_SUPPRESS_LOS_DET);
}

static void lgm_xpcs_usxgmii_an_config(struct lgm_xpcs *xpcs)
{
	lgm_xpcs_modify(xpcs, MDIO_MMD_AN, MDIO_CTRL1, LGM_XPCS_AN_CTRL_EN, 0);
	lgm_xpcs_modify(xpcs, MDIO_MMD_PCS, LGM_XPCS_PCS_DIG_CTRL1,
			LGM_XPCS_CL37_BP, LGM_XPCS_CL37_BP);
	lgm_xpcs_modify(xpcs, MDIO_MMD_VEND2, LGM_XPCS_MII_AN_CTRL,
			LGM_XPCS_MII_AN_INTR_EN | LGM_XPCS_TX_CONFIG |
			LGM_XPCS_SGMII_LINK_STS | LGM_XPCS_MII_CONTROL,
			LGM_XPCS_MII_AN_INTR_EN | LGM_XPCS_SGMII_LINK_STS |
			LGM_XPCS_MII_CONTROL);
	lgm_xpcs_modify(xpcs, MDIO_MMD_VEND2, LGM_XPCS_MII_DIG_CTRL1,
			LGM_XPCS_MAC_AUTO_SW, LGM_XPCS_MAC_AUTO_SW);
	lgm_xpcs_write(xpcs, MDIO_MMD_VEND2, LGM_XPCS_MII_LINK_TIMER_CTRL,
		       LGM_XPCS_USXGMII_LINK_TIMER);
	lgm_xpcs_modify(xpcs, MDIO_MMD_VEND2, LGM_XPCS_MII_DIG_CTRL1,
			LGM_XPCS_CL37_TMR_OVERRIDE, LGM_XPCS_CL37_TMR_OVERRIDE);
	lgm_xpcs_modify(xpcs, MDIO_MMD_VEND2, MII_BMCR,
			BMCR_FULLDPLX | LGM_XPCS_MII_SPEED_MASK,
			BMCR_FULLDPLX | LGM_XPCS_MII_SPEED_10000);
	lgm_xpcs_modify(xpcs, MDIO_MMD_VEND2, MII_BMCR, BMCR_ANENABLE,
			BMCR_ANENABLE);
}

static void lgm_xpcs_cl37_an_config(struct lgm_xpcs *xpcs, bool sgmii)
{
	u16 an_ctrl = LGM_XPCS_MII_AN_INTR_EN | LGM_XPCS_MII_CONTROL;

	lgm_xpcs_modify(xpcs, MDIO_MMD_AN, MDIO_CTRL1, LGM_XPCS_AN_CTRL_EN, 0);
	lgm_xpcs_modify(xpcs, MDIO_MMD_PCS, LGM_XPCS_PCS_DIG_CTRL1,
			LGM_XPCS_CL37_BP, LGM_XPCS_CL37_BP);
	lgm_xpcs_modify(xpcs, MDIO_MMD_VEND2, MII_BMCR, BMCR_ANENABLE, 0);

	if (sgmii)
		an_ctrl |= FIELD_PREP(LGM_XPCS_PCS_MODE,
				      LGM_XPCS_PCS_MODE_SGMII) |
			   LGM_XPCS_SGMII_LINK_STS;
	else
		an_ctrl |= FIELD_PREP(LGM_XPCS_PCS_MODE,
				      LGM_XPCS_PCS_MODE_BASEX);

	lgm_xpcs_modify(xpcs, MDIO_MMD_VEND2, LGM_XPCS_MII_AN_CTRL,
			LGM_XPCS_PCS_MODE | LGM_XPCS_TX_CONFIG |
			LGM_XPCS_SGMII_LINK_STS | LGM_XPCS_MII_AN_INTR_EN |
			LGM_XPCS_MII_CONTROL, an_ctrl);
	lgm_xpcs_modify(xpcs, MDIO_MMD_VEND2, LGM_XPCS_MII_DIG_CTRL1,
			LGM_XPCS_MAC_AUTO_SW, sgmii ? LGM_XPCS_MAC_AUTO_SW : 0);

	if (!sgmii)
		lgm_xpcs_modify(xpcs, MDIO_MMD_VEND2, MII_ADVERTISE,
				LGM_XPCS_MII_ADV_MASK, ADVERTISE_1000XFULL);

	lgm_xpcs_modify(xpcs, MDIO_MMD_VEND2, MII_BMCR, BMCR_ANENABLE,
			BMCR_ANENABLE);
}

static const struct lgm_xpcs_serdes *
lgm_xpcs_serdes_get(phy_interface_t interface)
{
	switch (interface) {
	case PHY_INTERFACE_MODE_USXGMII:
	case PHY_INTERFACE_MODE_10GBASER:
		return &lgm_xpcs_serdes_10g;
	case PHY_INTERFACE_MODE_SGMII:
	case PHY_INTERFACE_MODE_1000BASEX:
		return &lgm_xpcs_serdes_1g;
	default:
		return NULL;
	}
}

static void lgm_xpcs_mode_set(struct lgm_xpcs *xpcs,
			      phy_interface_t interface)
{
	switch (interface) {
	case PHY_INTERFACE_MODE_USXGMII:
		lgm_xpcs_usxgmii_mode_set(xpcs);
		break;
	case PHY_INTERFACE_MODE_10GBASER:
		lgm_xpcs_10gbaser_mode_set(xpcs);
		break;
	default:
		lgm_xpcs_1g_mode_set(xpcs);
		break;
	}
}

static void lgm_xpcs_an_config(struct lgm_xpcs *xpcs,
			       phy_interface_t interface)
{
	switch (interface) {
	case PHY_INTERFACE_MODE_USXGMII:
		lgm_xpcs_usxgmii_an_config(xpcs);
		break;
	case PHY_INTERFACE_MODE_SGMII:
		lgm_xpcs_cl37_an_config(xpcs, true);
		break;
	case PHY_INTERFACE_MODE_1000BASEX:
		lgm_xpcs_cl37_an_config(xpcs, false);
		break;
	default:
		break;
	}
}

static int lgm_xpcs_init(struct lgm_xpcs *xpcs, phy_interface_t interface,
			 const struct lgm_xpcs_serdes *serdes)
{
	int ret;

	ret = lgm_xpcs_sram_wait(xpcs);
	if (ret)
		return ret;

	lgm_xpcs_serdes_reset(xpcs);

	ret = lgm_xpcs_power_good_wait(xpcs);
	if (ret)
		return ret;

	lgm_xpcs_an_disable(xpcs);
	lgm_xpcs_mode_set(xpcs, interface);
	lgm_xpcs_pll_config(xpcs, serdes);
	lgm_xpcs_lane_config(xpcs, serdes);

	ret = lgm_xpcs_vendor_reset(xpcs);
	if (ret)
		return ret;

	lgm_xpcs_tx_eq_config(xpcs, serdes);

	if (serdes == &lgm_xpcs_serdes_10g)
		lgm_xpcs_10g_rx_config(xpcs);

	lgm_xpcs_an_config(xpcs, interface);

	return 0;
}

static int lgm_xpcs_serdes_power_up(struct lgm_xpcs *xpcs)
{
	int ret;

	ret = phy_init(xpcs->serdes);
	if (ret)
		return ret;

	ret = phy_power_on(xpcs->serdes);
	if (ret)
		phy_exit(xpcs->serdes);

	return ret;
}

static void lgm_xpcs_serdes_power_down(struct lgm_xpcs *xpcs)
{
	phy_power_off(xpcs->serdes);
	phy_exit(xpcs->serdes);
}

static void lgm_xpcs_power_down(struct lgm_xpcs *xpcs)
{
	lockdep_assert_held(&xpcs->power_lock);

	if (xpcs->interface == PHY_INTERFACE_MODE_NA)
		return;

	lgm_xpcs_xgmii_clk_set(xpcs, false);
	lgm_xpcs_serdes_power_down(xpcs);
	xpcs->interface = PHY_INTERFACE_MODE_NA;
}

static int lgm_xpcs_power_up(struct lgm_xpcs *xpcs, phy_interface_t interface)
{
	const struct lgm_xpcs_serdes *serdes = lgm_xpcs_serdes_get(interface);
	int ret;

	lockdep_assert_held(&xpcs->power_lock);

	if (!serdes)
		return -EOPNOTSUPP;

	ret = lgm_xpcs_serdes_power_up(xpcs);
	if (ret) {
		dev_err(xpcs->dev, "failed to power up the SerDes: %d\n", ret);
		return ret;
	}

	ret = lgm_xpcs_xgmii_clk_set(xpcs, false);
	if (ret)
		goto power_down;

	ret = lgm_xpcs_init(xpcs, interface, serdes);
	if (ret)
		goto power_down;

	if (xpcs->info->rx_calibrate) {
		ret = phy_calibrate(xpcs->serdes);
		if (ret)
			dev_warn(xpcs->dev, "SerDes RX calibration failed: %d\n",
				 ret);
	}

	ret = lgm_xpcs_xgmii_clk_set(xpcs, true);
	if (ret)
		goto power_down;

	xpcs->interface = interface;
	dev_info(xpcs->dev, "configured for %s\n", phy_modes(interface));

	return 0;

power_down:
	lgm_xpcs_serdes_power_down(xpcs);

	return ret;
}

static unsigned int lgm_xpcs_pcs_inband_caps(struct phylink_pcs *pcs,
					     phy_interface_t interface)
{
	switch (interface) {
	case PHY_INTERFACE_MODE_USXGMII:
	case PHY_INTERFACE_MODE_SGMII:
	case PHY_INTERFACE_MODE_1000BASEX:
		return LINK_INBAND_ENABLE;
	case PHY_INTERFACE_MODE_10GBASER:
		return LINK_INBAND_DISABLE;
	default:
		return 0;
	}
}

static void lgm_xpcs_pcs_disable(struct phylink_pcs *pcs)
{
	struct lgm_xpcs *xpcs = lgm_xpcs_from_pcs(pcs);

	mutex_lock(&xpcs->power_lock);

	lgm_xpcs_power_down(xpcs);

	mutex_unlock(&xpcs->power_lock);
}

static int lgm_xpcs_pcs_config(struct phylink_pcs *pcs, unsigned int neg_mode,
			       phy_interface_t interface,
			       const unsigned long *advertising,
			       bool permit_pause_to_mac)
{
	struct lgm_xpcs *xpcs = lgm_xpcs_from_pcs(pcs);
	int ret = 0;

	mutex_lock(&xpcs->power_lock);

	if (xpcs->interface == interface)
		goto unlock;

	lgm_xpcs_power_down(xpcs);

	ret = lgm_xpcs_power_up(xpcs, interface);

unlock:
	mutex_unlock(&xpcs->power_lock);

	return ret;
}

static void lgm_xpcs_usxgmii_state_get(struct lgm_xpcs *xpcs,
				       struct phylink_link_state *state)
{
	unsigned int speed;
	u16 stat, an;

	stat = lgm_xpcs_read(xpcs, MDIO_MMD_PCS, MDIO_STAT1);
	an = lgm_xpcs_read(xpcs, MDIO_MMD_VEND2, LGM_XPCS_MII_AN_INTR_STS);

	if (!(stat & MDIO_STAT1_LSTATUS) || !(an & LGM_XPCS_USXGMII_LINK))
		return;

	speed = FIELD_GET(LGM_XPCS_USXGMII_SPEED, an);
	if (speed >= ARRAY_SIZE(lgm_xpcs_usxgmii_speeds))
		return;

	state->link = true;
	state->an_complete = true;
	state->speed = lgm_xpcs_usxgmii_speeds[speed];
	state->duplex = an & LGM_XPCS_USXGMII_FULL_DUPLEX ? DUPLEX_FULL :
							    DUPLEX_HALF;
}

static void lgm_xpcs_10gbaser_state_get(struct lgm_xpcs *xpcs,
					struct phylink_link_state *state)
{
	u16 stat, baser;

	stat = lgm_xpcs_read(xpcs, MDIO_MMD_PCS, MDIO_STAT1);
	baser = lgm_xpcs_read(xpcs, MDIO_MMD_PCS, MDIO_PCS_10GBRT_STAT1);

	if (!(stat & MDIO_STAT1_LSTATUS) ||
	    !(baser & MDIO_PCS_10GBRT_STAT1_BLKLK))
		return;

	state->link = true;
	state->speed = SPEED_10000;
	state->duplex = DUPLEX_FULL;
}

static void lgm_xpcs_sgmii_state_get(struct lgm_xpcs *xpcs,
				     struct phylink_link_state *state)
{
	unsigned int speed;
	u16 an;

	an = lgm_xpcs_read(xpcs, MDIO_MMD_VEND2, LGM_XPCS_MII_AN_INTR_STS);
	if (!(an & LGM_XPCS_SGMII_LINK))
		return;

	speed = FIELD_GET(LGM_XPCS_SGMII_SPEED, an);
	if (speed >= ARRAY_SIZE(lgm_xpcs_sgmii_speeds))
		return;

	state->link = true;
	state->an_complete = true;
	state->speed = lgm_xpcs_sgmii_speeds[speed];
	state->duplex = an & LGM_XPCS_SGMII_FULL_DUPLEX ? DUPLEX_FULL :
							  DUPLEX_HALF;
}

static void lgm_xpcs_1000basex_state_get(struct lgm_xpcs *xpcs,
					 unsigned int neg_mode,
					 struct phylink_link_state *state)
{
	u16 bmsr, lpa;

	bmsr = lgm_xpcs_read(xpcs, MDIO_MMD_VEND2, MII_BMSR);
	lpa = lgm_xpcs_read(xpcs, MDIO_MMD_VEND2, MII_LPA);

	phylink_mii_c22_pcs_decode_state(state, neg_mode, bmsr, lpa);
}

static void lgm_xpcs_pcs_get_state(struct phylink_pcs *pcs,
				   unsigned int neg_mode,
				   struct phylink_link_state *state)
{
	struct lgm_xpcs *xpcs = lgm_xpcs_from_pcs(pcs);

	state->link = false;

	if (xpcs->interface != state->interface)
		return;

	switch (xpcs->interface) {
	case PHY_INTERFACE_MODE_USXGMII:
		lgm_xpcs_usxgmii_state_get(xpcs, state);
		break;
	case PHY_INTERFACE_MODE_10GBASER:
		lgm_xpcs_10gbaser_state_get(xpcs, state);
		break;
	case PHY_INTERFACE_MODE_SGMII:
		lgm_xpcs_sgmii_state_get(xpcs, state);
		break;
	case PHY_INTERFACE_MODE_1000BASEX:
		lgm_xpcs_1000basex_state_get(xpcs, neg_mode, state);
		break;
	default:
		break;
	}
}

static void lgm_xpcs_pcs_link_up(struct phylink_pcs *pcs,
				 unsigned int neg_mode,
				 phy_interface_t interface, int speed,
				 int duplex)
{
	struct lgm_xpcs *xpcs = lgm_xpcs_from_pcs(pcs);

	if (interface != PHY_INTERFACE_MODE_USXGMII)
		return;

	lgm_xpcs_modify(xpcs, MDIO_MMD_PCS, LGM_XPCS_PCS_DIG_CTRL1,
			LGM_XPCS_USRA_RST, LGM_XPCS_USRA_RST);

	if (lgm_xpcs_poll(xpcs, MDIO_MMD_PCS, LGM_XPCS_PCS_DIG_CTRL1,
			  LGM_XPCS_USRA_RST, 0, LGM_XPCS_USRA_TIMEOUT_US))
		dev_err(xpcs->dev, "rate adapter reset timed out\n");
}

static const struct phylink_pcs_ops lgm_xpcs_pcs_ops = {
	.pcs_inband_caps = lgm_xpcs_pcs_inband_caps,
	.pcs_disable = lgm_xpcs_pcs_disable,
	.pcs_config = lgm_xpcs_pcs_config,
	.pcs_get_state = lgm_xpcs_pcs_get_state,
	.pcs_link_up = lgm_xpcs_pcs_link_up,
};

/**
 * lgm_xpcs_pcs_get() - get the PCS of a Lightning Mountain XPCS node
 * @dev: device of the consumer, for example the MAC or the switch
 * @np: XPCS device tree node, the target of a pcs-handle property
 *
 * The function links @dev to the XPCS device, so that the XPCS stays bound
 * while the consumer uses the PCS.
 *
 * Return: the PCS, ERR_PTR(-ENODEV) if the node is disabled, or
 * ERR_PTR(-EPROBE_DEFER) if the XPCS driver has not bound to the node yet.
 */
struct phylink_pcs *lgm_xpcs_pcs_get(struct device *dev,
				     struct device_node *np)
{
	struct platform_device *pdev;
	struct lgm_xpcs *xpcs;

	if (!of_device_is_available(np))
		return ERR_PTR(-ENODEV);

	pdev = of_find_device_by_node(np);
	if (!pdev)
		return ERR_PTR(-EPROBE_DEFER);

	xpcs = platform_get_drvdata(pdev);
	if (!xpcs) {
		put_device(&pdev->dev);
		return ERR_PTR(-EPROBE_DEFER);
	}

	if (!device_link_add(dev, &pdev->dev, DL_FLAG_AUTOREMOVE_CONSUMER)) {
		put_device(&pdev->dev);
		return ERR_PTR(-EINVAL);
	}

	put_device(&pdev->dev);

	return &xpcs->pcs;
}
EXPORT_SYMBOL_GPL(lgm_xpcs_pcs_get);

static int lgm_xpcs_xgmii_clk_get(struct lgm_xpcs *xpcs)
{
	unsigned int args[2];

	if (!of_property_present(xpcs->dev->of_node,
				 "maxlinear,xgmii-clock-gate"))
		return 0;

	xpcs->xgmii_clk =
		syscon_regmap_lookup_by_phandle_args(xpcs->dev->of_node,
						     "maxlinear,xgmii-clock-gate",
						     ARRAY_SIZE(args), args);
	if (IS_ERR(xpcs->xgmii_clk))
		return dev_err_probe(xpcs->dev, PTR_ERR(xpcs->xgmii_clk),
				     "failed to get the XGMII clock gate\n");

	if (args[1] >= BITS_PER_TYPE(u32))
		return dev_err_probe(xpcs->dev, -EINVAL,
				     "invalid XGMII clock gate bit %u\n",
				     args[1]);

	xpcs->xgmii_clk_reg = args[0];
	xpcs->xgmii_clk_mask = BIT(args[1]);

	return 0;
}

static int lgm_xpcs_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct lgm_xpcs *xpcs;
	struct clk *clk;
	int ret;

	xpcs = devm_kzalloc(dev, sizeof(*xpcs), GFP_KERNEL);
	if (!xpcs)
		return -ENOMEM;

	xpcs->info = device_get_match_data(dev);
	xpcs->dev = dev;
	xpcs->interface = PHY_INTERFACE_MODE_NA;

	ret = devm_mutex_init(dev, &xpcs->lock);
	if (ret)
		return ret;

	ret = devm_mutex_init(dev, &xpcs->power_lock);
	if (ret)
		return ret;

	xpcs->base = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(xpcs->base))
		return PTR_ERR(xpcs->base);

	clk = devm_clk_get_optional_enabled(dev, NULL);
	if (IS_ERR(clk))
		return dev_err_probe(dev, PTR_ERR(clk),
				     "failed to enable the clock\n");

	xpcs->serdes = devm_phy_get(dev, NULL);
	if (IS_ERR(xpcs->serdes))
		return dev_err_probe(dev, PTR_ERR(xpcs->serdes),
				     "failed to get the SerDes\n");

	ret = lgm_xpcs_xgmii_clk_get(xpcs);
	if (ret)
		return ret;

	xpcs->pcs.ops = &lgm_xpcs_pcs_ops;
	xpcs->pcs.poll = true;
	__set_bit(PHY_INTERFACE_MODE_USXGMII, xpcs->pcs.supported_interfaces);
	__set_bit(PHY_INTERFACE_MODE_10GBASER, xpcs->pcs.supported_interfaces);
	__set_bit(PHY_INTERFACE_MODE_SGMII, xpcs->pcs.supported_interfaces);
	__set_bit(PHY_INTERFACE_MODE_1000BASEX, xpcs->pcs.supported_interfaces);

	platform_set_drvdata(pdev, xpcs);

	return 0;
}

static void lgm_xpcs_remove(struct platform_device *pdev)
{
	struct lgm_xpcs *xpcs = platform_get_drvdata(pdev);

	mutex_lock(&xpcs->power_lock);

	lgm_xpcs_power_down(xpcs);

	mutex_unlock(&xpcs->power_lock);
}

static const struct of_device_id lgm_xpcs_of_match[] = {
	{ .compatible = "maxlinear,lgm-xpcs", .data = &lgm_xpcs_info },
	{ .compatible = "maxlinear,lgm-wan-xpcs", .data = &lgm_xpcs_wan_info },
	{ }
};
MODULE_DEVICE_TABLE(of, lgm_xpcs_of_match);

static struct platform_driver lgm_xpcs_driver = {
	.probe = lgm_xpcs_probe,
	.remove = lgm_xpcs_remove,
	.driver = {
		.name = "pcs-mxl-lgm-xpcs",
		.of_match_table = lgm_xpcs_of_match,
	},
};
module_platform_driver(lgm_xpcs_driver);

MODULE_AUTHOR("John Crispin <john@phrozen.org>");
MODULE_DESCRIPTION("MaxLinear Lightning Mountain XPCS driver");
MODULE_LICENSE("GPL");
