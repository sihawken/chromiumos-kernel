// SPDX-License-Identifier: GPL-2.0+

#include <linux/backing-dev.h>
#include <linux/ctype.h>
#include <linux/freezer.h>
#include <linux/hugetlb.h>
#include <linux/kstaled.h>
#include <linux/kthread.h>
#include <linux/mm_inline.h>
#include <linux/mm_types.h>
#include <linux/module.h>
#include <linux/pagemap.h>
#include <linux/sched/task_stack.h>
#include <linux/swap.h>
#include <linux/compaction.h>

#include "internal.h"

/* refcnts from page table owner and kstaled */
#define KSTALED_MAX_REF		2
#define KSTALED_REF_MASK	(((1 << (ilog2(KSTALED_MAX_REF) + 1)) - 1) << \
				 PAGE_TYPE_NEXT)

/* conditional reschedule every min scanned */
#define KSTALED_MIN_SCANNED	512
/* unconditional reschedule every max scanned */
#define KSTALED_MAX_SCANNED	8192

/* worker thread scan period in seconds */
static int kstaled_period __read_mostly;
/* wait queue to monitor scan period change */
static DECLARE_WAIT_QUEUE_HEAD(kstaled_wait);

/* pressure level = available memory * memory scale / total memory */
#define KSTALED_MEM_SCALE	100
/* reclaim intervals in periods at different memory pressure levels */
static int kstaled_intervals[KSTALED_MEM_SCALE] = {
	1, 1, 1, 1, 1, 2, 2, 2, 2, 2,
	3, 3, 3, 3, 4, 4, 5, 5, 6, 6,
	7, 7, 8, 9, 10, 11, 12, 13, 14, 16,
	17, 19, 21, 23, 26, 28, 31, 34, 37, 41,
	45, 50, 55, 60, 66, 73, 80, 88, 97, 107,
};

static inline unsigned kstaled_ref_cnt(struct page *page)
{
	unsigned cnt;

	BUILD_BUG_ON(KSTALED_REF_MASK & PAGE_TYPE_BASE);

	cnt = ~page->page_type >> PAGE_TYPE_NEXT;

	VM_BUG_ON_PAGE(cnt > KSTALED_MAX_REF, page);

	return cnt;
}

static inline void kstaled_init_ref(struct page *page)
{
	VM_BUG_ON_PAGE(~page->page_type >> PAGE_TYPE_NEXT, page);

	page->page_type &= ~(1 << PAGE_TYPE_NEXT);
}

static inline bool kstaled_get_ref(struct page *page)
{
	unsigned cnt;
	unsigned old, new;

	do {
		old = READ_ONCE(page->page_type);
		cnt = ~old >> PAGE_TYPE_NEXT;
		if (!cnt)
			break;

		VM_BUG_ON_PAGE(cnt >= KSTALED_MAX_REF, page);

		new = old & ~KSTALED_REF_MASK;
		new |= ~(++cnt << PAGE_TYPE_NEXT) & KSTALED_REF_MASK;
	} while (cmpxchg(&page->page_type, old, new) != old);

	return cnt;
}

static inline bool kstaled_put_ref(struct page *page)
{
	unsigned cnt;
	unsigned old, new;

	do {
		old = READ_ONCE(page->page_type);
		cnt = ~old >> PAGE_TYPE_NEXT;

		VM_BUG_ON_PAGE(!cnt, page);
		VM_BUG_ON_PAGE(cnt > KSTALED_MAX_REF, page);

		new = old & ~KSTALED_REF_MASK;
		new |= ~(--cnt << PAGE_TYPE_NEXT) & KSTALED_REF_MASK;
	} while (cmpxchg(&page->page_type, old, new) != old);

	return cnt;
}

static inline void kstaled_set_ptl(struct kstaled_struct *kstaled, spinlock_t *ptl)
{
	VM_BUG_ON(kstaled->ptl);
	VM_BUG_ON(kstaled->ptl_held);

	kstaled->ptl = ptl;
}

static inline spinlock_t *kstaled_unset_ptl(struct kstaled_struct *kstaled)
{
	spinlock_t *ptl = kstaled->ptl;

	VM_BUG_ON(!ptl);

	if (kstaled->ptl_held) {
		lockdep_assert_held(kstaled->ptl);
		spin_unlock(ptl);
		kstaled->ptl_held = false;
	}

	kstaled->ptl = NULL;

	return ptl;
}

static inline bool kstaled_grab_ptl(struct kstaled_struct *kstaled)
{
	VM_BUG_ON(!kstaled->ptl);
	VM_BUG_ON(!rcu_read_lock_sched_held());

	if (kstaled->ptl_held) {
		lockdep_assert_held(kstaled->ptl);
		return false;
	}

	while (!spin_trylock(kstaled->ptl)) {
		rcu_read_unlock_sched();
		cond_resched();
		rcu_read_lock_sched();
	}

	kstaled->ptl_held = true;

	return true;
}

static void kstaled_check_pte(struct kstaled_struct *kstaled, pte_t *ptep)
{
	pte_t pte;
	struct page *page;

restart:
	pte = READ_ONCE(*ptep);
	if (!pte_present(pte) || pte_special(pte) || pte_devmap(pte) ||
	    !pte_young(pte))
		return;

	VM_BUG_ON(!pfn_valid(pte_pfn(pte)));

	page = compound_head(pte_page(pte));
	if (!PageLRU(page) || PageMlocked(page) || PageUnevictable(page))
		return;

	if (kstaled_grab_ptl(kstaled)) {
		if (!pte_same(*ptep, pte))
			goto restart;

		page = compound_head(pte_page(pte));
		if (!PageLRU(page))
			return;
	}

	VM_BUG_ON_PAGE(PageHuge(page), page);
	VM_BUG_ON_PAGE(PageTail(page), page);
	VM_BUG_ON_PAGE(!page_count(page), page);
	VM_BUG_ON_PAGE(!page_mapped(page), page);
	VM_BUG_ON_PAGE(!PageAnon(page) && !page->mapping, page);

	if (!PageAnon(page) && mapping_unevictable(page->mapping))
		return;

	if (ptep_test_and_clear_young(NULL, 0, ptep) && PageStale(page))
		ClearPageStale(page);
}

static void kstaled_scan_ptep(struct kstaled_struct *kstaled, struct page *page)
{
	int i;
	pte_t *pte = page_address(page);

	VM_BUG_ON(!rcu_read_lock_sched_held());
	VM_BUG_ON_PAGE(!PageTable(page), page);
	VM_BUG_ON_PAGE(!kstaled_ref_cnt(page), page);

	kstaled_set_ptl(kstaled, ptlock_ptr(page));

	for (i = 0; i < PTRS_PER_PTE; i++)
		kstaled_check_pte(kstaled, pte + i);

	kstaled_unset_ptl(kstaled);

	rcu_read_unlock_sched();
	cond_resched();
	rcu_read_lock_sched();
}

static void kstaled_check_pmd(struct kstaled_struct *kstaled, pmd_t *pmdp)
{
	pmd_t pmd;
	struct page *page;

restart:
	pmd = READ_ONCE(*pmdp);
	if (!pmd_present(pmd) || pmd_devmap(pmd) || !pmd_young(pmd))
		return;

	VM_BUG_ON(!pfn_valid(pmd_pfn(pmd)));

	page = pmd_page(pmd);
	if (!pmd_trans_huge(pmd) && !pmd_huge(pmd)) {
		spinlock_t *ptl;

		VM_BUG_ON_PAGE(!PageTable(page), page);

		if (!kstaled_get_ref(page))
			return;

		ptl = kstaled_unset_ptl(kstaled);
		kstaled_scan_ptep(kstaled, page);
		kstaled_put_ptep(page);
		kstaled_set_ptl(kstaled, ptl);
		return;
	}

	if (!PageLRU(page) || PageMlocked(page) || PageUnevictable(page))
		return;

	if (kstaled_grab_ptl(kstaled)) {
		if (!pmd_same(*pmdp, pmd))
			goto restart;

		if (!PageLRU(page))
			return;
	}

	VM_BUG_ON_PAGE(PageHuge(page), page);
	VM_BUG_ON_PAGE(!PageTransHuge(page), page);
	VM_BUG_ON_PAGE(!PageSwapBacked(page), page);
	VM_BUG_ON_PAGE(!page_count(page), page);
	VM_BUG_ON_PAGE(!page_mapped(page), page);
	VM_BUG_ON_PAGE(!PageAnon(page) && !page->mapping, page);

	if (!PageAnon(page) && mapping_unevictable(page->mapping))
		return;

	if (pmdp_test_and_clear_young(NULL, 0, pmdp) && PageStale(page))
		ClearPageStale(page);
}

static void kstaled_scan_pmdp(struct kstaled_struct *kstaled, struct page *page)
{
	int i;
	pmd_t *pmd = page_address(page);

	VM_BUG_ON(!rcu_read_lock_sched_held());
	VM_BUG_ON_PAGE(!kstaled_ref_cnt(page), page);

	kstaled_set_ptl(kstaled, ptlock_ptr(page));

	for (i = 0; i < PTRS_PER_PMD; i++)
		kstaled_check_pmd(kstaled, pmd + i);

	kstaled_unset_ptl(kstaled);

	rcu_read_unlock_sched();
	cond_resched();
	rcu_read_lock_sched();
}

static void kstaled_clear_young(struct kstaled_struct *kstaled)
{
	struct page *page;

	rcu_read_lock_sched();

	list_for_each_entry_rcu(page, &kstaled->pmdp_list, pmdp_list) {
		if (!kstaled_get_ref(page))
			continue;

		kstaled_scan_pmdp(kstaled, page);
		kstaled_put_pmdp(page);
	}

	rcu_read_unlock_sched();
}

static inline int kstaled_reclaim_batch(enum kstaled_action action)
{
	switch (action) {
	case KSTALED_DROP:
		return 1;
	case KSTALED_SWAP:
		return SWAP_BATCH * 2;
	case KSTALED_WRITEBACK:
		return SWAP_BATCH * 4;
	default:
		VM_BUG_ON(true);
		return 0;
	}
}

static bool kstaled_lru_reclaimable(enum lru_list lru)
{
	struct backing_dev_info *bdi;
	bool reclaimable = false;

	if (!is_file_lru(lru))
		return get_nr_swap_pages() > kstaled_reclaim_batch(KSTALED_SWAP);

	rcu_read_lock();

	list_for_each_entry_rcu(bdi, &bdi_list, bdi_list) {
		if (bdi->owner && bdi->owner->parent &&
		    !bdi_write_congested(bdi)) {
			reclaimable = true;
			break;
		}
	}

	rcu_read_unlock();

	return reclaimable;
}

static enum kstaled_action kstaled_page_action(struct page *page,
					       enum lru_list lru)
{
	struct address_space *mapping = READ_ONCE(page->mapping);

	VM_BUG_ON(!rcu_read_lock_held());
	VM_BUG_ON_PAGE(PageHuge(page), page);
	VM_BUG_ON_PAGE(PageTail(page), page);
	VM_BUG_ON_PAGE(!PageLRU(page), page);
	VM_BUG_ON_PAGE(!PageSwapBacked(page) == !is_file_lru(lru), page);

	if (PageStale(page)) {
		if (PageWriteback(page))
			return KSTALED_KEEP;
		if (!PageDirty(page))
			return KSTALED_DROP;
		if (PageSwapBacked(page))
			return KSTALED_SWAP;
		if (PageAnon(page))
			return KSTALED_DROP;

		/* not checking inode_write_congested() due to its overhead */
		return mapping ? KSTALED_WRITEBACK : KSTALED_KEEP;
	}

	if (!PageAnon(page) && mapping_unevictable(mapping))
		return KSTALED_UNEVICT;

	SetPageStale(page);

	return KSTALED_KEEP;
}

extern void kstaled_shrink_list(struct kstaled_struct *kstaled,
				struct list_head *head, int file,
				int isolated, bool flush);

static void kstaled_reclaim_stale(struct kstaled_struct *kstaled,
				  enum lru_list lru, bool flush)
{
	int i;
	LIST_HEAD(head);
	int isolated = 0;
	int file = is_file_lru(lru);

	VM_BUG_ON(kstaled->reclaim_list_size[KSTALED_SWAP + !file]);

	for (i = 0; i < ARRAY_SIZE(kstaled->reclaim_list); i++) {
		VM_BUG_ON(!list_empty(kstaled->reclaim_list + i) ==
			  !kstaled->reclaim_list_size[i]);

		if (!flush &&
		    kstaled->reclaim_list_size[i] < kstaled_reclaim_batch(i))
			continue;

		list_splice_init(kstaled->reclaim_list + i, &head);
		isolated += kstaled->reclaim_list_size[i];
		kstaled->reclaim_list_size[i] = 0;
	}

	if (!isolated)
		return;

	kstaled_shrink_list(kstaled, &head, file, isolated, flush);
}

static inline bool kstaled_need_resched(spinlock_t *lock, int scanned)
{
	if (scanned % KSTALED_MIN_SCANNED)
		return false;

	if (!(scanned % KSTALED_MAX_SCANNED))
		return true;

	if (need_resched())
		return true;

	lockdep_assert_held(lock);

	return spin_needbreak(lock);
}

static struct page *kstaled_cond_resched(struct kstaled_struct *kstaled,
					 enum lru_list lru, struct page *next)
{
	struct page *page = kstaled->page;
	struct pglist_data *node = kstaled_node(kstaled);

	lockdep_assert_held(&node->lru_lock);
	VM_BUG_ON(!rcu_read_lock_held());
	VM_BUG_ON_PAGE(!PageLRU(page), page);
	VM_BUG_ON_PAGE(page_count(page), page);

	if (is_file_lru(lru))
		__ClearPageSwapBacked(page);
	else
		__SetPageSwapBacked(page);

	list_add_tail(&page->lru, &next->lru);

	rcu_read_unlock();
	spin_unlock(&node->lru_lock);

	cond_resched();

	kstaled_reclaim_stale(kstaled, lru, false);

	while (!spin_trylock(&node->lru_lock))
		cond_resched();
	rcu_read_lock();

	next = kstaled_lru_reclaimable(lru) ? list_next_entry(page, lru) : NULL;

	list_del(&page->lru);

	return next;
}

static void kstaled_update_stats(struct kstaled_struct *kstaled,
				 enum lru_list lru, int scanned)
{
	int i;
	int isolated = 0;
	int file = is_file_lru(lru);
	struct pglist_data *node = kstaled_node(kstaled);
	struct lruvec *lruvec = node_lruvec(node);

	lockdep_assert_held(&node->lru_lock);

	for (i = 0; i < MAX_NR_ZONES; i++) {
		if (kstaled->isolated[i]) {
			isolated += kstaled->isolated[i];
			update_lru_size(lruvec, lru, i, -kstaled->isolated[i]);
			kstaled->isolated[i] = 0;
		}

		if (kstaled->unevicted[i]) {
			update_lru_size(lruvec, lru, i, -kstaled->unevicted[i]);
			update_lru_size(lruvec, LRU_UNEVICTABLE, i,
					kstaled->unevicted[i]);
			kstaled->unevicted[i] = 0;
		}
	}

	if (isolated) {
		__mod_node_page_state(node, NR_ISOLATED_ANON + file, isolated);
		__count_vm_events(PGDEACTIVATE, isolated);
	}

	if (scanned)
		__count_vm_events(PGSCAN_KSWAPD, scanned);
}

static void kstaled_find_stale(struct kstaled_struct *kstaled, enum lru_list lru)
{
	struct page *page, *next;
	int scanned = 0;
	struct pglist_data *node = kstaled_node(kstaled);
	struct lruvec *lruvec = node_lruvec(node);

	VM_BUG_ON(!is_active_lru(lru) &&
		  memchr_inv(kstaled->reclaim_list_size, 0,
			     sizeof(kstaled->reclaim_list_size)));

	while (!spin_trylock(&node->lru_lock))
		cond_resched();
	rcu_read_lock();

	list_for_each_entry_safe(page, next, lruvec->lists + lru, lru) {
		int npages = hpage_nr_pages(page);
		enum zone_type zone = page_zonenum(page);
		enum kstaled_action action = kstaled_page_action(page, lru);

		switch (action) {
		case KSTALED_KEEP:
			break;
		case KSTALED_UNEVICT:
			ClearPageActive(page);
			SetPageUnevictable(page);
			list_move(&page->lru, lruvec->lists + LRU_UNEVICTABLE);
			kstaled->unevicted[zone] += npages;
			break;
		case KSTALED_DROP:
		case KSTALED_SWAP:
		case KSTALED_WRITEBACK:
			if (!get_page_unless_zero(page))
				break;
			ClearPageLRU(page);
			ClearPageActive(page);
			SetPageReclaim(page);
			list_move(&page->lru, kstaled->reclaim_list + action);
			kstaled->reclaim_list_size[action] += npages;
			kstaled->isolated[zone] += npages;
			break;
		default:
			VM_BUG_ON(true);
		}

		if (!kstaled_need_resched(&node->lru_lock, ++scanned))
			continue;

		kstaled_update_stats(kstaled, lru, scanned);
		scanned = 0;

		next = kstaled_cond_resched(kstaled, lru, next);
		if (!next)
			break;
	}

	if (scanned)
		kstaled_update_stats(kstaled, lru, scanned);

	rcu_read_unlock();
	spin_unlock_irq(&node->lru_lock);

	cond_resched();
}

static inline void kstaled_reclaim_lru(struct kstaled_struct *kstaled)
{
	enum lru_list lru;

	for_each_evictable_lru(lru) {
		if (!kstaled_lru_reclaimable(lru))
			continue;

		kstaled_find_stale(kstaled, lru);
		kstaled_reclaim_stale(kstaled, lru, is_active_lru(lru));
	}
}

static inline void kstaled_may_compact(struct kstaled_struct *kstaled)
{
	struct pglist_data *node = kstaled_node(kstaled);

	/* compaction needed & helpful, wake up kcompactd */
	if (kstaled->reclaimed &&
	    test_and_clear_bit(PGDAT_WAKEUP_KCOMPACTD, &node->flags))
		wakeup_kcompactd(node, 0, MAX_NR_ZONES);
}

static bool kstaled_should_reclaim(struct kstaled_struct *kstaled)
{
	int i;
	int interval;
	unsigned long avail, total;
	unsigned long reserved = 0, free = 0, used = 0;
	struct pglist_data *node = kstaled_node(kstaled);

	/* assume all zones are subject to reclaim for now */
	for (i = 0; i < MAX_NR_ZONES; i++) {
		enum lru_list lru;
		struct zone *zone = node->node_zones + i;

		if (!managed_zone(zone))
			continue;

		reserved += min_wmark_pages(zone);
		free += zone_page_state_snapshot(zone, NR_FREE_PAGES);

		for_each_lru(lru)
			used += zone_page_state_snapshot(zone,
					NR_ZONE_LRU_BASE + lru);
	}

	total = free + used;
	avail = free > reserved ? free - reserved : 0;

	i = avail * KSTALED_MEM_SCALE / total;
	if (i >= ARRAY_SIZE(kstaled_intervals)) {
		WARN_ONCE(true, "kstaled: avail memory %ld total memory %ld",
			  avail, total);
		i = ARRAY_SIZE(kstaled_intervals) - 1;
	}

	interval = READ_ONCE(kstaled_intervals[i]);
	if (interval && interval <= kstaled->ticks - kstaled->reclaim_tick) {
		kstaled->reclaimed = 0;
		kstaled->reclaim_tick = kstaled->ticks++;
		return true;
	}

	kstaled->ticks++;
	return false;
}

static void kstaled_wait_event(void)
{
	DEFINE_WAIT(wait);

	if (freezing(current) || kthread_should_stop())
		return;

	prepare_to_wait(&kstaled_wait, &wait, TASK_INTERRUPTIBLE);

	if (!kthread_should_stop())
		schedule();

	finish_wait(&kstaled_wait, &wait);
}

static int kstaled_node_worker(void *data)
{
	DEFINE_WAIT(wait);
	struct kstaled_struct *kstaled = data;

	set_freezable();
	current->flags |= PF_MEMALLOC | PF_SWAPWRITE | PF_KSWAPD;

	while (true) {
		int period = READ_ONCE(kstaled_period) * HZ;

		if (period)
			period += jiffies;
		else {
			kstaled_wait_event();
			continue;
		}

		if (try_to_freeze())
			continue;

		if (kthread_should_stop())
			break;

		if (kstaled_should_reclaim(kstaled)) {
			lru_add_drain_all();
			kstaled_clear_young(kstaled);
			kstaled_reclaim_lru(kstaled);
			kstaled_may_compact(kstaled);
		}

		period -= jiffies;
		if (period <= 0)
			continue;

		add_wait_queue(&kstaled_wait, &wait);
		schedule_timeout_interruptible(period);
		remove_wait_queue(&kstaled_wait, &wait);
	}

	return 0;
}

static ssize_t intervals_show(struct kobject *kobj, struct kobj_attribute *attr,
			      char *buf)
{
	int i;
	int n = 0;

	for (i = 0; i < ARRAY_SIZE(kstaled_intervals) - 1; i++)
		n += snprintf(buf + n, PAGE_SIZE - n, "%d ",
			      kstaled_intervals[i]);

	return n + snprintf(buf + n, PAGE_SIZE - n, "%d\n",
			    kstaled_intervals[i]);
}

static ssize_t intervals_store(struct kobject *kobj, struct kobj_attribute *attr,
			       const char *buf, size_t len)
{
	int i;
	typeof(*kstaled_intervals) *intervals;
	int err = 0;
	char *str = (void *)buf;

	str = strim(str);
	if (!*str)
		return -EINVAL;

	intervals = kzalloc(sizeof(kstaled_intervals), GFP_KERNEL);
	if (!intervals)
		return -ENOMEM;

	for (i = 0; i < ARRAY_SIZE(kstaled_intervals); i++) {
		intervals[i] = simple_strtoull(str, &str, 0);
		if (!*str)
			break;

		if (!isspace(*str)) {
			err = -EINVAL;
			goto failed;
		}

		while (isspace(*str))
			str++;
	}

	if (i == ARRAY_SIZE(kstaled_intervals))
		err = -E2BIG;
	else
		memcpy(kstaled_intervals, intervals, sizeof(kstaled_intervals));
failed:
	kfree(intervals);

	return err ? : len;
}

static struct kobj_attribute kstaled_intervals_attr = __ATTR_RW(intervals);

static ssize_t period_show(struct kobject *kobj, struct kobj_attribute *attr,
			   char *buf)
{
	return sprintf(buf, "%u\n", kstaled_period);
}

static ssize_t period_store(struct kobject *kobj, struct kobj_attribute *attr,
			    const char *buf, size_t len)
{
	int err;
	unsigned long period;

	err = kstrtoul(buf, 10, &period);
	if (err)
		return err;

	if (period > INT_MAX / HZ)
		return -ERANGE;

	kstaled_period = period;
	wake_up_interruptible_all(&kstaled_wait);

	return len;
}

static struct kobj_attribute kstaled_period_attr = __ATTR_RW(period);

static struct attribute *kstaled_attrs[] = {
	&kstaled_period_attr.attr,
	&kstaled_intervals_attr.attr,
	NULL
};

static struct attribute_group kstaled_attr_group = {
	.name = "kstaled",
	.attrs = kstaled_attrs,
};

static int __init kstaled_module_init(void)
{
	int i;
	int err;
	struct task_struct *task;
	struct kstaled_struct *kstaled = &NODE_DATA(first_memory_node)->kstaled;

	INIT_LIST_HEAD(&kstaled->pmdp_list);
	spin_lock_init(&kstaled->pmdp_list_lock);

	for (i = 0; i < ARRAY_SIZE(kstaled->reclaim_list); i++)
		INIT_LIST_HEAD(kstaled->reclaim_list + i);

	/* page used as placeholder when iterating lru list */
	kstaled->page = alloc_page(GFP_KERNEL);
	if (!kstaled->page) {
		pr_err("kstaled: failed to allocate page\n");
		return -ENOMEM;
	}

	page_ref_dec(kstaled->page);
	SetPageLRU(kstaled->page);

	err = sysfs_create_group(mm_kobj, &kstaled_attr_group);
	if (err) {
		pr_err("kstaled: failed to create sysfs group\n");
		goto free_page;
	}

	task = kthread_run(kstaled_node_worker, kstaled, "kstaled");
	err = PTR_ERR_OR_ZERO(task);
	if (!err)
		return 0;

	pr_err("kstaled: failed to start worker thread\n");

	sysfs_remove_group(mm_kobj, &kstaled_attr_group);
free_page:
	__ClearPageLRU(kstaled->page);
	free_hot_cold_page(kstaled->page, false);

	return err;
}

late_initcall(kstaled_module_init);

static void kstaled_free_ptep(struct rcu_head *head)
{
	struct page *page = container_of(head, struct page, rcu_head);

	__free_page(page);
}

static void kstaled_free_pmdp(struct rcu_head *head)
{
	struct page *page = container_of(head, struct page, rcu_head);

	/* pmdp_list overlaps with mapping */
	page->mapping = NULL;
	__free_page(page);
}

inline bool kstaled_is_enabled(void)
{
	return READ_ONCE(kstaled_period);
}

bool kstaled_put_ptep(struct page *page)
{
	VM_BUG_ON_PAGE(!PageTable(page), page);

	if (!kstaled_ref_cnt(page))
		return false;

	if (kstaled_put_ref(page))
		return true;

	pgtable_page_dtor(page);
	call_rcu_sched(&page->rcu_head, kstaled_free_ptep);

	return true;
}

bool kstaled_put_pmdp(struct page *page)
{
	struct kstaled_struct *kstaled;

	if (!kstaled_ref_cnt(page))
		return false;

	if (kstaled_put_ref(page))
		return true;

	kstaled = &NODE_DATA(page_to_nid(page))->kstaled;
	spin_lock(&kstaled->pmdp_list_lock);
	list_del_rcu(&page->pmdp_list);
	spin_unlock(&kstaled->pmdp_list_lock);

	pgtable_pmd_page_dtor(page);
	call_rcu_sched(&page->rcu_head, kstaled_free_pmdp);

	return true;
}

void kstaled_init_ptep(pmd_t *pmd, struct page *page)
{
	VM_BUG_ON_PAGE(!PageTable(page), page);

	/* ignore temporary pmd_t during thp split */
	if (object_is_on_stack(pmd))
		return;

	lockdep_assert_held(ptlock_ptr(virt_to_page(pmd)));

	if (kstaled_ref_cnt(virt_to_page(pmd)) && !kstaled_ref_cnt(page))
		kstaled_init_ref(page);
}

void kstaled_init_pmdp(struct mm_struct *mm, pmd_t *pmd)
{
	struct page *page;
	struct kstaled_struct *kstaled;

	/* ignore static mm_struct like init_mm, etc. */
	if (core_kernel_data((unsigned long)mm))
		return;

	lockdep_assert_held(&mm->page_table_lock);

	page = virt_to_page(pmd);
	if (kstaled_ref_cnt(page))
		return;

	kstaled_init_ref(page);

	VM_BUG_ON_PAGE(page->mapping, page);

	kstaled = &NODE_DATA(page_to_nid(page))->kstaled;
	spin_lock(&kstaled->pmdp_list_lock);
	list_add_tail_rcu(&page->pmdp_list, &kstaled->pmdp_list);
	spin_unlock(&kstaled->pmdp_list_lock);
}
