// SPDX-License-Identifier: GPL-2.0-only
/*
 * MaxLinear Lightning Mountain WAN SerDes PHY
 *
 * Copyright (C) 2026 John Crispin <john@phrozen.org>
 */

#include <linux/bitfield.h>
#include <linux/bits.h>
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/phy/phy.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/reset.h>

#define LGM_WAN_APP_APB_TIMEOUT_CTRL		0x00
#define  LGM_WAN_APP_APB_CLK_FREQ		GENMASK(9, 0)
#define  LGM_WAN_APP_APB_CLK_FREQ_MHZ		200

#define LGM_WAN_SHELL_GEN_CTRL			0x00
#define  LGM_WAN_SHELL_REF_CLK_EN		BIT(16)
#define  LGM_WAN_SHELL_PARA_CLK_GATE		BIT(13)
#define  LGM_WAN_SHELL_PON_CLK_GATE		BIT(12)
#define  LGM_WAN_SHELL_AON_CLK_GATE		BIT(11)
#define  LGM_WAN_SHELL_XPCS_RST_N		BIT(6)
#define  LGM_WAN_SHELL_PHY_RST_N		BIT(5)
#define  LGM_WAN_SHELL_PON_RST_N		BIT(4)
#define LGM_WAN_SHELL_SRAM_SCR			0x08
#define  LGM_WAN_SHELL_SRAM_BYPASS		BIT(0)
#define LGM_WAN_SHELL_EXT_PG_CTRL		0x50
#define  LGM_WAN_SHELL_PCS_PWR_STABLE		BIT(5)
#define  LGM_WAN_SHELL_PMA_PWR_STABLE		BIT(3)
#define LGM_WAN_SHELL_MODE_SEL			0x58
#define  LGM_WAN_SHELL_GEPON_SEL		BIT(3)
#define  LGM_WAN_SHELL_REFCLK_EN		BIT(2)
#define  LGM_WAN_SHELL_LOOP_SYNC_SEL		BIT(1)
#define  LGM_WAN_SHELL_PON_ETH_SEL		BIT(0)

#define LGM_WAN_SHELL_CLK_GATES						\
	(LGM_WAN_SHELL_PARA_CLK_GATE | LGM_WAN_SHELL_PON_CLK_GATE |	\
	 LGM_WAN_SHELL_AON_CLK_GATE)
#define LGM_WAN_SHELL_RESETS						\
	(LGM_WAN_SHELL_XPCS_RST_N | LGM_WAN_SHELL_PHY_RST_N |		\
	 LGM_WAN_SHELL_PON_RST_N)

#define LGM_WAN_CR(reg)				((reg) << 2)
#define LGM_WAN_CR_SUP_DIG_SUP_OVRD_IN_0	0x000e
#define  LGM_WAN_CR_RTUNE_REQ_OVRD		GENMASK(4, 3)
#define  LGM_WAN_CR_RTUNE_REQ			BIT(2)
#define LGM_WAN_CR_AON_INIT_PWRUP_DOWN		0x2014
#define  LGM_WAN_CR_PWR_DONE			BIT(0)
#define LGM_WAN_CR_RTUNE_STATUS			0x203b
#define  LGM_WAN_CR_RTUNE_DONE			BIT(1)
#define LGM_WAN_CR_PCS_XF_ATE_OVRD_IN_2		0x3008
#define  LGM_WAN_CR_ADAPT_REQ			GENMASK(5, 4)
#define LGM_WAN_CR_PCS_XF_RX_ADAPT_ACK		0x3010
#define  LGM_WAN_CR_RX_ADAPT_ACK		BIT(0)

#define LGM_WAN_RESET_DELAY_US			2
#define LGM_WAN_RTUNE_SLEEP_US			10
#define LGM_WAN_RTUNE_TIMEOUT_US		100000
#define LGM_WAN_RTUNE_DONE_SLEEP_US		5
#define LGM_WAN_RTUNE_DONE_TIMEOUT_US		25000
#define LGM_WAN_ADAPT_SLEEP_US			10
#define LGM_WAN_ADAPT_TIMEOUT_US		50000

struct lgm_wan_serdes {
	struct device *dev;
	struct regmap *shell;
	struct regmap *app;
	void __iomem *cr;
	struct clk *clk;
	struct reset_control *reset;
};

#define LGM_WAN_SERDES_REGMAP_CONFIG(_name)			\
	{							\
		.name = _name,					\
		.reg_bits = 32,					\
		.val_bits = 32,					\
		.reg_stride = 4,				\
		.val_format_endian = REGMAP_ENDIAN_NATIVE,	\
	}

static const struct regmap_config lgm_wan_serdes_shell_regmap_config =
	LGM_WAN_SERDES_REGMAP_CONFIG("shell");

static const struct regmap_config lgm_wan_serdes_app_regmap_config =
	LGM_WAN_SERDES_REGMAP_CONFIG("app");

static int lgm_wan_serdes_clk_gates_open(struct lgm_wan_serdes *serdes)
{
	int ret;

	ret = regmap_update_bits(serdes->shell, LGM_WAN_SHELL_GEN_CTRL,
				 LGM_WAN_SHELL_CLK_GATES,
				 LGM_WAN_SHELL_PON_CLK_GATE);
	usleep_range(10, 20);

	return ret;
}

static int lgm_wan_serdes_shell_resets_set(struct lgm_wan_serdes *serdes,
					   u32 mask, bool assert)
{
	int ret;

	ret = regmap_update_bits(serdes->shell, LGM_WAN_SHELL_GEN_CTRL, mask,
				 assert ? 0 : mask);
	usleep_range(5, 10);

	return ret;
}

static int lgm_wan_serdes_shell_init(struct lgm_wan_serdes *serdes)
{
	int ret;

	ret = regmap_update_bits(serdes->app, LGM_WAN_APP_APB_TIMEOUT_CTRL,
				 LGM_WAN_APP_APB_CLK_FREQ,
				 FIELD_PREP(LGM_WAN_APP_APB_CLK_FREQ,
					    LGM_WAN_APP_APB_CLK_FREQ_MHZ));
	if (ret)
		return ret;

	ret = regmap_clear_bits(serdes->shell, LGM_WAN_SHELL_SRAM_SCR,
				LGM_WAN_SHELL_SRAM_BYPASS);
	if (ret)
		return ret;

	ret = regmap_set_bits(serdes->shell, LGM_WAN_SHELL_GEN_CTRL,
			      LGM_WAN_SHELL_REF_CLK_EN);
	if (ret)
		return ret;

	ret = lgm_wan_serdes_clk_gates_open(serdes);
	if (ret)
		return ret;

	ret = regmap_update_bits(serdes->shell, LGM_WAN_SHELL_MODE_SEL,
				 LGM_WAN_SHELL_PON_ETH_SEL |
				 LGM_WAN_SHELL_LOOP_SYNC_SEL |
				 LGM_WAN_SHELL_GEPON_SEL,
				 LGM_WAN_SHELL_PON_ETH_SEL);
	if (ret)
		return ret;

	ret = lgm_wan_serdes_shell_resets_set(serdes, LGM_WAN_SHELL_RESETS,
					      true);
	if (ret)
		return ret;

	ret = lgm_wan_serdes_clk_gates_open(serdes);
	if (ret)
		return ret;

	ret = regmap_set_bits(serdes->shell, LGM_WAN_SHELL_EXT_PG_CTRL,
			      LGM_WAN_SHELL_PMA_PWR_STABLE |
			      LGM_WAN_SHELL_PCS_PWR_STABLE);
	if (ret)
		return ret;

	usleep_range(5, 10);

	ret = regmap_set_bits(serdes->shell, LGM_WAN_SHELL_MODE_SEL,
			      LGM_WAN_SHELL_REFCLK_EN);
	if (ret)
		return ret;

	return lgm_wan_serdes_shell_resets_set(serdes,
					       LGM_WAN_SHELL_XPCS_RST_N |
					       LGM_WAN_SHELL_PHY_RST_N, false);
}

static int lgm_wan_serdes_init(struct phy *phy)
{
	struct lgm_wan_serdes *serdes = phy_get_drvdata(phy);
	int ret;

	ret = clk_prepare_enable(serdes->clk);
	if (ret)
		return ret;

	ret = reset_control_deassert(serdes->reset);
	if (ret)
		goto clk_disable;

	udelay(LGM_WAN_RESET_DELAY_US);

	ret = lgm_wan_serdes_shell_init(serdes);
	if (ret)
		goto reset_assert;

	return 0;

reset_assert:
	reset_control_assert(serdes->reset);
clk_disable:
	clk_disable_unprepare(serdes->clk);

	return ret;
}

static int lgm_wan_serdes_exit(struct phy *phy)
{
	struct lgm_wan_serdes *serdes = phy_get_drvdata(phy);
	int ret;

	ret = lgm_wan_serdes_shell_resets_set(serdes, LGM_WAN_SHELL_RESETS,
					      true);
	if (ret)
		return ret;

	ret = reset_control_assert(serdes->reset);
	if (ret)
		return ret;

	clk_disable_unprepare(serdes->clk);

	return 0;
}

static bool lgm_wan_serdes_rtune_override(struct lgm_wan_serdes *serdes)
{
	void __iomem *ovrd = serdes->cr +
			     LGM_WAN_CR(LGM_WAN_CR_SUP_DIG_SUP_OVRD_IN_0);
	u32 val;

	val = readl(ovrd);
	val &= ~LGM_WAN_CR_RTUNE_REQ;
	val |= LGM_WAN_CR_RTUNE_REQ_OVRD;
	writel(val, ovrd);

	if ((readl(ovrd) & LGM_WAN_CR_RTUNE_REQ_OVRD) !=
	    LGM_WAN_CR_RTUNE_REQ_OVRD)
		return false;

	return readl(serdes->cr + LGM_WAN_CR(LGM_WAN_CR_AON_INIT_PWRUP_DOWN)) &
	       LGM_WAN_CR_PWR_DONE;
}

static int lgm_wan_serdes_reset(struct phy *phy)
{
	struct lgm_wan_serdes *serdes = phy_get_drvdata(phy);
	bool done;
	u32 val;
	int ret;

	ret = read_poll_timeout(lgm_wan_serdes_rtune_override, done, done,
				LGM_WAN_RTUNE_SLEEP_US,
				LGM_WAN_RTUNE_TIMEOUT_US, false, serdes);
	if (ret) {
		dev_err(serdes->dev, "resistor tuning override timed out\n");
		return ret;
	}

	ret = readl_poll_timeout(serdes->cr +
				 LGM_WAN_CR(LGM_WAN_CR_RTUNE_STATUS), val,
				 val & LGM_WAN_CR_RTUNE_DONE,
				 LGM_WAN_RTUNE_DONE_SLEEP_US,
				 LGM_WAN_RTUNE_DONE_TIMEOUT_US);
	if (ret)
		dev_err(serdes->dev, "resistor tuning timed out\n");

	return ret;
}

static int lgm_wan_serdes_calibrate(struct phy *phy)
{
	struct lgm_wan_serdes *serdes = phy_get_drvdata(phy);
	void __iomem *req = serdes->cr +
			    LGM_WAN_CR(LGM_WAN_CR_PCS_XF_ATE_OVRD_IN_2);
	u32 val;
	int ret;

	writel(readl(req) | LGM_WAN_CR_ADAPT_REQ, req);

	ret = readl_poll_timeout(serdes->cr +
				 LGM_WAN_CR(LGM_WAN_CR_PCS_XF_RX_ADAPT_ACK),
				 val, val & LGM_WAN_CR_RX_ADAPT_ACK,
				 LGM_WAN_ADAPT_SLEEP_US,
				 LGM_WAN_ADAPT_TIMEOUT_US);

	writel(readl(req) & ~LGM_WAN_CR_ADAPT_REQ, req);
	usleep_range(10, 20);

	return ret;
}

static const struct phy_ops lgm_wan_serdes_ops = {
	.init = lgm_wan_serdes_init,
	.exit = lgm_wan_serdes_exit,
	.reset = lgm_wan_serdes_reset,
	.calibrate = lgm_wan_serdes_calibrate,
	.owner = THIS_MODULE,
};

static struct regmap *lgm_wan_serdes_regmap_init(struct platform_device *pdev,
						 const struct regmap_config *config)
{
	void __iomem *base;

	base = devm_platform_ioremap_resource_byname(pdev, config->name);
	if (IS_ERR(base))
		return ERR_CAST(base);

	return devm_regmap_init_mmio(&pdev->dev, base, config);
}

static int lgm_wan_serdes_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct phy_provider *provider;
	struct lgm_wan_serdes *serdes;
	struct phy *phy;

	serdes = devm_kzalloc(dev, sizeof(*serdes), GFP_KERNEL);
	if (!serdes)
		return -ENOMEM;

	serdes->dev = dev;

	serdes->shell = lgm_wan_serdes_regmap_init(pdev,
						   &lgm_wan_serdes_shell_regmap_config);
	if (IS_ERR(serdes->shell))
		return PTR_ERR(serdes->shell);

	serdes->app = lgm_wan_serdes_regmap_init(pdev,
						 &lgm_wan_serdes_app_regmap_config);
	if (IS_ERR(serdes->app))
		return PTR_ERR(serdes->app);

	serdes->cr = devm_platform_ioremap_resource_byname(pdev, "cr");
	if (IS_ERR(serdes->cr))
		return PTR_ERR(serdes->cr);

	serdes->clk = devm_clk_get(dev, NULL);
	if (IS_ERR(serdes->clk))
		return dev_err_probe(dev, PTR_ERR(serdes->clk),
				     "failed to get the clock\n");

	serdes->reset = devm_reset_control_get_exclusive(dev, NULL);
	if (IS_ERR(serdes->reset))
		return dev_err_probe(dev, PTR_ERR(serdes->reset),
				     "failed to get the reset\n");

	phy = devm_phy_create(dev, NULL, &lgm_wan_serdes_ops);
	if (IS_ERR(phy))
		return dev_err_probe(dev, PTR_ERR(phy),
				     "failed to create the PHY\n");

	phy_set_drvdata(phy, serdes);

	provider = devm_of_phy_provider_register(dev, of_phy_simple_xlate);

	return PTR_ERR_OR_ZERO(provider);
}

static const struct of_device_id lgm_wan_serdes_of_match[] = {
	{ .compatible = "maxlinear,lgm-wan-serdes" },
	{ }
};
MODULE_DEVICE_TABLE(of, lgm_wan_serdes_of_match);

static struct platform_driver lgm_wan_serdes_driver = {
	.probe = lgm_wan_serdes_probe,
	.driver = {
		.name = "phy-mxl-lgm-wan-serdes",
		.of_match_table = lgm_wan_serdes_of_match,
	},
};
module_platform_driver(lgm_wan_serdes_driver);

MODULE_AUTHOR("John Crispin <john@phrozen.org>");
MODULE_DESCRIPTION("MaxLinear Lightning Mountain WAN SerDes PHY driver");
MODULE_LICENSE("GPL");
