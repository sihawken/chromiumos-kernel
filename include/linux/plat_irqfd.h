/*
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */
#ifndef PLAT_IRQFD_H
#define PLAT_IRQFD_H

struct plat_irq_forward_irqfd {
	struct eventfd_ctx	*eventfd;
	int			(*handler)(void *, void *);
	void			*data;
	wait_queue_entry_t	wait;
	poll_table		pt;
	struct work_struct	shutdown;
	struct plat_irq_forward_irqfd		**pirqfd;
};

int plat_irq_forward_irqfd_enable(int (*handler)(void *, void *), void *data, struct plat_irq_forward_irqfd **pirqfd, int fd);
#endif /* PLAT_IRQFD_H */
