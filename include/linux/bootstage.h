#ifndef __BOOTSTAGE_H
#define __BOOTSTAGE_H
#include "mach/bootstage.h"

enum bootstage_id {
	BOOTSTAGE_START,
	THREAD1_DONE,
	POST_SETUP_ARCH,
	PRE_REST_INIT,
	POST_INIT_TMPFS,
	PRE_INITCALLS,
	KTHREADD_INIT,
	INIT_SMP,
	POST_BASIC_SETUP,
	PRE_INIT_POST,
	POST_INIT_POST,
	BOOTSTAGE_COUNT
};
unsigned long timer_get_us(void);
#ifdef CONFIG_BOOTSTAGE
unsigned long bootstage_mark(enum bootstage_id id, const char *name);
#else
static inline unsigned long bootstage_mark(enum bootstage_id id,
		const char *name)
{
	return 0;
}
#endif
/* TODO define empty timer_get_us for non-tegra2 platform. */

struct bootstage_record;

#endif
