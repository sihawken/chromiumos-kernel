/* SPDX-License-Identifier: GPL-2.0+ */

#ifndef _LINUX_KSTALED_H
#define _LINUX_KSTALED_H

#include <linux/mm_types.h>

struct page_vma_mapped_walk;
struct zone;

#ifdef CONFIG_KSTALED

/*
 * Age ranges from zero to KSTALED_MAX_AGE. Zero means it's never set
 * (e.g., a page never used). A cyclic value between one and the max
 * points to a bucket on the ring below. Age is set when page is added
 * to the ring, updated when accessed, and cleared when deleted from
 * the ring.
 *
 * After the age of a page is updated, the page is moved into a new
 * bucket by reclaim when it scans the ring. The head of the ring is
 * the age of the hottest pages; the tail is the age of the coldest
 * pages. If the ring isn't in use, then the head is zero; and the
 * tail must be zero too in this case.
 *
 * The ring shares the same data structure (i.e., doubly linked list)
 * with inactive LRU list (kstaled doesn't use active LRU list). The
 * head is incremented after each PMD walk adds a bucket to the ring.
 * The tail is incremented after reclaim removes a bucket from the
 * ring.
 *
 * Pages that are added or accessed after the second to the last PMD
 * walk are hot, and the rest are cold. This means cold pages are
 * guaranteed to be at least one scan interval old.
 */
#define KSTALED_AGE_WIDTH	4
#define KSTALED_LRU_TYPES	2
#define KSTALED_MAX_AGE		GENMASK(KSTALED_AGE_WIDTH - 1, 0)
#define KSTALED_AGE_MASK	(KSTALED_MAX_AGE << KSTALED_AGE_PGOFF)

struct kstaled_struct {
	/* pmd page list protected by spin lock */
	struct list_head pmdp_list;
	spinlock_t pmdp_list_lock;
	/* pages scanned: slab pressure numerator */
	atomic_long_t scanned;
	/* hot pages detected by pmd and rmap walks */
	atomic_long_t hot;
	/* cold pages = total lru pages - hot pages */
	atomic_long_t cold;
	/* wait queue for cold pages when depleted */
	wait_queue_head_t throttled;
	/* ring of buckets for pages of cyclic ages */
	struct page ring[KSTALED_LRU_TYPES][KSTALED_MAX_AGE];
	unsigned tail[KSTALED_LRU_TYPES];
	unsigned head;
	/* true if reclaim has tried to use the ring */
	bool peeked;
};

bool kstaled_is_enabled(void);
bool kstaled_put_ptep(struct page *page);
bool kstaled_put_pmdp(struct page *page);
void kstaled_init_ptep(pmd_t *pmd, struct page *page);
void kstaled_init_pmdp(struct mm_struct *mm, pmd_t *pmd);
unsigned kstaled_get_age(struct page *page);
void kstaled_set_age(struct page *page);
void kstaled_clear_age(struct page *page);
void kstaled_update_age(struct page *page);
void kstaled_direct_aging(struct page_vma_mapped_walk *pvmw);
void kstaled_enable_throttle(void);
void kstaled_disable_throttle(void);
bool kstaled_throttle_alloc(struct zone *zone, int order, gfp_t gfp_mask);
bool kstaled_direct_reclaim(struct zone *zone, int order, gfp_t gfp_mask);

#else /* CONFIG_KSTALED */

#define KSTALED_AGE_WIDTH	0
#define KSTALED_AGE_MASK	0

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

static inline unsigned kstaled_get_age(struct page *page)
{
	return 0;
}

static inline void kstaled_set_age(struct page *page)
{
}

static inline void kstaled_clear_age(struct page *page)
{
}

static inline void kstaled_update_age(struct page *page)
{
}

static inline void kstaled_direct_aging(struct page_vma_mapped_walk *pvmw)
{
}

static inline void kstaled_enable_throttle(void)
{
}

static inline void kstaled_disable_throttle(void)
{
}

static inline bool kstaled_throttle_alloc(struct zone *zone, int order,
					  gfp_t gfp_mask)
{
	return true;
}

static inline bool kstaled_direct_reclaim(struct zone *zone, int order,
					  gfp_t gfp_mask)
{
	return false;
}

#endif /* CONFIG_KSTALED */
#endif /* _LINUX_KSTALED_H */
