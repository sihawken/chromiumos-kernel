// SPDX-License-Identifier: GPL-2.0-only
/*
 *	drivers/md/dm-elwin.cc
 *
 *	Copyright 2022 Google LLC.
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

struct elwin_config {
	struct dm_dev *dev;
	sector_t start;

	unsigned long sector_size;
	unsigned long sector_shift;

	unsigned long tag_size;
	unsigned long ntags;
	unsigned long ntags_buckets;
	unsigned long ntags_per_bucket;
	unsigned long bytes_per_bucket;
	u8 **ptags;
	struct elwin_spin_map spinmap;

	struct bio_set bs;

	struct workqueue_struct *spin_queue;
};

#define ELWIN_SECTOR_TAG(ec, n) \
	(&ec->ptags[n / ec->ntags_per_bucket][n % ec->ntags_per_bucket * ec->tag_size])
#define ELWIN_BUCKET_SECTORS_AFTER(ec, n) \
	(ec->ntags_per_bucket - n % ec->ntags_per_bucket)

struct elwin_io {
	struct elwin_config *ec;
	struct bio *orig_bio;
	struct bio *clone_bio;

	sector_t sector;
	sector_t elwin_sector;
	unsigned long elwin_sector_count;

	struct work_struct work;
};

/*
 * DM elwin profile, protection is performed layer above (dm-crypt)
 */
static const struct blk_integrity_profile elwin_profile = {
	.name			= "DM-DIF-EXT-TAG",
	.generate_fn		= NULL,
	.verify_fn		= NULL,
};

static void elwin_set_integrity(struct dm_target *ti, struct elwin_config *ec) {
	struct gendisk *disk = dm_disk(dm_table_get_md(ti->table));
	struct blk_integrity bi;

	memset(&bi, 0, sizeof(bi));
	bi.profile = &elwin_profile;
	bi.tuple_size = ec->tag_size;
	bi.tag_size = bi.tuple_size;
	bi.interval_exp = __ffs(ec->sector_size);

	blk_integrity_register(disk, &bi);
	blk_queue_max_integrity_segments(disk->queue, UINT_MAX);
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

	bioset_exit(&ec->bs);

	elwin_spin_map_free(&ec->spinmap);

	for (i = 0; i < ec->ntags_buckets; ++i) {
		kfree(ec->ptags[i]);
		ec->ptags[i] = NULL;
	}
	kfree(ec->ptags);
	ec->ptags = NULL;

	if (ec->dev)
		dm_put_device(ti, ec->dev);

	kfree(ec);
}

/*
 * Construct an elwin mapping: <dev_path> <offset> <sector_size> <tag_size>
 */
static int elwin_ctr(struct dm_target *ti, unsigned int argc, char **argv)
{
	struct elwin_config *ec;
	unsigned long long start;
	unsigned long long sector_size;
	unsigned long long tag_size;
	char tmp_c;
	int r, i;

	if (argc != 4) {
		ti->error = "Invalid argument count";
		return -EINVAL;
	}

	if (sscanf(argv[1], "%llu%c", &start, &tmp_c) != 1 ||
			start != (sector_t)start) {
		ti->error = "Invalid device sector";
		return -EINVAL;
	}

	if (sscanf(argv[2], "%llu%c", &sector_size, &tmp_c) != 1 ||
			(sector_size & (sector_size - 1)) || sector_size < SECTOR_SIZE ||
			sector_size > 4096) {
		ti->error = "Invalid sector size";
		return -EINVAL;
	}

	if (sscanf(argv[3], "%llu%c", &tag_size, &tmp_c) != 1) {
		ti->error = "Invalid tag size";
		return -EINVAL;
	}

	if (ti->len & ((sector_size >> SECTOR_SHIFT) - 1)) {
		ti->error = "Device size is not multiple of sector size";
		return -EINVAL;
	}

	ec = kzalloc(sizeof(*ec), GFP_KERNEL);
	if (ec == NULL) {
		ti->error = "Cannot allocate elwin context";
		return -ENOMEM;
	}

	ti->per_io_data_size = sizeof(struct elwin_io);
	ti->num_discard_bios = 1;
	ti->num_flush_bios = 1;
	ec->start = start;

	ti->private = ec;

	ec->sector_size = sector_size;
	ec->sector_shift = __ffs(ec->sector_size) - SECTOR_SHIFT;

	ec->tag_size = tag_size;
	ec->ntags = ti->len >> ec->sector_shift;
	ec->ntags_per_bucket = (1 << MAX_ORDER) / ec->tag_size;
	ec->bytes_per_bucket = ec->ntags_per_bucket * ec->tag_size;
	ec->ntags_buckets = (ec->ntags + ec->ntags_per_bucket - 1) / ec->ntags_per_bucket;
	ec->ptags = kzalloc(sizeof(u8*) * ec->ntags_buckets, GFP_KERNEL);
	if (ec->ptags == NULL) {
		ti->error = "Cannot allocate elwin tags";
		elwin_dtr(ti);
		return -ENOMEM;
	}

	for (i = 0; i < ec->ntags_buckets; ++i) {
		unsigned long long n = ec->ntags_per_bucket;
		ec->ptags[i] =
			kzalloc(ec->tag_size * n, GFP_KERNEL);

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

	ec->spin_queue = alloc_workqueue("kelwin_spin", WQ_MEM_RECLAIM, 1);
	if (!ec->spin_queue) {
		ti->error = "Failed to create elwin io queue";
		elwin_dtr(ti);
		return r;
	}

	r = dm_get_device(ti, argv[0], dm_table_get_mode(ti->table), &ec->dev);
	if (r) {
		ti->error = "Device lookup failed";
		elwin_dtr(ti);
		return r;
	}

	elwin_set_integrity(ti, ec);

	return 0;
}

static void elwin_start_write(struct elwin_io *io);
static void elwin_start_read(struct elwin_io *io);

static void elwin_spin(struct work_struct *work)
{
	struct elwin_io *io = container_of(work, struct elwin_io, work);
	struct elwin_config *ec = io->ec;

	elwin_spin_map_lock_range(
		&ec->spinmap, io->elwin_sector, io->elwin_sector_count);

	if (bio_data_dir(io->orig_bio) == READ) {
		elwin_start_read(io);
	} else {
		elwin_start_write(io);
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

static void elwin_integrity_tags(struct elwin_io *io) {
	struct elwin_config *ec = io->ec;
	struct bio_integrity_payload *bip = bio_integrity(io->orig_bio);
	sector_t elwin_sector = io->elwin_sector;
	sector_t elwin_sector_limit = io->elwin_sector + io->elwin_sector_count;

	if (!bip)
		return;

	while (elwin_sector < elwin_sector_limit) {
		sector_t sectors_todo = min(ELWIN_BUCKET_SECTORS_AFTER(ec, elwin_sector), elwin_sector_limit - elwin_sector);
		unsigned bytes_todo = sectors_todo * ec->tag_size;
		char *tag_ptr = ELWIN_SECTOR_TAG(ec, elwin_sector);

		do {
			struct bio_vec biv = bvec_iter_bvec(bip->bip_vec, bip->bip_iter);
			unsigned bytes_now = min(biv.bv_len, bytes_todo);
			char *tag_addr;
			BUG_ON(!bip->bip_iter.bi_size);
			BUG_ON(PageHighMem(biv.bv_page));
			tag_addr = lowmem_page_address(biv.bv_page) + biv.bv_offset;

			if (bio_data_dir(io->orig_bio) == WRITE) {
				memcpy(tag_ptr, tag_addr, bytes_now);
			} else {
				memcpy(tag_addr, tag_ptr, bytes_now);
			}

			bvec_iter_advance(bip->bip_vec, &bip->bip_iter, bytes_now);
			tag_ptr += bytes_now;
			bytes_todo -= bytes_now;
		} while(bytes_todo);

		elwin_sector += sectors_todo;
	}
}

static void elwin_end_io(struct bio *clone)
{
	struct elwin_io *io = clone->bi_private;
	struct elwin_config *ec = io->ec;

	if (bio_data_dir(io->orig_bio) == READ)
		elwin_integrity_tags(io);

	elwin_spin_map_unlock_range(
		&ec->spinmap, io->elwin_sector, io->elwin_sector_count);

	io->orig_bio->bi_status = io->clone_bio->bi_status;
	bio_put(io->clone_bio);
	bio_endio(io->orig_bio);
}

static void elwin_start_read(struct elwin_io *io)
{
	generic_make_request(io->clone_bio);
}

static void elwin_start_write(struct elwin_io *io)
{
	elwin_integrity_tags(io);
	generic_make_request(io->clone_bio);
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
	if (unlikely((bio->bi_iter.bi_sector & ((ec->sector_size >> SECTOR_SHIFT) - 1)) != 0))
		return DM_MAPIO_KILL;

	if (unlikely(bio->bi_iter.bi_size & (ec->sector_size - 1)))
		return DM_MAPIO_KILL;

	/* For FLUSH/DISCARD ops just remap the request. */
	if (unlikely(bio->bi_opf & REQ_PREFLUSH || bio_op(bio) == REQ_OP_DISCARD)) {
		bio_set_dev(bio, ec->dev->bdev);
		if (bio_sectors(bio))
			bio->bi_iter.bi_sector = ec->start +
				dm_target_offset(ti, bio->bi_iter.bi_sector);
		return DM_MAPIO_REMAPPED;
	}

	io = dm_per_bio_data(bio, sizeof(struct elwin_io));
	io->ec = ec;
	io->orig_bio = bio;
	io->clone_bio = NULL;
	io->sector = dm_target_offset(ti, bio->bi_iter.bi_sector);
	io->elwin_sector = bio->bi_iter.bi_sector >> ec->sector_shift;
	io->elwin_sector_count = bio->bi_iter.bi_size / ec->sector_size;

	/* Fast clone to share underlying buffers. */
	io->clone_bio = bio_clone_fast(io->orig_bio, GFP_NOIO, &ec->bs);
	if (unlikely(!io->clone_bio)) {
		io->orig_bio->bi_status = BLK_STS_RESOURCE;
		return DM_MAPIO_KILL;
	}

	io->clone_bio->bi_private = io;
	io->clone_bio->bi_end_io = elwin_end_io;
	io->clone_bio->bi_opf = io->orig_bio->bi_opf;
	io->clone_bio->bi_iter.bi_sector = ec->start + io->sector;
	io->clone_bio->bi_opf &= ~REQ_INTEGRITY;
	io->clone_bio->bi_integrity = NULL;
	bio_set_dev(io->clone_bio, ec->dev->bdev);

	if (!elwin_lock_range_or_queue(io))
		return DM_MAPIO_SUBMITTED;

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
	struct elwin_config *ec = (struct elwin_config *) ti->private;

	limits->max_segment_size = PAGE_SIZE;
	limits->logical_block_size =
		max_t(unsigned int, limits->logical_block_size, ec->sector_size);
	limits->physical_block_size =
		max_t(unsigned int, limits->physical_block_size, ec->sector_size);
	limits->io_min = max_t(unsigned int, limits->io_min, ec->sector_size);
}

static struct target_type elwin_target = {
	.name = "elwin",
	.version = {1, 0, 0},
	.module = THIS_MODULE,
	.features		= DM_TARGET_SINGLETON | DM_TARGET_INTEGRITY,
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
