/*
 * Platform IRQ API definition
 *
 * Copyright (C) 2012 Red Hat, Inc.  All rights reserved.
 *     Author: Alex Williamson <alex.williamson@redhat.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */
#ifndef VFIO_H
#define VFIO_H


//#include <linux/iommu.h>
#include <linux/mm.h>
#include <linux/workqueue.h>
#include <linux/poll.h>
#include <uapi/linux/vfio.h>

long platform_irq_ioctl(void *device_data, unsigned long arg);

/*
 * IRQfd - generic
 */
/*
struct virqfd {
	void			*opaque;
	struct eventfd_ctx	*eventfd;
	int			(*handler)(void *, void *);
	void			(*thread)(void *, void *);
	void			*data;
	struct work_struct	inject;
	wait_queue_entry_t		wait;
	poll_table		pt;
	struct work_struct	shutdown;
	struct virqfd		**pvirqfd;
};
*/

/*
extern int platform_irq_virqfd_enable(void *opaque,
			      int (*handler)(void *, void *),
			      void (*thread)(void *, void *),
			      void *data, struct virqfd **pvirqfd, int fd);
extern int platform_irq_virqfd_enable_nodev(int (*handler)(void *, void *),
				    void (*thread)(void *, void *),
				    void *data, struct virqfd **pvirqfd, int fd);
extern void platform_irq_virqfd_disable(struct virqfd **pvirqfd);
*/

#endif /* VFIO_H */
