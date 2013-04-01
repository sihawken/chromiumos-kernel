/*
 * kernel/warn_hash.c
 *
 * Sends warning hashes to userlevel via debugfs.
 *
 * Copyright (C) 2013 The Chromium OS Authors
 * This program is free software, released under the GPL.
 */

#include <linux/warn_hash.h>
#include <linux/types.h>	/* must be included before cryptohash.h */
#include <linux/cryptohash.h>
#include <linux/debugfs.h>
#include <linux/export.h>
#include <linux/list.h>
#include <linux/seq_file.h>
#include <linux/slab.h>
#include <linux/stddef.h>

struct warn_hashes {
	struct list_head list;  /* must be first */
	u32 fileline_hash;
	u32 format_hash;
};

struct warn_hashes warn_hash_head = {
	.list = LIST_HEAD_INIT(warn_hash_head.list)
};

static DEFINE_MUTEX(warn_hash_lock);
int n_warn_hashes;
#define MAX_WARN_HASHES 100


void warn_hash_report(const char *file, int line, const char *format)
{
	/* for sha1 hash */
	u8 data[64];
	u32 digest[5];
	u32 hash_buffer[16];
	struct warn_hashes *wh;

	mutex_lock(&warn_hash_lock);
	if (n_warn_hashes > MAX_WARN_HASHES)
		return;
	mutex_unlock(&warn_hash_lock);

	wh = kmalloc(sizeof(struct warn_hashes), GFP_KERNEL);
	if (wh == NULL)
		return;

	memset(data, 0, sizeof(data));
	data[0] = line & 0xff;
	data[1] = (line >> 8) & 0xff;
	memcpy(data + 2, file, min(strlen(file), sizeof(data) - 2));
	sha_transform(digest, data, hash_buffer);
	wh->fileline_hash = digest[0];

	memset(data, 0, sizeof(data));
	memcpy(data, file, min(strlen(format), sizeof(data)));
	sha_transform(digest, data, hash_buffer);
	wh->format_hash = digest[0];

	mutex_lock(&warn_hash_lock);
	list_add(&wh->list, &warn_hash_head.list);
	n_warn_hashes++;
	mutex_unlock(&warn_hash_lock);
}
EXPORT_SYMBOL(warn_hash_report);

/* wakeup_sources_stats_show */

static int warn_hash_show(struct seq_file *m, void *unused)
{
	struct list_head *l, *n;
	struct warn_hashes *wh;
	bool warned = false;
	int ret;

	mutex_lock(&warn_hash_lock);

	list_for_each_safe(l, n, &warn_hash_head.list) {
		wh = list_entry(l, struct warn_hashes, list);
		ret = seq_printf(m, "p%08x\nf%08x\n", wh->fileline_hash,
			wh->format_hash);
		if (ret && !warned) {
			printk(KERN_WARNING "lost some warning hashes\n");
			warned = true;
		}
		list_del(l);
		kfree(wh);
	}
	n_warn_hashes = 0;

	mutex_unlock(&warn_hash_lock);
	return 0;
}

static int warn_hash_open(struct inode *inode, struct file *file)
{
	return single_open(file, warn_hash_show, NULL);
}

static const struct file_operations warn_hash_operations = {
	.owner	  = THIS_MODULE,
	.open	   = warn_hash_open,
	.read	   = seq_read,
	.llseek	 = seq_lseek,
	.release	= single_release,
};

static int __init warn_hash_init(void)
{
	mutex_init(&warn_hash_lock);
	debugfs_create_file("warn_hash", S_IFREG | S_IRUGO,
			NULL, NULL, &warn_hash_operations);
	return 0;
}

module_init(warn_hash_init)
