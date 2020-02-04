/* SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note */
/*
 * Platform IRQ API definition
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */
#ifndef _UAPIPLATFORMIRQ_H
#define _UAPIPLATFORMIRQ_H

#include <linux/types.h>
#include <linux/ioctl.h>

#define PLATFORM_IRQ_API_VERSION	0

struct platform_irq_level_triggered {
	struct eventfd_ctx *trigger;
	struct virqfd *unmask;
	bool is_masked;
	spinlock_t spinlock; // needs to be initialized with spin_lock_init()
	uint32_t irq_num;
};

struct platform_irq_edge_triggered {
	struct eventfd_ctx *trigger;
	uint32_t irq_num;
};

/* ------ IOCTLs for Platform IRQ file descriptor (/dev/platform-irq) ------ */

/**
 *
 * Set masking and unmasking of interrupts.  Caller provides
 * struct platform_irq_set with all fields set.
 *
 */
struct platform_irq_set {
	__u32	argsz;
	__u32	action_flags;
#define PLATFORM_IRQ_SET_LEVEL_TRIGGER_EVENTFD	(1 << 0)
#define PLATFORM_IRQ_SET_LEVEL_UNMASK_EVENTFD	(1 << 1)
#define PLATFORM_IRQ_SET_EDGE_TRIGGER		(1 << 2)
	__u32	irq_number_host;
	__u32	count;
	__u8	eventfd[];
};
#define PLATFORM_DEVICE_SET_IRQS 123321



/* ***************************************************************** */

#endif /* _UAPIPLATFORMIRQ_H */
