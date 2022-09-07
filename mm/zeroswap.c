// SPDX-License-Identifier: GPL-2.0-or-later

#define pr_fmt(fmt) KBUILD_MODNAME ": " fmt

#include <linux/module.h>
#include <linux/types.h>
#include <linux/rmap.h>
#include <linux/mm_inline.h>
#include <linux/frontswap.h>
#include <linux/swap.h>
#include <linux/mm_types.h>
#include <linux/page-flags.h>
#include <linux/swapops.h>
#include <linux/writeback.h>
#include <linux/pagemap.h>

struct unmap_one_arg {
	bool keep;
};

static bool unmap_one_swap_entry(struct page *page, struct vm_area_struct *vma,
			unsigned long address, void *arg)
{
	struct unmap_one_arg *unmap_one_arg = arg;
	bool ret = true;
	struct mm_struct *const mm = vma->vm_mm;
	pte_t *pte;
	spinlock_t *ptl;
	swp_entry_t entry;

	VM_BUG_ON_PAGE(!PageLocked(page), page);
	VM_BUG_ON_PAGE(page_mapped(page), page);
	VM_BUG_ON_PAGE(PageLRU(page), page);
	VM_BUG_ON_PAGE(PageDirty(page), page);

	pte = get_locked_pte(mm, address, &ptl);
	VM_BUG_ON_PAGE(!pte, page);
	if (pte_none(*pte)) {
		goto out_unlock;
	} else if (pte_present(*pte)) {
		unmap_one_arg->keep = true;
		ret = false;
		goto out_unlock;
	}

	flush_cache_page(vma, address, page_to_pfn(page));
	entry = pte_to_swp_entry(*pte);
	/* we should not run into a migration pte */
	VM_BUG_ON_PAGE(non_swap_entry(entry), page);
	free_swap_and_cache(entry);
	pte_clear_not_present_full(mm, address, pte, false);
	dec_mm_counter(mm, MM_SWAPENTS);
out_unlock:
	pte_unmap_unlock(pte, ptl);
	return ret;
}

static int try_unmap_swap_entries(struct page *page) {
	struct unmap_one_arg unmap_one_arg = {
		.keep = false
	};
	struct rmap_walk_control rwc = {
		.rmap_one = unmap_one_swap_entry,
		.arg = (void*)&unmap_one_arg,
	};
	rmap_walk(page, &rwc);

	if (unmap_one_arg.keep)
		return AOP_WRITEPAGE_KEEP;

	return AOP_WRITEPAGE_CLEAN;
}

static int zeroswap_frontswap_store(unsigned type, pgoff_t offset,
				struct page *page)
{
	void *nonzero;
	void *src = kmap_atomic(page);
	nonzero = memchr_inv(src, 0, PAGE_SIZE);
	kunmap_atomic(src);

	/* todo, expose the number of bytes before the first non-zero as a metric */
	if (nonzero)
		return -1;

	return try_unmap_swap_entries(page);
}

static int zeroswap_frontswap_load(unsigned type, pgoff_t offset,
				struct page *page)
{
	/* we never actually store anything */
	return -1;
}

static void zeroswap_frontswap_init(unsigned type)
{
}

static void zeroswap_frontswap_invalidate_page(unsigned type, pgoff_t offset)
{
}

static void zeroswap_frontswap_invalidate_area(unsigned type)
{
}

static struct frontswap_ops zeroswap_frontswap_ops = {
	.store = zeroswap_frontswap_store,
	.load = zeroswap_frontswap_load,
	.init = zeroswap_frontswap_init,
	.invalidate_page = zeroswap_frontswap_invalidate_page,
	.invalidate_area = zeroswap_frontswap_invalidate_area,
};

static int __init init_zeroswap(void)
{
	frontswap_register_ops(&zeroswap_frontswap_ops);
	return 0;
}
late_initcall(init_zeroswap);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Brian Geffon <bgeffon@google.com>");
MODULE_DESCRIPTION("Support for dropping zero pages ahead of swap");
