/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 Benetti Engineering sas
 *
 * Authors:
 *   Giulio Benetti <giulio.benetti@benettiengineering.com>
 */

#include <platform_override.h>
#include <sbi/riscv_io.h>
#include <sbi/sbi_bitops.h>
#include <sbi/sbi_domain.h>
#include <sbi/sbi_ecall_interface.h>
#include <sbi/sbi_system.h>

/*
 * The machine timer has the register layout of a CLINT and is described
 * as such in the devicetree, but it only counts once it is enabled.
 */
#define ESP32S31_MTIMER_CTL		0x10004010
#define ESP32S31_MTIMER_CTL_EN		BIT(0)

#define ESP32S31_LP_SYS_CTRL		0x20700008
#define ESP32S31_LP_SYS_CTRL_SW_RST	BIT(1)

static int esp32s31_system_reset_check(u32 type, u32 reason)
{
	switch (type) {
	case SBI_SRST_RESET_TYPE_COLD_REBOOT:
	case SBI_SRST_RESET_TYPE_WARM_REBOOT:
		return 1;
	default:
		return 0;
	}
}

static void esp32s31_system_reset(u32 type, u32 reason)
{
	writel(readl((void *)ESP32S31_LP_SYS_CTRL) |
	       ESP32S31_LP_SYS_CTRL_SW_RST, (void *)ESP32S31_LP_SYS_CTRL);
}

static struct sbi_system_reset_device esp32s31_reset = {
	.name			= "esp32s31-reset",
	.system_reset_check	= esp32s31_system_reset_check,
	.system_reset		= esp32s31_system_reset,
};

static int esp32s31_early_init(bool cold_boot)
{
	int rc;

	rc = generic_early_init(cold_boot);
	if (rc)
		return rc;

	/* Every hart has its own machine timer, at the same address */
	writel(ESP32S31_MTIMER_CTL_EN, (void *)ESP32S31_MTIMER_CTL);

	if (cold_boot)
		sbi_system_reset_add_device(&esp32s31_reset);

	return 0;
}

static int esp32s31_platform_init(const void *fdt, int nodeoff,
				  const struct fdt_match *match)
{
	generic_platform_ops.early_init = esp32s31_early_init;

	return 0;
}

static const struct fdt_match esp32s31_match[] = {
	{ .compatible = "esp,esp32s31" },
	{ },
};

const struct fdt_driver esp32s31 = {
	.match_table	= esp32s31_match,
	.init		= esp32s31_platform_init,
};
