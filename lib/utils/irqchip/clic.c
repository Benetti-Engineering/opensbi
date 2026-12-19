/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 Benetti Engineering sas
 *
 * Authors:
 *   Giulio Benetti <giulio.benetti@benettiengineering.com>
 */

#include <sbi/riscv_asm.h>
#include <sbi/riscv_encoding.h>
#include <sbi/riscv_io.h>
#include <sbi/sbi_bitops.h>
#include <sbi/sbi_console.h>
#include <sbi/sbi_domain.h>
#include <sbi/sbi_error.h>
#include <sbi/sbi_hart.h>
#include <sbi/sbi_hartmask.h>
#include <sbi/sbi_irqchip.h>
#include <sbi/sbi_scratch.h>
#include <sbi_utils/irqchip/clic.h>

/*
 * A hart has a single CLIC and it replaces the xie/xip CSRs for all the
 * interrupts of the hart, hence only one instance makes sense.
 */
static struct clic_data *clic_dev;

static inline void *clic_this_hart_base(void)
{
	if (!clic_dev)
		return NULL;

	return (void *)clic_dev->hart_addr[current_hartindex()];
}

static inline void *clic_int_reg(void *base, u32 irq, u32 reg)
{
	return base + CLIC_INT_BASE + irq * CLIC_INT_STRIDE + reg;
}

static void clic_local_write(u32 irq, u32 reg, u8 val)
{
	void *base = clic_this_hart_base();

	if (!base || irq >= clic_dev->num_irqs)
		return;

	writeb(val, clic_int_reg(base, irq, reg));
}

/*
 * The local interrupt operations are shared by all the harts but a hart
 * only is in CLIC mode once clic_warm_irqchip_init() ran on it, and some
 * harts might not have a CLIC at all.
 */
static void clic_local_enable(u32 irq)
{
	if (sbi_hart_clic_mode())
		clic_local_write(irq, CLIC_INT_IE, 1);
	else
		csr_set(CSR_MIE, BIT(irq));
}

static void clic_local_disable(u32 irq)
{
	if (sbi_hart_clic_mode()) {
		clic_local_write(irq, CLIC_INT_IE, 0);
		/*
		 * The machine timer interrupt is disabled once it is taken
		 * and until the next event is programmed: this is where a
		 * latched one is acknowledged.
		 */
		if (irq == IRQ_M_TIMER &&
		    (clic_dev->flags & CLIC_FLAG_MTIMER_EDGE))
			clic_local_write(irq, CLIC_INT_IP, 0);
	} else
		csr_clear(CSR_MIE, BIT(irq));
}

static void clic_local_set_pending(u32 irq)
{
	if (sbi_hart_clic_mode())
		clic_local_write(irq, CLIC_INT_IP, 1);
	else
		csr_set(CSR_MIP, BIT(irq));
}

static void clic_local_clear_pending(u32 irq)
{
	if (sbi_hart_clic_mode())
		clic_local_write(irq, CLIC_INT_IP, 0);
	else
		csr_clear(CSR_MIP, BIT(irq));
}

static const struct sbi_irqchip_local_ops clic_local_ops = {
	.enable		= clic_local_enable,
	.disable	= clic_local_disable,
	.set_pending	= clic_local_set_pending,
	.clear_pending	= clic_local_clear_pending,
};

/* Interrupts which are taken by the supervisor when there is one */
static bool clic_irq_is_supervisor(u32 irq)
{
	switch (irq) {
	case IRQ_S_SOFT:
	case IRQ_S_TIMER:
	case IRQ_S_EXT:
		return true;
	default:
		return irq >= CLIC_NUM_LOCAL_IRQS;
	}
}

static int clic_set_mode(void)
{
	unsigned long tvec = csr_read(CSR_MTVEC);

	tvec &= ~MTVEC_CLIC_MODE_MASK;
	csr_write(CSR_MTVEC, tvec | MTVEC_MODE_CLIC);
	if ((csr_read(CSR_MTVEC) & MTVEC_CLIC_MODE_MASK) != MTVEC_MODE_CLIC) {
		/* Stay in CLINT mode with the trap handler we came with */
		csr_write(CSR_MTVEC, tvec);
		return SBI_ENOTSUPP;
	}

	return 0;
}

static int clic_set_config(void *base, bool smode)
{
	u32 cfg, nmbits;

	/*
	 * Do not assign any clicintctl bit to the interrupt level: all the
	 * interrupts of a privilege mode then share the highest level and
	 * never preempt each other, clicintctl only orders the interrupts
	 * which are pending at the same time.
	 */
	cfg = readl(base + CLIC_CFG);
	cfg &= ~(CLIC_CFG_MNLBITS | CLIC_CFG_SNLBITS | CLIC_CFG_UNLBITS |
		 CLIC_CFG_NMBITS);
	if (!smode) {
		writel(cfg, base + CLIC_CFG);
		return 0;
	}

	/*
	 * The privilege mode of an interrupt is encoded in one or two
	 * clicintattr bits depending on the modes the CLIC knows about.
	 * S-mode is 01 or 0x and M-mode is 11 or 1x, so the same values
	 * can be used with both.
	 */
	for (nmbits = 2; nmbits; nmbits--) {
		writel(INSERT_FIELD(cfg, CLIC_CFG_NMBITS, nmbits),
		       base + CLIC_CFG);
		if (EXTRACT_FIELD(readl(base + CLIC_CFG),
				  CLIC_CFG_NMBITS) == nmbits)
			return 0;
	}

	return SBI_ENOTSUPP;
}

static int clic_warm_irqchip_init(struct sbi_irqchip_device *dev)
{
	bool smode = misa_extension('S');
	void *base = clic_this_hart_base();
	u8 attr;
	u32 i;
	int rc;

	if (!base)
		return 0;

	rc = clic_set_mode();
	if (rc) {
		sbi_printf("%s: hart%d cannot enter CLIC mode\n", __func__,
			   current_hartid());
		return rc;
	}

	rc = clic_set_config(base, smode);
	if (rc) {
		sbi_printf("%s: hart%d has no S-mode interrupts\n", __func__,
			   current_hartid());
		return rc;
	}

	/* A non-zero threshold masks the interrupts up to that level */
	csr_write(CSR_MINTTHRESH, 0);
	if (smode)
		csr_write(CSR_SINTTHRESH, 0);

	/*
	 * Start from a known state with everything disabled. The supervisor
	 * can only use the interrupts given to it here: the others are not
	 * visible in its view of the registers. The supervisor software and
	 * timer interrupts have no hardware source, they are edge-triggered
	 * so that their pending bit is under software control.
	 */
	for (i = 0; i < clic_dev->num_irqs; i++) {
		if (smode && clic_irq_is_supervisor(i))
			attr = INSERT_FIELD(0, CLIC_INT_ATTR_MODE, PRV_S);
		else
			attr = INSERT_FIELD(0, CLIC_INT_ATTR_MODE, PRV_M);
		if (i == IRQ_S_SOFT || i == IRQ_S_TIMER)
			attr |= CLIC_INT_ATTR_TRIG_EDGE;
		if (i == IRQ_M_TIMER &&
		    (clic_dev->flags & CLIC_FLAG_MTIMER_EDGE))
			attr |= CLIC_INT_ATTR_TRIG_EDGE;

		writeb(0, clic_int_reg(base, i, CLIC_INT_IE));
		writeb(attr, clic_int_reg(base, i, CLIC_INT_ATTR));
		writeb(0xff, clic_int_reg(base, i, CLIC_INT_CTL));
		writeb(0, clic_int_reg(base, i, CLIC_INT_IP));
	}

	return 0;
}

int clic_cold_irqchip_init(struct clic_data *clic)
{
	unsigned long addr;
	u32 j;
	int rc;

	if (!clic || !clic->size)
		return SBI_EINVAL;
	if (clic->num_irqs < CLIC_NUM_LOCAL_IRQS ||
	    clic->num_irqs > CLIC_MAX_IRQS)
		return SBI_EINVAL;
	if (clic_dev)
		return SBI_EALREADY;

	sbi_for_each_hartindex(i) {
		addr = clic->hart_addr[i];
		if (!addr)
			continue;
		sbi_hartmask_set_hartindex(i, &clic->irqchip.target_harts);

		/* The harts might all use the same address for their bank */
		for (j = 0; j < i; j++) {
			if (clic->hart_addr[j] == addr)
				break;
		}
		if (j < i)
			continue;

		rc = sbi_domain_root_add_memrange(addr, clic->size, clic->size,
						  SBI_DOMAIN_MEMREGION_MMIO |
						  SBI_DOMAIN_MEMREGION_M_READABLE |
						  SBI_DOMAIN_MEMREGION_M_WRITABLE);
		if (rc)
			return rc;
	}

	clic->irqchip.id = clic->unique_id;
	clic->irqchip.caps = SBI_IRQCHIP_CAPS_WIRED;
	clic->irqchip.num_hwirq = clic->num_irqs;
	clic->irqchip.warm_init = clic_warm_irqchip_init;
	rc = sbi_irqchip_add_device(&clic->irqchip);
	if (rc)
		return rc;

	clic_dev = clic;
	return sbi_irqchip_set_local_ops(&clic_local_ops);
}
