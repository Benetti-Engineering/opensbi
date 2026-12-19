/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 Benetti Engineering sas
 *
 * Authors:
 *   Giulio Benetti <giulio.benetti@benettiengineering.com>
 */

#include <sbi/sbi_error.h>
#include <sbi_utils/fdt/fdt_helper.h>
#include <sbi_utils/serial/esp32-uart.h>
#include <sbi_utils/serial/fdt_serial.h>

static int serial_esp32_init(const void *fdt, int nodeoff,
			     const struct fdt_match *match)
{
	uint64_t reg_addr, reg_size;
	int rc;

	if (nodeoff < 0 || !fdt)
		return SBI_ENODEV;

	rc = fdt_get_node_addr_size(fdt, nodeoff, 0, &reg_addr, &reg_size);
	if (rc < 0 || !reg_addr || !reg_size)
		return SBI_ENODEV;

	return esp32_uart_init(reg_addr);
}

static const struct fdt_match serial_esp32_match[] = {
	{ .compatible = "esp,esp32s31-uart" },
	{ },
};

const struct fdt_driver fdt_serial_esp32 = {
	.match_table = serial_esp32_match,
	.init = serial_esp32_init
};
