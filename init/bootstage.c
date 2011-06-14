#include <linux/debugfs.h>
#include <linux/mutex.h>
#include <linux/kernel.h>
#include <linux/uaccess.h>
#include <linux/slab.h>

#include "linux/bootstage.h"

#define MAX_NAME 32
struct bootstage_record {
	unsigned long time;
	const char name[MAX_NAME];
};

//#define BOOTSTAGES_SIZE ((MAX_NAME + 10) * num_bootstages)

/* this array is to record the bootstages at the beginning of
 * kernel initialization, before memory is initialized. */
static struct bootstage_record bootstages[BOOTSTAGE_COUNT];

static size_t num_bootstages = BOOTSTAGE_COUNT;
static struct bootstage_record *full_bootstages = bootstages;

unsigned long bootstage_mark (enum bootstage_id id, const char *name)
{
	unsigned long curr = timer_get_us();
	int len = strlen(name);
	memcpy (full_bootstages[id].name, name, min(len + 1, MAX_NAME));
	full_bootstages[id].time = curr;
	return curr;
}

static DEFINE_MUTEX(bootstage_mutex);

static ssize_t bootstage_read(struct file *file, char __user *buf,
		size_t count, loff_t *ppos)
{
	int err = 0;
	char *lbuf;
	char *tmp;
	int i;
	int remaining = 0;
	int size = (MAX_NAME + 10) * num_bootstages;

	if (*ppos)
		return 0;

	mutex_lock (&bootstage_mutex);
	err = -EFAULT;
	lbuf = kmalloc (size, GFP_KERNEL);
	if (!lbuf) {
		err = -ENOMEM;
		goto out;
	}
	tmp = lbuf;
	remaining = size;
	for (i = 0; i < num_bootstages; i++) {
		int ret = snprintf (tmp, remaining, "%s\t%d\n", full_bootstages[i].name,
			full_bootstages[i].time);
		tmp += ret;
		remaining -= ret;
		if (remaining < 0) {
			goto out;
		}
		if (remaining == 0 && i < num_bootstages - 1) {
			printk (KERN_WARNING "bootstages array is too large");
			break;
		}
	}
	if (count > size - remaining)
		count = size - remaining;
	if (copy_to_user (buf, lbuf, count))
		goto out;
	err = count;
	*ppos += count;
out:
	kfree (buf);
	mutex_unlock (&bootstage_mutex);
	return err;
}

static ssize_t bootstage_write(struct file *file, const char __user *buf,
		size_t count, loff_t *ppos)
{
	mutex_lock (&bootstage_mutex);
	mutex_unlock (&bootstage_mutex);
	return 0;
}

static const struct file_operations bootstage_operations = {
	.read	= bootstage_read,
	.write	= bootstage_write,
};

static int __init bootstage_init(void)
{
	struct dentry *dir;
	dir = debugfs_create_dir("bootstage", NULL);
	if (dir && !IS_ERR(dir)) {
		debugfs_create_file("report", S_IFREG|S_IRUSR|S_IRGRP|S_IROTH,
				dir, NULL, &bootstage_operations);
	}
	return 0;
}
postcore_initcall(bootstage_init);
