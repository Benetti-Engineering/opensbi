/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 Benetti Engineering sas
 *
 * Authors:
 *   Giulio Benetti <giulio.benetti@benettiengineering.com>
 */

#include <libfdt.h>
#include <sbi/riscv_encoding.h>
#include <sbi/sbi_error.h>
#include <sbi/sbi_heap.h>
#include <sbi/sbi_scratch.h>
#include <sbi_utils/fdt/fdt_cpu.h>
#include <sbi_utils/fdt/fdt_helper.h>
#include <sbi_utils/irqchip/clic.h>
#include <sbi_utils/irqchip/fdt_irqchip.h>

static int irqchip_clic_parse_banks(const void *fdt, int nodeoff,
				    struct clic_data *clic, bool *mlevel)
{
	u32 phandle, hwirq, hartindex;
	uint64_t addr, size;
	const fdt32_t *val;
	int i, count, rc;

	/*
	 * A CLIC node describes the register banks of one privilege level
	 * and lists the external interrupt of that level of each hart, in
	 * the order of the banks. Only the machine-level node is for us.
	 */
	val = fdt_getprop(fdt, nodeoff, "interrupts-extended", &count);
	if (!val || count < 2 * sizeof(fdt32_t))
		return SBI_EINVAL;
	count = count / sizeof(fdt32_t);

	for (i = 0; i < count / 2; i++) {
		phandle = fdt32_to_cpu(val[2 * i]);
		hwirq = fdt32_to_cpu(val[2 * i + 1]);
		if (hwirq != IRQ_M_EXT)
			continue;
		*mlevel = true;

		hartindex = fdt_cpu_intc_phandle_to_hartindex(phandle);
		if (!sbi_hartindex_valid(hartindex))
			continue;

		rc = fdt_get_node_addr_size(fdt, nodeoff,
					    (clic->flags & CLIC_FLAG_SELF_BANK) ?
					    0 : i, &addr, &size);
		if (rc < 0 || !addr || !size)
			return SBI_ENODEV;

		clic->hart_addr[hartindex] = addr;
		clic->size = size;
	}

	return 0;
}

static int irqchip_clic_cold_init(const void *fdt, int nodeoff,
				  const struct fdt_match *match)
{
	struct clic_data *clic;
	bool mlevel = false;
	const fdt32_t *val;
	int rc, len;

	clic = sbi_zalloc(CLIC_DATA_SIZE(sbi_hart_count()));
	if (!clic)
		return SBI_ENOMEM;

	clic->unique_id = nodeoff;
	clic->flags = (unsigned long)match->data;

	rc = irqchip_clic_parse_banks(fdt, nodeoff, clic, &mlevel);
	if (rc || !mlevel)
		goto fail_free_data;

	val = fdt_getprop(fdt, nodeoff, "riscv,num-sources", &len);
	if (!val || len < sizeof(fdt32_t)) {
		rc = SBI_EINVAL;
		goto fail_free_data;
	}
	clic->num_irqs = fdt32_to_cpu(*val);

	rc = clic_cold_irqchip_init(clic);
	if (rc)
		goto fail_free_data;

	return 0;

fail_free_data:
	sbi_free(clic);
	return rc;
}

static const struct fdt_match irqchip_clic_match[] = {
	{ .compatible = "esp,esp32s31-clic",
	  .data = (void *)(CLIC_FLAG_SELF_BANK | CLIC_FLAG_MTIMER_EDGE) },
	{ .compatible = "riscv,clic" },
	{ /* sentinel */ }
};

const struct fdt_driver fdt_irqchip_clic = {
	.match_table = irqchip_clic_match,
	.init = irqchip_clic_cold_init,
};
