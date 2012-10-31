/*
 * Bit error fixing across suspend-to-ram for Snow board.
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

#include <linux/highmem.h>
#include <linux/init.h>
#include <linux/memblock.h>
#include <linux/of_fdt.h>
#include <linux/slab.h>

#include <plat/pm.h>

#include <mach/bitfix-snow.h>

/*
 * Description of what's going on here...
 *
 * We've got 0x80000000 bytes (2G) of memory.
 *
 * We are sometimes getting a bunch of bit flips (memory corruption) across
 * suspend / resume.  That's because the read-only BIOS has a bug that takes
 * SDRAM out of self-refresh for a while before we start clocking memory.
 *
 * When we get corruption, the following bits are always the same for the
 * addresses of the corrupted bits:
 *  -  0x03ff0083
 * Said another way: if bits were corrupted at *addr1, *addr2, ... *addrN
 * then we know that
 *   (addr1 & 0x03ff0083) == (addr2 & 0x03ff0083)
 *   ...
 *   (addr1 & 0x03ff0083) == (addrN & 0x03ff0083)
 *
 * An explanation of the 0x03ff0083:
 *  - The 0x00000003 bit has to do with byte.  Each byte in a 32-bit word goes
 *    to a different chip.
 *  - The 0x00000080 bit has to do with interleaving.  Addresses with the same
 *    value of 0x00000080 are on the same "channel".  Channel 1 is serviced
 *    by a set of 4 chips (1 per byte) and channel 2 by a different 4 chips.
 *  - The 0x03ff0000 makes some sense but isn't completely understood.  We have
 *    15 row bits that are 0x7fff0000.  ...so it lines up pretty nicely.  It's
 *    just weird that we seem to corrupt rows that are far away from each
 *    other.
 *
 * We see failures of a given chip ~2% of the time during suspend/resume.
 * We think that chips fail independent of each other.  So two chips failing
 * at the same time should be 2% * 2% = .04% of the time.
 *
 * When we see failures we tend to see several failures within a single 4K
 * chunk but nearby 4K chunks are fine.
 *
 * Right now we are only going to take advantage of the third fact above
 * (the 0x03ff0000) to recover from corruption.  We'll call all addresses that
 * have the same value for (addr & 0x03ff0000) part of the same "corruption
 * unit" and assert that all corruption happens within a single corruption unit
 * (unless we get a double-corruption which should be extremely rate).
 *
 * There are 0x400 (1024) corruption units.  We'll "allocate" one corruption
 * unit at boot time (2 megs of memory).  At sleep time we'll compute the xor
 * of the other 1023 corruption units and store it in our allocated unit (we'll
 * call this the xor block).
 *
 * We'll then rely on an out-of-band singnal (CRC) to identify bad chunks (8K)
 * of memory at resume time.  When we are told that a chunk is bad then we
 * will recompute it.  Since all bad chunks are in a single corrutpion unit
 * we can always recompute successfully.
 *
 * Chunks that are XORed together are called an "XOR group".  There are 1024
 * chunks in an XOR group, each from a different corruption unit.
 *
 *
 * SIDE NOTES:
 * - We chose not to take advantage of the fact that corruption is limited
 *   to 1 of the 8 chips because our out-of-band signal (CRC) can't tell
 *   us this information.
 *
 *
 * PUTTING it into physical address terms (assumes chunk size is 8K):
 *
 * Store xor of:
 *    0x00000000 - 0x00001fff
 *    0x00010000 - 0x00011fff
 *    0x00020000 - 0x00021fff
 *    ...
 *    0x03fe0000 - 0x03fe1fff
 * In 0x03ff0000 - 0x03ff1fff
 *
 * Store xor of:
 *    0x00002000 - 0x00003fff
 *    0x00012000 - 0x00013fff
 *    0x00022000 - 0x00023fff
 *    ...
 *    0x03fe2000 - 0x03fe3fff
 * In 0x03ff2000 - 0x03ff3fff
 *
 * ...
 *
 * Store xor of:
 *    0x0000e000 - 0x0000ffff
 *    0x0001e000 - 0x0001ffff
 *    0x0002e000 - 0x0002ffff
 *    ...
 *    0x03fee000 - 0x03feffff
 * In 0x03ffe000 - 0x03ffffff
 *
 * ...
 * ...
 *
 * Store xor of:
 *    0x04000000 - 0x04001fff
 *    0x04010000 - 0x04011fff
 *    0x04020000 - 0x04021fff
 *    ...
 *    0x07fe0000 - 0x07fe1fff
 * In 0x07ff0000 - 0x07ff1fff
 *
 * ...
 * ...
 * ...
 *
 * Store xor of:
 *    0x7c00e000 - 0x7c00ffff
 *    0x7c01e000 - 0x7c01ffff
 *    0x7c02e000 - 0x7c02ffff
 *    ...
 *    0x7ffee000 - 0x7ffeffff
 * In 0x7fffe000 - 0x7fffffff
 *
 */

/* Functionality is automatically enabled/disabled at boot time based on need */
static bool bitfix_enabled = false;

/* Chunk of memory to use for comparisons; allocated between prepare/finish */
static u8 *compare_chunk;

/*
 * For now it makes sense to just hard code SDRAM base and size since this
 * only affects a single machine.  If we find this code to be useful in some
 * other scenario then we can parameterize.
 *
 * NOTE: I think memblock can give us this.
 */
#define MEM_SIZE			0x80000000UL
#define SDRAM_BASE			0x40000000

/*
 * If (addr1 & 0x03ff0000) == (addr2 & 0x03ff0000) then they are part of the
 * same corruption unit.  When corruption happens all of it is within a single
 * corruption unit.
 */
#define CORRUPTION_UNIT_BITS	10
#define CORRUPTION_UNIT_COUNT	(1 << CORRUPTION_UNIT_BITS)
#define CORRUPTION_UNIT_OFFSET	16
#define CORRUPTION_UNIT_MASK	((CORRUPTION_UNIT_COUNT - 1) << \
				 CORRUPTION_UNIT_OFFSET)


/*
 * The out-of-band CRC algorithm works on 8K chunks and will notify us about
 * corruption of whole chunks.  So we work with 8K chunks too.
 *
 * One nice thing about 8K chunks is that it works well with our cache, which
 * is 32KB 2-way set-associative.  I believe that with 8K (and maybe even 16K)
 * we can keep the "destination" block in cache as we walk through chunks doing
 * the xor.
 *
 * We can actually work with chunk sizes where CHUNK_BITS can be anything
 * up to (and including) CORRUPTION_UNIT_OFFSET without code changes (though
 * comments above would be wrong), so if it makes more sense to adjust the
 * out-of-band CRC we can.
 */
#define CHUNK_BITS		13
#define CHUNK_SIZE		(1 << CHUNK_BITS)
#define CHUNK_MASK		(CHUNK_SIZE - 1)
#define PAGES_PER_CHUNK		(CHUNK_SIZE / PAGE_SIZE)

/* Chunks must be <= a SUPERCHUNK */
#define SUPERCHUNK_SIZE		(1 << CORRUPTION_UNIT_OFFSET)

#if CORRUPTION_UNIT_OFFSET < CHUNK_BITS
#error "Chunks must be smaller than corruption unit offset"
#endif

/*
 * Since the important bits for a corruption unit occur in the middle of
 * an address we need to do two different loops to find xor groups.  We'll
 * call this the "upper" loop and the "lower" loop.
 */

#define UPPER_OFFSET	(CORRUPTION_UNIT_OFFSET + CORRUPTION_UNIT_BITS)
#define UPPER_LOOPS	(MEM_SIZE / (1 << UPPER_OFFSET))
#define LOWER_OFFSET	CHUNK_BITS
#define LOWER_LOOPS	(1 << (CORRUPTION_UNIT_OFFSET - LOWER_OFFSET))

/*
 * We'll reserve one of the corruption units for storing xor.
 * Could be anything 0 - CORRUPTION_UNIT_COUNT but we should make
 * sure it doesn't collide with other needs on physical memory.
 *
 * TODO: could actually loop over these since it appears that bitfix_reserve()
 * can detect conflicts.
 */
#define XOR_CORRUPTION_UNIT_NUM		(CORRUPTION_UNIT_COUNT / 2)


/**
 * Tell whether the two regions overlap at all.
 *
 * If there's any overlap between the region ptr..ptr+size and
 * what..what+whatsz then we'll return true.
 *
 * @ptr: Start of region 1.
 * @size: Size of region 1.
 * @what: Start of region 2.
 * @whatsz: Size of region 2.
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
 * Get the address of the given superchunk in the xor corruption unit.
 *
 * @superchunk_num: The superchunk to get.
 * @return: The physical base address of the given superchunk in the xor
 * 	corruption unit.
 */

static phys_addr_t bitfix_get_xor_superchunk_addr(int superchunk_num)
{
	phys_addr_t upper_base_addr = SDRAM_BASE + \
		(superchunk_num << UPPER_OFFSET);
	phys_addr_t xor_superchunk_addr = upper_base_addr +
		(XOR_CORRUPTION_UNIT_NUM << CORRUPTION_UNIT_OFFSET);

	return xor_superchunk_addr;
}


/**
 * Return the corruption unit of the given chunk.
 *
 * @chunk: Address of a chunk.
 * @return: The corruption unit it belongs to.
 *
 */
static u32 bitfix_get_corruption_unit(phys_addr_t chunk)
{
	return (chunk & CORRUPTION_UNIT_MASK) >> CORRUPTION_UNIT_OFFSET;
}

/**
 * Run xor on the given page; storing in the given corruption unit.
 *
 * We'll xor the given page into the equivalnet page in the given corruption
 * unit.
 *
 * @page_addr: The address of the page to read.
 * @dest_corruption_unit: The corruption unit to store into.
 */

static void bitfix_xor_page(phys_addr_t page_addr, u32 dest_corruption_unit)
{
	phys_addr_t dest_page_addr = (page_addr & ~CORRUPTION_UNIT_MASK) |
		(dest_corruption_unit << CORRUPTION_UNIT_OFFSET);
	u32 *virt_page = kmap_atomic(phys_to_page(page_addr));
	u32 *virt_dest_page = kmap_atomic(phys_to_page(dest_page_addr));
	int word_num;

	BUG_ON(page_addr & ~PAGE_MASK);
	BUG_ON(dest_page_addr == page_addr);

	for (word_num = 0; word_num < PAGE_SIZE / 4; word_num++)
		virt_dest_page[word_num] ^= virt_page[word_num];

	kunmap_atomic(virt_page);
	kunmap_atomic(virt_dest_page);
}

/**
 * Process the given page for bitfixing.
 *
 * The bitfix contract looks something like this:
 * - Only pages that have been processed can be recovered.
 * - If a page isn't processed then the skip_fn passed to bitfix_recover_chunk()
 *   should indicate that it was skipped.
 * - You should never process a page that overlaps bitfix reserved memory.
 *   See bitfix_does_overlap_reserved().
 * - AT THE MOMENT: Either all pages in a chunk need to be processed or none
 *   of them should be.  We could change this assumption.  If we did, we'd
 *   want to change where we call skip_fn()--we'd want to call it page-by-
 *   page instead of on a chunk-by-chunk.
 */

void bitfix_process_page(phys_addr_t page_addr)
{
	u32 corruption_unit;

	if (!bitfix_enabled)
		return;

	corruption_unit = bitfix_get_corruption_unit(page_addr);
	BUG_ON(corruption_unit == XOR_CORRUPTION_UNIT_NUM);

	bitfix_xor_page(page_addr, XOR_CORRUPTION_UNIT_NUM);
}

static void bitfix_compare(phys_addr_t addr, const u32 *orig,
			   const u32 *recovered)
{
	int i;

	for (i = 0; i < PAGE_SIZE/4; i++)
		if (orig[i] != recovered[i])
			pr_info("...fixed 0x%08x from 0x%08x to 0x%08x\n",
				addr + (i * 4), orig[i], recovered[i]);
}

/**
 * Run xor on an xor group, storing the result in one chunk in the group.
 *
 * @dest_chunk: Address of the start of the chunk to store the xor in.
 * 	When we're doing our original computations this will be the last chunk
 * 	in the xor group.  If we're recoving this will be the start of the
 * 	bad chunk.
 * @skip_fn: (NOTE: we will never skip chunks in the XOR_CORRUPTION_UNIT_NUM)
 */
static void bitfix_process_xor_group(phys_addr_t dest_chunk,
				     bitfix_skip_fn_t skip_fn)
{
	const u32 dest_corruption_unit = bitfix_get_corruption_unit(dest_chunk);
	u32 corruption_unit;

	BUG_ON(skip_fn(dest_chunk, CHUNK_SIZE));

	for (corruption_unit = 0; corruption_unit < CORRUPTION_UNIT_COUNT;
	     corruption_unit++)
	{
		phys_addr_t this_chunk = (dest_chunk & ~CORRUPTION_UNIT_MASK) |
			(corruption_unit << CORRUPTION_UNIT_OFFSET);
		u32 page_num;

		if (corruption_unit == dest_corruption_unit)
			continue;

		if ((corruption_unit != XOR_CORRUPTION_UNIT_NUM) &&
		    skip_fn(this_chunk, CHUNK_SIZE)) {
			pr_info("DOUG: skip chunk at %08x\n", this_chunk);
			continue;
		}

		for (page_num = 0; page_num < (CHUNK_SIZE / PAGE_SIZE); page_num++) {
			phys_addr_t this_page = this_chunk + page_num * PAGE_SIZE;
			bitfix_xor_page(this_page, dest_corruption_unit);
		}
	}
}


// TODO: Take in a mask to only recover some addresses.  This could help
// us handle double-bit errors???
void bitfix_recover_chunk(phys_addr_t failed_addr, bitfix_skip_fn_t skip_fn)
{
	const phys_addr_t bad_chunk_addr = failed_addr & ~(CHUNK_MASK);
	int page_num;

	pr_info("%s: Attempting recovery at %08x\n", __func__, failed_addr);

	/*
	 * Clear each page in prep for xor to recover.  Keep a copy for
	 * comparison purposes.
	 */
	for (page_num = 0; page_num < PAGES_PER_CHUNK; page_num++) {
		u32 offset = page_num * PAGE_SIZE;
		phys_addr_t addr = bad_chunk_addr + offset;
		char *virt;

		virt = kmap_atomic(phys_to_page(addr));

		if (compare_chunk != NULL)
			memcpy(compare_chunk + offset, virt, PAGE_SIZE);

		clear_page(virt);

		kunmap_atomic((void *) virt);
	}

	bitfix_process_xor_group(bad_chunk_addr, skip_fn);

	/*
	 * Do comparisons to characterize the corruption.
	 */
	if (compare_chunk != NULL) {
		for (page_num = 0; page_num < PAGES_PER_CHUNK; page_num++) {
			u32 offset = page_num * PAGE_SIZE;
			phys_addr_t addr = bad_chunk_addr + offset;
			char *virt;

			virt = kmap_atomic(phys_to_page(addr));
			bitfix_compare(addr,
				       (u32 *) (compare_chunk + offset),
				       (u32 *) virt);
			kunmap_atomic((void *) virt);
		}
	}
}

void bitfix_prepare(void)
{
	int upper_i;

	if (!bitfix_enabled)
		return;

	/*
	 * pm_check should already be enabled; but re-set chunk size just
	 * in case someone was playing around with sysfs.
	 */
	s3c_pm_check_enable(true, CHUNK_SIZE);

	/*
	 * TODO: if we chunk-align this then we should be able to bitfix better.
	 * That's because we don't allow bitfixing of anything that has a chunk
	 * that overlaps this memory.
	 */
	compare_chunk = kmalloc(CHUNK_SIZE, GFP_KERNEL);

	for (upper_i = 0; upper_i < UPPER_LOOPS; upper_i++) {
		void *virt;
		phys_addr_t upper_base_addr = SDRAM_BASE + \
			(upper_i << UPPER_OFFSET);
		phys_addr_t xor_superchunk_addr = upper_base_addr +
			(XOR_CORRUPTION_UNIT_NUM << CORRUPTION_UNIT_OFFSET);

		u32 lower_i;

		for (lower_i = 0; lower_i < (SUPERCHUNK_SIZE / PAGE_SIZE); lower_i++) {
			phys_addr_t addr = xor_superchunk_addr + (lower_i * PAGE_SIZE);

			virt = kmap_atomic(phys_to_page(addr));
			memset(virt, 0, PAGE_SIZE);
			kunmap_atomic((void *) virt);
		}
	}
}

void bitfix_finish(void)
{
	kfree(compare_chunk);
	compare_chunk = NULL;
}

bool bitfix_does_overlap_reserved(phys_addr_t phys, unsigned long len)
{
	int upper_i;

	if (!bitfix_enabled)
		return false;

	for (upper_i = 0; upper_i < UPPER_LOOPS; upper_i++) {
		phys_addr_t upper_base_addr = SDRAM_BASE + \
			(upper_i << UPPER_OFFSET);
		phys_addr_t xor_superchunk_addr = upper_base_addr +
			(XOR_CORRUPTION_UNIT_NUM << CORRUPTION_UNIT_OFFSET);

		if (in_region(phys, len, xor_superchunk_addr, SUPERCHUNK_SIZE))
		    return true;
	}

	if ((compare_chunk != NULL) &&
	    in_region(phys, len, virt_to_phys(compare_chunk), CHUNK_SIZE))
		return true;

	return false;
}

/**
 * Scan the device tree looking for devices that need bitfix.
 *
 * We only run on a single version of the readonly firmware that has the
 * issue we're trying to fix.  We can find the readonly firmware in:
 * 	firmware/chromeos/readonly-firmware-version
 * We want to match exactly:
 * 	Google_Snow.2695.90.0
 */
static int __init init_dt_scan_bitfix(unsigned long node, const char *uname,
				      int depth, void *data)
{
	bool *is_needed = data;
	const char *version;

	/*
	 * Shouldn't be any other nodes called readonly-firmware-version, so
	 * don't bother checking the whole path.
	 */
	version = of_get_flat_dt_prop(node, "readonly-firmware-version", NULL);
	if (version == NULL) {
		return 0;
	}

	*is_needed = strcmp(version, "Google_Snow.2695.90.0") == 0;

	return 0;
}

/**
 * Return whether bitfix is needed on this platform.
 */
static bool bitfix_is_needed(void)
{
	bool is_needed = false;

	of_scan_flat_dt(init_dt_scan_bitfix, &is_needed);
	return is_needed;
}

/**
 * Reserve memory for bitfix; call from platform reserve code.
 *
 * This function will auto-detect whether bitfix is needed and will disable
 * all bitfix functionality if it's not.
 */

void __init bitfix_reserve(void)
{
	int i;
	int ret;

	if (!bitfix_is_needed()) {
		/* TEST ONLY! */
		pr_err("DOUG: Enabling bitfix even though it's not needed\n");
		//return;
	}
	bitfix_enabled = true;

	for (i = 0; i < UPPER_LOOPS; i++) {
		phys_addr_t xor_superchunk_addr = bitfix_get_xor_superchunk_addr(i);
		bool was_reserved;

		pr_debug("%s: trying to reserve %08x@%08x\n",
			__func__, SUPERCHUNK_SIZE, xor_superchunk_addr);
		was_reserved = memblock_is_region_reserved(xor_superchunk_addr,
			SUPERCHUNK_SIZE);
		if (was_reserved) {
			pr_err("%s: memory already reserved %08x@%08x\n",
				__func__, SUPERCHUNK_SIZE, xor_superchunk_addr);
			goto error;
		}

		ret = memblock_reserve(xor_superchunk_addr, SUPERCHUNK_SIZE);
		if (ret) {
			pr_err("%s: memblock_reserve fail (%d) %08x@%08x\n",
				__func__, ret, SUPERCHUNK_SIZE,
				xor_superchunk_addr);
			goto error;
		}
	}
	pr_info("%s: Reserved %08lx bytes\n", __func__,
		SUPERCHUNK_SIZE * UPPER_LOOPS);

	/* We need pm_check enabled and need a matching chunk_size */
	s3c_pm_check_enable(true, CHUNK_SIZE);

	return;
error:
	/*
	 * If we detected that we needed bitfix code and we couldn't init
	 * then that's a serious problem.  Dump stack so it's pretty obvious.
	 */
	WARN_ON(true);

	for (i--; i >= 0; i--) {
		phys_addr_t xor_superchunk_addr = bitfix_get_xor_superchunk_addr(i);
		ret = memblock_free(xor_superchunk_addr, SUPERCHUNK_SIZE);
		WARN_ON(ret);
	}
	bitfix_enabled = false;

	__memblock_dump_all();
}
