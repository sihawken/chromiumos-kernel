// SPDX-License-Identifier: GPL-2.0-only
/*
 * Debug IPI support
 *
 * Copyright (C) 2020 Linaro Limited
 * Author: Sumit Garg <sumit.garg@linaro.org>
 */

#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/kgdb.h>
#include <linux/nmi.h>
#include <linux/smp.h>

#include "ipi_debug.h"

static struct irq_desc *ipi_debug_desc __read_mostly;
static int ipi_debug_id __read_mostly;
static bool is_nmi;

void arm64_debug_ipi(cpumask_t *mask)
{
	if (WARN_ON_ONCE(!ipi_debug_desc))
		return;

	__ipi_send_mask(ipi_debug_desc, mask);
}

void arch_trigger_cpumask_backtrace(const cpumask_t *mask, bool exclude_self)
{
	/*
	 * NOTE: though nmi_trigger_cpumask_backtrace has "nmi_" in the name,
	 * nothing about it truly needs to be backed by an NMI, it's just that
	 * it's _allowed_ to be called from an NMI. If set_smp_debug_ipi()
	 * failed to get an NMI (or pseudo-NMI) this will just be backed by a
	 * regular IPI.
	 */
	nmi_trigger_cpumask_backtrace(mask, exclude_self, arm64_debug_ipi);
}

static irqreturn_t ipi_debug_handler(int irq, void *data)
{
	irqreturn_t ret = IRQ_NONE;
	unsigned int cpu = smp_processor_id();

	/*
	 * NOTE: Just like in arch_trigger_cpumask_backtrace(), we're calling
	 * a function with "nmi_" in the name but it works fine even if we
	 * are using a regulaor IPI.
	 */
	if (nmi_cpu_backtrace(get_irq_regs()))
		ret = IRQ_HANDLED;

	if (!kgdb_nmicallback(cpu, get_irq_regs()))
		ret = IRQ_HANDLED;

	return ret;
}

void debug_ipi_setup(void)
{
	if (!ipi_debug_desc)
		return;

	if (is_nmi) {
		if (!prepare_percpu_nmi(ipi_debug_id))
			enable_percpu_nmi(ipi_debug_id, IRQ_TYPE_NONE);
	} else {
		enable_percpu_irq(ipi_debug_id, IRQ_TYPE_NONE);
	}
}

void debug_ipi_teardown(void)
{
	if (!ipi_debug_desc)
		return;

	if (is_nmi) {
		disable_percpu_nmi(ipi_debug_id);
		teardown_percpu_nmi(ipi_debug_id);
	} else {
		disable_percpu_irq(ipi_debug_id);
	}
}

void __init set_smp_debug_ipi(int ipi)
{
	int err;

	if (!request_percpu_nmi(ipi, ipi_debug_handler, "IPI", &cpu_number)) {
		is_nmi = true;
	} else {
		err = request_percpu_irq(ipi, ipi_debug_handler, "IPI", &cpu_number);
		if (WARN_ON(err))
			return;

		irq_set_status_flags(ipi, IRQ_HIDDEN);
	}

	ipi_debug_desc = irq_to_desc(ipi);
	ipi_debug_id = ipi;
}
