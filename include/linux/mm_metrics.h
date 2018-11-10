/* SPDX-License-Identifier: GPL-2.0+ */

#ifndef _LINUX_MM_METRICS_H
#define _LINUX_MM_METRICS_H

#include <linux/timekeeping.h>
#include <linux/sched/clock.h>

/*
 * We squeeze swapout timestamp into swp_offset because we don't
 * want to allocate extra memory for it. Normally we have 50 bits
 * in swp_offset on x86_64 and arm64. So we use 25 bits for the
 * timestamp and the rest for offset. The timestamp is uptime in
 * second, and it won't overflow within one year. The max size of
 * swapfile is 128G, which is more than enough for now. If we have
 * less than 50 bits in swp_offset due to 32-bit swp_entry_t or
 * X86_BUG_L1TF, we don't enable the timestamp.
 */
#define SWP_TIME_BITS	25
#define SWP_OFFSET_BITS	25
#define SWP_TM_OFF_BITS	(SWP_TIME_BITS + SWP_OFFSET_BITS)

struct histogram {
	struct rcu_head rcu;
	unsigned int size;
	u64 __percpu *buckets;
	u64 thresholds[0];
};

enum {
	MM_SWAP_REFAULT,
	MM_SWAP_LATENCY,
	MM_RECLAIM_LATENCY,
	NR_MM_METRICS,
};

extern bool swap_refault_enabled __read_mostly;
extern struct histogram __rcu *mm_metrics_files[NR_MM_METRICS];

#ifdef CONFIG_MM_METRICS

static inline pgoff_t swp_offset(swp_entry_t swap)
{
	return swap_refault_enabled && swp_type(swap) < MAX_SWAPFILES ?
	       _swp_offset(swap) & GENMASK_ULL(SWP_OFFSET_BITS - 1, 0) :
	       _swp_offset(swap);
}

static inline bool swp_entry_same(swp_entry_t s1, swp_entry_t s2)
{
	return swp_type(s1) == swp_type(s2) && swp_offset(s1) == swp_offset(s2);
}

static inline bool swp_page_same(swp_entry_t swap, struct page *page)
{
	swp_entry_t entry = { .val = page_private(page) };

	VM_BUG_ON(!PageSwapCache(page));

	return swp_entry_same(swap, entry);
}

static inline bool swp_radix_same(swp_entry_t swap, void *radix)
{
	return radix_tree_exceptional_entry(radix) &&
	       swp_entry_same(swap, radix_to_swp_entry(radix));
}

#define mm_metrics_enabled(type) rcu_access_pointer(mm_metrics_files[type])

#else /* CONFIG_MM_METRICS */

#define swp_offset(swap) _swp_offset(swap)

#define swp_entry_same(s1, s2)		((s1).val == (s2).val)

#define swp_page_same(swap, page)	((swap).val == page_private(page))

#define swp_radix_same(swap, radix)	(swp_to_radix_entry(swap) == (radix))

#define mm_metrics_enabled(type)	0

#endif /* CONFIG_MM_METRICS */

extern void mm_metrics_record(unsigned int type, u64 val, u64 count);

static inline void mm_metrics_swapout(swp_entry_t *swap)
{
	if (mm_metrics_enabled(MM_SWAP_REFAULT)) {
		u64 start = ktime_get_seconds();

		VM_BUG_ON(swp_type(*swap) >= MAX_SWAPFILES);
		VM_BUG_ON(!swp_offset(*swap));

		swap->val &= ~GENMASK_ULL(SWP_TM_OFF_BITS - 1, SWP_OFFSET_BITS);
		if (start < BIT_ULL(SWP_TIME_BITS))
			swap->val |= start << SWP_OFFSET_BITS;
	}
}

static inline void mm_metrics_swapin(swp_entry_t swap)
{
	if (mm_metrics_enabled(MM_SWAP_REFAULT)) {
		u64 start = _swp_offset(swap) >> SWP_OFFSET_BITS;

		VM_BUG_ON(swp_type(swap) >= MAX_SWAPFILES);
		VM_BUG_ON(!swp_offset(swap));

		if (start)
			mm_metrics_record(MM_SWAP_REFAULT,
					  ktime_get_seconds() - start, 1);
	}
}

static inline u64 mm_metrics_swapin_start(void)
{
	return mm_metrics_enabled(MM_SWAP_LATENCY) ? sched_clock() : 0;
}

static inline void mm_metrics_swapin_end(u64 start)
{
	if (mm_metrics_enabled(MM_SWAP_LATENCY) && start)
		mm_metrics_record(MM_SWAP_LATENCY, sched_clock() - start, 1);
}

static inline u64 mm_metrics_reclaim_start(void)
{
	return mm_metrics_enabled(MM_RECLAIM_LATENCY) ? sched_clock() : 0;
}

static inline void mm_metrics_reclaim_end(u64 start)
{
	if (mm_metrics_enabled(MM_RECLAIM_LATENCY) && start)
		mm_metrics_record(MM_RECLAIM_LATENCY, sched_clock() - start, 1);
}

#endif /* _LINUX_MM_METRICS_H */
