/*
 * Copyright (C) 2010 The Chromium OS Authors <chromium-os-dev@chromium.org>
 *                    All Rights Reserved.
 *
 * This file is released under the GPL.
 *
 * The boot cache device mapper reads a set of contiguously stored blocks.
 * These blocks are copies of the blocks read during an earlier boot. Only
 * small reads (less than some number of blocks) are selected for the cache,
 * since this results in the highest benefit.
 *
 * The boot cache is typically stored after the verity checksums but
 * does not require verity. The data for the boot cache consists of
 * three sections: a header, the block numbers and the cache blocks.
 *
 * The boot cache is created by separate user process that reads a
 * block trace created if the Boot Cache is invalid.
 */
#include <linux/async.h>
#include <linux/atomic.h>
#include <linux/debugfs.h>
#include <linux/delay.h>
#include <linux/device-mapper.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/workqueue.h>

#include <linux/device-mapper.h>
#include <linux/dm-bht.h>

#define DM_MSG_PREFIX "bootcache"

enum {
	DEFAULT_MAX_BLOCKS = 50000,
	DEFAULT_SIZE_LIMIT = 16,
	DEFAULT_MAX_TRACE = 1 << 12,
	MIN_IOS = 32,
	MIN_BIOS = 2 * MIN_IOS,
	DEV_MODE = FMODE_READ | FMODE_WRITE
};

enum {
	BLK_SHIFT = 12,
	BLK_SIZE = 1<<BLK_SHIFT,
	BLK_MASK = BLK_SIZE - 1,
	SECTOR_BLOCK_SHIFT = 3,
	BOOTCACHE_MAGIC = 1651470196,
	BOOTCACHE_VERSION = 2
};

enum {
	BC_INIT = 1,
	BC_TRACING,
	BC_FILLING,
	BC_FILLED,
	BC_PASS_THROUGH
};

struct bootcache_args {
	const char	*device;	/* Device being cached.
					 * The boot cache also uses
					 * this device for storing its
					 * cache. */
	const char	*signature;	/* Identifies the data on the
					 * device. (e.g. the root hex
					 * digest from verity) */
	u64		cache_start;	/* Start of cache on device */
	u64		max_blocks;	/* Max num of blocks to cache */
	u64		size_limit;	/* Reads this size or larger will
					 * not be cached */
	u64		max_trace;	/* Maximum number of trace records
					 * to collect */
};

struct bootcache_trace {
	u64	blkno;  /* Blocks number */
	u64	count;  /* Number of blocks traced */
	u64	ino;    /* Inode number of file */
} __attribute__((__packed__));

struct bootcache_inst {
	atomic_t num_requests;     /* Read requests */
	atomic_t num_hits;         /* Number of hits */
	atomic_t num_blocks_used;  /* Cached blocks used */
	atomic_t waited;           /* How often have we waited */
	atomic_t overlapped;       /* Blocks used while reading rest */
};

struct bootcache_hdr {
	u32	magic;
	u32	version;
	u32	state;
	u32	num_blks_meta;
	u32	num_blks_data;
	/* The following fields are used to determine if the boot cache
	 * needs to be rebuilt.
	 */
	u32	max_sectors;
	u32	max_hw_sectors;
	char	date[12];
	char	time[12];
	/* Multiply by 2 because it is in hex digits and this is in ascii. */
	char	signature[2 * DM_BHT_MAX_DIGEST_SIZE + 1];
} __attribute__((__packed__));

struct bootcache_block {
	struct bootcache_block	*next;
	u64		blkno;
	bool		is_filled;
	struct page	*page;
};

struct bootcache {
	const char	*name;		/* Taken from device being cached */
	struct bootcache_inst	inst;	/* Instrumentation */
	struct bootcache_args	args;	/* Arguments */
	atomic_t	state;		/* Cache state */
	atomic_t	inuse;		/* Inuse counter */
	atomic_t	trace_next;	/* Next element to fill for tracing */
	struct bootcache_trace	*trace;	/* bootcache_trace of blocks read */
	u32		max_io;		/* Max blocks we can read/write */
	struct bio_set	*bio_set;	/* Set of bios for reading blocks */
	struct dm_dev	*dev;		/* Device */
	struct dentry	*debugfs_dir;	/* Directory to read instrumentation */
	struct delayed_work	work;	/* Delayed work to write new cache */
	struct mutex	cache_lock;	/* Locks everything in the cache */
	struct mutex	io_lock;	/* Locks across I/O */
	struct bootcache_hdr	hdr;	/* Computed hdr to be compared with
					 * on disk header.
					 */
};

static struct dentry *Debugfs_root; /* top-level debugfs dir for verity */

static inline u64 bytes2blocks(u64 bytes)
{
	return (bytes + BLK_MASK) >> BLK_SHIFT;
}

static inline u64 blocks2bytes(u64 blocks)
{
	return blocks << BLK_SHIFT;
}

static inline u64 sectors2blocks(u64 sectors)
{
	return sectors >> SECTOR_BLOCK_SHIFT;
}

static inline u64 blocks2sectors(u64 blocks)
{
	return blocks << SECTOR_BLOCK_SHIFT;
}

static unsigned long get_ino(struct bio *bio)
{
	if (!bio)
		return 0;
	if (!bio->bi_io_vec)
		return 0;
	if (!bio->bi_io_vec->bv_page)
		return 0;
	if (!bio->bi_io_vec->bv_page->mapping)
		return 0;
	if (!bio->bi_io_vec->bv_page->mapping->host)
		return 0;
	return bio->bi_io_vec->bv_page->mapping->host->i_ino;
}

static void record(struct bootcache *cache, struct bio *bio)
{
	u64	blkno = sectors2blocks(bio->bi_sector);
	u64	count = bytes2blocks(bio->bi_size);
	struct bootcache_trace	*tr;

	if (atomic_read(&cache->trace_next) == cache->args.max_trace)
		return;
	tr = &cache->trace[atomic_inc_return(&cache->trace_next) - 1];
	tr->blkno = blkno;
	tr->count = count;
	tr->ino   = get_ino(bio);
}

void read_bootcache(struct bootcache *cache, struct bio *bio)
{
	bio->bi_bdev = cache->dev->bdev;
	if (bytes2blocks(bio->bi_size) < cache->args.size_limit) {
		atomic_inc(&cache->inst.num_requests);
		record(cache, bio);
		generic_make_request(bio);
		if (atomic_read(&cache->inst.num_requests) % 1000 == 0) {
			DMINFO("hits = %u / %u",
				atomic_read(&cache->inst.num_hits),
				atomic_read(&cache->inst.num_requests));
		}
	} else {
		generic_make_request(bio);
	}
}

static ssize_t trace_read_fs(struct file *file, char __user *buf,
				size_t count, loff_t *ppos)
{
	struct bootcache	*cache = file->private_data;
	char	*data;
	size_t	next;
	size_t	size;
	ssize_t	err = 0;

	atomic_inc(&cache->inuse);
	if (atomic_read(&cache->state) != BC_TRACING) {
		err = -ENODEV;
		goto exit;
	}
	data = (char *)cache->trace;
	next = atomic_read(&cache->trace_next);
	size = next * sizeof(struct bootcache_trace);
	if (*ppos >= size)
		goto exit;
	if (*ppos + count > size)
		count = size - *ppos;
	err = copy_to_user(buf, data + *ppos, count);
	if (err) {
		err = -EFAULT;
		goto exit;
	}
	*ppos += count;
	err = count;
exit:
	atomic_dec(&cache->inuse);
	return err;
}

static int trace_open_fs(struct inode *inode, struct file *file)
{
	file->private_data = inode->i_private;
	return 0;
}

static const struct file_operations trace_fops = {
	.open = trace_open_fs,
	.read = trace_read_fs,
};

static int init_debugfs_cache(struct bootcache *cache)
{
	struct dentry	*dir;
	struct dentry	*dent;

	dir = debugfs_create_dir(cache->name, Debugfs_root);
	if (!dir || IS_ERR(dir))
		goto cant_create_dir;
	dent = debugfs_create_file("trace",
			S_IFREG | S_IRUSR | S_IRGRP | S_IROTH,
			dir, cache, &trace_fops);
	if (!dent)
		goto cant_create_file;
	cache->debugfs_dir = dir;
	return 0;

cant_create_file:
	debugfs_remove_recursive(dir);
cant_create_dir:
	return -ENODEV;
}

static void bootcache_cleanup_debugfs(struct bootcache *cache)
{
	debugfs_remove_recursive(cache->debugfs_dir);
}

/**
 * max_io determines the maximum number of 4k blocks that can
 * be passed in one read request to the underlying device.
 * @cache:           the max_sectors and max_hw_sectors must
 *                   be filled in.
 * @proposed_max_io: maxium number of blocks the caller wants
 *                   to read at a time.
 *
 * Returns maximum number of 4k blocks that can be read but
 * no more than proposed_max_io
 */
static u32 max_io(struct bootcache *cache, u32 proposed_max_io)
{
	u32	max_sectors;
	u32	max_io;

	if (cache->hdr.max_sectors < cache->hdr.max_hw_sectors)
		max_sectors = cache->hdr.max_sectors;
	else
		max_sectors = cache->hdr.max_hw_sectors;
	max_io = sectors2blocks(max_sectors);
	if (proposed_max_io < max_io)
		max_io = proposed_max_io;
	return max_io;
}

static void init_hdr(struct bootcache_hdr *hdr, struct block_device *bdev,
			const char *signature)
{
	hdr->magic = BOOTCACHE_MAGIC;
	hdr->version = BOOTCACHE_VERSION;
	strncpy(hdr->date, __DATE__, sizeof(hdr->date));
	strncpy(hdr->time, __TIME__, sizeof(hdr->time));
	hdr->state = 0;
	hdr->num_blks_meta = 0;
	hdr->num_blks_data = 0;
	hdr->max_hw_sectors = queue_max_hw_sectors(bdev_get_queue(bdev));
	hdr->max_sectors = queue_max_sectors(bdev_get_queue(bdev));
	strncpy(hdr->signature, signature, sizeof(hdr->signature));
}

/**
 * match_dev_by_uuid - callback for finding a partition using its uuid
 * @dev:	device passed in by the caller
 * @uuid_data:	opaque pointer to a uuid packed by part_pack_uuid().
 *
 * Returns 1 if the device matches, and 0 otherwise.
 */
static int match_dev_by_uuid(struct device *dev, void *uuid_data)
{
	u8 *uuid = uuid_data;
	struct hd_struct *part = dev_to_part(dev);

	if (!part->info)
		goto no_match;

	if (memcmp(uuid, part->info->uuid, sizeof(part->info->uuid)))
		goto no_match;

	return 1;
no_match:
	return 0;
}

/**
 * dm_get_device_by_uuid: claim a device using its UUID
 * @ti:			current dm_target
 * @uuid_string:	36 byte UUID hex encoded
 *			(xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx)
 * @dev_start:		offset in sectors passed to dm_get_device
 * @dev_len:		length in sectors passed to dm_get_device
 * @dm_dev:		dm_dev to populate
 *
 * Wraps dm_get_device allowing it to use a unique partition id
 * to find a given partition on any drive. This code is based on
 * printk_all_partitions in that it walks all of the registered
 * block devices.
 *
 * N.B., uuid_string is not checked for safety just strlen().
 */
static int dm_get_device_by_uuid(struct dm_target *ti, const char *uuid_str,
			     sector_t dev_start, sector_t dev_len,
			     struct dm_dev **dm_dev)
{
	struct device *dev = NULL;
	dev_t devt = 0;
	char devt_buf[BDEVT_SIZE];
	u8 uuid[16];
	size_t uuid_length = strlen(uuid_str);

	if (uuid_length < 36)
		goto bad_uuid;
	/* Pack the requested UUID in the expected format. */
	part_pack_uuid(uuid_str, uuid);

	dev = class_find_device(&block_class, NULL, uuid, &match_dev_by_uuid);
	if (!dev)
		goto found_nothing;

	devt = dev->devt;
	put_device(dev);

	/* The caller may specify +/-%u after the UUID if they want a partition
	 * before or after the one identified.
	 */
	if (uuid_length > 36) {
		unsigned int part_offset;
		char sign;
		unsigned minor = MINOR(devt);
		if (sscanf(uuid_str + 36, "%c%u", &sign, &part_offset) == 2) {
			if (sign == '+') {
				minor += part_offset;
			} else if (sign == '-') {
				minor -= part_offset;
			} else {
				DMWARN("Trailing characters after UUID: %s\n",
					uuid_str);
			}
			devt = MKDEV(MAJOR(devt), minor);
		}
	}

	/* Construct the dev name to pass to dm_get_device.  dm_get_device
	 * doesn't support being passed a dev_t.
	 */
	snprintf(devt_buf, sizeof(devt_buf), "%u:%u", MAJOR(devt), MINOR(devt));

	/* TODO(wad) to make this generic we could also pass in the mode. */
	if (!dm_get_device(ti, devt_buf, dm_table_get_mode(ti->table), dm_dev))
		return 0;

	ti->error = "Failed to acquire device";
	DMDEBUG("Failed to acquire discovered device %s", devt_buf);
	return -1;
bad_uuid:
	ti->error = "Bad UUID";
	DMDEBUG("Supplied value '%s' is an invalid UUID", uuid_str);
	return -1;
found_nothing:
	DMDEBUG("No matching partition for GUID: %s", uuid_str);
	ti->error = "No matching GUID";
	return -1;
}

static int bootcache_get_device(
	struct dm_target *ti,
	const char *devname,
	sector_t dev_start,
	sector_t dev_len,
	struct dm_dev **dm_dev)
{
	do {
		/* Try the normal path first since if everything is ready, it
		 * will be the fastest.
		 */
		if (!dm_get_device(ti, devname,
				   dm_table_get_mode(ti->table), dm_dev))
			return 0;

		/* Try the device by partition UUID */
		if (!dm_get_device_by_uuid(ti, devname, dev_start, dev_len,
					   dm_dev))
			return 0;

		/* No need to be too aggressive since this is a slow path. */
		msleep(500);
	} while (driver_probe_done() != 0 || *dm_dev == NULL);
	async_synchronize_full();
	return -1;
}

/**
 * bootcache_ctr - Construct a boot cache
 * @ti:   Target being created
 * @argc: Number of elements in argv
 * @argv: Vector of key-value pairs (see below)
 *
 * Accepts the folowing keys [defaults in brackets]:
 * @device:      Device being cached. The boot cache is alsoe stored here.
 * @signature:	 Signature to determine if cache is valid. Typically
 *			the root hex digest for verity.
 * @cache_start: Start on the device for the boot cache.
 * @max_blocks:  Maximum number of blocks to cache in memory [50000]
 * @size_limit:  In blocks, max size reads to cache [16]
 * @max_trace:   Number of entries in block trace made during boot [4096]
 *
 * Example:
 * device=0f5dbd05-c063-a848-a296-b8b8c2c24b28+1
 * signature=10e8cfcd6ce7568bf71190994a41196ebadf0e78
 * cache_start=1741200
 * max_blocks=60000
 * size_limit=20
 * max_trace=64000
 */
static int bootcache_ctr(struct dm_target *ti, unsigned argc, char **argv)
{
	struct bootcache	*cache = NULL;
	const char	*signature = NULL;
	const char	*device = NULL;
	u64	cache_start = 0;
	u64	max_blocks = DEFAULT_MAX_BLOCKS;
	u64	size_limit = DEFAULT_SIZE_LIMIT;
	u64	max_trace  = DEFAULT_MAX_TRACE;
	int	rc = 0;
	int	i;

	for (i = 0; i < argc; ++i) {
		char *key, *val;
		DMWARN("Argument %d: '%s'", i, argv[i]);
		key = strsep(&argv[i], "=");
		val = strsep(&argv[i], "");
		if (!key) {
			DMWARN("Bad argument %d: missing key?", i);
			break;
		}
		if (!val) {
			DMWARN("Bad argument %d='%s': missing value", i, key);
			break;
		}
		if (!strcmp(key, "device")) {
			device = val;
		} else if (!strcmp(key, "signature")) {
			signature = val;
		} else if (!strcmp(key, "cache_start")) {
			if (strict_strtoull(val, 10, &cache_start)) {
				ti->error = "Invalid cache_start";
				return -EINVAL;
			}
		} else if (!strcmp(key, "max_blocks")) {
			if (strict_strtoull(val, 10, &max_blocks)) {
				ti->error = "Invalid max_blocks";
				return -EINVAL;
			}
		} else if (!strcmp(key, "size_limit")) {
			if (strict_strtoull(val, 10, &size_limit)) {
				ti->error = "Invalid size_limit";
				return -EINVAL;
			}
		} else if (!strcmp(key, "max_trace")) {
			if (strict_strtoull(val, 10, &max_trace)) {
				ti->error = "Invalid max_trace";
				return -EINVAL;
			}
		} else {
			DMWARN("unknown option %s", key);
		}
	}

#define NEEDARG(n) \
	if (!(n)) { \
		ti->error = "Missing argument: " #n; \
		return -EINVAL; \
	}

	NEEDARG(device);
	NEEDARG(signature);
	NEEDARG(cache_start);

#undef NEEDARG

	/* The device mapper device should be setup read/write */
	if ((dm_table_get_mode(ti->table) & DEV_MODE) != DEV_MODE) {
		ti->error = "Must be created read/write.";
		return -EINVAL;
	}

	cache = kzalloc(sizeof(*cache), GFP_KERNEL);
	if (!cache)
		goto bad_cache;
	mutex_init(&cache->cache_lock);
	mutex_init(&cache->io_lock);

	atomic_set(&cache->inst.num_requests, 0);
	atomic_set(&cache->inst.num_hits, 0);
	atomic_set(&cache->inst.num_blocks_used, 0);
	atomic_set(&cache->inst.waited, 0);
	atomic_set(&cache->inst.overlapped, 0);

	cache->args.device = device;
	cache->args.signature = signature;
	cache->args.cache_start = cache_start;
	cache->args.max_blocks = max_blocks;
	cache->args.size_limit = size_limit;
	cache->args.max_trace = max_trace;

	/* Start in the tracing state until the code to read
	 * the header is inplace.
	 */
	atomic_set(&cache->state, BC_TRACING);
	atomic_set(&cache->inuse, 0);
	atomic_set(&cache->trace_next, 0);
	cache->trace = kzalloc(sizeof(*cache->trace) * cache->args.max_trace,
			GFP_KERNEL);

	cache->max_io = max_io(cache, DEFAULT_SIZE_LIMIT);

	/* For the name, use the device default with / changed to _ */
	cache->name = dm_disk(dm_table_get_md(ti->table))->disk_name;

	if (init_debugfs_cache(cache))
		goto bad_debugfs;

	rc = bootcache_get_device(ti, device,
		blocks2sectors(cache->args.cache_start),
		ti->len, &cache->dev);
	if (rc) {
		DMERR("Failed to acquire device '%s': %d", device, rc);
		ti->error = "Device lookup failed";
		goto bad_dev;
	}

	init_hdr(&cache->hdr, cache->dev->bdev, signature);

	/* Allocate the bioset used for request padding */
	cache->bio_set = bioset_create(MIN_BIOS, 0);
	if (!cache->bio_set) {
		ti->error = "Cannot allocate verity bioset";
		goto bad_bio_set;
	}

	ti->num_flush_requests = 1;
	ti->private = cache;

	{
		char	vdev[BDEVNAME_SIZE];
		bdevname(cache->dev->bdev, vdev);
		DMINFO("dev:%s", vdev);
	}
	mutex_lock(&cache->cache_lock);

	DMINFO("cache:%p", cache);
	return 0;

bad_bio_set:
	dm_put_device(ti, cache->dev);
bad_dev:
	bootcache_cleanup_debugfs(cache);
bad_debugfs:
	kfree(cache);   /* hash is not secret so no need to zero */
bad_cache:
	return -EINVAL;
}

static int bootcache_status(struct dm_target *ti, status_type_t type,
				char *result, uint maxlen)
{
	struct bootcache	*cache = (struct bootcache *) ti->private;
	uint	sz = 0;
	char	vdev[BDEVNAME_SIZE];

	switch (type) {
	case STATUSTYPE_INFO:
		DMEMIT("%d %d %d %d %d",
		       atomic_read(&cache->inst.num_requests),
		       atomic_read(&cache->inst.num_hits),
		       atomic_read(&cache->inst.num_blocks_used),
		       atomic_read(&cache->inst.waited),
		       atomic_read(&cache->inst.overlapped));
		break;

	case STATUSTYPE_TABLE:
		bdevname(cache->dev->bdev, vdev);
		DMEMIT("/dev/%s %llu %s",
			vdev,
			(u64)cache->args.cache_start,
			cache->hdr.signature);
		break;
	}
	return 0;
}

static void bootcache_dtr(struct dm_target *ti)
{
	struct bootcache *cache = (struct bootcache *)ti->private;

	DMDEBUG("Destroying bio set");
	bioset_free(cache->bio_set);

	DMDEBUG("Putting dev");
	dm_put_device(ti, cache->dev);

	DMDEBUG("Removing debugfs dir");
	bootcache_cleanup_debugfs(cache);

	DMDEBUG("Destroying config");
	kfree(cache);
}

static int bootcache_map(struct dm_target *ti, struct bio *bio,
			union map_info *map_context)
{
	read_bootcache(ti->private, bio);
	return DM_MAPIO_SUBMITTED;
}

static int bootcache_merge(struct dm_target *ti, struct bvec_merge_data *bvm,
				struct bio_vec *biovec, int max_size)
{
	struct bootcache	*cache = ti->private;
	struct request_queue	*q = bdev_get_queue(cache->dev->bdev);

	if (!q->merge_bvec_fn)
		return max_size;

	bvm->bi_bdev = cache->dev->bdev;
	bvm->bi_sector = blocks2sectors(cache->args.cache_start) +
				bvm->bi_sector - ti->begin;

	/* Optionally, this could just return 0 to stick to single pages. */
	return min(max_size, q->merge_bvec_fn(q, bvm, biovec));
}

static int bootcache_iterate_devices(struct dm_target *ti,
				iterate_devices_callout_fn fn, void *data)
{
	struct bootcache	*cache = ti->private;

	return fn(ti, cache->dev,
		blocks2sectors(cache->args.cache_start), ti->len, data);
}

static void bootcache_io_hints(struct dm_target *ti,
			    struct queue_limits *limits)
{
	limits->logical_block_size = BLK_SIZE;
	limits->physical_block_size = BLK_SIZE;
	blk_limits_io_min(limits, BLK_SIZE);
}

static struct target_type Bootcache_target = {
	.name   = "bootcache",
	.version = {0, 1, 0},
	.module = THIS_MODULE,
	.ctr    = bootcache_ctr,
	.dtr    = bootcache_dtr,
	.map    = bootcache_map,
	.merge  = bootcache_merge,
	.status = bootcache_status,
	.iterate_devices = bootcache_iterate_devices,
	.io_hints = bootcache_io_hints,
};

static int __init dm_bootcache_init(void)
{
	int rc = -ENOMEM;

	Debugfs_root = debugfs_create_dir("dm-bootcache", NULL);
	if (!Debugfs_root) {
		DMERR("failed to create debugfs directory");
		rc = -ENODEV;
		goto bad_debugfs_dir;
	}

	rc = dm_register_target(&Bootcache_target);
	if (rc < 0) {
		DMERR("register failed %d", rc);
		goto register_failed;
	}

	DMINFO("version %u.%u.%u loaded", Bootcache_target.version[0],
	       Bootcache_target.version[1], Bootcache_target.version[2]);

	return rc;

register_failed:
	debugfs_remove_recursive(Debugfs_root);
bad_debugfs_dir:
	return rc;
}

static void __exit dm_bootcache_exit(void)
{
	dm_unregister_target(&Bootcache_target);
	debugfs_remove_recursive(Debugfs_root);
}

module_init(dm_bootcache_init);
module_exit(dm_bootcache_exit);

MODULE_AUTHOR("Paul Taysom <taysom@chromium.org>");
MODULE_DESCRIPTION(DM_NAME " for accelerating boot");
MODULE_LICENSE("GPL");
