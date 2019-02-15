#ifndef _LINUX_LOW_MEM_NOTIFY_H
#define _LINUX_LOW_MEM_NOTIFY_H

#include <linux/jiffies.h>
#include <linux/mm.h>
#include <linux/ratelimit.h>
#include <linux/stddef.h>
#include <linux/swap.h>

extern unsigned low_mem_margin_percent;
extern unsigned long low_mem_minfree;
void low_mem_notify(void);
void low_mem_analyze_swap(unsigned long jiffies_now);
extern const struct file_operations low_mem_notify_fops;
extern bool low_mem_margin_enabled;
extern unsigned int low_mem_ram_vs_swap_weight;
extern struct ratelimit_state low_mem_logging_ratelimit;

/* If nonzero, perform swap rate analysis */
extern unsigned long low_mem_swap_rate_threshold;
/* Wait at least until this time to perform the next swap analysis. */
extern unsigned long low_mem_swap_jiffies;
/* The state of swapping at the last check. */
extern bool low_mem_swap_heavy_pressure;

#ifdef CONFIG_SYSFS
extern void low_mem_threshold_notify(void);
#else
static inline void low_mem_threshold_notify(void) { }
#endif

/*
 * Compute available memory used by files that can be reclaimed quickly.
 */
static inline unsigned long get_available_file_mem(void)
{
	unsigned long file_mem =
			global_page_state(NR_ACTIVE_FILE) +
			global_page_state(NR_INACTIVE_FILE);
	unsigned long dirty_mem = global_page_state(NR_FILE_DIRTY);
	unsigned long min_file_mem = min_filelist_kbytes >> (PAGE_SHIFT - 10);
	unsigned long clean_file_mem = file_mem - dirty_mem;
	/* Conservatively estimate the amount of available_file_mem */
	unsigned long available_file_mem = (clean_file_mem > min_file_mem) ?
			(clean_file_mem - min_file_mem) : 0;
	return available_file_mem;
}

/*
 * Available anonymous memory.
 */
static inline unsigned long get_available_anon_mem(void)
{
	return global_page_state(NR_ACTIVE_ANON) +
		global_page_state(NR_INACTIVE_ANON);
}

/* Compute "available" memory, a number that is loosely based on the amount of
 * memory that either is free, or can be reclaimed quickly.  The number is
 * adjusted up for the presence of free swap space, and down when swapping
 * becomes too heavy.
 */
static inline unsigned long get_available_mem_adj(void)
{
	/* free_pages is completely unallocated; clean file-backed memory
	 * (file_mem - dirty_mem) is easy to reclaim, except for the last
	 * min_filelist_kbytes. totalreserve_pages is the reserve of pages that
	 * are not available to user space.
	 */
	unsigned long raw_free_pages = global_page_state(NR_FREE_PAGES);
	unsigned long free_pages = (raw_free_pages > totalreserve_pages) ?
			raw_free_pages - totalreserve_pages : 0;
	unsigned long easy_pages = free_pages + get_available_file_mem();
	unsigned long swappable_pages = min_t(unsigned long,
			get_nr_swap_pages(), get_available_anon_mem());
	unsigned long max_available_pages;
	/* The contribution of swap is reduced by a factor of
	 * low_mem_ram_vs_swap_weight.
	 */
	unsigned long available_pages = easy_pages
		+ swappable_pages / low_mem_ram_vs_swap_weight;

	if (low_mem_swap_heavy_pressure) {
		/* If swap pressure is high, ensure that available_pages is at
		 * most just below the margin (after taking the MB rounding into
		 * account.
		 */
		const unsigned long mb_in_pages = 1024 * 1024 / PAGE_SIZE;

		max_available_pages = low_mem_minfree - 2 * mb_in_pages;
		available_pages = min(available_pages, max_available_pages);
	}
	return available_pages;
}

/*
 * Returns TRUE if we are in a low memory state.
 */
static inline bool is_low_mem_situation(void)
{
	static bool was_low_mem;	/* = false, as per style guide */
	bool is_low_mem;
	unsigned long available_mem;

	if (!low_mem_margin_enabled)
		return false;

	/* Periodically check if sustained swap rates are too high.  This has a
	 * side effect on the available memory computation in
	 * get_available_mem_adj().  The side effect is updated at the next call
	 * to low_mem_analyze_swap().
	 */
	if (low_mem_swap_rate_threshold &&
	    time_after(jiffies, low_mem_swap_jiffies))
		low_mem_analyze_swap(jiffies);
	available_mem = get_available_mem_adj();
	/* For backwards compatibility with the older margin interface, trigger
	 * the /dev/chromeos-low_mem device when we are below the lowest
	 * threshold.
	 */
	is_low_mem = available_mem < low_mem_minfree;

	if (unlikely(is_low_mem && !was_low_mem) &&
	    __ratelimit(&low_mem_logging_ratelimit)) {
		pr_info("entering low_mem (avail RAM = %lu kB, avail swap %lu kB, avail file %lu kB, anon mem: %lu kB)\n",
			available_mem * PAGE_SIZE / 1024,
			get_nr_swap_pages() * PAGE_SIZE / 1024,
			get_available_file_mem() * PAGE_SIZE / 1024,
			get_available_anon_mem() * PAGE_SIZE / 1024);
	}
	was_low_mem = is_low_mem;

	if (is_low_mem)
		low_mem_notify();

	return is_low_mem;
}
#else
static inline bool low_mem_check(void) { return false; }
#endif
