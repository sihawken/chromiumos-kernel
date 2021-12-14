/*
 * Copyright (C) 2010 The Chromium OS Authors <chromium-os-dev@chromium.org>
 *                    All Rights Reserved.
 *
 * This file is released under the GPL.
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
#include <crypto/gcm.h>

#include <linux/device-mapper.h>

#define DM_MSG_PREFIX "elwin"

#define MIN_IOS 64

#define ELWIN_SECTOR_SIZE PAGE_SIZE
#define ELWIN_SECTOR_SHIFT PAGE_SHIFT
#define ELWIN_NONCE_SIZE 16
#define ELWIN_AUTH_TAG_SIZE 8

struct elwin_spin_map {
	unsigned long *bitmap;
	unsigned long size;
};

static int elwin_spin_map_init(struct elwin_spin_map *map, unsigned long size)
{
	unsigned long bytes;

	/* Amount of required bytes, rounded up to the multiple of |unsigned long|. */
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

static void elwin_spin_map_unlock(struct elwin_spin_map *map, unsigned long bit)
{
	BUG_ON(bit >= map->size);
	BUG_ON(!map->bitmap);
	clear_bit_unlock(bit, map->bitmap);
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

struct elwin_tag {
	unsigned char nonce[ELWIN_NONCE_SIZE];
	unsigned char checksum[ELWIN_AUTH_TAG_SIZE];
};

struct elwin_config {
	struct dm_dev *dev;
	sector_t start;

	unsigned long long ntags;
	struct elwin_tag *tags;
	struct elwin_spin_map spinmap;

	struct bio_set bs;

	struct workqueue_struct *spin_queue;
	struct workqueue_struct *integrity_queue;

	struct crypto_aead *aead_tfm;
};

struct elwin_io {
	struct elwin_config *ec;
	struct bio *orig_bio;
	struct bio *clone_bio;

	sector_t sector;
	sector_t elwin_sector;
	unsigned long elwin_sector_count;

	struct aead_request aead_req;
	struct scatterlist sg_in[3];
	struct scatterlist sg_out[3];

	blk_status_t error;
	struct work_struct work;
};

static void elwin_dtr(struct dm_target *ti)
{
	struct elwin_config *ec = (struct elwin_config *) ti->private;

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

	elwin_spin_map_free(&ec->spinmap);

	vfree(ec->tags);
	ec->tags = NULL;

	if (ec->dev)
		dm_put_device(ti, ec->dev);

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
	int r;
	unsigned char aead_key[16];  // XXX use const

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

	ti->per_io_data_size = sizeof(struct elwin_io);
	ti->num_discard_bios = 1;
	ti->num_flush_bios = 1;
	ec->start = start;

	ti->private = ec;

	ec->ntags = ti->len >> (ELWIN_SECTOR_SHIFT - SECTOR_SHIFT);
	ec->tags = vmalloc(sizeof(struct elwin_tag) * ec->ntags);
	if (ec->tags == NULL) {
		ti->error = "Cannot allocate elwin tags";
		elwin_dtr(ti);
		return -ENOMEM;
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

	ec->spin_queue = alloc_workqueue("kelwin_io", WQ_MEM_RECLAIM, 1);
	if (!ec->spin_queue) {
		ti->error = "Failed to create elwin io queue";
		elwin_dtr(ti);
		return r;
	}

	ec->integrity_queue = alloc_workqueue("kelwin", WQ_HIGHPRI | WQ_CPU_INTENSIVE | WQ_MEM_RECLAIM | WQ_UNBOUND, num_online_cpus());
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

	return 0;
}

static int elwin_convert_sector_xor(struct elwin_io *io,
				    unsigned char *dst, unsigned char *src,
				    unsigned char nonce[ELWIN_NONCE_SIZE],
				    unsigned char auth_tag[ELWIN_AUTH_TAG_SIZE])
{
	int todo = ELWIN_SECTOR_SIZE;
	unsigned char auth_tag_tmp[ELWIN_AUTH_TAG_SIZE];
	unsigned char *auth_tag_buf;

	if (bio_data_dir(io->orig_bio) == READ)
		auth_tag_buf = auth_tag_tmp;
	else
		auth_tag_buf = auth_tag;

	memset(auth_tag_buf, 0, ELWIN_AUTH_TAG_SIZE);

	while (todo > 0) {
		crypto_xor(auth_tag_buf, src, ELWIN_AUTH_TAG_SIZE);
		crypto_xor(auth_tag_buf, src + ELWIN_AUTH_TAG_SIZE, ELWIN_AUTH_TAG_SIZE);
		crypto_xor_cpy(dst, src, nonce, ELWIN_NONCE_SIZE);
		dst += ELWIN_NONCE_SIZE;
		src += ELWIN_NONCE_SIZE;
		todo -= ELWIN_NONCE_SIZE;
	}
	if (bio_data_dir(io->orig_bio) == READ &&
	    memcmp(auth_tag_buf, auth_tag, ELWIN_AUTH_TAG_SIZE))
		return BLK_STS_PROTECTION;
	return 0;
}

static int elwin_convert_sector_aead(struct elwin_io *io,
				     unsigned char *dst, unsigned char *src,
				     unsigned char nonce[ELWIN_NONCE_SIZE],
				     unsigned char auth_tag[ELWIN_AUTH_TAG_SIZE])
{
	struct aead_request *req = &io->aead_req;
	DECLARE_CRYPTO_WAIT(wait);
	int r;

	sg_init_table(io->sg_in, 3);
	sg_set_buf(&io->sg_in[0], nonce, ELWIN_NONCE_SIZE);
	sg_set_buf(&io->sg_in[1], src, ELWIN_SECTOR_SIZE);
	sg_set_buf(&io->sg_in[2], auth_tag, ELWIN_AUTH_TAG_SIZE);

	sg_init_table(io->sg_out, 3);
	sg_set_buf(&io->sg_out[0], nonce, ELWIN_NONCE_SIZE);
	sg_set_buf(&io->sg_out[1], dst, ELWIN_SECTOR_SIZE);
	sg_set_buf(&io->sg_out[2], auth_tag, ELWIN_AUTH_TAG_SIZE);

	aead_request_set_tfm(req, io->ec->aead_tfm);
	aead_request_set_ad(req, ELWIN_NONCE_SIZE);
	aead_request_set_callback(req, 0, crypto_req_done, &wait);

	if (bio_data_dir(io->orig_bio) == READ) {
		aead_request_set_crypt(req, io->sg_in, io->sg_out, ELWIN_SECTOR_SIZE + ELWIN_AUTH_TAG_SIZE, nonce);
		r = crypto_wait_req(crypto_aead_decrypt(req), &wait);
	} else {
		aead_request_set_crypt(req, io->sg_in, io->sg_out, ELWIN_SECTOR_SIZE, nonce);
		r = crypto_wait_req(crypto_aead_encrypt(req), &wait);
	}

	if (r == -EBADMSG)
		return BLK_STS_PROTECTION;
	else if (r)
		return BLK_STS_IOERR;

	return 0;
}

static int elwin_convert_sector(struct elwin_io *io,
				unsigned char *dst, unsigned char *src,
				unsigned char nonce[ELWIN_NONCE_SIZE],
				unsigned char auth_tag[ELWIN_AUTH_TAG_SIZE])
{
	if (false)
		return elwin_convert_sector_xor(io, dst, src, nonce, auth_tag);
	else
		return elwin_convert_sector_aead(io, dst, src, nonce, auth_tag);
}

static void elwin_convert(struct work_struct *work)
{
	struct elwin_io *io = container_of(work, struct elwin_io, work);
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
		unsigned char *src, *dst;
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
		tag = &ec->tags[elwin_sector];

		/* Generate a new nonce on write. */
		if (bio_data_dir(bio_in) == WRITE) {
			get_random_bytes(tag->nonce, ELWIN_NONCE_SIZE);
		}

		io->error = elwin_convert_sector(
			io, dst, src, tag->nonce, tag->checksum);

		if (io->error) return;

		/* Advance iterators and the sector index. */
		++elwin_sector;
		bio_advance_iter(bio_in, &iter_in, ELWIN_SECTOR_SIZE);
		bio_advance_iter(bio_out, &iter_out, ELWIN_SECTOR_SIZE);
	} while (iter_in.bi_size);
}

static struct bio *elwin_clone_bio(struct elwin_io *io)
{
	struct elwin_config *ec = io->ec;
	struct bio *bio_in = io->orig_bio;
	struct bio *clone;
	unsigned int nr_iovecs =
		(bio_in->bi_iter.bi_size + PAGE_SIZE - 1) >> PAGE_SHIFT;
	unsigned int i, len, remaining_size;
	struct page *page;

	clone = bio_alloc_bioset(GFP_NOIO, nr_iovecs, &ec->bs);
	if (!clone)
		return NULL;

	remaining_size = bio_in->bi_iter.bi_size;

	for (i = 0; i < nr_iovecs; ++i) {
		page = alloc_page(GFP_KERNEL);
		if (!page) {
			bio_free_pages(clone);
			bio_put(clone);
			return NULL;
		}
		len = (remaining_size > PAGE_SIZE) ? PAGE_SIZE : remaining_size;
		bio_add_page(clone, page, len, 0);
		remaining_size -= len;
	}

	return clone;
}

static void elwin_finish_bio(struct elwin_io *io)
{
	struct elwin_config *ec = io->ec;

	elwin_spin_map_unlock_range(
		&ec->spinmap, io->elwin_sector, io->elwin_sector_count);

	if (bio_data_dir(io->orig_bio) == WRITE)
		bio_free_pages(io->clone_bio);

	io->orig_bio->bi_status = io->error;
	bio_put(io->clone_bio);
	bio_endio(io->orig_bio);
}

static void elwin_start_convert(struct work_struct *work)
{
	struct elwin_io *io = container_of(work, struct elwin_io, work);

	elwin_convert(work);

	if (bio_data_dir(io->orig_bio) == WRITE && !io->error) {
		generic_make_request(io->clone_bio);
		return;
	}

	elwin_finish_bio(io);
}

static void elwin_end_io(struct bio *clone)
{
	struct elwin_io *io = (struct elwin_io *) clone->bi_private;
	struct elwin_config *ec = io->ec;

	io->error = clone->bi_status;

	if (bio_data_dir(clone) == READ && !io->error) {
		INIT_WORK(&io->work, elwin_start_convert);
		queue_work(ec->integrity_queue, &io->work);
		return;
	}

	elwin_finish_bio(io);
}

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

static void elwin_start_read(struct elwin_io *io)
{
	struct elwin_config *ec = io->ec;
	struct bio *clone;

	/* Fast clone to share underlying buffers for read. */
	clone = bio_clone_fast(io->orig_bio, GFP_NOIO, &ec->bs);
	if (!clone) {
		io->orig_bio->bi_status = BLK_STS_RESOURCE;
		bio_endio(io->orig_bio);
		return;
	}

	elwin_bio_init(io, clone);

	elwin_spin_map_lock_range(
		&ec->spinmap, io->elwin_sector, io->elwin_sector_count);

	generic_make_request(clone);
}

static void elwin_start_write(struct elwin_io *io)
{
	struct elwin_config *ec = io->ec;
	struct bio *clone;

	/* Allocate new bio on write so we do not destroy original buffer. */
	clone = elwin_clone_bio(io);
	if (!clone) {
		io->orig_bio->bi_status = BLK_STS_RESOURCE;
		bio_endio(io->orig_bio);
		return;
	}

	elwin_bio_init(io, clone);

	elwin_spin_map_lock_range(
		&ec->spinmap, io->elwin_sector, io->elwin_sector_count);

	INIT_WORK(&io->work, elwin_start_convert);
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

	io = dm_per_bio_data(bio, sizeof(struct elwin_io));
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
	int r = dm_register_target(&elwin_target);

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
