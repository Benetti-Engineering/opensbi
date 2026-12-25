/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 Giulio Benetti <giulio.benetti@benettiengineering.com>
 */

#include <sbi/riscv_io.h>
#include <sbi/sbi_bitops.h>
#include <sbi/sbi_error.h>
#include <sbi/sbi_system.h>
#include <sbi_utils/fdt/fdt_driver.h>
#include <sbi_utils/fdt/fdt_helper.h>

#define GLB_SWRST_CFG2			0x548
#define GLB_CTRL_PWRON_RST		BIT(0)

/* The clock source of the MCU domain is selected in the always-on domain */
#define HBN_OFFSET			0xf000
#define HBN_GLB				0x30
#define HBN_ROOT_CLK_SEL_PLL		BIT(1)
#define HBN_ROOT_CLK_SEL_XTAL		BIT(0)

static volatile char *glb_base;

static int bl808_system_reset_check(u32 type, u32 reason)
{
	switch (type) {
	case SBI_SRST_RESET_TYPE_COLD_REBOOT:
	case SBI_SRST_RESET_TYPE_WARM_REBOOT:
		return 1;
	}

	return 0;
}

static void bl808_system_reset(u32 type, u32 reason)
{
	volatile char *hbn_glb = glb_base + HBN_OFFSET + HBN_GLB;
	volatile char *swrst = glb_base + GLB_SWRST_CFG2;

	/* The boot ROM expects to start from the internal RC oscillator */
	writel(readl(hbn_glb) & ~HBN_ROOT_CLK_SEL_XTAL, hbn_glb);
	writel(readl(hbn_glb) & ~HBN_ROOT_CLK_SEL_PLL, hbn_glb);

	/* The reset is triggered by the rising edge */
	writel(readl(swrst) & ~GLB_CTRL_PWRON_RST, swrst);
	writel(readl(swrst) | GLB_CTRL_PWRON_RST, swrst);
}

static struct sbi_system_reset_device bl808_reset = {
	.name = "bl808-reset",
	.system_reset_check = bl808_system_reset_check,
	.system_reset = bl808_system_reset,
};

static int bl808_reset_init(const void *fdt, int nodeoff,
			    const struct fdt_match *match)
{
	uint64_t reg_addr;
	int rc;

	rc = fdt_get_node_addr_size(fdt, nodeoff, 0, &reg_addr, NULL);
	if (rc < 0 || !reg_addr)
		return SBI_ENODEV;

	glb_base = (volatile char *)(unsigned long)reg_addr;

	sbi_system_reset_add_device(&bl808_reset);

	return 0;
}

static const struct fdt_match bl808_reset_match[] = {
	{ .compatible = "bflb,bl808-glb" },
	{ },
};

const struct fdt_driver fdt_reset_bl808 = {
	.match_table = bl808_reset_match,
	.init = bl808_reset_init,
};
