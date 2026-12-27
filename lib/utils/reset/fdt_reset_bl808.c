/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 Giulio Benetti <giulio.benetti@benettiengineering.com>
 */

#include <sbi/riscv_asm.h>
#include <sbi/riscv_io.h>
#include <sbi/sbi_bitops.h>
#include <sbi/sbi_error.h>
#include <sbi/sbi_system.h>
#include <sbi_utils/fdt/fdt_driver.h>
#include <sbi_utils/fdt/fdt_helper.h>

#define GLB_SWRST_CFG2			0x548
#define GLB_CTRL_PWRON_RST		BIT(0)

/* The always-on domain, that also selects the clock of the MCU domain */
#define HBN_OFFSET			0xf000
#define HBN_CTL				0x00
#define HBN_CTL_PWR_ON_OPTION		BIT(25)
#define HBN_CTL_PWRDN_HBN_CORE		BIT(9)
#define HBN_CTL_MODE			BIT(7)
#define HBN_IRQ_MODE			0x14
#define HBN_IRQ_MODE_PIN_WAKEUP_EN	BIT(27)
#define HBN_IRQ_MODE_ACOMP_EN		(0xfU << 20)
#define HBN_IRQ_MODE_BOR_EN		BIT(18)
#define HBN_IRQ_MODE_PIN_WAKEUP_MASK	(0x1ffU << 4)
#define HBN_IRQ_CLR			0x1c
#define HBN_GLB				0x30
#define HBN_ROOT_CLK_SEL_PLL		BIT(1)
#define HBN_ROOT_CLK_SEL_XTAL		BIT(0)
#define HBN_SRAM			0x34
#define HBN_SRAM_RETRAM_SLP		BIT(7)
#define HBN_SRAM_RETRAM_RET		BIT(6)

static volatile char *glb_base;

static int bl808_system_reset_check(u32 type, u32 reason)
{
	switch (type) {
	case SBI_SRST_RESET_TYPE_SHUTDOWN:
	case SBI_SRST_RESET_TYPE_COLD_REBOOT:
	case SBI_SRST_RESET_TYPE_WARM_REBOOT:
		return 1;
	}

	return 0;
}

/*
 * There is no way to remove the power, so hibernate with only the always-on
 * domain supplied. The alarm of the RTC is left as the only wake-up source,
 * and a wake-up is a cold boot.
 */
static void bl808_system_shutdown(void)
{
	volatile char *hbn = glb_base + HBN_OFFSET;
	u32 val;

	val = readl(hbn + HBN_IRQ_MODE);
	val &= ~(HBN_IRQ_MODE_PIN_WAKEUP_EN | HBN_IRQ_MODE_ACOMP_EN |
		 HBN_IRQ_MODE_BOR_EN);
	writel(val | HBN_IRQ_MODE_PIN_WAKEUP_MASK, hbn + HBN_IRQ_MODE);

	/* An event that is already pending would wake up at once */
	writel(~0U, hbn + HBN_IRQ_CLR);
	writel(0, hbn + HBN_IRQ_CLR);

	/* Keep the retention RAM, that is used together with the RTC */
	val = readl(hbn + HBN_SRAM) & ~HBN_SRAM_RETRAM_SLP;
	writel(val | HBN_SRAM_RETRAM_RET, hbn + HBN_SRAM);

	val = readl(hbn + HBN_CTL);
	val &= ~(HBN_CTL_PWR_ON_OPTION | HBN_CTL_PWRDN_HBN_CORE);
	writel(val, hbn + HBN_CTL);
	writel(val | HBN_CTL_MODE, hbn + HBN_CTL);

	while (1)
		wfi();
}

static void bl808_system_reset(u32 type, u32 reason)
{
	volatile char *hbn_glb = glb_base + HBN_OFFSET + HBN_GLB;
	volatile char *swrst = glb_base + GLB_SWRST_CFG2;

	/* The boot ROM expects to start from the internal RC oscillator */
	writel(readl(hbn_glb) & ~HBN_ROOT_CLK_SEL_XTAL, hbn_glb);
	writel(readl(hbn_glb) & ~HBN_ROOT_CLK_SEL_PLL, hbn_glb);

	if (type == SBI_SRST_RESET_TYPE_SHUTDOWN)
		bl808_system_shutdown();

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
