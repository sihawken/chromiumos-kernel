/*
 * API definition for Platform IRQ Forwarding to KVM guests
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */
#ifndef _UAPIPLATIRQFORWARD_H
#define _UAPIPLATIRQFORWARD_H

#include <linux/ioctl.h>

#define PLAT_IRQ_FORWARD_API_VERSION	0

#define PLAT_IRQ_FORWARD_TYPE       (';')
#define PLAT_IRQ_FORWARD_BASE       100

struct plat_irq_forward_edge_triggered {
	struct eventfd_ctx *trigger;
	uint32_t irq_num;
	struct list_head list;
};

struct plat_irq_forward_level_triggered {
	struct eventfd_ctx *trigger;
	struct plat_irq_forward_irqfd *unmask;
	bool is_masked;
	spinlock_t spinlock;
	uint32_t irq_num;
	struct list_head list;
};

/**
 *
 * Set masking and unmasking of interrupts.  Caller provides
 * struct plat_irq_forward_set with all fields set.
 *
 */
struct plat_irq_forward_set {
	__u32	argsz;
	__u32	action_flags;
#define PLAT_IRQ_FORWARD_SET_LEVEL_TRIGGER_EVENTFD	(1 << 0)
#define PLAT_IRQ_FORWARD_SET_LEVEL_UNMASK_EVENTFD	(1 << 1)
#define PLAT_IRQ_FORWARD_SET_EDGE_TRIGGER		(1 << 2)
	__u32	irq_number_host;
	__u32	count;
	__u8	eventfd[];
};

/* ---- IOCTLs for Platform IRQ Forwarding fd (/dev/plat-irq-forward) ---- */
#define PLAT_IRQ_FORWARD_SET _IO(PLAT_IRQ_FORWARD_TYPE, PLAT_IRQ_FORWARD_BASE + 0)

/* *********************************************************************** */

#endif /* _UAPIPLATIRQFORWARD_H */
