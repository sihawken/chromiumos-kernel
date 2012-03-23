 /*
 * Copyright (C) 2012 The Chromium OS Authors <chromium-os-dev@chromium.org>
 *                    All Rights Reserved.
 *
 * Cache interface for dm-verity. This implements a cache which records
 * block device reads during boot, permits these ordered blocks to be
 * written to a block device by user space, and then use this 'cache' to
 * read blocks during the next read.
 *
 * The intended use is to remove small block and out-of-order reads from
 * the boot path.
 *
 * This file is released under the GPL.
 */

/*
 * TODO(sjg)
 *
 * cache_get_valid_entry_count() should exclude blocks that haven't had
 * their data written yet
 * allocate cache memory at start to avoid running out
 */

#include <linux/dm-bht.h>
#include <linux/bsearch.h>
#include <linux/debugfs.h>
#include <linux/device-mapper.h>
#include <linux/err.h>
#include <linux/seq_file.h>
#include <linux/slab.h>
#include <linux/sort.h>
#include <linux/workqueue.h>
#include <asm/atomic.h>

#include "dm-verity.h"
#include "dm-vcache.h"

#define RECORD_CACHE

#define PLAY_CACHE

#define ALLOC_PAGES

/* Debugging feature */
#if 0
#define DMCACHE(fmt, args...)	DMINFO(fmt, ## args)
#else
#define DMCACHE(...)
#endif

#define DM_MSG_PREFIX "vcache"

/*
 * This holds information about a block read from verity. We collect all
 * of these reads to track performance and timing.
 *
 * The block size is a constant: VERITY_BLOCK_SIZE. We assume that a single
 * read of more blocks than an 'unsigned long' can hold are unlikely (this
 * would be 16TB at present). Verity requires that reads do not exceed its
 * limit anyway, I think. That limit is the number of hashes that can fit in
 * a block. For a block size of 4KB and a 32-byte hash, this is 128 hashes
 * per block, so the maximum read size is 128 * 4KB/block = 512KB.
 */
struct verity_entry {
	unsigned long long block;		/* aligned block index */
	unsigned long count;			/* aligned count in blocks */
	unsigned flags;				/* some flags (RECORDF_...) */
	unsigned wait_ns;	/* duration sitting on wait queue in ns */
	unsigned read_ns;	/* duration waiting for read to complete */
	unsigned wait_verify_ns; /* duration sitting on wait q for verify */
	unsigned verify_ns;	/* duration waiting for verify to complete */
	unsigned long cache_pos; /* block position of this data in cache */
	unsigned io_queue;	/* number of entries in io queue at issue */
	unsigned start_time_us;	/* start time in us since verity start */
	struct timespec now;	/* time when entry was recorded */
};

/*The cache metadata, for use by the meta file operations */
struct verity_meta_file {
	atomic_t available;		/* 1 if available, 0 if in use */
	char *data;			/* the data, NULL if none */
	size_t size;			/* size of the data */
};

/*
 * A cache of data read from the device. In 'record' mode we support caching
 * data that we read from the device, and later writing that cache to the
 * device for use on the next boot.
 *
 * In 'playback' mode, we support reading the cache from the device and then
 * using it to avoid device access during boot.
 *
 * Cache block size is VERITY_BLOCK_SIZE, so anything here that
 * refers to a block means a block of this size.
 */
struct verity_cache {
	const char *name;		/* name of this cache */
	struct verity_config *vc;	/* pointer up to verity config */
	struct dentry *debugfs_dir;	/* our debugfs directory */
	int error;			/* 0 if ok, -ve if an error occurred */
	struct work_struct work;	/* for reading the cache on startup */

	/*
	 * These keep track of the current r/w position in cache, in terms
	 * of entries (IO transactions consisting of one or more blocks)
	 * and blocks (each of VERITY_BLOCK_SIZE bytes).
	 *
	 * When recording data into the cache it is the next block/entry
	 * we will write to. When filling a previously-recorded cache from
	 * disk, it is the next entry/block we will read from disk.
	 */
	atomic_t entry_pos;	/* position of next entry read/written */
	atomic_t block_pos;	/* position of next block read/written */

	/* Used when recording blocks to put in the cache */
	int recording_active;		/* true if recording to cache */
	unsigned entry_alloced;		/* number of allocated blocks */
	struct verity_entry *entries;	/* the entries */
	struct page **page;		/* list of pages for each block */
	struct dm_dev *dev;		/* Device which holds the cache */
	unsigned long start_block;	/* start block of cache on device */
	unsigned long num_blocks;	/* size of cache in blocks */
	unsigned long block_size;	/* size of blocks in bytes */
	unsigned long block_shift;	/* block_size = 1 << block_shift */

	/*
	 * Things used for reading the cache at start-up, and subsequently
	 * providing hits from the cache.
	 */
	unsigned long first_data_block;	/* first block with actual data */
	unsigned long read_offset;	/* current read offset into cache */

	/*
	 * number of entries that will be in the cache once we finishing
	 * reading everything.
	 */
	unsigned long num_entries;

	struct timespec start_time;	/* Time when cache started up */
	struct verity_meta_file meta_file;	/* prepared cache metadata */
	struct timespec read_start_time;	/* start time of cache read */
	struct timespec cache_read_done;	/* finished reading cache */

	/*
	* This workqueue handles reading data in at start of day.
	* TODO(sjg): use a request queue instead
	*/
	struct workqueue_struct *cache_ioq;
	struct bio_set *bio_set;
};

/* A single cache entry on the device, which can contain multiple blocks */
struct verity_entry_hdr {
	u64 block;	/* aligned block index */
	u32 count;	/* aligned count in blocks */
	/*
	 * Block position of this data in cache, with flags
	 * TODO(sjg): Are we allowed to use bitfields for this?
	 */
	u32 cache_pos_flags;
};

enum {
	VERITY_CACHE_MAGIC	= 0xfa5173adU,
	VERITY_CACHE_VERSION	= 1,
	VERITY_ALLOC_ORDER	= 7,	/* get_free_pages() order */

	/*
	 * If an IO request is larger than this number of verity blocks, we
	 * don't cache it.
	 */
	VERITY_LARGEST_CACHED_IO	= 256
};

/* flags for the cache header (validity, compression, etc.) */
enum {
	VERITYF_VALID		= 1,	/* cache has valid data */
};

/* Header for the verity block cache on the device */
struct verity_cache_hdr {
	u32 magic;		/* VERITY_CACHE_MAGIC */
	u32 hdr_size;		/* length of this header in bytes */
	u32 version[3];		/* the three version values for verity */
	u32 cache_version;	/* version number for cache */
	u32 flags;		/* some flags (VERITYF_...) */
	u32 num_entries;	/* number of cache entries */

	u32 num_blocks;		/* number of blocks in cache */
	u32 first_data_block;	/* block number of start of first entry */
	u32 pad[6];		/* pad to 64-byte boundary */

	/*
	 * An array of struct verity_entry_hdr follows.
	 *
	 * After that, we have the data itself, starting 'first_data_block'
	 * blocks after the block containing this header.
	 */
};

static void dmvcache_read_work(struct work_struct *work);


int dmvcache_claim_next_entry(struct verity_cache *cache)
{
	/* Subtract 1 from the count to get the position of the final entry */
	return atomic_inc_return(&cache->entry_pos) - 1;
}

/**
 * Returns the number of valid entries in the cache - i.e. those where the
 * transactions are completed and all data is in the cache.
 *
 * @param cache		Verity cache to examine
 * @return number of valid entries, 0 if none
 */
static unsigned cache_get_valid_entry_count(struct verity_cache *cache)
{
	return atomic_read(&cache->entry_pos);
}

/*
 * Check if we need to exxpand our record area, and do so if needed. This
 * may sleep.
 *
 * @param vc		Verity config information
 * @param entrynum	Sequence number that we need to make space for
 *			This must be <= cache->entry_alloced
 * @return 0 if ok, -ENOMEM if out of memory
 */
int dmvcache_check_record_area(struct verity_cache *cache, unsigned entrynum)
{
	/* Put a sensible limit on this */
	if (entrynum < 0x80000000U && cache->recording_active
			&& cache->entry_alloced <= entrynum) {
		unsigned alloced = cache->entry_alloced;
		struct verity_entry *new_blk;

		if (!alloced)
			alloced = 256;
		while (alloced <= entrynum)
			alloced *= 2;
		new_blk = kzalloc(alloced * sizeof(struct verity_entry),
				  GFP_KERNEL);
		if (!new_blk) {
			pr_err("dm-verity: recording area exhausted at %u\n",
			       cache->entry_alloced);
			cache->recording_active = false;
			return -ENOMEM;
		}
		if (cache->entry_alloced)
			memcpy(new_blk, cache->entries,
			       cache->entry_alloced *
					sizeof(struct verity_entry));
		cache->entry_alloced = alloced;
		cache->entries = new_blk;
		pr_debug("dm-verity: recording area size now %u\n", alloced);
	}

	return 0;
}

/**
 * Add elements to an array up to a maximum.
 *
 * Increments the atomic array count by 'inc', and returns the position of
 * the first new element (which will be the old array count). If there is
 * no space, returns -1.
 *
 * @param atom		Atomic element count
 * @param inc		Number of elements to add
 * @param max_count	Maximum number of elements allowed
 * @param first		On success, returns position of first element to add
 * @return 0 if ok, -1 if no space
 */
static int atomic_add_elements(atomic_t *atom, int inc, int max_count,
			       unsigned int *first)
{
	int new_value, value;

	/* Loop until we know whether there is room to add the value */
	do {

		value = atomic_read(atom);
		new_value = value + inc;
		if (new_value > max_count)
			return -1;
	} while (atomic_cmpxchg(atom, value, new_value) != value);
	*first = value;
	return 0;
}

/*
static void verity_dump_page(const char *name, struct page *page)
{
	printk("dump page '%s' page %p @ %p\n", name, page, page_address(page));
	print_hex_dump(KERN_INFO, "   ", DUMP_PREFIX_OFFSET, 16, 1,
			     page_address(page), 256, true);
}
*/

/**
 * Cache data that we read from the block device.
 *
 * @param vc		Verity config
 * @param cache_offset	Returns block number in cache where we stored the data
 * @param bio		Block I/O structure containing the completed bio
 * @param count		Number of verity blocks read
 * @return 0 if cache, -ve on error
 */
static int cache_data(struct verity_cache *cache, unsigned long long block,
		      unsigned long *cache_offset,
		      struct bio *bio, unsigned long count)
{
	unsigned int offset;
	unsigned int idx;

	DMCACHE("cache_data: block_pos=%d, block=%llu, count=%ld, num=%ld",
	       atomic_read(&cache->block_pos), block, count,
	       cache->num_blocks);
	if (atomic_add_elements(&cache->block_pos, count,
				     cache->num_blocks, &offset)) {
		DMCACHE("cache ran out of block space");
		return -ENOSPC;
	}

	/* Copy the data blocks into our cache */
	for (idx = bio->bi_idx; idx < bio->bi_vcnt; idx++) {
		struct bio_vec *bv = bio_iovec_idx(bio, idx);
#ifdef ALLOC_PAGES
		struct page *page;
#endif
		BUG_ON(bv->bv_offset % cache->block_size);
		BUG_ON(bv->bv_len % cache->block_size);

#ifdef ALLOC_PAGES
		/*
		 * TODO: make this page 'copy-on-write' otherwise we can't be
		 * our data will stay intact
		 * TODO: Need to move this alloc elsewhere
		 */
		page = alloc_page(GFP_ATOMIC);
		if (!page)
			return -ENOMEM;
		/* TODO: put memory alloc in init */
		cache->page[offset + idx] = page;
		{
			char *src_buff;
			char *dst_buff;

			src_buff = kmap_atomic(bv->bv_page, KM_USER0);
			dst_buff = kmap_atomic(page, KM_USER1);
			memcpy(dst_buff, src_buff, cache->block_size);
			kunmap_atomic(src_buff, KM_USER0);
			kunmap_atomic(dst_buff, KM_USER1);
		}
#else
		get_page(bv->bv_page);
		cache->page[offset + idx] = bv->bv_page;
#endif
	}
	*cache_offset = offset;

	return 0;
}

/* Compare two entries according to their block number */
static int h_cmp_entries(const void *v1, const void *v2)
{
	const struct verity_entry *entry1 = v1;
	const struct verity_entry *entry2 = v2;

	return (int)(entry1->block - entry2->block);
}

static struct verity_entry *cache_find(struct verity_cache *cache,
		unsigned long long block, unsigned long count)
{
	struct verity_entry *entry;
	struct verity_entry key;

	key.block = block;
	key.count = count;
	entry = bsearch(&key, cache->entries, cache->num_entries,
			sizeof(struct verity_entry), h_cmp_entries);
	DMCACHE("cache_find block=%llu, count=%lu  = %p", block, count,
	       entry);
	if (!entry)
		return NULL;

	/* Check that it holds everything */
	if (entry->block != block || entry->count != count ||
			entry->cache_pos == -1) {
		DMCACHE("   - found but: block=%llu, count=%lu, pos=%lu",
		       entry->block, entry->count, entry->cache_pos);
		return NULL;
	}
	return entry;
}

static int cache_entry_is_loaded(const struct verity_cache *cache,
			     const struct verity_entry *entry)
{
	return entry->cache_pos + entry->count <=
			atomic_read(&cache->block_pos);
}

int dmvcache_single_read(struct verity_cache *cache, u8 *dst,
			 unsigned long long block, unsigned io_queue,
			 struct verity_cache *play_cache)
{
	struct verity_entry *entry;
	struct page *src_page;
	struct timespec now;
	char *src_buff;

#ifdef PLAY_CACHE
	entry = cache_find(cache, block, 1);
#else
	entry = NULL;
#endif
	if (!entry)
		return -ENOENT;

	src_page = cache->page[entry->cache_pos];

	/* If the entry isn't loaded yet, signal a cache wait */
	if (!cache_entry_is_loaded(cache, entry))
		return -EAGAIN;

	BUG_ON(!src_page);
	if (!(entry->flags & DMVCACHE_ENTRYF_HASH))
		DMWARN("cache block %lld should be marked as a hash",
			entry->block);

	/* TODO: probably should drop the atomic here */
	src_buff = kmap_atomic(src_page, KM_USER0);
	memcpy(dst, src_buff, cache->block_size);
	kunmap_atomic(src_buff, KM_USER0);

	ktime_get_ts(&now);
	dmvcache_record_io(cache,
		dmvcache_claim_next_entry(cache), NULL,
		block, 1, DMVCACHE_ENTRYF_HASH | DMVCACHE_ENTRYF_CACHED,
		io_queue, &now, play_cache);

	/* Mark the entry as used */
	entry->flags |= DMVCACHE_ENTRYF_USED;

	return 0;
}

int dmvcache_handle_bio(struct verity_cache *cache, struct bio *bio)
{
	unsigned long long block;
	struct verity_entry *entry;
	struct bio_vec *bvec;
	int i;

	block = to_bytes(bio->bi_sector >> cache->block_shift);
#ifdef PLAY_CACHE
	entry = cache_find(cache, block, bio->bi_size >> cache->block_shift);
#else
	entry = NULL;
#endif
	if (!entry)
		return -ENOENT;
	/*
	 * TODO(sjg): If we expected to find it, print a warning
	 * if (io->count <= VERITY_LARGEST_CACHED_IO)
	 *	DMCACHE("cache read failed, size %lld blocks",
	 *		io->count);
	 */
	if (entry->flags & DMVCACHE_ENTRYF_HASH)
		DMWARN("cache block %lld should not be marked as a hash",
			entry->block);

	/* if not yet loaded, try later */
	if (!cache_entry_is_loaded(cache, entry)) {
		DMCACHE("- entry found, but deferring, cache_pos = %lu, "
			"count = %lu, block_pos = %d",
			entry->cache_pos, entry->count,
			atomic_read(&cache->block_pos));
		return -EAGAIN;
	}

	if (!entry)
		return -ENOENT;

	/* Mark the entry as used */
	entry->flags |= DMVCACHE_ENTRYF_USED;

	/* Copy over the data */
	bio_for_each_segment(bvec, bio, i) {
		/* Should we just use kmap() here? */
		char *dst_buff = __bio_kmap_atomic(bio, i, KM_USER0);
		struct page *src_page;
		char *src_buff;

		/* Do a few sanity checks */
		src_page = cache->page[entry->cache_pos + i];
		BUG_ON(!src_page);
		src_buff = kmap_atomic(src_page, KM_USER1);
		BUG_ON(!src_buff);
		BUG_ON(!dst_buff);

		DMCACHE("segment %d: cache_pos %lu (%p, %p, %u)",
		       i, entry->cache_pos + i,
		       dst_buff,
		       src_buff + bvec->bv_offset,
		       bvec->bv_len);
		memcpy(dst_buff,
		       src_buff + bvec->bv_offset,
		       bvec->bv_len);

		__bio_kunmap_atomic(bio, KM_USER0);
		kunmap_atomic(src_buff, KM_USER1);
	}

	return 0;
}

static int compare_against_playcache(struct verity_cache *cache,
		struct verity_cache *playcache, struct verity_entry *entry)
{
	struct verity_entry *pentry;
	unsigned i;
	int ok = true;

	/* Find the entry */
	pentry = cache_find(playcache, entry->block, entry->count);
	if (!pentry) {
		DMCACHE("compare: cache_find failed");
		return -ENOENT;
	}

	/* Give up if the playcache doesn't have the data */
	BUG_ON(pentry->block != entry->block);
	BUG_ON(pentry->count != entry->count);
	if (pentry->cache_pos == -1) {
		DMCACHE("compare: cache_pos == -1");
		return -ENOENT;
	}

	/* Check each block */
	for (i = 0; ok && i < entry->count; i++) {
		struct page *page = cache->page[entry->cache_pos];
		struct page *playpage = playcache->page[pentry->cache_pos];
		char *buff;
		char *playbuff;

		if (!page || !playpage)
			continue;

		/* If we got it out of the cache, it might be the same page */
		if (page == playpage)
			continue;
		buff = kmap_atomic(page, KM_USER0);
		playbuff = kmap_atomic(playpage, KM_USER1);
		BUG_ON(!buff);
		BUG_ON(!playbuff);
		ok = !memcmp(buff, playbuff, cache->block_size);
		kunmap_atomic(buff, KM_USER0);
		kunmap_atomic(playbuff, KM_USER1);
	}

	if (!ok) {
		pr_info("compare fail: block=%llu, count=%lu, offset=%d, "
			"pos=%lu, playpos=%lu\n",
		       entry->block, entry->count, i,
			entry->cache_pos, pentry->cache_pos);
	}

	return ok;
}

struct verity_entry *dmvcache_record_io(struct verity_cache *cache,
		unsigned entrynum, struct bio *bio, unsigned long long block,
		unsigned long count, unsigned flags, unsigned int io_queue,
		struct timespec *start_time, struct verity_cache *play_cache)
{
	if (cache->recording_active && entrynum < cache->entry_alloced) {
		struct verity_entry *entry;
		struct timespec ts;
		int err = -1;

		entry = &cache->entries[entrynum];
		ktime_get_ts(&entry->now);
		entry->block = block;
		entry->count = count;
		entry->flags = flags;
		entry->cache_pos = -1UL;

		/*
		 * TODO(sjg): Assumption about block device of hashes and data
		 * being the same.
		 */
		BUG_ON(entry->block >= cache->start_block);

		/* See if this IO is small enough to cache */
#ifdef RECORD_CACHE
		if (bio && count <= VERITY_LARGEST_CACHED_IO)
			err = cache_data(cache, entry->block,
				&entry->cache_pos, bio, count);
		else
			DMDEBUG("block count %lu too big - not caching",
				count);
		if (!err) {
			compare_against_playcache(cache, play_cache, entry);
		}
#endif
		entry->io_queue = io_queue;
		ts = entry->now;
		timespec_sub(ts, cache->start_time);

		entry->start_time_us = ts.tv_sec * 1000000 + ts.tv_nsec / 1000;

		return entry;
	}

	return NULL;
}

void dmvcache_update_entry_times(struct verity_entry *entry,
				 struct timespec *start_time,
				 struct timespec *read_time,
				 struct timespec *verify_q_time,
				 struct timespec *verify_start_time)
{
	unsigned start, read, verify_q, verify_start, now;

	start = timespec_to_ns(start_time);
	read = timespec_to_ns(read_time);
	verify_q = timespec_to_ns(verify_q_time);
	verify_start = timespec_to_ns(verify_start_time);
	now = timespec_to_ns(&entry->now);

	entry->wait_ns = read - start;
	entry->read_ns = verify_q - read;
	entry->wait_verify_ns = verify_start - verify_q;
	entry->verify_ns = now - verify_start;
}

static int verity_cache_read_entries(struct verity_cache *cache, char *ptr,
				     size_t size)
{
	struct verity_entry_hdr *hdr, *end;

	/* we must have a whole number of entries */
	if (size % sizeof(*hdr)) {
		DMERR("Cache read alignment error: %d bytes of entries "
			"is not a whole multiple of sizeof(verity_entry_hdr) "
			"which is %d\n", size, sizeof(*hdr));
		return -EINVAL;
	}
	hdr = (struct verity_entry_hdr *)ptr;
	end = hdr + size / sizeof(*hdr);
	DMCACHE("   - entries %d\n", end - hdr);

	for (; hdr < end; hdr++) {
		struct verity_entry *entry;
		unsigned pos;

		/* Add this element if there is space */
		if (atomic_add_elements(&cache->entry_pos, 1,
					cache->num_entries, &pos))
			break;

		entry = &cache->entries[pos];
		entry->block = hdr->block;
		entry->count = hdr->count;
		entry->cache_pos = hdr->cache_pos_flags &
				DMVCACHE_ENTRYF_POS_MASK;
		if (entry->cache_pos == (-1U & DMVCACHE_ENTRYF_POS_MASK))
			entry->cache_pos = -1;
		entry->flags = hdr->cache_pos_flags &
				DMVCACHE_ENTRYF_FLAGS_MASK;
	}
	DMCACHE("entry_pos = %d", atomic_read(&cache->entry_pos));
	return 0;
}

/**
 * Process a page of information read from the on-disk cache.
 *
 * This will be at most a single page of data, since for the moment that's
 * what we think the biovec does.
 *
 * The very first page will contain the cache header, so we read that here.
 * It will also contain some entry headers so we read those also. Subsequent
 * pages will contain more entry headers. Eventually we get through all the
 * headers and subsequent pages contain actual data. In the case of data
 * pages, we record a pointer to the page for later use to provide cached
 * data.
 *
 * TODO: Can a biovec hold >1 consecutive pages - if so change this function
 */
static int verity_cache_process(struct verity_cache *cache, struct page *page,
				char *buff, size_t size)
{
	unsigned upto = 0;

	/* read the header */
	DMCACHE("read page, read_offset = %lu", cache->read_offset);
	if (!cache->read_offset) {
		struct verity_cache_hdr *hdr = (struct verity_cache_hdr *)buff;

		DMCACHE("   - header\n");
		if (hdr->magic != VERITY_CACHE_MAGIC) {
			DMERR("Cache read magic failure %#x should be %#x\n",
				hdr->magic, VERITY_CACHE_MAGIC);
			return -EIO;
		}
		if (hdr->cache_version != VERITY_CACHE_VERSION) {
			DMERR("Cache read verion %d should be %d\n",
				hdr->cache_version, VERITY_CACHE_VERSION);
			return -EIO;
		}
		/*
		 * TODO: compare version
		for (i = 0; i < ARRAY_SIZE(verity_target.version); i++) {
			if (hdr->version[i] != verity_target.version[i]) {
				DMERR("Cache read header version %d: %d "
					"should be %d\n",
				      i, hdr->version[i],
				      verity_target.version[i]);
				return -EIO;
			}
		}
		 */
		if (hdr->hdr_size != sizeof(*hdr)) {
			DMERR("Cache read header len %d should be %d\n",
				hdr->hdr_size, sizeof(*hdr));
			return -EIO;
		}

		if (!hdr->flags & VERITYF_VALID) {
			DMWARN("Cache marked invalid, so ignoring it\n");
			return -EIO;
		}

		cache->num_entries = hdr->num_entries;
		cache->entry_alloced = hdr->num_entries;
		cache->num_blocks = hdr->num_blocks;
		cache->first_data_block = hdr->first_data_block;
		upto = hdr->hdr_size;

		/* We need a pointer to each page */
		cache->page = kzalloc(cache->num_blocks *
					sizeof(struct page *), GFP_KERNEL);
		if (!cache->page) {
			DMERR("Cache read page memory exhausted (%lu)\n",
			      cache->num_blocks * sizeof(struct page *));
			return -ENOMEM;
		}

		cache->entries = kzalloc(cache->num_entries *
						sizeof(struct verity_entry),
					 GFP_KERNEL);
		if (!cache->entries) {
			DMERR("Cache read entry memory exhausted (%lu)\n",
			      cache->num_entries *
					sizeof(struct verity_entry));
			return -ENOMEM;
		}
		DMCACHE("cache has %lu entries, %lu blocks",
		       cache->num_entries, cache->num_blocks);
	}
	/* read the entry index */
	if (atomic_read(&cache->entry_pos) < cache->num_entries) {
		return verity_cache_read_entries(cache, buff + upto,
						 size - upto);
	}

	DMCACHE("   - blocks, read_offset = %lu, "
		"first_block = %lu",
		cache->read_offset, cache->first_data_block);

	/* store the page containing the cache data */
	if (cache->read_offset >= cache->first_data_block &&
			atomic_read(&cache->block_pos) < cache->num_blocks) {
		unsigned cache_pos = atomic_inc_return(&cache->block_pos) - 1;

		/* TODO: not needed? so bio_free() doesn't punt our pages */
		get_page(page);

		/* There is only a single thread running this function */
		cache->page[cache_pos] = page;
	}

	return 0;
}

/* Asynchronously called upon the completion of I/O issued from
 * verity_cache_read().
 */
static void verity_cache_end_io(struct bio *bio, int error)
{
	struct verity_cache *cache = bio->bi_private;
	struct bio_vec *bvec;
	int i, err;

	if (unlikely(!bio_flagged(bio, BIO_UPTODATE) && !error))
		error = -EIO;

	if (unlikely(error)) {
		DMERR("Error occurred in cache read: %d (%llu, %u)",
		      error, (unsigned long long)bio->bi_sector,
		      bio->bi_size);
		bio_put(bio);
		cache->error = error;
		return;
	}

	/* process the data we received */
	DMCACHE("%s: got %u segments", __func__, bio->bi_vcnt);
	bio_for_each_segment(bvec, bio, i) {
		/* Should we just use kmap() here? */
		char *buff = __bio_kmap_atomic(bio, i, KM_USER0);

		err = verity_cache_process(cache, bvec->bv_page, buff,
					   cache->block_size);
		cache->read_offset++;

		__bio_kunmap_atomic(bio, KM_USER0);
		if (err)
			break;
	}

	bio_put(bio);
	if (err) {
		cache->error = error;
		return;
	}

	DMCACHE("   - blocks, cache_pos = %d", atomic_read(&cache->block_pos));

	/* Remember to read the next block of data */
	INIT_WORK(&cache->work, dmvcache_read_work);
	queue_work(cache->cache_ioq, &cache->work);
}

/* Shared destructor for all cache bios */
static void verity_cache_bio_destructor(struct bio *bio)
{
	struct verity_cache *cache = bio->bi_private;

	bio_free(bio, cache->bio_set);
}

/**
 * Build a bio structure for a read operation.
 *
 * @param cache		Pointer to cache
 * @param biop		Returns pointer to bio
 * @param start_block	First block to read (units ->cache_size bytes)
 * @param count		Number of blocks to read (each ->cache_size bytes)
 * @return 0 if ok, -ve on error
 */
static int verity_build_bio(struct verity_cache *cache, struct bio **biop,
		     unsigned long long start_block, unsigned long count)
{
	struct page *page = NULL;
	unsigned pages_left;
	struct bio *bio;
	struct bio_vec *bvec;
	unsigned blk;

	DMCACHE("%s: start=%lld, count=%lx", __func__, start_block, count);
	bio = bio_alloc_bioset(0, count, cache->bio_set);
	if (unlikely(!bio)) {
		DMWARN("Out of memory for verity playcache bio");
		return -ENOMEM;
	}

	bio->bi_private = cache;
	bio->bi_idx = 0;
	bio->bi_size = count * cache->block_size; /* ?? */
	bio->bi_sector = to_sector(start_block << cache->block_shift);
	bio->bi_bdev = cache->dev->bdev;
	bio->bi_end_io = verity_cache_end_io;
	bio->bi_rw = REQ_META;
	/* Only need to free the bio since the page is managed by cache */
	bio->bi_destructor = verity_cache_bio_destructor;
	bio->bi_vcnt = count;

	/* Now allocate pages for the io_vec */
	pages_left = 0;
	for (blk = 0, bvec = bio->bi_io_vec; blk < count; blk++, bvec++) {
		/* Allocate more pages if we need them */
		if (!pages_left) {
			unsigned order;

			order = min(VERITY_ALLOC_ORDER, ilog2(count - blk));
			do {
				page = alloc_pages(GFP_KERNEL, order);
				if (page)
					break;
				if (!order--) {
					DMWARN("Out of memory for verity "
						"playcache biovec");
					return -ENOMEM;
				}
			} while (1);
			pages_left = 1 << order;
			DMCACHE("Allocated %u pages, order %u", pages_left,
			       order);
		}

		/* Set up the next vector */
		bvec->bv_offset = 0;
		bvec->bv_len = cache->block_size;
		bvec->bv_page = page++;
		pages_left--;
		/*
		 * TODO: Surely we can have a vec pointing to more than
		 * one page even if we need to use bi_phys_segments?
		 */
	}

	*biop = bio;
	return 0;
}

/* Read the next lot of blocks into the play cache */
static int dmvcache_read_next(struct verity_cache *cache, size_t count)
{
	struct bio *bio;
	off_t pos;
	int err;

	if (cache->error)
		return cache->error;

	pos = cache->start_block + cache->read_offset;
	err = verity_build_bio(cache, &bio, pos, count);
	if (err) {
		DMERR("Cache read error %d at block %d, read_offset "
		      "%#lx, device offset %#lx\n",
		      err, atomic_read(&cache->block_pos),
		      cache->read_offset, pos);
		return err;
	}

	/* Fire off the request - it will call verity_cache_end_io later */
	generic_make_request(bio);
	return 0;
}

static void dmvcache_read_work(struct work_struct *work)
{
	struct verity_cache *cache = container_of(work, struct verity_cache,
					       work);
	int toread;

	/*
	 * If this is not the first read, make sure it doesn't go beyond the
	 * end of the cache.
	 */
	toread = cache->num_blocks - atomic_read(&cache->block_pos);
	if (toread > 0) {
		toread = min(toread, (512 * 1024) >> cache->block_shift);
		dmvcache_read_next(cache, toread);
	} else {
		struct timespec ts;

		/* We are done */
		ktime_get_ts(&ts);
		pr_info("  ");
		pr_info("  ");
		DMCACHE("Cache read completed, %d entries, %d blocks, %u us",
		       atomic_read(&cache->entry_pos),
		       atomic_read(&cache->block_pos),
		       (unsigned) (timespec_to_ns(&ts) -
		       timespec_to_ns(&cache->read_start_time)) / 1000);
		pr_info("  ");
		pr_info("  ");
	}
}

/**
 * Start reading in the playcache. Since this is the first read, we
 * don't yet know the size of the cache since we haven't read the
 * header. Hopefully 128KB will get the whole header including the
 * entry information, but if not then we will read more.
 *
 * @param cache		Cache to read into
 */
int dmvcache_read_all_blocks(struct verity_cache *cache)
{
	ktime_get_ts(&cache->read_start_time);

	return dmvcache_read_next(cache, (128 << 10) >> cache->block_shift);
}

void dmvcache_seq_show(struct verity_cache *cache, struct seq_file *seq)
{
	seq_printf(seq, "%lu\tcache_start_block\n",
		   cache->start_block);
	seq_printf(seq, "%lu\tcache_blocks\n",
		   cache->num_blocks);
}

static int dmvcache_record_seq_show(struct seq_file *seq, void *offset)
{
	struct verity_cache *cache = seq->private;
	size_t count = cache_get_valid_entry_count(cache);
	unsigned recnum;

	seq_printf(seq, "# Seq   Time   Block   #  H  Cache  UC  "
			"Wait(us)   Read   Wait Verify  Pend\n");
// 	sort(cache->entries, count, sizeof(struct verity_entry),
// 	     h_cmp_entries, NULL);
	for (recnum = 0; recnum < count; recnum++) {
		struct verity_entry *blk = &cache->entries[recnum];

		seq_printf(seq, "%4u %7u %7llu %3lu %2c %6ld %2c%c ",
			   recnum, blk->start_time_us / 1000,
			   blk->block, blk->count,
			   blk->flags & DMVCACHE_ENTRYF_HASH ? 'H' : '.',
			   (long)blk->cache_pos,
			   blk->flags & DMVCACHE_ENTRYF_USED ? 'u' : ' ',
			   blk->flags & DMVCACHE_ENTRYF_CACHED ? 'C' : ' ');
		seq_printf(seq, "%9u %6u %6u %6u %5u",
			   blk->wait_ns / 1000, blk->read_ns / 1000,
			   blk->wait_verify_ns / 1000, blk->verify_ns / 1000,
			   blk->io_queue);
		seq_printf(seq, "\n");
	}

	return 0;
}

static int dmvcache_record_open_fs(struct inode *inode, struct file *file)
{
	return single_open(file, dmvcache_record_seq_show, inode->i_private);
}

static const struct file_operations dmvcache_record_fops = {
	.open = dmvcache_record_open_fs,
	.read = seq_read,
	.llseek = seq_lseek,
	.release = single_release,
};

static char *build_cache_meta_data(struct verity_cache *cache, size_t *sizep)
{
	struct verity_entry *entry;
	struct verity_entry_hdr *out;
	struct verity_cache_hdr *hdr;
	unsigned num_entries;
	size_t size, i;
	char *data;

	/* work out the size of this meta data first */
	num_entries = cache_get_valid_entry_count(cache);
	size = sizeof(struct verity_cache_hdr);
	size += sizeof(struct verity_entry_hdr) * num_entries;
	size = ALIGN(size, cache->block_size);

	data = kzalloc(size, GFP_KERNEL);
	if (!data)
		return NULL;

	/* First off, create the header */
	hdr = (struct verity_cache_hdr *)data;
	hdr->magic = VERITY_CACHE_MAGIC;
	/*
	 * TODO: Get access to verity version
	 * for (i = 0; i < ARRAY_SIZE(verity_target.version); i++)
	 *	hdr->version[i] = verity_target.version[i];
	 */
	hdr->cache_version = VERITY_CACHE_VERSION;
	hdr->flags = VERITYF_VALID;
	hdr->num_entries = num_entries;
	hdr->num_blocks = atomic_read(&cache->block_pos);
	hdr->first_data_block = size >> cache->block_shift;

	/* Now we can write the entries, sorted by block number */
	entry = cache->entries;
	sort(entry, num_entries, sizeof(*entry), h_cmp_entries, NULL);
	out = (struct verity_entry_hdr*)(hdr + 1);
	hdr->hdr_size = (void *)out - (void *)hdr;
	for (i = 0; i < num_entries; i++, entry++, out++) {
		out->block = entry->block;
		out->count = entry->count;
		out->cache_pos_flags = entry->cache_pos | entry->flags;
	}
	BUG_ON((char *)out > data + size);

	*sizep = size;
	return data;
}

static ssize_t dmvcache_meta_read(struct file *file, char __user *buf,
		size_t count, loff_t *ppos)
{
	struct verity_cache *cache = file->private_data;
	char *data;
	size_t size;
	int ret;

	data = build_cache_meta_data(cache, &size);
	if (!data)
		return -ENOMEM;
	ret = simple_read_from_buffer(buf, count, ppos, data, size);
	kfree(data);
	return ret;
}

static int dmvcache_meta_open(struct inode *inode, struct file *file)
{
	struct verity_cache *cache = inode->i_private;
	struct verity_meta_file *meta = &cache->meta_file;

	/* We only allow one open at a time */
	file->private_data = inode->i_private;
	if (!atomic_dec_and_test(&meta->available) == 1) {
		/*
		 * TODO: Feels like a tiny race here, if release() is called
		 * at this point. That release() will not free the data, then
		 * we come back here, which won't either. Do we need a
		 * spinlock?
		 */
		atomic_inc(&meta->available);
		return -EBUSY;
	}

	/*
	 * Build the cache metadata which will be provided through
	 * cache_meta_read(). We destroy this in cache_meta_release().
	 */
	meta->data = build_cache_meta_data(cache, &meta->size);
	if (!meta->data)
		return -ENOMEM;
	return 0;
}

static int dmvcache_meta_release(struct inode *inode, struct file *file)
{
	struct verity_cache *cache = file->private_data;
	struct verity_meta_file *meta = &cache->meta_file;

	BUG_ON(!meta->data);
	kfree(meta->data);
	meta->data = NULL;
	atomic_inc(&meta->available);
	return 0;
}

static const struct file_operations dmvcache_meta_fops = {
	.open = dmvcache_meta_open,
	.release = dmvcache_meta_release,
	.read = dmvcache_meta_read,
};

static ssize_t cache_read_debugfs(struct file *file, char __user *buf,
		size_t count, loff_t *ppos)
{
	struct verity_cache *cache = file->private_data;
	size_t size, nread;
	size_t offset;

	/* work out the number of valid blocks */
	size = atomic_read(&cache->block_pos) * cache->block_size;
	if (*ppos >= size)
		return 0;

	if (*ppos + count > size)
		count = size - *ppos;

	/* start reading from this offset */
	offset = (size_t)(*ppos & (cache->block_size - 1));
	for (nread = 0; nread < count;) {
		unsigned blk = (*ppos + nread) >> cache->block_shift;
		struct page *page = cache->page[blk];
		size_t todo;
		char *data;
		int err;

		/* figure out how many bytes to read */
		todo = min(count - nread, (ssize_t)cache->block_size - offset);
		BUG_ON(!page);
		data = kmap(page);
		err = copy_to_user(buf + nread, data + offset, todo);
		kunmap(page);
		if (err)
			return -EFAULT;
		offset = 0;
		nread += todo;
	}

	*ppos += nread;
	return nread;
}

static int dmvcache_open_fs(struct inode *inode, struct file *file)
{
	file->private_data = inode->i_private;
	return 0;
}

static const struct file_operations verity_cache_fops = {
	.open = dmvcache_open_fs,
	.read = cache_read_debugfs,
};

int dmvcache_init_debugfs(struct verity_cache *cache,
			  struct dentry *parent_dir)
{
	struct dentry *dir, *dent;

	dir = debugfs_create_dir(cache->name, parent_dir);
	if (!dir || IS_ERR(dir))
		goto cant_create_dir;

	dent = debugfs_create_file("record",
			S_IFREG | S_IRUSR | S_IRGRP | S_IROTH,
			dir, cache, &dmvcache_record_fops);
	if (!dent)
		goto cant_create_file;
	dent = debugfs_create_file("cache-data",
			S_IFREG | S_IRUSR | S_IRGRP | S_IROTH,
			dir, cache, &verity_cache_fops);
	if (!dent)
		goto cant_create_file;
	dent = debugfs_create_file("cache-meta",
			S_IFREG | S_IRUSR | S_IRGRP | S_IROTH,
			dir, cache, &dmvcache_meta_fops);
	if (!dent)
		goto cant_create_file;
	cache->debugfs_dir = dir;

	return 0;

cant_create_file:
	debugfs_remove_recursive(dir);
cant_create_dir:
	return -ENODEV;
}

void dmvcache_set_active(struct verity_cache *cache, int active)
{
	cache->recording_active = active;
}

struct verity_cache *dmvcache_init(struct verity_config *vc,
		const char *name, struct dm_dev *dev, sector_t start_sector,
		unsigned long block_shift, unsigned long num_blocks,
		struct dentry *debugfs_parent)
{
	struct verity_cache *cache;

	/* For simplicity we assume that one page == one block */
	BUG_ON(PAGE_SHIFT != block_shift);

	cache = kmalloc(sizeof(*cache), GFP_KERNEL);
	if (!cache)
		return NULL;

	if (debugfs_parent && dmvcache_init_debugfs(cache, debugfs_parent))
		goto debugfs_fail;

	cache->vc = vc;
	cache->name = name;
	cache->dev = dev;
	cache->block_shift = block_shift;
	cache->block_size = 1 << block_shift;
	cache->page = kzalloc(num_blocks * sizeof(struct page *), GFP_KERNEL);
	if (!cache->page)
		goto page_alloc_fail;
	cache->num_blocks = num_blocks;
	atomic_set(&cache->block_pos, 0);
	atomic_set(&cache->entry_pos, 0);
	cache->entry_alloced = 0;
	cache->recording_active = true;
	atomic_set(&cache->meta_file.available, 1);

	/* TODO(sjg): No need to do this stuff for a record cache */

	/* Start cache on the next block boundary after the hash area */
	cache->start_block = DIV_ROUND_UP(to_bytes(start_sector),
					  cache->block_size);

	cache->cache_ioq = alloc_workqueue("kverityd_cacheio",
						WQ_HIGHPRI, 1);
	if (!cache->cache_ioq) {
		DMERR("failed to create workqueue cache_ioq");
		goto bad_cache_queue;
	}

	/* We should only have 1-2 reads outstanding for now, 4 is plenty */
	cache->bio_set = bioset_create(4, 0);
	if (!cache->bio_set) {
		DMERR("failed to create cache bioset");
		goto bad_bs;
	}

	pr_info("verity: %s cache at %lu MB, size %lu blocks, %lu MB\n",
		cache->name,
		cache->start_block * cache->block_size >> 20,
		num_blocks,
		(num_blocks * cache->block_size) >> 20);

	ktime_get_ts(&cache->start_time);
	return cache;

bad_bs:
	destroy_workqueue(cache->cache_ioq);
bad_cache_queue:
	kfree(cache->page);
page_alloc_fail:
	debugfs_remove_recursive(cache->debugfs_dir);
debugfs_fail:
	kfree(cache);
	return NULL;
}

void dmvcache_destroy(struct verity_cache *cache)
{
	destroy_workqueue(cache->cache_ioq);

	/* TODO: free any pages alloced by the cache */
	kfree(cache->page);
	kfree(cache);
}
