// SPDX-License-Identifier: GPL-2.0+
/*
 * Character device API via which user space sends memory over to the host.
 *
 * Copyright (C) 2021 Google, Inc.
 *
 * Author: Abhishek Bhardwaj <abhishekbh@chromium.org>
 */

#define pr_fmt(fmt) "pensieve: " fmt

#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/idr.h>
#include <linux/kernel.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/fs.h>

#include "pensieve_common.h"
#include "pensieve_user.h"

/* Data sent to the host in response to a |PENSIEVE_IOCTL_SEND_MEMORY|. */
struct pensieve_ioctl_send_memory_data {
	uint64_t guest_phys_addr;
	uint64_t size;
	uint64_t id;
};

int pensieve_open(struct inode *inode, struct file *file)
{
	file->private_data = get_driver_data();
	return 0;
}

int pensieve_release(struct inode *inode, struct file *file)
{
	return 0;
}

static void write_data_to_bar(u8 __iomem *hwmem,
			      struct pensieve_ioctl_send_memory_data *data)
{
	writeq(data->guest_phys_addr, hwmem);
	hwmem += sizeof(data->guest_phys_addr);
	writeq(data->size, hwmem);
	hwmem += sizeof(data->size);

	/*
	 * This barrier ensures that the last write ("doorbell") happens at the
	 * end, indicating the device that the data is complete.
	 */
	wmb();
	writeq(data->id, hwmem);

	/* The read here ensures the data written is settled in the device. */
	readq(hwmem);
}

/*
 * Handles |PENSIEVE_IOCTL_SEND_MEMORY|. Creates a copy of user space memory and
 * sends metadata about the kernel's copy to the host.
 */
static long handle_ioctl_send_memory(struct pensieve_driver_priv *driver_priv,
			      void *arg)
{
	void *kernel_addr = NULL;
	int ret = -1;
	struct pensieve_ioctl_send_memory buf = { 0 };
	struct pensieve_ioctl_send_memory_data data = { 0 };
	bool lock_acquired = false;

	if (copy_from_user(&buf, arg, sizeof(buf))) {
		pr_err("Failed to copy send ioctl data\n");
		ret = -EFAULT;
		goto err;
	}

	kernel_addr = kmalloc(buf.size, GFP_KERNEL);
	if (!kernel_addr) {
		ret = -ENOMEM;
		goto err;
	}

	if (copy_from_user(kernel_addr, (void *)buf.guest_addr, buf.size)) {
		pr_err("Failed to copy user memory into kernel memory\n");
		ret = -EFAULT;
		goto err;
	}

	ret = mutex_lock_interruptible(&driver_priv->lock);
	if (ret) {
		pr_err("Failed to acquire mutex: %d\n", ret);
		goto err;
	}
	lock_acquired = true;

	data.id = driver_priv->next_mem_id;
	++driver_priv->next_mem_id;
	/*
	 * The host VA is guest PA. Easier to read contents of guest PA in the
	 * host.
	 */
	data.guest_phys_addr = virt_to_phys(kernel_addr);
	data.size = buf.size;
	write_data_to_bar(driver_priv->hwmem, &data);
	ret = 0;

err:
	/*
	 * Regardless of success or error the kernel buffer needs to be freed.
	 * In the success case the device has a copy of the memory and in the
	 * error case no reason to keep the buffer around.
	 */
	kfree(kernel_addr);
	if (lock_acquired)
		mutex_unlock(&driver_priv->lock);

	return ret;
}

long pensieve_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	struct pensieve_driver_priv *driver_priv = file->private_data;

	switch (cmd) {
	case PENSIEVE_IOCTL_SEND_MEMORY: {
		return handle_ioctl_send_memory(driver_priv,
						(void __user *)arg);
	}

	default:
		return -EINVAL;
	};

	return 0;
}

ssize_t pensieve_read(struct file *file, char __user *buf, size_t count,
		      loff_t *offset)
{
	return -EIO;
}

ssize_t pensieve_write(struct file *file, const char __user *buf, size_t count,
		       loff_t *offset)
{
	return -EIO;
}
