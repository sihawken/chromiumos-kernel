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

#include <linux/blkdev.h>
#include <linux/fs.h>
#include <linux/vfs.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/buffer_head.h>
#include <linux/bio.h>

#include "squashfs_fs.h"
#include "squashfs_fs_sb.h"
#include "squashfs.h"
#include "decompressor.h"
#include "page_actor.h"

/*
 * Returns the amount of bytes copied to the page actor.
 */
static int copy_bio_to_actor(struct bio* bio,
			     struct squashfs_page_actor *actor,
			     int offset, int req_length)
{
	int bytes_to_copy, copied_bytes = 0;
	int actor_offset = 0;
	void *actor_addr = squashfs_first_page(actor);
	int bvec_index = 0;
	struct bio_vec bvec = bio->bi_io_vec[bvec_index];

	while (actor_addr && bvec_index < bio->bi_vcnt &&
	       copied_bytes < req_length) {
		bytes_to_copy = min_t(int, bvec.bv_len - offset,
				      PAGE_SIZE - actor_offset);
		bytes_to_copy = min_t(int, bytes_to_copy,
				      req_length - copied_bytes);
		memcpy(actor_addr + actor_offset,
		       page_address(bvec.bv_page) + bvec.bv_offset + offset,
		       bytes_to_copy);

		actor_offset += bytes_to_copy;
		copied_bytes += bytes_to_copy;
		offset += bytes_to_copy;

		if (actor_offset >= PAGE_SIZE) {
			actor_offset = 0;
			actor_addr = squashfs_next_page(actor);
		}
		if (offset >= bvec.bv_len) {
			++bvec_index;
			if (bvec_index < bio->bi_vcnt) {
				bvec = bio->bi_io_vec[bvec_index];
				offset = 0;
			}
		}
	}
	squashfs_finish_page(actor);
	return copied_bytes;
}

struct bio_read_context {
	struct bio *bio;
	struct page **pages;
	int page_count;
};

static void free_bio_read_context(struct bio_read_context *bio_ctx) {
	if (bio_ctx->bio) {
		bio_put(bio_ctx->bio);
		bio_ctx->bio = NULL;
	}
	if (bio_ctx->pages) {
		int i;

		for (i = 0; i < bio_ctx->page_count; ++i)
			if (bio_ctx->pages[i])
				__free_page(bio_ctx->pages[i]);
		kfree(bio_ctx->pages);
		bio_ctx->pages = NULL;
		bio_ctx->page_count = 0;
	}
}

static int squashfs_bio_read(struct super_block *sb, u64 index, int length,
			     struct bio_read_context *bio_ctx,
			     int *block_offset)
{
	struct squashfs_sb_info *msblk = sb->s_fs_info;
	const u64 read_start = round_down(index, msblk->devblksize);
	const sector_t block = read_start >> msblk->devblksize_log2;
	const u64 read_end = round_up(index + length, msblk->devblksize);
	const sector_t block_end = read_end >> msblk->devblksize_log2;

	const int blksz = msblk->devblksize;
	const int block_count = block_end - block;
	const int bio_max_pages = min_t(int, block_count, BIO_MAX_PAGES);
	int offset = read_start - round_down(index, PAGE_SIZE);
	int res = 0;
	int i, page_index;

	memset(bio_ctx, 0, sizeof(*bio_ctx));
	*block_offset = index & ((1 << msblk->devblksize_log2) - 1);
	bio_ctx->page_count =
		(block_count * blksz + offset - 1) / PAGE_SIZE + 1;
	bio_ctx->pages =
		kzalloc(bio_ctx->page_count * sizeof(struct page *), GFP_NOIO);
	if (!bio_ctx->pages)
		return -ENOMEM;

	for (i = 0; i < bio_ctx->page_count; ++i) {
		bio_ctx->pages[i] = alloc_page(GFP_NOIO);
		if (!bio_ctx->pages[i]) {
			res = -ENOMEM;
			goto out;
		}
	}

	bio_ctx->bio = bio_alloc(GFP_NOIO, bio_max_pages);
	if (!bio_ctx->bio) {
		res = -ENOMEM;
		goto out;
	}
	bio_set_dev(bio_ctx->bio, sb->s_bdev);
	bio_ctx->bio->bi_opf = READ;
	bio_ctx->bio->bi_iter.bi_sector =
		block * (msblk->devblksize >> SECTOR_SHIFT);

	for (i = 0, page_index = 0; i < block_count; ++i) {
		if (!bio_add_page(bio_ctx->bio, bio_ctx->pages[page_index], blksz,
				  offset)) {
			res = -EIO;
			goto out;
		}
		offset += blksz;
		if (offset >= PAGE_SIZE) {
			offset = 0;
			++page_index;
		}
	}
	res = submit_bio_wait(bio_ctx->bio);
out:
	if (res)
		free_bio_read_context(bio_ctx);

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
	int compressed;
	int offset;
	struct bio_read_context bio_ctx;
	struct bio_vec bvec;

	if (length) {
		/*
		 * Datablock.
		 */
		compressed = SQUASHFS_COMPRESSED_BLOCK(length);
		length = SQUASHFS_COMPRESSED_SIZE_BLOCK(length);
		TRACE("Block @ 0x%llx, %scompressed size %d, src size %d\n",
			index, compressed ? "" : "un", length, output->length);
	} else {
		/*
		 * Metadata block.
		 */
		const u8* data;

		length = 2;
		if (index + length > msblk->bytes_used) {
			res = -EIO;
			goto out;
		}
		res = squashfs_bio_read(sb, index, length, &bio_ctx, &offset);
		if (res)
			goto out;

		/* Extract the length of the metadata block */
		bvec = bio_ctx.bio->bi_io_vec[0];
		data = page_address(bvec.bv_page) + bvec.bv_offset;
		length = data[offset];
		if (offset == bvec.bv_len - 1) {
			bvec = bio_ctx.bio->bi_io_vec[1];
			data = page_address(bvec.bv_page) + bvec.bv_offset;
			length |= data[0] << 8;
		} else {
			length |= data[offset + 1] << 8;
		}
		free_bio_read_context(&bio_ctx);

		compressed = SQUASHFS_COMPRESSED(length);
		length = SQUASHFS_COMPRESSED_SIZE(length);
		index += 2;

		TRACE("Block @ 0x%llx, %scompressed size %d\n", index,
		      compressed ? "" : "un", length);
	}
	if (next_index)
		*next_index = index + length;

	res = squashfs_bio_read(sb, index, length, &bio_ctx, &offset);
	if (res)
		goto out;

	if (compressed) {
		if (msblk->stream) {
			res = squashfs_decompress(msblk, bio_ctx.bio, offset,
						  length, output);
		} else {
			res = -EIO;
		}
	} else {
		res = copy_bio_to_actor(bio_ctx.bio, output, offset, length);
	}
	free_bio_read_context(&bio_ctx);
out:
	if (res < 0)
		ERROR("Failed to read block 0x%llx: %d\n", index, res);

	return res;
}
