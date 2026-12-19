/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 Benetti Engineering sas
 *
 * Authors:
 *   Giulio Benetti <giulio.benetti@benettiengineering.com>
 */

#include <sbi/riscv_io.h>
#include <sbi/sbi_bitops.h>
#include <sbi/sbi_console.h>
#include <sbi_utils/serial/esp32-uart.h>

/* clang-format off */

#define ESP32_UART_FIFO			0x00
#define ESP32_UART_STATUS		0x1c

#define ESP32_UART_STATUS_RXFIFO_CNT	GENMASK(7, 0)
#define ESP32_UART_STATUS_TXFIFO_CNT	GENMASK(23, 16)

#define ESP32_UART_FIFO_LEN		128

/* clang-format on */

static volatile char *uart_base;

/*
 * The baud rate, the clocks and the pins are the ones of the previous boot
 * stage: nothing but the FIFOs is touched here.
 */
static void esp32_uart_putc(char ch)
{
	while (EXTRACT_FIELD(readl(uart_base + ESP32_UART_STATUS),
			     ESP32_UART_STATUS_TXFIFO_CNT) >=
	       ESP32_UART_FIFO_LEN - 2)
		;

	writel(ch, uart_base + ESP32_UART_FIFO);
}

static int esp32_uart_getc(void)
{
	/* Reading an empty FIFO returns undefined data */
	if (!EXTRACT_FIELD(readl(uart_base + ESP32_UART_STATUS),
			   ESP32_UART_STATUS_RXFIFO_CNT))
		return -1;

	return readl(uart_base + ESP32_UART_FIFO) & 0xff;
}

static struct sbi_console_device esp32_uart_console = {
	.name		= "esp32_uart",
	.console_putc	= esp32_uart_putc,
	.console_getc	= esp32_uart_getc
};

int esp32_uart_init(unsigned long base)
{
	uart_base = (volatile char *)base;
	sbi_console_set_device(&esp32_uart_console);

	return 0;
}
