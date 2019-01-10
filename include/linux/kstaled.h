/* SPDX-License-Identifier: GPL-2.0+ */

#ifndef _LINUX_KSTALED_H
#define _LINUX_KSTALED_H

#ifdef CONFIG_KSTALED
#include <generated/bounds.h>

#define kstaled_node(p)		container_of(p, struct pglist_data, kstaled)

enum kstaled_action {
	KSTALED_DROP,
	KSTALED_SWAP,
	KSTALED_WRITEBACK,
	/* above are reclaimable */
	KSTALED_RECLAIM,
	/* below are not reclaimable */
	KSTALED_KEEP,
	KSTALED_UNEVICT,
};

struct kstaled_struct {
	bool ptl_held;
	spinlock_t *ptl;
	struct list_head pmdp_list;
	spinlock_t pmdp_list_lock;
	unsigned long ticks;
	unsigned long reclaim_tick;
	unsigned long reclaimed;
	struct list_head reclaim_list[KSTALED_RECLAIM];
	int reclaim_list_size[KSTALED_RECLAIM];
	int isolated[MAX_NR_ZONES];
	int unevicted[MAX_NR_ZONES];
	struct page *page;
};

bool kstaled_is_enabled(void);
bool kstaled_put_ptep(struct page *page);
bool kstaled_put_pmdp(struct page *page);
void kstaled_init_ptep(pmd_t *pmd, struct page *page);
void kstaled_init_pmdp(struct mm_struct *mm, pmd_t *pmd);
#else
struct kstaled_struct {
};

static inline bool kstaled_is_enabled(void)
{
	return false;
}

static inline bool kstaled_put_ptep(struct page *page)
{
	return false;
}

static inline bool kstaled_put_pmdp(struct page *page)
{
	return false;
}

static inline void kstaled_init_ptep(pmd_t *pmd, struct page *page)
{
}

static inline void kstaled_init_pmdp(struct mm_struct *mm, pmd_t *pmd)
{
}
#endif
#endif /* _LINUX_KSTALED_H */
