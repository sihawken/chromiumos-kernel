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

/* the number of timing recorded in the bootstages array */
static size_t num_bootstages = BOOTSTAGE_COUNT;
/* the space size of the bootstages array */
static size_t cap_bootstages = BOOTSTAGE_COUNT;
static struct bootstage_record *full_bootstages = bootstages;

static inline unsigned long __bootstage_mark (int idx, const char *name)
{
	unsigned long curr = timer_get_us();
	int len = strlen(name);
	memcpy (full_bootstages[idx].name, name, min(len + 1, MAX_NAME));
	full_bootstages[idx].time = curr;
	return curr;
}

/* this is used during the initialization of the kernel,
 * so all slots are predefined, and no lock is needed to protect it. */
unsigned long bootstage_mark (enum bootstage_id id, const char *name)
{
	return __bootstage_mark (id, name);
}

static inline int __inc_bootstages (void)
{
	struct bootstage_record *tmp;
	
	cap_bootstages *= 2;
	tmp = kmalloc (sizeof (*tmp) * cap_bootstages,
			GFP_KERNEL);
	if (!tmp)
		return -1;
	memcpy (tmp, full_bootstages, sizeof (*tmp) * num_bootstages);

	/* full_bootstages first points to bootstages,
	 * which is a static array. */
	if (full_bootstages != bootstages)
		kfree (full_bootstages);
	full_bootstages = tmp;
	return 0;
}

static DEFINE_MUTEX(bootstage_mutex);

// TODO write all data to the buffer in one function call.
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

	// TODO should I allocate/deallocate outside the lock?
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
		int ret = snprintf (tmp, remaining, "%s\t%ld\n", full_bootstages[i].name,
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
	char *lbuf;
	int err = 0;
	
	lbuf = kmalloc (count, GFP_KERNEL);
	if (!lbuf)
		return -ENOMEM;
	if (copy_from_user (lbuf, buf, count)) {
		kfree (lbuf);
		return -EFAULT;
	}

	mutex_lock (&bootstage_mutex);
	if (num_bootstages == cap_bootstages) {
		if (__inc_bootstages() < 0)
			err = -EFAULT;
	}
	if (err == 0) {
		/* the input string has '\n' in the end,
		 * but doesn't end with 0. */
		lbuf[count - 1] = 0;
		__bootstage_mark (num_bootstages, lbuf);
		num_bootstages++;
		err = count;
	}
	mutex_unlock (&bootstage_mutex);
	kfree (lbuf);
	return err;
}

static ssize_t dummy_write(struct file *file, const char __user *buf,
		size_t count, loff_t *ppos)
{
	return 0;
}

static ssize_t dummy_read(struct file *file, char __user *buf,
		size_t count, loff_t *ppos)
{
	return 0;
}

static const struct file_operations report_operations = {
	.read	= bootstage_read,
	.write	= dummy_write,
};

static const struct file_operations mark_operations = {
	.read	= dummy_read,
	.write	= bootstage_write,
};

static int __init bootstage_init(void)
{
	struct dentry *dir;
	dir = debugfs_create_dir("bootstage", NULL);
	if (dir && !IS_ERR(dir)) {
		debugfs_create_file("report", S_IFREG|S_IRUSR|S_IRGRP|S_IROTH,
				dir, NULL, &report_operations);
		debugfs_create_file("mark", S_IFREG|S_IRUSR|S_IWUGO,
				dir, NULL, &mark_operations);
	}
	return 0;
}
postcore_initcall(bootstage_init);
