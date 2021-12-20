// SPDX-License-Identifier: GPL-2.0-only
/*
 *  drivers/md/dm-elwin.cc
 *
 *  Copyright 2022 Google LLC.
 */
/*
 * dm-elwin is a similar to dm-crypt target in aead mode, with the difference
 * that none of metadata (AAD, IV, tag) are persisted on disk, but only in
 * memory. The intention of the module is to be providing an integrity layer for
 * non-persistent use cases, e.g. swap.
 */

#include <linux/err.h>
#include <linux/module.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/key.h>
#include <linux/bio.h>
#include <linux/blkdev.h>
#include <linux/random.h>
#include <linux/scatterlist.h>
#include <asm/page.h>
#include <asm/unaligned.h>
#include <crypto/algapi.h>
#include <crypto/aead.h>
#include <crypto/aes.h>
#include <crypto/gcm.h>

#include <linux/device-mapper.h>

#define DM_MSG_PREFIX "elwin"

#define MIN_IOS 64

#define ELWIN_SECTOR_SIZE PAGE_SIZE
#define ELWIN_SECTOR_SHIFT PAGE_SHIFT
#define ELWIN_NONCE_SIZE 12
#define ELWIN_AUTH_TAG_SIZE 12

static DEFINE_SPINLOCK(elwin_clients_lock);
static unsigned int elwin_clients_n;
/*
 * Per-instance page limit for elwin targets. Total allowed memory is shared
 * evenly among instances.
 */
static volatile unsigned long elwin_pages_per_client;
#define ELWIN_MEMORY_PERCENT			2
#define ELWIN_MIN_PAGES_PER_CLIENT		(BIO_MAX_PAGES * 16)

/*
 * Elwin spin map is a bitmap of per-logical-sector lock-bits to ensure there is
 * only one in-flight IO to each sector. In swapping situation it should not
 * ever occur, and thus the design of the interlocking considers the concurent
 * access an exceptional situation, in which it guarantees only correctness,
 * but not performance. Locking can be done either through `try` functions,
 * which return `false` if the locking failed, or through non-`try` functions,
 * which spin until locking is available.
 */
struct elwin_spin_map {
	unsigned long *bitmap;
	unsigned long size;
};

static int elwin_spin_map_init(struct elwin_spin_map *map, unsigned long size)
{
	unsigned long bytes;

	/*
	 * Amount of required bytes, rounded up to the multiple of
	 * |unsigned long|, since test_and_set_bit_lock requires |unsigned long|
	 * array.
	 */
	bytes = (size + 7) >> 3;
	bytes += bytes % sizeof(unsigned long);

	map->bitmap = kzalloc(bytes, GFP_KERNEL);
	if (!map->bitmap)
		return -ENOMEM;

	map->size = size;

	return 0;
}

static void elwin_spin_map_free(struct elwin_spin_map *map)
{
	kfree(map->bitmap);
	map->bitmap = NULL;
	map->size = 0;
}

static void elwin_spin_map_lock(struct elwin_spin_map *map, unsigned long bit)
{
	BUG_ON(bit >= map->size);
	BUG_ON(!map->bitmap);
	while (test_and_set_bit_lock(bit, map->bitmap))
		;
}

static void elwin_spin_map_unlock(struct elwin_spin_map *map, unsigned long bit)
{
	BUG_ON(bit >= map->size);
	BUG_ON(!map->bitmap);
	clear_bit_unlock(bit, map->bitmap);
}

static bool elwin_spin_map_try_lock(struct elwin_spin_map *map,
				    unsigned long bit)
{
	BUG_ON(bit >= map->size);
	BUG_ON(!map->bitmap);
	return !test_and_set_bit_lock(bit, map->bitmap);
}

static void elwin_spin_map_lock_range(struct elwin_spin_map *map,
				      unsigned long from,
				      unsigned long count)
{
	int i;

	BUG_ON(from + count > map->size);
	BUG_ON(!map->bitmap);

	for (i = from; i < from + count; ++i)
		elwin_spin_map_lock(map, i);
}

static void elwin_spin_map_unlock_range(struct elwin_spin_map *map,
					unsigned long from,
					unsigned long count)
{
	int i;

	BUG_ON(from + count > map->size);
	BUG_ON(!map->bitmap);

	for (i = from; i < from + count; ++i)
		elwin_spin_map_unlock(map, i);
}

static bool elwin_spin_map_try_lock_range(struct elwin_spin_map *map,
					  unsigned long from,
					  unsigned long count)
{
	int i;

	BUG_ON(from + count > map->size);
	BUG_ON(!map->bitmap);

	for (i = from; i < from + count; ++i) {
		if (!elwin_spin_map_try_lock(map, i)) {
			elwin_spin_map_unlock_range(map, from, i);
			return false;
		}
	}

	return true;
}

struct elwin_tag {
	u8 nonce[ELWIN_NONCE_SIZE];
	u8 auth_tag[ELWIN_AUTH_TAG_SIZE];
};

struct elwin_config {
	struct dm_dev *dev;
	sector_t start;

	unsigned long long ntags;
	unsigned long long ntags_buckets;
	unsigned long long ntags_per_bucket;
	struct elwin_tag **ptags;
	struct elwin_spin_map spinmap;

	mempool_t bio_page_pool;
	struct percpu_counter n_allocated_pages;

	struct bio_set bs;
	struct mutex bio_alloc_lock;

	struct workqueue_struct *spin_queue;
	struct workqueue_struct *integrity_queue;

	struct crypto_aead *aead_tfm;
};

#define ELWIN_SECTOR_TAG(ec, n) \
	&ec->ptags[n / ec->ntags_per_bucket][n % ec->ntags_per_bucket]

struct elwin_io {
	struct elwin_config *ec;
	struct bio *orig_bio;
	struct bio *clone_bio;

	sector_t sector;
	sector_t elwin_sector;
	unsigned long elwin_sector_count;

	blk_status_t error;
	struct work_struct work;

	sector_t current_elwin_sector;
	struct scatterlist sg_in[4];
	struct scatterlist sg_out[4];
	struct aead_request aead_req;
};

/* Page allocation logic is copied from dm-crypt.c */
static void *elwin_page_alloc(gfp_t gfp_mask, void *pool_data)
{
	struct elwin_config *ec = pool_data;
	struct page *page;

	/*
	 * Note, percpu_counter_read_positive() may over (and under) estimate
	 * the current usage by at most (batch - 1) * num_online_cpus() pages,
	 * but avoids potential spinlock contention of an exact result.
	 */
	if (unlikely(percpu_counter_read_positive(&ec->n_allocated_pages) >= elwin_pages_per_client) &&
	    likely(gfp_mask & __GFP_NORETRY))
		return NULL;

	page = alloc_page(gfp_mask);
	if (likely(page != NULL))
		percpu_counter_add(&ec->n_allocated_pages, 1);

	return page;
}

static void elwin_page_free(void *page, void *pool_data)
{
	struct elwin_config *ec = pool_data;

	__free_page(page);
	percpu_counter_sub(&ec->n_allocated_pages, 1);
}

static void elwin_calculate_pages_per_client(void)
{
	unsigned long pages =
		(totalram_pages() - totalhigh_pages()) * ELWIN_MEMORY_PERCENT / 100;

	if (!elwin_clients_n)
		return;

	pages /= elwin_clients_n;
	if (pages < ELWIN_MIN_PAGES_PER_CLIENT)
		pages = ELWIN_MIN_PAGES_PER_CLIENT;
	elwin_pages_per_client = pages;
}

static void elwin_dtr(struct dm_target *ti)
{
	struct elwin_config *ec = (struct elwin_config *) ti->private;
	int i;

	ti->private = NULL;

	if (!ec)
		return;

	if (ec->spin_queue)
		destroy_workqueue(ec->spin_queue);
	if (ec->integrity_queue)
		destroy_workqueue(ec->integrity_queue);

	crypto_free_aead(ec->aead_tfm);
	ec->aead_tfm = NULL;

	bioset_exit(&ec->bs);
	mempool_exit(&ec->bio_page_pool);

	WARN_ON(percpu_counter_sum(&ec->n_allocated_pages) != 0);
	percpu_counter_destroy(&ec->n_allocated_pages);

	mutex_destroy(&ec->bio_alloc_lock);

	elwin_spin_map_free(&ec->spinmap);

	for (i = 0; i < ec->ntags_buckets; ++i) {
		kfree(ec->ptags[i]);
		ec->ptags[i] = NULL;
	}
	kfree(ec->ptags);
	ec->ptags = NULL;

	if (ec->dev) {
		dm_put_device(ti, ec->dev);

		spin_lock(&elwin_clients_lock);
		WARN_ON(!elwin_clients_n);
		elwin_clients_n--;
		elwin_calculate_pages_per_client();
		spin_unlock(&elwin_clients_lock);
	}

	kfree(ec);
}

/*
 * Construct an elwin mapping: <dev_path> <offset>
 */
static int elwin_ctr(struct dm_target *ti, unsigned int argc, char **argv)
{
	struct elwin_config *ec;
	unsigned long long start;
	char tmp_c;
	int r, i;
	u8 aead_key[AES_MAX_KEY_SIZE];

	if (argc != 2) {
		ti->error = "Invalid argument count";
		return -EINVAL;
	}

	if (ti->len & ((ELWIN_SECTOR_SIZE >> SECTOR_SHIFT) - 1)) {
		ti->error = "Device size is not multiple of sector size";
		return -EINVAL;
	}

	if (sscanf(argv[1], "%llu%c", &start, &tmp_c) != 1 ||
			start != (sector_t)start) {
		ti->error = "Invalid device sector";
		return -EINVAL;
	}

	ec = kzalloc(sizeof(*ec), GFP_KERNEL);
	if (ec == NULL) {
		ti->error = "Cannot allocate elwin context";
		return -ENOMEM;
	}

	ti->per_io_data_size = sizeof(struct elwin_io) + crypto_aead_reqsize(ec->aead_tfm);
	ti->num_discard_bios = 1;
	ti->num_flush_bios = 1;
	ec->start = start;

	ti->private = ec;

	ec->ntags = ti->len >> (ELWIN_SECTOR_SHIFT - SECTOR_SHIFT);
	ec->ntags_per_bucket = (1 << MAX_ORDER) / sizeof(struct elwin_tag);
	ec->ntags_buckets = (ec->ntags + ec->ntags_per_bucket - 1) / ec->ntags_per_bucket;
	ec->ptags = kzalloc(sizeof(struct elwin_tag*) * ec->ntags_buckets, GFP_KERNEL);
	if (ec->ptags == NULL) {
		ti->error = "Cannot allocate elwin tags";
		elwin_dtr(ti);
		return -ENOMEM;
	}

	for (i = 0; i < ec->ntags_buckets; ++i) {
		unsigned long long n = ec->ntags_per_bucket;
		ec->ptags[i] =
			kzalloc(sizeof(struct elwin_tag) * n, GFP_KERNEL);

		if (!ec->ptags[i]) {
			ti->error = "Cannot allocate elwin tags";
			elwin_dtr(ti);
			return -ENOMEM;
		}
	}

	r = elwin_spin_map_init(&ec->spinmap, ec->ntags);
	if (r) {
		ti->error = "Cannot initialize elwin spinmap";
		elwin_dtr(ti);
		return r;
	}

	r = bioset_init(&ec->bs, MIN_IOS, 0, BIOSET_NEED_BVECS);
	if (r) {
		ti->error = "Cannot allocate elwin bioset";
		elwin_dtr(ti);
		return r;
	}

	mutex_init(&ec->bio_alloc_lock);

	r = percpu_counter_init(&ec->n_allocated_pages, 0, GFP_KERNEL);
	if (r) {
		ti->error = "Cannot initialize elwin page counter";
		elwin_dtr(ti);
		return r;
	}

	r = mempool_init(
		&ec->bio_page_pool, BIO_MAX_PAGES, elwin_page_alloc,
		elwin_page_free, ec);
	if (r) {
		ti->error = "Cannot allocate elwin bio page pool";
		elwin_dtr(ti);
		return r;
	}

	ec->aead_tfm = crypto_alloc_aead("gcm(aes)", 0, 0);
	if (IS_ERR(ec->aead_tfm)) {
		r = PTR_ERR(ec->aead_tfm);
		ec->aead_tfm = NULL;
		ti->error = "Cannot allocate elwin aead tfm";
		elwin_dtr(ti);
		return r;
	}

	get_random_bytes(aead_key, sizeof(aead_key));
	r = crypto_aead_setkey(ec->aead_tfm, aead_key, sizeof(aead_key));
	if (r) {
		ti->error = "Failed to set elwin aead key";
		elwin_dtr(ti);
		return r;
	}

	r = crypto_aead_setauthsize(ec->aead_tfm, ELWIN_AUTH_TAG_SIZE);
	if (r) {
		ti->error = "Failed to set elwin aead tag size";
		elwin_dtr(ti);
		return r;
	}

	ec->spin_queue = alloc_workqueue("kelwin_spin", WQ_MEM_RECLAIM, 1);
	if (!ec->spin_queue) {
		ti->error = "Failed to create elwin io queue";
		elwin_dtr(ti);
		return r;
	}

	ec->integrity_queue = alloc_workqueue(
		"kelwin",
		WQ_HIGHPRI | WQ_CPU_INTENSIVE | WQ_MEM_RECLAIM | WQ_UNBOUND,
		num_online_cpus());
	if (!ec->integrity_queue) {
		ti->error = "Failed to create elwin integrity queue";
		elwin_dtr(ti);
		return r;
	}

	r = dm_get_device(ti, argv[0], dm_table_get_mode(ti->table), &ec->dev);
	if (r) {
		ti->error = "Device lookup failed";
		elwin_dtr(ti);
		return r;
	}

	spin_lock(&elwin_clients_lock);
	elwin_clients_n++;
	elwin_calculate_pages_per_client();
	spin_unlock(&elwin_clients_lock);

	return 0;
}

static int elwin_convert_sector_aead(
	struct elwin_io *io, unsigned long elwin_sector,
	u8 *dst, u8 *src,
	u8 nonce[ELWIN_NONCE_SIZE],
	u8 auth_tag[ELWIN_AUTH_TAG_SIZE])
{
	struct aead_request *req = &io->aead_req;
	DECLARE_CRYPTO_WAIT(wait);
	int r;

	memset(req, 0, sizeof(struct aead_request));

	io->current_elwin_sector = elwin_sector;

	sg_init_table(io->sg_in, 4);
	sg_set_buf(&io->sg_in[0], &io->current_elwin_sector, sizeof(elwin_sector));
	sg_set_buf(&io->sg_in[1], nonce, ELWIN_NONCE_SIZE);
	sg_set_buf(&io->sg_in[2], src, ELWIN_SECTOR_SIZE);
	sg_set_buf(&io->sg_in[3], auth_tag, ELWIN_AUTH_TAG_SIZE);

	sg_init_table(io->sg_out, 4);
	sg_set_buf(&io->sg_out[0], &io->current_elwin_sector, sizeof(elwin_sector));
	sg_set_buf(&io->sg_out[1], nonce, ELWIN_NONCE_SIZE);
	sg_set_buf(&io->sg_out[2], dst, ELWIN_SECTOR_SIZE);
	sg_set_buf(&io->sg_out[3], auth_tag, ELWIN_AUTH_TAG_SIZE);

	aead_request_set_tfm(req, io->ec->aead_tfm);
	aead_request_set_ad(req, sizeof(elwin_sector) + ELWIN_NONCE_SIZE);
	aead_request_set_callback(req, 0, crypto_req_done, &wait);

	if (bio_data_dir(io->orig_bio) == READ) {
		aead_request_set_crypt(
			req, io->sg_in, io->sg_out,
			ELWIN_SECTOR_SIZE + ELWIN_AUTH_TAG_SIZE, nonce);
		r = crypto_wait_req(crypto_aead_decrypt(req), &wait);
	} else {
		aead_request_set_crypt(
			req, io->sg_in, io->sg_out, ELWIN_SECTOR_SIZE, nonce);
		r = crypto_wait_req(crypto_aead_encrypt(req), &wait);
	}

	if (r == -EBADMSG) {
		DMERR_LIMIT("INTEGRITY AEAD ERROR, sector %llu",
			    (unsigned long long)le64_to_cpu(elwin_sector));
		return BLK_STS_PROTECTION;
	} else if (r)
		return BLK_STS_IOERR;

	return 0;
}

static void elwin_convert(struct elwin_io *io)
{
	struct elwin_config *ec = io->ec;
	struct bio *bio_in = io->orig_bio;
	struct bio *bio_out =
		bio_data_dir(io->orig_bio) == READ
		? io->orig_bio
		: io->clone_bio;
	struct bvec_iter iter_in = bio_in->bi_iter;
	struct bvec_iter iter_out = bio_out->bi_iter;
	unsigned long elwin_sector = io->elwin_sector;

	do {
		struct bio_vec bv_in = bio_iter_iovec(bio_in, iter_in);
		struct bio_vec bv_out = bio_iter_iovec(bio_out, iter_out);
		u8 *src, *dst;
		struct elwin_tag *tag;

		BUG_ON(elwin_sector >= io->ec->ntags);

		/* Reject unexpected unaligned bio. */
		if (unlikely(bv_in.bv_len & (ELWIN_SECTOR_SIZE - 1))) {
			io->error = BLK_STS_IOERR;
			return;
		}

		/* Calculate source and destination buffers addresses. */
		src = page_address(bv_in.bv_page) + bv_in.bv_offset;
		dst = page_address(bv_out.bv_page) + bv_out.bv_offset;

		/* Select the tag for the sector. */
		tag = ELWIN_SECTOR_TAG(ec, elwin_sector);

		/* Generate a new nonce on write. */
		if (bio_data_dir(bio_in) == WRITE)
			get_random_bytes(tag->nonce, ELWIN_NONCE_SIZE);

		io->error = elwin_convert_sector_aead(
			io, elwin_sector, dst, src, tag->nonce, tag->auth_tag);

		if (io->error)
			return;

		/* Advance iterators and the sector index. */
		++elwin_sector;
		bio_advance_iter(bio_in, &iter_in, ELWIN_SECTOR_SIZE);
		bio_advance_iter(bio_out, &iter_out, ELWIN_SECTOR_SIZE);
	} while (iter_in.bi_size);
}

static void elwin_free_clone_pages(struct elwin_config *ec, struct bio *clone)
{
	struct bio_vec *bv;
	struct bvec_iter_all iter_all;

	bio_for_each_segment_all(bv, clone, iter_all) {
		BUG_ON(!bv->bv_page);
		mempool_free(bv->bv_page, &ec->bio_page_pool);
	}
}

/*
 * Generate a new unfragmented bio with the given size
 * This should never violate the device limitations (but only because
 * max_segment_size is being constrained to PAGE_SIZE).
 *
 * This function may be called concurrently. If we allocate from the mempool
 * concurrently, there is a possibility of deadlock. For example, if we have
 * mempool of 256 pages, two processes, each wanting 256, pages allocate from
 * the mempool concurrently, it may deadlock in a situation where both processes
 * have allocated 128 pages and the mempool is exhausted.
 *
 * In order to avoid this scenario we allocate the pages under a mutex.
 *
 * In order to not degrade performance with excessive locking, we try
 * non-blocking allocations without a mutex first but on failure we fallback
 * to blocking allocations with a mutex.
 *
 * This function is mostly copied from crypt_alloc_buffer in dm-crypt.c
 */
static struct bio *elwin_clone_bio(struct elwin_io *io)
{
	struct elwin_config *ec = io->ec;
	struct bio *bio_in = io->orig_bio;
	struct bio *clone;
	gfp_t gfp_mask = GFP_NOWAIT | __GFP_HIGHMEM;
	unsigned int nr_iovecs =
		(bio_in->bi_iter.bi_size + PAGE_SIZE - 1) >> PAGE_SHIFT;
	unsigned int i, len, remaining_size;
	struct page *page;

	for (;;) {
		bool locked = false;

		if (unlikely(gfp_mask & __GFP_DIRECT_RECLAIM)) {
			mutex_lock(&ec->bio_alloc_lock);
			locked = true;
		}

		clone = bio_alloc_bioset(GFP_NOIO, nr_iovecs, &ec->bs);
		if (!clone)
			break;

		remaining_size = bio_in->bi_iter.bi_size;

		for (i = 0; i < nr_iovecs; ++i) {
			page = mempool_alloc(&ec->bio_page_pool, gfp_mask);
			if (!page) {
				elwin_free_clone_pages(ec, clone);
				bio_put(clone);
				gfp_mask |= __GFP_DIRECT_RECLAIM;
				clone = NULL;
				break;
			}
			len = (remaining_size > PAGE_SIZE)
				? PAGE_SIZE
				: remaining_size;
			bio_add_page(clone, page, len, 0);
			remaining_size -= len;
		}
		if (unlikely(locked))
			mutex_unlock(&ec->bio_alloc_lock);
		if (!remaining_size)
			break;
	}

	return clone;
}

/* Forward declarations of some interdepenendent functions. */
static void elwin_convert_write(struct work_struct *work);
static void elwin_convert_read(struct work_struct *work);
static void elwin_end_io(struct bio *clone);

/*
 * Read path:
 *  * Fast clone bio with the same pages - since we are allowed to dirty those.
 *  * Try locking the range in spin-map. Post to spin queue if fails.
 *  * Issue bio to the underlying subsystem.
 *  * Callback is called when bio finishes, it may be called in irq context.
 *  * Callback posts the task to integrity queue.
 *  * Integrity queue decrypts, verifies the tag and finishes original bio.
 *  * Resources allocated for the io are freed.
 *
 * Write path:
 *  * Try locking the range in spin-map. Post to spin queue if fails.
 *  * Post task to integrity queue - so we do not potentially sleep on an
 *    allocation of io buffers within caller context.
 *  * Integrity queue full clones the bio - we can't be encrypting the data
 *    in-place since the caller expects that buffers to be read-only, thus
 *    we also allocate new buffer pages.
 *  * Integrity queue generate a new nonce, uses it to encrypt the data into the
 *    newly allocated buffer, and stores nonce and tag in memory.
 *  * Integrity queue issues a bio to the underlying subsystem.
 *  * Callback is called when bio finishes, it may be called in irq context.
 *  * Resources allocated for the io are freed.
 */

static void elwin_bio_init(struct elwin_io *io, struct bio *clone)
{
	struct elwin_config *ec = io->ec;

	clone->bi_private = io;
	clone->bi_end_io = elwin_end_io;
	clone->bi_opf = io->orig_bio->bi_opf;
	clone->bi_iter.bi_sector = ec->start + io->sector;
	bio_set_dev(clone, ec->dev->bdev);
	io->clone_bio = clone;
}

static void elwin_spin(struct work_struct *work)
{
	struct elwin_io *io = container_of(work, struct elwin_io, work);
	struct elwin_config *ec = io->ec;

	elwin_spin_map_lock_range(
		&ec->spinmap, io->elwin_sector, io->elwin_sector_count);

	if (bio_data_dir(io->orig_bio) == READ) {
		generic_make_request(io->clone_bio);
	} else {
		INIT_WORK(&io->work, elwin_convert_write);
		queue_work(ec->integrity_queue, &io->work);
	}
}

static bool elwin_lock_range_or_queue(struct elwin_io *io)
{
	struct elwin_config *ec = io->ec;

	if (elwin_spin_map_try_lock_range(
		&ec->spinmap, io->elwin_sector, io->elwin_sector_count))
		return true;

	INIT_WORK(&io->work, elwin_spin);
	queue_work(ec->spin_queue, &io->work);

	return false;
}

static void elwin_unlock_range(struct elwin_io *io)
{
	struct elwin_config *ec = io->ec;

	elwin_spin_map_unlock_range(
		&ec->spinmap, io->elwin_sector, io->elwin_sector_count);
}

static void elwin_finish_bio(struct elwin_io *io)
{
	struct elwin_config *ec = io->ec;

	elwin_unlock_range(io);

	if (bio_data_dir(io->orig_bio) == WRITE)
		elwin_free_clone_pages(ec, io->clone_bio);

	io->orig_bio->bi_status = io->error;
	bio_put(io->clone_bio);
	bio_endio(io->orig_bio);
}

static void elwin_end_io(struct bio *clone)
{
	struct elwin_io *io = (struct elwin_io *) clone->bi_private;
	struct elwin_config *ec = io->ec;

	io->error = clone->bi_status;

	if (bio_data_dir(clone) == READ && !io->error) {
		INIT_WORK(&io->work, elwin_convert_read);
		queue_work(ec->integrity_queue, &io->work);
		return;
	}

	elwin_finish_bio(io);
}

static void elwin_convert_read(struct work_struct *work)
{
	struct elwin_io *io = container_of(work, struct elwin_io, work);

	elwin_convert(io);
	elwin_finish_bio(io);
}

static void elwin_convert_write(struct work_struct *work)
{
	struct elwin_io *io = container_of(work, struct elwin_io, work);
	struct bio *clone;

	/* Allocate new bio on write so we do not destroy original buffer. */
	clone = elwin_clone_bio(io);
	if (unlikely(!clone)) {
		io->orig_bio->bi_status = BLK_STS_RESOURCE;
		bio_endio(io->orig_bio);
		return;
	}

	elwin_bio_init(io, clone);
	elwin_convert(io);

	if (io->error) {
		elwin_finish_bio(io);
		return;
	}

	generic_make_request(io->clone_bio);
}

static void elwin_start_read(struct elwin_io *io)
{
	struct elwin_config *ec = io->ec;
	struct bio *clone;

	/* Fast clone to share underlying buffers for read. */
	clone = bio_clone_fast(io->orig_bio, GFP_NOIO, &ec->bs);
	if (unlikely(!clone)) {
		io->orig_bio->bi_status = BLK_STS_RESOURCE;
		bio_endio(io->orig_bio);
		return;
	}

	elwin_bio_init(io, clone);
	if (!elwin_lock_range_or_queue(io))
		return;

	generic_make_request(clone);
}

static void elwin_start_write(struct elwin_io *io)
{
	struct elwin_config *ec = io->ec;

	if (!elwin_lock_range_or_queue(io))
		return;

	INIT_WORK(&io->work, elwin_convert_write);
	queue_work(ec->integrity_queue, &io->work);
}

static int elwin_map(struct dm_target *ti, struct bio *bio)
{
	struct elwin_config *ec = (struct elwin_config *) ti->private;
	struct elwin_io *io;

	/* Check if bio is too large, split as needed. */
	if (unlikely(bio->bi_iter.bi_size > (BIO_MAX_PAGES << PAGE_SHIFT)) &&
			(bio_data_dir(bio) == WRITE))
		dm_accept_partial_bio(bio, ((BIO_MAX_PAGES << PAGE_SHIFT) >> SECTOR_SHIFT));

	/*
	 * Ensure that bio is a multiple of internal sector encryption size
	 * and is aligned to this size as defined in IO hints.
	 */
	if (unlikely((bio->bi_iter.bi_sector & ((ELWIN_SECTOR_SIZE >> SECTOR_SHIFT) - 1)) != 0))
		return DM_MAPIO_KILL;

	if (unlikely(bio->bi_iter.bi_size & (ELWIN_SECTOR_SIZE - 1)))
		return DM_MAPIO_KILL;

	/* For FLUSH/DISCARD ops just remap the request. */
	if (unlikely(bio->bi_opf & REQ_PREFLUSH || bio_op(bio) == REQ_OP_DISCARD)) {
		bio_set_dev(bio, ec->dev->bdev);
		if (bio_sectors(bio))
			bio->bi_iter.bi_sector = ec->start +
				dm_target_offset(ti, bio->bi_iter.bi_sector);
		return DM_MAPIO_REMAPPED;
	}

	io = dm_per_bio_data(bio, sizeof(struct elwin_io) + crypto_aead_reqsize(ec->aead_tfm));
	io->ec = ec;
	io->orig_bio = bio;
	io->clone_bio = NULL;
	io->sector = dm_target_offset(ti, bio->bi_iter.bi_sector);
	io->elwin_sector = bio->bi_iter.bi_sector >> (ELWIN_SECTOR_SHIFT - SECTOR_SHIFT);
	io->elwin_sector_count = bio->bi_iter.bi_size / ELWIN_SECTOR_SIZE;

	if (bio_data_dir(bio) == READ)
		elwin_start_read(io);
	else
		elwin_start_write(io);

	return DM_MAPIO_SUBMITTED;
}

static void elwin_status(struct dm_target *ti, status_type_t type,
		unsigned int status_flags, char *result, unsigned int maxlen)
{
	struct elwin_config *ec = (struct elwin_config *) ti->private;

	switch (type) {
	case STATUSTYPE_INFO:
		result[0] = '\0';
		break;

	case STATUSTYPE_TABLE:
		snprintf(result, maxlen, "%s %llu", ec->dev->name,
				(unsigned long long) ec->start);
		break;
	}
}

static int elwin_iterate_devices(struct dm_target *ti,
		iterate_devices_callout_fn fn, void *data)
{
	struct elwin_config *ec = (struct elwin_config *) ti->private;

	return fn(ti, ec->dev, ec->start, ti->len, data);
}

/* Hint the client that we expect a certain block-size for input, not 512. */
static void elwin_io_hints(struct dm_target *ti, struct queue_limits *limits)
{
	limits->max_segment_size = PAGE_SIZE;

	limits->logical_block_size =
		max_t(unsigned int, limits->logical_block_size, ELWIN_SECTOR_SIZE);
	limits->physical_block_size =
		max_t(unsigned int, limits->physical_block_size, ELWIN_SECTOR_SIZE);
	limits->io_min = max_t(unsigned int, limits->io_min, ELWIN_SECTOR_SIZE);
}

static struct target_type elwin_target = {
	.name = "elwin",
	.version = {1, 0, 0},
	.module = THIS_MODULE,
	.ctr = elwin_ctr,
	.dtr = elwin_dtr,
	.map = elwin_map,
	.status = elwin_status,
	.iterate_devices = elwin_iterate_devices,
	.io_hints = elwin_io_hints,
};

static int __init dm_elwin_init(void)
{
	int r;

	r = dm_register_target(&elwin_target);

	if (r < 0)
		DMERR("register failed %d", r);

	return r;
}

static void __exit dm_elwin_exit(void)
{
	dm_unregister_target(&elwin_target);
}

module_init(dm_elwin_init);
module_exit(dm_elwin_exit);

MODULE_AUTHOR("Daniil Lunev <dlunev@chromium.org>");
MODULE_DESCRIPTION(DM_NAME " target for ephemeral light-weight integrity");
MODULE_LICENSE("GPL");
