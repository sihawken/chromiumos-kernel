/*
 * Test code for bitfix-snow.c; run with bitfix-test.sh
 *
 * Not super clean code but useful as a quick test.  You can run this in a
 * desktop environment to get do some basic testing on the bitfix algorithms.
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

#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <sys/mman.h>
#include <sys/types.h>

typedef int bool;
typedef unsigned char u8;
typedef unsigned int u32;
typedef unsigned long addr_t;	/* Integer type big enough to hold pointer */
typedef u32 phys_addr_t;

u32 *mem;

#define phys_to_virt(addr)	((void*) &(mem[((phys_addr_t)(addr) - \
				               SDRAM_BASE) / 4]))
#define virt_to_phys(addr)	((phys_addr_t)((char *)(addr) - (char *)mem))

#define pr_err			printf
#define pr_info			printf
#define pr_debug(...)		do { ; } while (0)

#define phys_to_page(addr)	(addr)
#define kmap_atomic(page)	(phys_to_virt(page))
#define kunmap_atomic(virt)

#define BUG_ON(x)		assert(!(x))
#define WARN_ON(x)		assert(!(x))
#define WARN_ON_ONCE		WARN_ON

#define PAGE_SIZE		4096
#define PAGE_MASK		(~(PAGE_SIZE-1))

#define false 			0
#define true			(!false)
#define __init

#define ARRAY_SIZE(x) (sizeof(x) / sizeof((x)[0]))

#define CONFIG_SNOW_BITFIX

#include "bitfix-snow.h"


int memblock_reserve(phys_addr_t base, phys_addr_t size)
{
	return 0;
}
void __memblock_dump_all(void)
{
	return;
}
int memblock_free(phys_addr_t base, phys_addr_t size)
{
	return 0;
}
int memblock_is_region_reserved(phys_addr_t base, phys_addr_t size)
{
	return 0;
}

void s3c_pm_check_set_enable(bool enable)
{
	;
}

void s3c_pm_check_set_chunksize(int chunk_size)
{
	;
}

int __init of_scan_flat_dt(int (*it)(unsigned long node,
				     const char *uname, int depth,
				     void *data),
			   void *data)
{
	return -1;
}

void *__init of_get_flat_dt_prop(unsigned long node, const char *name,
				 unsigned long *size)
{
	return NULL;
}

#define clear_page(addr)	memset(addr, 0, PAGE_SIZE)
#define kmalloc(size, flags)	malloc(size)
#define kzalloc(size, flags)	calloc(size, 1)
#define kfree(addr)		free(addr)

#define CONFIG_SAMSUNG_PM_CHECK_CHUNKSIZE	8


/* Auto-generated from bitfix-snow.c */
#include "bitfix-snow.inc"


static u32 val_for_addr(phys_addr_t addr)
{
	return addr;
}

static void fill_pages(void)
{
	int i;

	for (i = 0; i < MEM_SIZE/4; i++) {
		u32 *p = phys_to_virt(SDRAM_BASE + i*4);
		*p = val_for_addr(SDRAM_BASE + i*4);
	}
}

u32 phys_addrs_to_corrupt[] = {
	0xbd732638,
	0xbd732b5c,
	0xbd732d30,
	0xbd732d5c,
	0xbd732e2c,
	0xbd732f1c,
	0xbd733170,
	0xbd733608,
	0xbd733670,
	0xbd733e54,
	0xbd733f08,
	0xbd733f4c,
	0xb573604c,
	0xb5736b7c,
	0xb573710c,
	0xb573724c,
	0xb573770c,
	0xb5737a18,
	0xb5737b74,
	0xb1734760,
	0xb1734f58,
	0xb1735078,
	0xb1735510,
	0xb1735644,
	0xb1735e7c,
	0xad73a02c,
	0xad73a12c,
	0xad73a26c,
	0xad73a40c,
	0xad73a550,
	0xad73a608,
	0xad73b208,
	0xad73b978,
	0xad73bd1c,
	0xad73bd68,
	0xad73be70,
	0xa9738654,
	0xa973892c,
	0xa9738d78,
	0xa973927c,
	0xa973976c,
	0xa173c468,
	0xa173c73c,
	0xa173cc0c,
	0xa173ce0c,
	0xa173d70c,
	0xa173dd18,
	0x7d73222c,
	0x7d732808,
	0x7d732914,
	0x7d732960,
	0x7d733178,
	0x75737458,
	0x7173475c,
	0x71734b58,
	0x71734c50,
	0x71734d3c,
	0x71734d5c,
	0x71735570,
	0x71735968,
	0x71735f54,
	0x6d73a078,
	0x6d73a278,
	0x6d73ac44,
	0x6d73b31c,
	0x6d73ba44,
	0x6d73bb38,
	0x6d73bc1c,
	0x6d73bd30,
	0x6d73bf14,
	0x69738208,
	0x6973902c,
	0x69739130,
	0x69739208,
	0x69739c50,
};
u32 num_phys_addrs_to_corrupt = sizeof(phys_addrs_to_corrupt) /
	sizeof(phys_addrs_to_corrupt[0]);

/*
 * Want some of these in the same xor group as corruption.
 *
 * TODO: add more.
 *
 */
u32 test_skip_ranges[][2] = {
	{
		(0xbd732638 & ~CORRUPTION_UNIT_MASK) |
		(6 << CORRUPTION_UNIT_OFFSET),
		100
	},
};

bool should_skip(phys_addr_t addr, u32 size)
{
	int i;

	if (bitfix_does_overlap_reserved(addr, size))
		return true;

	for (i = 0; i < ARRAY_SIZE(test_skip_ranges); i++)
		if (in_region(addr, size,
			      test_skip_ranges[i][0],
			      test_skip_ranges[i][1]))
			return true;
	return false;
}

/*
 * This is similar code to what we'll be doing for real
 */
static void bitfix_compute_xors(void)
{
	phys_addr_t chunk_addr;

	bitfix_enabled = true;
	bitfix_prepare();

	for (chunk_addr = SDRAM_BASE; chunk_addr < SDRAM_BASE + MEM_SIZE;
	     chunk_addr += CHUNK_SIZE) {
		int page_num;

		u32 corruption_unit = bitfix_get_corruption_unit(chunk_addr);
		if (corruption_unit == XOR_CORRUPTION_UNIT_NUM)
			continue;

		/* Skip decision happens chunk at a time right now */
		if (should_skip(chunk_addr, CHUNK_SIZE)) {
			printf("compute skip %08x\n", chunk_addr);
			continue;
		}

		for (page_num = 0; page_num < PAGES_PER_CHUNK; page_num++) {
			phys_addr_t page_addr = chunk_addr +
				page_num * PAGE_SIZE;
			bitfix_process_page(page_addr);
		}
	}
}

void test_corruption(void)
{
	int i;
	int any_fail = 0;

	for (i = 0; i < num_phys_addrs_to_corrupt; i++) {
		u32 addr = phys_addrs_to_corrupt[i];
		u32 *p = phys_to_virt(addr);
		*p = 0xbadc0de1;
	}

	for (i = 0; i < num_phys_addrs_to_corrupt; i++) {
		u32 addr = phys_addrs_to_corrupt[i];
		bitfix_recover_chunk(addr, should_skip);
	}

	for (i = 0; i < num_phys_addrs_to_corrupt; i++) {
		u32 addr = phys_addrs_to_corrupt[i];
		u32 *p = phys_to_virt(addr);
		if (*p != val_for_addr(addr)) {
			printf("Fail @ 0x%08x: 0x%08x should be 0x%08x\n",
			       addr, *p, val_for_addr(addr));
			any_fail = 1;
		}
	}

	if (!any_fail) {
		printf("All pass!\n");
	}
}

int main (int argc, char** argv)
{
	int fd;

	/* Should pass file to use as 'memory' as the one-and-only argument */
	if (argc < 2) {
		printf("Bad args\n");
		return -1;
	}

	/* Open "memory" file */
	fd = open(argv[1], O_RDWR | O_CREAT, S_IWUSR | S_IRUSR);
	if (fd == -1) {
		printf("Couldn't open %s\n", argv[1]);
		return -1;
	}
	ftruncate(fd, MEM_SIZE);

	/* Use 'mmap' to create memory. */
        mem = mmap(NULL, MEM_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (mem == NULL) {
		printf("Couldn't map\n");
		return -1;
	}

	fill_pages();

	bitfix_compute_xors();

	test_corruption();

	return 0;
}
