// SPDX-License-Identifier: GPL-2.0
/*
 *	linux/mm/mseal.c
 *
 */

#include <linux/capability.h>
#include <linux/mman.h>
#include <linux/mm.h>
#include <linux/syscalls.h>
#include <linux/sched.h>
#include "internal.h"

#include <linux/pagewalk.h>
#include <linux/hugetlb.h>
#include <linux/shm.h>
#include <linux/mman.h>
#include <linux/fs.h>
#include <linux/highmem.h>
#include <linux/security.h>
#include <linux/mempolicy.h>
#include <linux/personality.h>
#include <linux/syscalls.h>
#include <linux/swap.h>
#include <linux/swapops.h>
#include <linux/mmu_notifier.h>
#include <linux/migrate.h>
#include <linux/perf_event.h>
#include <linux/pkeys.h>
#include <linux/ksm.h>
#include <linux/uaccess.h>
#include <linux/mm_inline.h>
#include <linux/pgtable.h>
#include <asm/cacheflush.h>
#include <asm/mmu_context.h>
#include <asm/tlbflush.h>

#include "internal.h"

static bool arch_can_do_mseal(unsigned long types, unsigned long flags)
{
	if (types & ~MM_SEAL_ALL)
		return false;

	if (flags)
		return false;

	return true;
}

/*
 * Check if the vma is allowed to be modified.
 */
bool can_modify_vma(struct vm_area_struct *vma, enum mm_action action,
		    enum caller_origin called)
{
	if (vma->vm_start >> 16 == 0x5000) {
		printk(KERN_DEBUG
		       "can_modify_vma vma=%px, action=%x, vm_seals=%x pid=%d",
		       vma, action, vma->vm_seals, task_pid_nr(current));
	}

	if (called == ON_BEHALF_OF_KERNEL)
		return true;

	switch (action) {
	case MM_ACTION_MPROTECT:
		if (vma->vm_seals & VM_SEAL_MPROTECT)
			return false;
		break;

	case MM_ACTION_MUNMAP:
		if (vma->vm_seals & VM_SEAL_MUNMAP)
			return false;
		break;

	case MM_ACTION_MREMAP:
		if (vma->vm_seals & VM_SEAL_MREMAP)
			return false;
		break;

	case MM_ACTION_MMAP:
		if (vma->vm_seals & VM_SEAL_MMAP)
			return false;
		break;

	default:
		return false;
	}

	return true;
}

/*
 * Check if the vmas of memory range are allowed to be modified.
 */
bool can_modify_mm(struct mm_struct *mm, unsigned long start, unsigned long end,
		   enum mm_action action, enum caller_origin called)

{
	struct vm_area_struct *vma;

	if (start >> 16 == 0x5000) {
		printk(KERN_DEBUG "can_modify_mm action=%x start=%x, end=%x, pid=%d",
		       action, start, end, task_pid_nr(current));
	}

	while (true) {
		vma = find_vma_intersection(mm, start, end);
		if (!vma)
			break;

		if (!can_modify_vma(vma, action, called)) {
			printk(KERN_DEBUG
			       "can_modify_mm return rejected start=%x, end=%x, pid=%d",
			       start, end, task_pid_nr(current));
			return false;
		}

		if (end < vma->vm_end)
			break;

		start = vma->vm_end;
	}

	if (start >> 16 == 0x5000) {
		printk(KERN_DEBUG
		       "can_modify_mm return allowed start=%x, end=%x, pid=%d",
		       start, end, task_pid_nr(current));
	}

	// Allow by default.
	return true;
}

/*
 * Check if a seal type can be added to VMA.
 */
bool can_add_vma_seals(struct vm_area_struct *vma, unsigned int newSeals)
{
	printk(KERN_DEBUG,
	       "can_add_vma_seals vma=%px, vm_seals=%x, newSeals=%x pid=%d",
	       vma, vma->vm_seals, newSeals, task_pid_nr(current));

	if ((vma->vm_seals & VM_SEAL_MSEAL) && (newSeals & ~vma->vm_seals)) {
		printk(KERN_DEBUG,
		       "can_add_seals return rejected start=%x, end=%x, pid=%d",
		       vma->vm_start, vma->vm_end, task_pid_nr(current));
		return false;
	}

	return true;
}

static int mseal_fixup(struct vm_area_struct *vma, struct vm_area_struct **prev,
		       unsigned long start, unsigned long end,
		       unsigned long addflags)
{
	struct mm_struct *mm = vma->vm_mm;
	int ret = 0;

	printk(KERN_DEBUG
	       "mseal_fixup vma=%px, vma_start=%x, vma_end=%x, prev=%px, start=%x, end=%x, addflags=%x, pid=%d",
	       vma, vma->vm_start, vma->vm_end, *prev, start, end, addflags, task_pid_nr(current));

	/* 
	 * Handle split at start and end.
	 * Note: sealed VMA doesn't merge with other VMAs.
	 */
	if (start != vma->vm_start) {
		printk(KERN_DEBUG "mseal_fixup vma=%px, split start pid=%d",
		       vma, task_pid_nr(current));

		ret = split_vma(mm, vma, start, 1);

		printk(KERN_DEBUG
		       "mseal_fixup after split: vma->vm_start %x ret=%d, pid=%d",
		       vma->vm_start, ret, task_pid_nr(current));
		if (ret)
			goto out;
	}

	if (end != vma->vm_end) {
		printk(KERN_DEBUG "mseal_fixup vma=%px, split end pid=%d", vma,
		       task_pid_nr(current));
		ret = split_vma(mm, vma, end, 0);
		printk(KERN_DEBUG
		       "mseal_fixup vma->vm_end after split=%x, ret=%d, pid=%d",
		       vma->vm_end, ret, task_pid_nr(current));
		if (ret)
			goto out;
	}

	vma->vm_seals |= addflags;
	printk(KERN_DEBUG "mseal_fixup vma=%px, set vm_seals to %x pid=%d", vma,
	       vma->vm_seals, task_pid_nr(current));

out:
	*prev = vma;
	return ret;
}

static unsigned long convert_user_seal_type(unsigned long types)
{
	unsigned long newtypes = VM_SEAL_NONE;

	if (types & MM_SEAL_MSEAL)
		newtypes |= VM_SEAL_MSEAL;

	if (types & MM_SEAL_MPROTECT)
		newtypes |= VM_SEAL_MPROTECT;

	if (types & MM_SEAL_MUNMAP)
		newtypes |= VM_SEAL_MUNMAP;

	if (types & MM_SEAL_MMAP)
		newtypes |= VM_SEAL_MMAP;

	if (types & MM_SEAL_MREMAP)
		newtypes |= VM_SEAL_MREMAP;

	return newtypes;
}

static int apply_mm_seal(unsigned long start, unsigned long end,
			 unsigned long types)
{
	unsigned long nstart, tmp;
	struct vm_area_struct *vma, *prev = NULL;
	int error;
	unsigned long newtypes = convert_user_seal_type(types);

	vma = find_vma(current->mm, start);
	if (!vma || vma->vm_start > start)
		return -ENOMEM;

	printk(KERN_DEBUG "apply_mm_seal 1:vma=%px, prev=%px, next=%px, pid=%d",
	       vma, vma->vm_prev, vma->vm_next, task_pid_nr(current));

	prev = vma->vm_prev;
	if (start > vma->vm_start)
		prev = vma;
	for (nstart = start;;) {
		/* Here we know that vma->vm_start <= nstart < vma->vm_end. */
		tmp = vma->vm_end;
		if (tmp > end)
			tmp = end;

		if (!can_add_vma_seals(vma, newtypes)) {
			printk(KERN_DEBUG,
			       "can_add_seals return rejected start=%x, end=%x, pid=%d",
			       start, end, task_pid_nr(current));
			return -EACCES;
		}

		error = mseal_fixup(vma, &prev, nstart, tmp, newtypes);
		if (error)
			break;

		nstart = tmp;
		if (nstart < prev->vm_end)
			nstart = prev->vm_end;
		if (nstart >= end)
			break;

		vma = prev->vm_next;
		if (!vma || vma->vm_start != nstart) {
			/* No more vma left or a gap to next VMA */
			printk(KERN_DEBUG
			       "apply_mm_seal 2:vma=%px, vma->vm_start=%x, nstart=%x, pid=%d",
			       vma, vma ? vma->vm_start : -1, nstart,
			       task_pid_nr(current));

			error = -ENOMEM;
			break;
		}
	}

	return error;
}


static int do_mseal(unsigned long start, size_t len, unsigned long types,
		    unsigned long flags)
{
	int ret = 0;
	unsigned long end;
	struct mm_struct *mm = current->mm;

	if (!arch_can_do_mseal(types, flags)) {
		printk(KERN_DEBUG
		       "do_mseal invalid input type=%x, flags=%x, pid=%d",
		       types, flags, task_pid_nr(current));
		return -EINVAL;
	}

	start = untagged_addr(start);
	if (start & ~PAGE_MASK)
		return -EINVAL;

	if (!len)
		return 0;

	len = PAGE_ALIGN(len);
	end = start + len;
	if (end <= start)
		return -ENOMEM;

	printk(KERN_DEBUG "do_mseal start=%x, end=%x, type=0x%x, pid=%d", start,
	       end, types, task_pid_nr(current));

	if (mmap_write_lock_killable(mm))
		return -EINTR;

	ret = apply_mm_seal(start, end, types);

	printk(KERN_DEBUG "do_mseal apply_mm_seal ret=%d, types=0x%d pid=%d", ret,
	       types, task_pid_nr(current));

	mmap_write_unlock(current->mm);
	return ret;
}

SYSCALL_DEFINE4(mseal, unsigned long, start, size_t, len, int, types, int,
		flags)
{
	return do_mseal(start, len, types, flags);
}
