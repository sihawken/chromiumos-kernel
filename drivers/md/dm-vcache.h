/*
 * Copyright (C) 2012 The Chromium OS Authors <chromium-os-dev@chromium.org>
 *                    All Rights Reserved.
 *
 * This file is released under the GPL.
 *
 * Provide error types for use when creating a custom error handler.
 * See Documentation/device-mapper/dm-verity.txt
 */
#ifndef DM_VCACHE_H
#define DM_VCACHE_H

struct verity_cache;
struct dm_verity_io;
struct verity_config;
struct verity_entry;

/* Flags for a verity entry */
enum {
	DMVCACHE_ENTRYF_HASH		= 1UL << 31,	/* Hash block read */
	DMVCACHE_ENTRYF_USED		= 1UL << 30,	/* Was used */
	DMVCACHE_ENTRYF_CACHED		= 1UL << 29,	/* Was from cache */

	/* Flags are packed into cache_pos in struct verity_entry_hdr */
	DMVCACHE_ENTRYF_FLAGS_MASK	= 7UL << 29,	/* Mask to get flags */
	/* Mask to get cache_pos */
	DMVCACHE_ENTRYF_POS_MASK	= ~0 & DMVCACHE_ENTRYF_FLAGS_MASK,
};

/**
 * Claim the next cache entry.
 *
 * Move to the next entry in the cache and return the position where the new
 * entry should go. Note this function may return a cache position beyond the
 * end of the cache - if it does, then the caller must be careful not to write
 * anything.
 *
 * We will use this new entry to store information about the entry, such as
 * timing, block position, size and the actual data.
 *
 * @param cache		Verity cache pointer.
 * @return next available entry number (numbered from 0).
 */
int dmvcache_claim_next_entry(struct verity_cache *cache);

/**
 * Enables or disables the cache
 *
 * When recording this enables or disables recording of entry information
 * and data.
 *
 * @param cache		Verity cache pointer.
 * @param active	0 to set inactive, non-zero to set active
 */
void dmvcache_set_active(struct verity_cache *cache, int active);

/**
 * Record information about a verity IO issued and completed.
 *
 * @param cache		Verity cache pointer
 * @param entrynum	Cache entry number to update
 * @param bio		Block IO that we processed
 * @param block		Start block for read
 * @param count		Number of blocks read
 * @param flags		Entry flags - DMVCACHE_ENTRYF_...
 * @param io_queue	Number of entries on IO queue at IO issue
 * @param start_time	Time when this IO was issued
 * @return pointer to new cache entry, or NULL if none
 */
struct verity_entry *dmvcache_record_io(struct verity_cache *cache,
		unsigned entrynum, struct bio *bio, unsigned long long block,
		unsigned long count, unsigned flags, unsigned int io_queue,
		struct timespec *start_time, struct verity_cache *play_cache);

void dmvcache_update_entry_times(struct verity_entry *entry,
			struct timespec *start_time,
			struct timespec *read_time,
			struct timespec *verify_q_time,
			struct timespec *verify_start_time);

int dmvcache_check_record_area(struct verity_cache *cache, unsigned entrynum);
int dmvcache_record_hash_io(struct verity_cache *cache,
			    struct dm_verity_io *io);

int dmvcache_init_debugfs(struct verity_cache *cache,
			  struct dentry *dir);

void dmvcache_seq_show(struct verity_cache *cache, struct seq_file *seq);

int dmvcache_single_read(struct verity_cache *cache, u8 *dst,
			 unsigned long long block, unsigned io_queue,
			 struct verity_cache *play_cache);
int dmvcache_handle_bio(struct verity_cache *cache, struct bio *bio);

/**
 * Start reading all blocks to populate the cache.
 *
 * This is used to set up the cache at start of day. We read the cache
 * header and all available data. If there is no data then we silently
 * fail.
 *
 * This function will continue asynchronously using callbacks until all
 * the cache data is read.
 *
 * @param cache		Pointer to cache to read
 * @return 0 if ok, -1 if unable to read the data
 */
int dmvcache_read_all_blocks(struct verity_cache *cache);

/**
 * Initialize a new verity cache.
 *
 * This function does no I/O, but just gets the cache ready for use.
 * Initially there are no entries or blocks.
 *
 * @param cache		Pointer to verity config.
 * @param name		Name of this cache (only useful for users).
 * @param dev		Device which holds the cache
 * @param start_sector	The start sector in the block device where the cache
 *			will reside.
 * @param block_size	Cache block size in log2(bytes). At present this has
 *			to be the same as PAGE_SHIFT. The block size is
 *			1 << block_size.
 * @param num_blocks	Number of verity blocks in the cache, each of size
 *			VERITY_BLOCK_SIZE.
 * @param debugfs_dir	Parent directory for debugfs. We will create a
 *			subdir within this for our files (NULL if none).
 * @return a pointer to the newly created verity cache.
 */
struct verity_cache *dmvcache_init(struct verity_config *vc,
		const char *name, struct dm_dev *dev, sector_t start_sector,
		unsigned long block_shfit, unsigned long num_blocks,
		struct dentry *debugfs_parent);

/**
 * Destroy a verity cache.
 *
 * This frees all allocated data and destroys the cache.
 *
 * @param cache		Pointer to verity cache to destroy.
 */
void dmvcache_destroy(struct verity_cache *cache);

#endif  /* DM_VERITY_H */
