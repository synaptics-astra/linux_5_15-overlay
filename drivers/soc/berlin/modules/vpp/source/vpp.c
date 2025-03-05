// SPDX-License-Identifier: GPL-2.0
/* Copyright (C) 2020 Synaptics Incorporated */

#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/clk.h>
#include <linux/fs.h>
#include <linux/interrupt.h>
#include <linux/of_device.h>

#include "vpp_api.h"
#include "vpp_defines.h"
#include "tz_driver.h"
#include "avio_common.h"
#include "hal_vpp_wrap.h"

#define AVIO_VPP_CLK          "avio_vclk0"
#define AVIO_VPP_DPICLK       "avio_dpiclk"

static int vpp_is_recovery;
static int vpp_initialized;
static struct clk *g_vpp_clk;
static struct clk *g_dpi_vpp_clk;

static int enable_ampless_boot;

#ifdef MODULE
MODULE_IMPORT_NS(VFS_internal_I_am_really_a_filesystem_and_am_NOT_a_driver);
#define CMDLINE_LEN		1024
static void parse_cmdline(void)
{
	char *data;
	loff_t pos = 0;
	struct file *file;
	int ret;

	data = vzalloc(CMDLINE_LEN);
	if (!data)
		return;

	file = filp_open("/proc/cmdline", O_RDONLY, 0);
	if (IS_ERR(file)) {
		ret = PTR_ERR(file);
		pr_err("%s:%d: Failed to open /proc/cmdline %d\n", __func__, __LINE__, ret);
		goto err_free;
	}

	ret = kernel_read(file, data, CMDLINE_LEN, &pos);
	if (ret < 0) {
		pr_err("%s:%d: Failed to read /proc/cmdline %d\n", __func__, __LINE__, ret);
		goto err;
	}

	vpp_is_recovery = (strstr(data, " recovery ") != NULL);

err:
	fput(file);
err_free:
	vfree(data);
}
#else
static void parse_cmdline(void) {}

static int __init recovery_setup(char *__unused)
{
	vpp_is_recovery = 1;
	return 1;
}
__setup("recovery", recovery_setup);
#endif

int is_vpp_driver_initialized(void)
{
	return vpp_initialized ? 1 : 0;
}
EXPORT_SYMBOL(is_vpp_driver_initialized);

void vpp_force_enable_recovery(bool enable)
{
	//Force enable only, don't allow force disable.
	if (enable)
		vpp_is_recovery = enable;
}
EXPORT_SYMBOL(vpp_force_enable_recovery);

int VPP_Is_Recovery_Mode(void)
{
	return vpp_is_recovery;
}
EXPORT_SYMBOL(VPP_Is_Recovery_Mode);

int is_ampless_boot(void)
{
	return enable_ampless_boot;
}
EXPORT_SYMBOL(is_ampless_boot);

int VPP_Clock_Set_Rate(unsigned int clk_rate)
{
	int res = -EINVAL;

	if (g_vpp_clk != NULL) {
		if (clk_rate == clk_round_rate(g_vpp_clk, clk_rate)) {
			res = clk_set_rate(g_vpp_clk, clk_rate);
			if (res) {
				pr_err("%s:%d: Failed to set clock rate vpp clock\n", __func__, __LINE__);
			}
		} else {
			pr_err("%s:%d: Unsupported clock rate vpp clock\n", __func__, __LINE__);
		}
	} else {
		pr_err("%s:%d: VPP clock not probed\n", __func__, __LINE__);
	}

	return res;
}

int VPP_Clock_Set_Rate_Ext(unsigned int clk_rate)
{
	int res = 0;
	long clk_rrate;

	clk_rrate = clk_round_rate(g_dpi_vpp_clk, clk_rate);
	if (clk_rrate) {
		if (clk_rate == clk_rrate) {
			res = clk_set_rate(g_dpi_vpp_clk, clk_rate);
			if (res)
				pr_err("%s:%d: Failed to set clock rate vpp dpi clock\n", __func__, __LINE__);
		} else
			pr_err("%s:%d: Unsupported clock rate vpp dpi clock\n", __func__, __LINE__);
	}

	return res;
}

static int vpp_clock_config(struct platform_device *pdev)
{
	int ret;
	struct device *dev = &pdev->dev;

	g_vpp_clk = devm_clk_get(dev, AVIO_VPP_CLK);
	if (IS_ERR(g_vpp_clk)) {
		pr_err("VPP: Failed to get VPP clock");
		return PTR_ERR(g_vpp_clk);
	}

	ret = clk_prepare_enable(g_vpp_clk);
	if (ret < 0) {
		pr_err("VPP: Failed to enable VPP clock\n");
		return -EINVAL;
	}

	return 0;
}

static int vpp_clock_config_ext(struct platform_device *pdev)
{
	int ret = 0;
	struct device *dev = &pdev->dev;

	g_dpi_vpp_clk = devm_clk_get_optional(dev, AVIO_VPP_DPICLK);
	if (IS_ERR(g_dpi_vpp_clk)) {
		pr_err("VPP: Failed to get VPP DPI clock");
		return PTR_ERR(g_dpi_vpp_clk);
	}

	ret = clk_prepare_enable(g_dpi_vpp_clk);
	if (ret < 0)
		pr_err("VPP: Failed to enable VPP DPI clock\n");

	return ret;
}

static void vpp_read_config(struct platform_device *pdev)
{
	struct device_node *np;

	np = pdev->dev.of_node;
	of_property_read_u32(np, "enable_ampless_boot",
			&enable_ampless_boot);

	//Force recovery flow for ampless boot
	vpp_force_enable_recovery(enable_ampless_boot);

	pr_info("%s:%d: enable_ampless_boot - %x, is_recovery - %x\n",
		__func__, __LINE__, enable_ampless_boot, vpp_is_recovery);
}

static int syna_vpp_platform_probe(struct platform_device *pdev)
{
	int ret;

	parse_cmdline();

	//Defer probe until dependent soc module/s are probed/initialized
	if (!is_avio_driver_initialized())
		return -EPROBE_DEFER;

	//read enable_ampless_boot from dts file
	vpp_read_config(pdev);

	if (vpp_is_recovery) {
		ret = vpp_clock_config(pdev);
		if (ret) {
			pr_err("VPP: Clock configuration failed\n");
			return ret;
		}
		ret = vpp_clock_config_ext(pdev);
		if (ret) {
			pr_err("VPP: DPI Clock configuration failed\n");
			return ret;
		}
	}

	pr_info("vpp : probe successful, mode: %s\n", vpp_is_recovery ? "RECOVERY" : "NORMAL");
	vpp_initialized = 1;
	return 0;
}

static int syna_vpp_platform_remove(struct platform_device *pdev)
{
	vpp_initialized = 0;
	if (vpp_is_recovery) {
		clk_disable_unprepare(g_vpp_clk);
	}

	return 0;
}

static const struct of_device_id syna_vpp_of_match[] = {
	{ .compatible = "syna,vpp-drv",
	},
	{},
};
MODULE_DEVICE_TABLE(of, syna_vpp_of_match);

static struct platform_driver syna_vpp_platform_driver = {
	.probe = syna_vpp_platform_probe,
	.remove = syna_vpp_platform_remove,
	.driver = {
		.name = "syna-vpp-disp",
		.of_match_table = syna_vpp_of_match,
	},
};
module_platform_driver(syna_vpp_platform_driver);
MODULE_LICENSE("GPL");

EXPORT_SYMBOL(VPP_Clock_Set_Rate_Ext);
EXPORT_SYMBOL(VPP_Clock_Set_Rate);

MODULE_AUTHOR("Synaptics");
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("DRIVER_VPP");
