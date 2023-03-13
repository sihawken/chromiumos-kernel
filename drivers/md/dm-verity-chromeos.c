/*
 * Copyright (C) 2010 The Chromium OS Authors <chromium-os-dev@chromium.org>
 *                    All Rights Reserved.
 *
 * This file is released under the GPL.
 */
/*
 * Implements a Chrome OS platform specific error handler.
 * When verity detects an invalid block, this error handling will
 * attempt to corrupt the kernel boot image. On reboot, the bios will
 * detect the kernel corruption and switch to the alternate kernel
 * and root file system partitions.
 *
 * Assumptions:
 * 1. Partitions are specified on the command line using uuid.
 * 2. The kernel partition is the partition number is one less
 *    than the root partition number.
 */
#include <linux/bio.h>
#include <linux/blkdev.h>
#include <linux/crc32.h>
#include <linux/chromeos_platform.h>
#include <linux/device.h>
#include <linux/device-mapper.h>
#include <linux/efi.h>
#include <linux/err.h>
#include <linux/genhd.h>
#include <linux/kernel.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/mount.h>
#include <linux/notifier.h>
#include <linux/string.h>
#include <asm/page.h>

#include "dm-verity.h"

#define DM_MSG_PREFIX "verity-chromeos"
#define DMVERROR "DMVERROR"

struct gpt_header {
	__le64 signature;
	__le32 revision;
	__le32 header_size;
	__le32 header_crc32;
	__le32 reserved1;
	__le64 my_lba;
	__le64 alternate_lba;
	__le64 first_usable_lba;
	__le64 last_usable_lba;
	efi_guid_t disk_guid;
	__le64 partition_entry_lba;
	__le32 num_partition_entries;
	__le32 sizeof_partition_entry;
	__le32 partition_entry_array_crc32;

	/* The rest of the logical block is reserved by UEFI and must be zero.
	 * EFI standard handles this by:
	 *
	 * uint8_t		reserved2[ BlockSize - 92 ];
	 */
} __packed;

struct chromeos_kernel_gpt_attributes {
	u64 efi_spec:48;
	u64 priority:4;
	u64 tries:4;
	u64 success:1;
	u64 unused:7;
} __packed;

struct gpt_entry {
	efi_guid_t partition_type_guid;
	efi_guid_t unique_partition_guid;
	__le64 starting_lba;
	__le64 ending_lba;
	struct chromeos_kernel_gpt_attributes attributes;
	__le16 partition_name[72/sizeof(__le16)];
} __packed;

static void chromeos_invalidate_kernel_endio(struct bio *bio)
{
	if (bio->bi_status) {
		DMERR("%s: bio operation failed (status=0x%x)", __func__,
		      bio->bi_status);
		chromeos_set_need_recovery();
	}
	complete(bio->bi_private);
}

static int chromeos_invalidate_kernel_submit(struct bio *bio,
					     struct block_device *bdev,
					     unsigned int op,
					     unsigned int op_flags,
					     sector_t sector,
					     struct page *page)
{
	DECLARE_COMPLETION_ONSTACK(wait);
	unsigned int block_size = bdev_logical_block_size(bdev);

	if (block_size > page_size(page))
		panic("dm-verity failed to override signature");

	bio->bi_private = &wait;
	bio->bi_end_io = chromeos_invalidate_kernel_endio;
	bio_set_dev(bio, bdev);

	bio->bi_iter.bi_sector = sector;
	bio->bi_vcnt = 1;
	bio->bi_iter.bi_idx = 0;
	bio->bi_iter.bi_size = block_size;
	bio->bi_iter.bi_bvec_done = 0;
	bio_set_op_attrs(bio, op, op_flags);
	bio->bi_io_vec[0].bv_page = page;
	bio->bi_io_vec[0].bv_len = block_size;
	bio->bi_io_vec[0].bv_offset = 0;

	submit_bio(bio);
	/* Wait up to 2 seconds for completion or fail. */
	if (!wait_for_completion_timeout(&wait, msecs_to_jiffies(2000)))
		return -1;
	return 0;
}

static dev_t get_boot_dev_from_root_dev(struct block_device *root_bdev)
{
	/* Very basic sanity checking. This should be better. */
	if (!root_bdev || !root_bdev->bd_part ||
	    MAJOR(root_bdev->bd_dev) == 254 ||
	    root_bdev->bd_part->partno <= 1) {
		return 0;
	}
	return MKDEV(MAJOR(root_bdev->bd_dev), MINOR(root_bdev->bd_dev) - 1);
}

static char kern_guid[48];

/* get_boot_dev is bassed on dm_get_device_by_uuid in dm_bootcache. */
static dev_t get_boot_dev(void)
{
	const char partuuid[] = "PARTUUID=";
	char uuid[sizeof(partuuid) + 36];
	char *uuid_str;
	dev_t devt = 0;

	if (!strlen(kern_guid)) {
		DMERR("Couldn't get uuid, try root dev");
		return 0;
	}

	if (strncmp(kern_guid, partuuid, strlen(partuuid))) {
		/* Not prefixed with "PARTUUID=", so add it */
		strcpy(uuid, partuuid);
		strlcat(uuid, kern_guid, sizeof(uuid));
		uuid_str = uuid;
	} else {
		uuid_str = kern_guid;
	}
	devt = name_to_dev_t(uuid_str);
	if (!devt)
		goto found_nothing;
	return devt;

found_nothing:
	DMDEBUG("No matching partition for GUID: %s", uuid_str);
	return 0;
}

/* Replaces the first 8 bytes of a partition with DMVERROR */
static int chromeos_invalidate_kernel_bio(struct block_device *root_bdev)
{
	int ret = 0;
	struct block_device *bdev;
	struct bio *bio;
	struct page *page;
	dev_t devt;
	fmode_t dev_mode;

	devt = get_boot_dev();
	if (!devt) {
		devt = get_boot_dev_from_root_dev(root_bdev);
		if (!devt)
			return -EINVAL;
	}

	/* First we open the device for reading. */
	dev_mode = FMODE_READ | FMODE_EXCL;
	bdev = blkdev_get_by_dev(devt, dev_mode,
				 chromeos_invalidate_kernel_bio);
	if (IS_ERR(bdev)) {
		DMERR("invalidate_kernel: could not open device for reading");
		dev_mode = 0;
		ret = -1;
		goto failed_to_read;
	}

	bio = bio_alloc(GFP_NOIO, 1);
	if (!bio) {
		ret = -1;
		goto failed_bio_alloc;
	}

	page = alloc_page(GFP_NOIO);
	if (!page) {
		ret = -ENOMEM;
		goto failed_to_alloc_page;
	}

	/*
	 * Request read operation with REQ_PREFLUSH flag to ensure that the
	 * cache of non-volatile storage device has been flushed before read is
	 * started.
	 */
	if (chromeos_invalidate_kernel_submit(bio, bdev,
					      REQ_OP_READ,
					      REQ_SYNC | REQ_PREFLUSH,
					      0,
					      page)) {
		ret = -1;
		goto failed_to_submit_read;
	}

	/* We have a page. Let's make sure it looks right. */
	if (memcmp("CHROMEOS", page_address(page), 8)) {
		DMERR("invalidate_kernel called on non-kernel partition");
		ret = -EINVAL;
		goto invalid_header;
	} else {
		DMERR("invalidate_kernel: found CHROMEOS kernel partition");
	}

	/* Stamp it and rewrite */
	memcpy(page_address(page), DMVERROR, strlen(DMVERROR));

	/* The block dev was being changed on read. Let's reopen here. */
	blkdev_put(bdev, dev_mode);
	dev_mode = FMODE_WRITE | FMODE_EXCL;
	bdev = blkdev_get_by_dev(devt, dev_mode,
				 chromeos_invalidate_kernel_bio);
	if (IS_ERR(bdev)) {
		DMERR("invalidate_kernel: could not open device for writing");
		dev_mode = 0;
		ret = -1;
		goto failed_to_write;
	}

	/* We re-use the same bio to do the write after the read. Need to reset
	 * it to initialize bio->bi_remaining.
	 */
	bio_reset(bio);

	/*
	 * Request write operation with REQ_FUA flag to ensure that I/O
	 * completion for the write is signaled only after the data has been
	 * committed to non-volatile storage.
	 */
	if (chromeos_invalidate_kernel_submit(bio, bdev, REQ_OP_WRITE,
					      REQ_SYNC | REQ_FUA, 0, page)) {
		ret = -1;
		goto failed_to_submit_write;
	}

	DMERR("invalidate_kernel: completed.");
	ret = 0;
failed_to_submit_write:
failed_to_write:
invalid_header:
	__free_page(page);
failed_to_submit_read:
	/* Technically, we'll leak a page with the pending bio, but
	 *  we're about to panic so it's safer to do the panic() we expect.
	 */
failed_to_alloc_page:
	bio_put(bio);
failed_bio_alloc:
	if (dev_mode)
		blkdev_put(bdev, dev_mode);
failed_to_read:
	return ret;
}

static inline __le32
efi_crc32(const void *buf, unsigned long len)
{
	return cpu_to_le32(crc32(~0L, buf, len) ^ ~0L);
}

static int chromeos_gpt_io_submit(struct bio *bio,
				  struct block_device *bdev,
				  unsigned int op,
				  unsigned int op_flags,
				  bool primary,
				  struct page *hdr_page,
				  struct page *tbl_page)
{
	size_t block_size = bdev_logical_block_size(bdev);
	size_t sectors_per_lba = block_size >> SECTOR_SHIFT;
	sector_t nr_sectors = part_nr_sects_read(&bdev->bd_disk->part0);
	sector_t hdr_sector =
		primary
		// Physical LBA 1
		? sectors_per_lba
		// Or the last LBA of the device
		: nr_sectors - sectors_per_lba;
	int tbl_sector =
		primary
		// Next physical LBA after header
		? hdr_sector + sectors_per_lba
		// 16k before header, per EFI standard
		: hdr_sector - 16 * 1024 / block_size;

	bio_reset(bio);
	if (chromeos_invalidate_kernel_submit(bio, bdev,
					      op, op_flags,
					      hdr_sector,
					      hdr_page)) {
		return  -1;
	}

	bio_reset(bio);
	if (chromeos_invalidate_kernel_submit(bio, bdev,
					      op, op_flags,
					      tbl_sector,
					      tbl_page)) {
		return  -1;
	}

	return 0;
}

static int chromeos_update_gpt_counter(struct page *hdr_page,
				       struct page *tbl_page,
				       u8 partno)
{
	struct gpt_header *header = page_address(hdr_page);
	struct gpt_entry *entries = page_address(tbl_page);
	struct gpt_entry *active_entry = &entries[partno];

	if (active_entry->attributes.tries == 0)
		return -1;

	active_entry->attributes.tries--;
	header->partition_entry_array_crc32 =
		efi_crc32((const unsigned char *) (entries),
		(u64)le32_to_cpu(header->num_partition_entries) *
		le32_to_cpu(header->sizeof_partition_entry));
	header->header_crc32 = 0;
	header->header_crc32 = efi_crc32((const unsigned char *) (header),
		le32_to_cpu(header->header_size));

	return 0;
}

static int chromeos_handle_retries(struct bio *bio,
				   dev_t devt,
				   u8 partno,
				   bool primary,
				   struct page *hdr_page,
				   struct page *tbl_page)
{
	struct block_device *bdev;
	fmode_t dev_mode = 0;
	int ret = 0;

	dev_mode = FMODE_READ;
	bdev = blkdev_get_by_dev(devt, dev_mode,
				 chromeos_handle_retries);
	if (IS_ERR(bdev)) {
		DMERR("update_tries: could not open device for reading: %d",
		      PTR_ERR(bdev));
		dev_mode = 0;
		ret = -1;
		goto failed;
	}

	/*
	 * Request read operation with REQ_PREFLUSH flag to ensure that the
	 * cache of non-volatile storage device has been flushed before read is
	 * started.
	 */
	if (chromeos_gpt_io_submit(bio, bdev, REQ_OP_READ,
				   REQ_SYNC | REQ_PREFLUSH, primary,
				   hdr_page, tbl_page)) {
		DMERR("update_tries: failed reading %s GPT",
		      primary ? "primary" : "secondary");
		ret = -1;
		goto failed;
	}

	if (chromeos_update_gpt_counter(hdr_page, tbl_page, partno)) {
		DMERR("update_tries: retries exceeded");
		ret = -1;
		goto failed;
	}

	/* The block dev was being changed on read. Let's reopen here. */
	blkdev_put(bdev, dev_mode);
	dev_mode = FMODE_WRITE;
	bdev = blkdev_get_by_dev(devt, dev_mode,
				 chromeos_handle_retries);
	if (IS_ERR(bdev)) {
		DMERR("update_tries: could not open device for writing");
		dev_mode = 0;
		ret = -1;
		goto failed;
	}

	/*
	 * Request write operation with REQ_FUA flag to ensure that I/O
	 * completion for the write is signaled only after the data has been
	 * committed to non-volatile storage.
	 */

	if (chromeos_gpt_io_submit(bio, bdev, REQ_OP_WRITE,
				   REQ_SYNC | REQ_FUA, primary,
				   hdr_page, tbl_page)) {
		DMERR("update_tries: failed writing %s GPT",
		      primary ? "primary" : "secondary");
		ret = -1;
		goto failed;
	}

failed:
	if (dev_mode)
		blkdev_put(bdev, dev_mode);

	if (!ret)
		DMERR("update_tries: updated %s GPT",
		      primary ? "primary" : "secondary");

	return ret;
}

static int chromeos_update_tries(struct block_device *root_bdev)
{
	int ret = 0;
	struct bio *bio;
	struct page *hdr_page = NULL;
	struct page *tbl_page = NULL;
	dev_t devt = MKDEV(root_bdev->bd_disk->major, 0);
	u8 kernel_partno = root_bdev->bd_partno - 2;

	bio = bio_alloc(GFP_NOIO, 1);
	if (!bio) {
		ret = -1;
		goto failed_bio_alloc;
	}

	hdr_page = alloc_page(GFP_NOIO);
	tbl_page = alloc_page(GFP_NOIO);
	if (!hdr_page || !tbl_page) {
		ret = -ENOMEM;
		goto failed;
	}

	if (chromeos_handle_retries(bio, devt, kernel_partno, true,
				    hdr_page, tbl_page) ||
	    chromeos_handle_retries(bio, devt, kernel_partno, false,
				    hdr_page, tbl_page)) {
		DMERR("update_tries: retry failed, will invalidated kernel.");
		ret = -1;
		goto failed;
	}

	DMERR("update_tries: completed.");
	ret = 0;
failed:
	if (hdr_page)
		__free_page(hdr_page);
	if (tbl_page)
		__free_page(tbl_page);
	bio_put(bio);
failed_bio_alloc:
	return ret;
}

/*
 * Invalidate the kernel which corresponds to the root block device.
 *
 * This function stamps DMVERROR on the beginning of the kernel partition.
 *
 * The kernel partition is attempted to be found by subtracting 1 from
 *  the root partition.
 * If that fails, then the kernel_guid commandline parameter is used to
 *  find the kernel partition number.
 * The DMVERROR string is stamped over only the CHROMEOS string at the
 *  beginning of the kernel blob, leaving the rest of it intact.
 */
static int chromeos_invalidate_kernel(struct block_device *root_bdev)
{
	return chromeos_invalidate_kernel_bio(root_bdev);
}

static int error_handler(struct notifier_block *nb, unsigned long transient,
			 void *opaque_err)
{
	struct dm_verity_error_state *err =
		(struct dm_verity_error_state *) opaque_err;
	err->behavior = DM_VERITY_ERROR_BEHAVIOR_PANIC;
	if (transient)
		return 0;
	if (chromeos_update_tries(err->dev))
		return 0;
	if (chromeos_invalidate_kernel(err->dev))
		chromeos_set_need_recovery();
	return 0;
}

static struct notifier_block chromeos_nb = {
	.notifier_call = &error_handler,
	.next = NULL,
	.priority = 1,
};

static int __init dm_verity_chromeos_init(void)
{
	int r;

	r = dm_verity_register_error_notifier(&chromeos_nb);
	if (r < 0)
		DMERR("failed to register handler: %d", r);
	else
		DMINFO("dm-verity-chromeos registered");
	return r;
}

static void __exit dm_verity_chromeos_exit(void)
{
	dm_verity_unregister_error_notifier(&chromeos_nb);
}

module_init(dm_verity_chromeos_init);
module_exit(dm_verity_chromeos_exit);

MODULE_AUTHOR("Will Drewry <wad@chromium.org>");
MODULE_DESCRIPTION("chromeos-specific error handler for dm-verity");
MODULE_LICENSE("GPL");

/* Declare parameter with no module prefix */
#undef MODULE_PARAM_PREFIX
#define MODULE_PARAM_PREFIX	""
module_param_string(kern_guid, kern_guid, sizeof(kern_guid), 0);
