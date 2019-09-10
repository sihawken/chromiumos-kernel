/*
 * Squashfs - a compressed read only filesystem for Linux
 *
 * Copyright (c) 2002, 2003, 2004, 2005, 2006, 2007, 2008
 * Phillip Lougher <phillip@squashfs.org.uk>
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
#include <linux/bio.h>
#include <linux/pagemap.h>

#include "squashfs_fs.h"
#include "squashfs_fs_sb.h"
#include "squashfs.h"
#include "decompressor.h"
#include "page_actor.h"

struct squashfs_bio_request {
	struct buffer_head **bh;
	int bh_start;
	int bh_len;
};

/*
 * Returns the amount of bytes copied to the page actor or an error as
 * a negative number.
 */
static int squashfs_bh_to_actor(struct buffer_head **bh, int nr_buffers,
				struct squashfs_page_actor *actor,
				int blk_offset, int req_length, int blk_size)
{
	int bytes_to_copy, copied_bytes = 0;
	int actor_offset = 0, bh_offset = 0;
	const int input_size = nr_buffers * blk_size;
	const int output_capacity = actor->pages * PAGE_SIZE;
	void *actor_addr = squashfs_first_page(actor);

	if (blk_offset + req_length > input_size ||
	    req_length > output_capacity)
		return -EIO;

	while (copied_bytes < req_length) {
		bytes_to_copy = min_t(int, blk_size - blk_offset,
				      PAGE_SIZE - actor_offset);
		bytes_to_copy = min_t(int, bytes_to_copy,
				      req_length - copied_bytes);
		memcpy(actor_addr + actor_offset,
		       bh[bh_offset]->b_data + blk_offset, bytes_to_copy);

		actor_offset += bytes_to_copy;
		copied_bytes += bytes_to_copy;
		blk_offset += bytes_to_copy;

		if (actor_offset >= PAGE_SIZE) {
			actor_offset = 0;
			actor_addr = squashfs_next_page(actor);
		}
		if (blk_offset >= blk_size) {
			blk_offset = 0;
			++bh_offset;
		}
	}
	squashfs_finish_page(actor);
	return copied_bytes;
}

static void squashfs_bio_end_io(struct bio *bio)
{
	struct squashfs_bio_request *bio_req = bio->bi_private;
	blk_status_t error = bio->bi_status;
	int i;

	bio_put(bio);

	for (i = bio_req->bh_start; i < bio_req->bh_start + bio_req->bh_len;
	     ++i) {
		if (error)
			clear_buffer_uptodate(bio_req->bh[i]);
		else
			set_buffer_uptodate(bio_req->bh[i]);
		unlock_buffer(bio_req->bh[i]);
	}
	kfree(bio_req);
}

static void put_bh_array(struct buffer_head **bh, int start, int len)
{
	int i;

	for (i = start; i < start + len; ++i)
		put_bh(bh[i]);
}

static struct buffer_head **
create_buffer_head_array(struct super_block *sb, int nr_buffers, u64 block)
{
	int i;
	struct buffer_head **bh;

	bh = kmalloc_array(nr_buffers, sizeof(*bh), GFP_NOIO);
	if (!bh)
		return NULL;

	for (i = 0; i < nr_buffers; ++i) {
		bh[i] = sb_getblk(sb, block + i);
		if (!bh[i]) {
			put_bh_array(bh, 0, i);
			kfree(bh);
			return NULL;
		}
	}
	return bh;
}

static void free_bh_array(struct buffer_head **bh, int nr_buffers)
{
	if (bh) {
		put_bh_array(bh, 0, nr_buffers);
		kfree(bh);
	}
}

/*
 * Returns 0 on success and fills bh_ptr, nr_buffers and block_offset. An error
 * is otherwise returned as a negative number. Note that the caller must free
 * *bh_ptr on success.
 */
static int squashfs_bio_read(struct super_block *sb, u64 index, int length,
			     struct buffer_head ***bh_ptr, int *nr_buffers,
			     int *block_offset)
{
	struct bio *bio = NULL;
	struct buffer_head *bh, **bh_array;
	struct squashfs_bio_request *bio_req = NULL;
	int i, prev_block = 0;

	struct squashfs_sb_info *msblk = sb->s_fs_info;
	const u64 read_start = round_down(index, msblk->devblksize);
	const sector_t block = read_start >> msblk->devblksize_log2;

	const u64 read_end = round_up(index + length, msblk->devblksize);
	const sector_t block_end = read_end >> msblk->devblksize_log2;

	const int blksz = msblk->devblksize;
	const int bio_max_pages = min_t(int, block_end - block, BIO_MAX_PAGES);
	int offset = read_start - round_down(index, PAGE_SIZE);
	int res;

	*block_offset = index & ((1 << msblk->devblksize_log2) - 1);
	*nr_buffers = block_end - block;
	bh_array = create_buffer_head_array(sb, *nr_buffers, block);
	*bh_ptr = bh_array;
	if (!bh_array)
		return -ENOMEM;

	/* Create and submit the BIOs */
	for (i = 0; i < *nr_buffers; ++i, offset += blksz) {
		bh = bh_array[i];
		lock_buffer(bh);
		if (buffer_uptodate(bh)) {
			unlock_buffer(bh);
			continue;
		}
		offset %= PAGE_SIZE;

		/* Append the buffer to the current BIO if it is contiguous */
		if (bio && bio_req && prev_block + 1 == i) {
			if (bio_add_page(bio, bh->b_page, blksz, offset)) {
				bio_req->bh_len++;
				prev_block = i;
				continue;
			}
		}

		/* Otherwise, submit the current BIO and create a new one */
		if (bio)
			submit_bio(bio);

		bio_req = kzalloc(sizeof(struct squashfs_bio_request),
				  GFP_NOIO);
		bio = bio_req ? bio_alloc(GFP_NOIO, bio_max_pages) : NULL;
		if (!bio) {
			kfree(bio_req);
			unlock_buffer(bh);
			res = -ENOMEM;
			goto cleanup;
		}

		bio_set_dev(bio, sb->s_bdev);
		bio->bi_iter.bi_sector = (block + i) * (msblk->devblksize >> 9);
		bio->bi_private = bio_req;
		bio->bi_end_io = squashfs_bio_end_io;
		bio->bi_opf = READ;

		bio_req->bh = bh_array;
		bio_req->bh_start = i;
		bio_req->bh_len = 1;
		bio_add_page(bio, bh->b_page, blksz, offset);
		prev_block = i;
	}
	if (bio)
		submit_bio(bio);

	res = 0;

cleanup:
	for (i = 0; i < *nr_buffers; ++i) {
		wait_on_buffer(bh_array[i]);
		if (!buffer_uptodate(bh_array[i]) && res == 0)
			res = -EIO;
	}
	if (res) {
		free_bh_array(bh_array, *nr_buffers);
		*bh_ptr = NULL;
	}
	return res;
}

/*
 * Read and decompress a metadata block or datablock.  Length is non-zero
 * if a datablock is being read (the size is stored elsewhere in the
 * filesystem), otherwise the length is obtained from the first two bytes of
 * the metadata block.  A bit in the length field indicates if the block
 * is stored uncompressed in the filesystem (usually because compression
 * generated a larger block - this does occasionally happen with compression
 * algorithms).
 */
int squashfs_read_data(struct super_block *sb, u64 index, int length,
		       u64 *next_index, struct squashfs_page_actor *output)
{
	struct squashfs_sb_info *msblk = sb->s_fs_info;
	int res;
	struct buffer_head **bh = NULL;
	int nr_buffers;
	int compressed;
	int offset;

	if (length == 0) {
		/*
		 * Metadata block.
		 */
		length = 2;
		if (index + length > msblk->bytes_used) {
			res = -EIO;
			goto out;
		}
		res = squashfs_bio_read(sb, index, length, &bh, &nr_buffers,
					&offset);
		if (res)
			goto out;

		/* Extract the length of the metadata block */
		length = (u8) bh[0]->b_data[offset];
		length |= offset == msblk->devblksize - 1
			? (u8) bh[1]->b_data[0] << 8
			: (u8) bh[0]->b_data[offset + 1] << 8;

		compressed = SQUASHFS_COMPRESSED(length);
		length = SQUASHFS_COMPRESSED_SIZE(length);

		free_bh_array(bh, nr_buffers);
		bh = NULL;
		index += 2;
	} else {
		/*
		 * Data block.
		 */
		compressed = SQUASHFS_COMPRESSED_BLOCK(length);
		length = SQUASHFS_COMPRESSED_SIZE_BLOCK(length);
	}
	if (next_index)
		*next_index = index + length;

	res = squashfs_bio_read(sb, index, length, &bh, &nr_buffers, &offset);
	if (res)
		goto out;

	if (compressed) {
		if (!msblk->stream) {
			res = -EIO;
			goto out;
		}
		/* Note that this calls put_bh() */
		res = squashfs_decompress(msblk, bh, nr_buffers, offset, length,
					  output);
		kfree(bh);
		bh = NULL;
	} else {
		res = squashfs_bh_to_actor(bh, nr_buffers, output, offset,
					   length, msblk->devblksize);
	}
out:
	TRACE("compressed=%d index=%lld length=%d next_index=%lld result=%d\n",
	      compressed, index, length, next_index ? *next_index : -1, res);

	free_bh_array(bh, nr_buffers);

	if (res < 0)
		ERROR("Failed to read block 0x%llx\n", index);
	return res;
}
