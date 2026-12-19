/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 Benetti Engineering sas
 *
 * Authors:
 *   Giulio Benetti <giulio.benetti@benettiengineering.com>
 */

#ifndef __IRQCHIP_CLIC_H__
#define __IRQCHIP_CLIC_H__

#include <sbi/sbi_bitops.h>
#include <sbi/sbi_irqchip.h>
#include <sbi/sbi_types.h>

/* Registers of a hart's memory mapped CLIC register bank */
#define CLIC_CFG			0x0000
#define CLIC_INFO			0x0004
#define CLIC_INT_BASE			0x1000
#define CLIC_INT_STRIDE			4
#define CLIC_INT_IP			0
#define CLIC_INT_IE			1
#define CLIC_INT_ATTR			2
#define CLIC_INT_CTL			3

#define CLIC_CFG_MNLBITS		GENMASK(3, 0)
#define CLIC_CFG_NMBITS			GENMASK(5, 4)
#define CLIC_CFG_SNLBITS		GENMASK(19, 16)
#define CLIC_CFG_UNLBITS		GENMASK(27, 24)

#define CLIC_INFO_NUM_INTERRUPT		GENMASK(12, 0)

#define CLIC_INT_ATTR_SHV		BIT(0)
#define CLIC_INT_ATTR_TRIG_EDGE		BIT(1)
#define CLIC_INT_ATTR_TRIG_NEG		BIT(2)
#define CLIC_INT_ATTR_MODE		GENMASK(7, 6)

/* The interrupts below this number are the hart-local ones of CLINT mode */
#define CLIC_NUM_LOCAL_IRQS		16
/* The cause number of an interrupt is 12 bits wide */
#define CLIC_MAX_IRQS			4096

/*
 * Every hart sees its own register bank at the first address, the banks
 * are not laid out one after the other.
 */
#define CLIC_FLAG_SELF_BANK		BIT(0)
/*
 * The machine timer interrupt is a latched edge: its pending bit has to be
 * cleared by software.
 */
#define CLIC_FLAG_MTIMER_EDGE		BIT(1)

struct clic_data {
	/* Private members */
	struct sbi_irqchip_device irqchip;
	/* Public members */
	u32 unique_id;
	unsigned long flags;
	/* Number of interrupts, the hart-local ones included */
	u32 num_irqs;
	/* Size of a hart's register bank */
	unsigned long size;
	/* Machine-level register bank of each hart index, zero if none */
	unsigned long hart_addr[];
};

#define CLIC_DATA_SIZE(__hart_count)	(sizeof(struct clic_data) + \
					 (__hart_count) * sizeof(unsigned long))

int clic_cold_irqchip_init(struct clic_data *clic);

#endif
