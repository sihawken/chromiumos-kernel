/*
 * Squashfs - a compressed read only filesystem for Linux
 *
 * Copyright (c) 2002, 2003, 2004, 2005, 2006, 2007, 2008
 * Phillip Lougher <phillip@lougher.demon.co.uk>
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2,
 * or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 *
 * block.c
 */

/*
 * This file implements the low-level routines to read and decompress
 * datablocks and metadata blocks.
 */

#include <linux/fs.h>
#include <linux/vfs.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/buffer_head.h>
#include <linux/mpage.h>
#include <linux/sched.h>

#include "squashfs_fs.h"
#include "squashfs_fs_sb.h"
#include "squashfs.h"
#include "decompressor.h"

/* we don't need to initialize the buffer head completely.
 * all we need is to set what is required by do_mpage_readpage(). */
static int get_block(struct inode *inode, sector_t iblock,
		     struct buffer_head *bh_result, int create)
{
	struct super_block *sb = inode->i_sb;
	set_buffer_mapped(bh_result);
	bh_result->b_bdev = inode->i_bdev;
	bh_result->b_blocknr = iblock;
	bh_result->b_size = sb->s_blocksize;
	return 0;
}

static int read_mpages(struct super_block *sb, int length, u64 index)
{
	LIST_HEAD(pages);
	int nr_pages, i, j;
	pgoff_t page_offset;
	struct block_device *bdev = sb->s_bdev;

	length = ((((index + length) >> PAGE_CACHE_SHIFT) /* the last page */
		- (index >> PAGE_CACHE_SHIFT)) /* the first page */
		+ 1) << PAGE_CACHE_SHIFT;
	nr_pages = length >> PAGE_CACHE_SHIFT;

	for (page_offset = index >> PAGE_CACHE_SHIFT, i = 0;
			i < nr_pages; i++) {
		struct page *page = page_cache_alloc(bdev->bd_inode->i_mapping);
		if (page == NULL)
			goto nomem;

		page->index = page_offset + i;
		list_add(&page->lru, &pages);
	}

	/* mpage_readpages will remove the page from the page list
	 * when it adds the page to the page cache. */
	mpage_readpages(bdev->bd_inode->i_mapping, &pages, nr_pages, get_block);
	return nr_pages;

nomem:
	printk(KERN_ERR "not enough memory\n");
	for (j = 0; j < i; j++) {
		struct page *page = list_entry(pages.prev, struct page, lru);
		page_cache_release(page);
	}
	return -1;
}

struct page *wait_on_page(struct address_space *mapping, struct page *page)
{
	int err;

	err = lock_page_killable(page);
	if (unlikely(err)) {
		printk(KERN_ERR "can't unlock the page\n");
		return NULL;
	}

	if (page->mapping == NULL) {
		unlock_page(page);
		page_cache_release(page);
		page = page_cache_alloc(mapping);
		if (page == NULL)
			return NULL;
		goto read_again;
	}

	/* the page is read successfully. */
	if (PageUptodate(page)) {
		unlock_page(page);
		return page;
	}

	ClearPageError(page);
	printk(KERN_INFO "try to read the page again\n");
read_again:
	/* the read will unlock the page. */
	err = mpage_readpage(page, get_block);
	if (unlikely(err))
		return NULL;

	if (!PageUptodate(page)) {
		err = lock_page_killable(page);
		if (unlikely(err))
			return NULL;

		if (PageUptodate(page)) {
			unlock_page(page);
			return page;
		}

		if (page->mapping == NULL) {
			unlock_page(page);
			page_cache_release(page);
			page = page_cache_alloc(mapping);
			if (page == NULL)
				return NULL;
			goto read_again;
		}
		unlock_page(page);
	}

	printk(KERN_ERR "get a page not up-to-date\n");
	return NULL;
}

/*
 * Read the metadata block length, this is stored in the first two
 * bytes of the metadata block.
 */
static int get_block_length(struct super_block *sb,
			u64 *cur_index, int *offset, int *length)
{
	struct squashfs_sb_info *msblk = sb->s_fs_info;
	struct page *page;
	int npages;
	struct address_space *mapping = sb->s_bdev->bd_inode->i_mapping;

	npages = read_mpages(sb, PAGE_CACHE_SIZE,
			(*cur_index) << PAGE_CACHE_SHIFT);
	if (npages < 0)
		return -1;

	page = find_get_page(mapping, *cur_index);
	if (page == NULL)
		return -1;
	page = wait_on_page(mapping, page);
	if (page == NULL) {
		page_cache_release(page);
		return -1;
	}

	if (PAGE_CACHE_SIZE - *offset == 1) {
		unsigned char *kaddr = kmap_atomic(page, KM_USER0);

		*length = kaddr[*offset];
		kunmap_atomic(kaddr, KM_USER0);
		page_cache_release(page);

		(*cur_index)++;
		npages = read_mpages(sb, PAGE_CACHE_SIZE,
				(*cur_index) << PAGE_CACHE_SHIFT);
		if (npages < 0)
			return -1;

		page = find_get_page(mapping, *cur_index);
		if (page == NULL)
			return -1;
		page = wait_on_page(mapping, page);
		if (page == NULL) {
			page_cache_release(page);
			return -1;
		}

		kaddr = kmap_atomic(page, KM_USER0);
		*length |= kaddr[0];
		kunmap_atomic(kaddr, KM_USER0);
		page_cache_release(page);
		*offset = 1;
	} else {
		unsigned char *kaddr = kmap_atomic(page, KM_USER0);

		*length = kaddr[*offset] | (kaddr[*offset + 1] << 8);
		kunmap_atomic(kaddr, KM_USER0);
		page_cache_release(page);

		*offset += 2;

		if (*offset == msblk->devblksize) {
			(*cur_index)++;
			npages = read_mpages(sb, PAGE_CACHE_SIZE,
					(*cur_index) << PAGE_CACHE_SHIFT);
			if (npages < 0)
				return -1;
			*offset = 0;
		}
	}

	return 0;
}

/*
 * Read and decompress a metadata block or datablock.  Length is non-zero
 * if a datablock is being read (the size is stored elsewhere in the
 * filesystem), otherwise the length is obtained from the first two bytes of
 * the metadata block.  A bit in the length field indicates if the block
 * is stored uncompressed in the filesystem (usually because compression
 * generated a larger block - this does occasionally happen with zlib).
 */
int squashfs_read_data(struct super_block *sb, void **buffer, u64 index,
			int length, u64 *next_index, int srclength,
			int dst_npages)
{
	struct squashfs_sb_info *msblk = sb->s_fs_info;
	int bytes, compressed;
	int npages;
	struct address_space *mapping = sb->s_bdev->bd_inode->i_mapping;

	if (length) {
		/*
		 * Datablock.
		 */
		compressed = SQUASHFS_COMPRESSED_BLOCK(length);
		length = SQUASHFS_COMPRESSED_SIZE_BLOCK(length);
		if (next_index)
			*next_index = index + length;

		TRACE("Block @ 0x%llx, %scompressed size %d, src size %d\n",
			index, compressed ? "" : "un", length, srclength);

		if (length < 0 || length > srclength ||
				(index + length) > msblk->bytes_used)
			goto read_failure;

		npages = read_mpages(sb, length, index);
		if (npages < 0)
			goto read_failure;
	} else {
		/*
		 * Metadata block.
		 */
		int offset = index & (PAGE_CACHE_SIZE - 1);
		u64 cur_index = index >> PAGE_CACHE_SHIFT;

		if ((index + 2) > msblk->bytes_used)
			goto read_failure;

		if (get_block_length(sb, &cur_index, &offset, &length) < 0)
			goto read_failure;

		compressed = SQUASHFS_COMPRESSED(length);
		length = SQUASHFS_COMPRESSED_SIZE(length);
		if (next_index)
			*next_index = index + length + 2;

		TRACE("Block @ 0x%llx, %scompressed size %d\n", index,
				compressed ? "" : "un", length);

		if (length < 0 || length > srclength ||
					(index + length) > msblk->bytes_used)
			goto read_failure;

		index = (cur_index << PAGE_CACHE_SHIFT) + offset;
		npages = 0;
		if (length - (PAGE_CACHE_SIZE - offset) > 0) {
			npages = read_mpages(sb, length
					- (PAGE_CACHE_SIZE - offset),
					(cur_index + 1) << PAGE_CACHE_SHIFT);
			if (npages < 0)
				goto read_failure;
		}
		/* we have read a page in get_block_length. */
		npages++;
	}

	if (compressed) {
		if (msblk->decompressor->decompress_page) {
			length = msblk->decompressor->decompress_page(sb,
					buffer, npages, index, length,
					srclength, dst_npages);
			if (length < 0)
				goto read_failure;
		} else
			goto read_failure;
	} else {
		/* copy the data from the page cache to the local buffer. */
		int i, to_offset, from_offset, to_page;
		u64 page_index = index >> PAGE_CACHE_SHIFT;

		from_offset = index & (PAGE_CACHE_SIZE - 1);
		to_offset = 0;
		to_page = 0;
		bytes = length;
		length = 0;
		for (i = 0; i < npages && bytes > 0; i++) {
			void *kaddr;
			struct page *page;

			page = find_get_page(mapping, page_index + i);
			if (page == NULL)
				goto read_failure;
			page = wait_on_page(mapping, page);
			if (page == NULL) {
				page_cache_release(page);
				goto read_failure;
			}

			kaddr = kmap_atomic(page, KM_USER0);
			/* copy a page from the kaddr to buffer. */
			do {
				int avail = min(PAGE_CACHE_SIZE - from_offset,
						PAGE_CACHE_SIZE - to_offset);
				avail = min(avail, bytes);
				memcpy(buffer[to_page] + to_offset,
						kaddr + from_offset, avail);
				to_offset += avail;
				from_offset += avail;
				length += avail;
				bytes -= avail;
				/* if the destination page is full,
				 * go to the next page. */
				if (to_offset == PAGE_CACHE_SIZE) {
					to_page++;
					to_offset = 0;
				}
			} while (from_offset < PAGE_CACHE_SIZE
					&& bytes > 0);
			kunmap_atomic(kaddr, KM_USER0);
			page_cache_release(page);
			/* we are going to get a new source page,
			 * and the offset will start from 0. */
			from_offset = 0;
		}
	}

	return length;

read_failure:
	ERROR("squashfs_read_data failed to read block 0x%llx\n",
					(unsigned long long) index);
	return -EIO;
}
