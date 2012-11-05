/*
 * Utils for keeping track of which areas of RAM change during suspend code.
 *
 * Copyright (C) 2012 Google, Inc.
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/kernel.h>

#include <asm/memory.h>
#include <linux/pm.h>

static LIST_HEAD(volatile_chunks);
static DEFINE_SPINLOCK(volatile_chunks_lock);

/**
 * Tell whether the two regions overlap at all.
 *
 * If there's any overlap between the region ptr..ptr+size and
 * what..what+whatsz then we'll return true.
 *
 * @ptr: Start of region 1.
 * @size: Size of region 1 in bytes.
 * @what: Start of region 2.
 * @whatsz: Size of region 2 in bytes.
 * @return: True if the regions overlap; false otherwise.
*/

static inline bool in_region(phys_addr_t ptr, int size,
			     phys_addr_t what, size_t whatsz)
{
	if ((what + whatsz) <= ptr)
		return false;

	if (what >= (ptr + size))
		return false;

	return true;
}

/**
 * Register a range of memory as volatile.
 *
 * @chunk: The chunk to register; memory for this structure must remain
 *	allocated until the chunk is unregistered.
 */
void pm_register_suspend_volatile(struct pm_suspend_volatile_chunk *chunk)
{
	unsigned long flags;

	spin_lock_irqsave(&volatile_chunks_lock, flags);
	list_add_tail(&chunk->list, &volatile_chunks);
	spin_unlock_irqrestore(&volatile_chunks_lock, flags);
}

/**
 * Unregister a range of memory as volatile.
 *
 * @chunk: The chunk to unregister.  Should be exact pointer passed to register.
 */
void pm_unregister_suspend_volatile(struct pm_suspend_volatile_chunk *chunk)
{
	unsigned long flags;

	spin_lock_irqsave(&volatile_chunks_lock, flags);
	list_del(&chunk->list);
	spin_unlock_irqrestore(&volatile_chunks_lock, flags);
}

/**
 * Return true if the chunk overlaps memory that is touched by suspend process.
 *
 * Checks both memory that was registered with pm_register_suspend_volatile()
 * and memory that was tagged with __suspend_volatile.
 *
 * @start: Physical start address of chunk to check.
 * @num_bytes: Size of the chunk to check in bytes.
 */
bool pm_does_overlap_suspend_volatile(phys_addr_t start, size_t num_bytes)
{
	struct pm_suspend_volatile_chunk *chunk;
	unsigned long flags;
	bool is_volatile = false;

	/* Bits marked at compile time as suspend volatile */
	if (in_region(start, num_bytes, virt_to_phys(__start_suspend_volatile),
		      __stop_suspend_volatile - __start_suspend_volatile))
		return true;

	/* Bits registered dynamically */
	spin_lock_irqsave(&volatile_chunks_lock, flags);
	list_for_each_entry(chunk, &volatile_chunks, list) {
		if (in_region(start, num_bytes,
			      chunk->start, chunk->num_bytes)) {
			is_volatile = true;
			break;
		}
	}
	spin_unlock_irqrestore(&volatile_chunks_lock, flags);

	return is_volatile;
}
