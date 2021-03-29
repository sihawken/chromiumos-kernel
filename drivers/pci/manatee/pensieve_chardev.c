/*
   pensieve_chardev.c
	- Character device API via which user space sends memory over to
          the host.

   Copyright 2021  Abhishek Bhardwaj <abhishekbh@chromium.org>

   This program is free software: you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation, either version 3 of the License, or
   (at your option) any later version.
   This program is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
   GNU General Public License for more details.
   You should have received a copy of the GNU General Public License
   along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/idr.h>
#include <linux/kernel.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/fs.h>

#include "pensieve_chardev.h"
#include "pensieve_common.h"
#include "pensieve_log.h"
#include "pensieve_user.h"

#define DEV_MAJOR 89
#define KERNEL_MEM_MAP_ID_START 1
#define DEVICE_NAME "pensieve"
#define CLASS_NAME "pensieve-dev"

static int pensieve_open(struct inode *inode, struct file *file);
static int pensieve_release(struct inode *inode, struct file *file);
static long pensieve_ioctl(struct file *file, unsigned int cmd,
			   unsigned long arg);
static ssize_t pensieve_read(struct file *file, char __user *buf, size_t count,
			     loff_t *offset);
static ssize_t pensieve_write(struct file *file, const char __user *buf,
			      size_t count, loff_t *offset);

static const struct file_operations pensieve_fops = { .owner = THIS_MODULE,
						      .open = pensieve_open,
						      .release =
							      pensieve_release,
						      .unlocked_ioctl =
							      pensieve_ioctl,
						      .read = pensieve_read,
						      .write = pensieve_write };

struct pensieve_ioctl_send_data {
	uint64_t guest_phys_addr;
	uint64_t size;
	uint32_t id;
};

static int pensieve_uevent(struct device *dev, struct kobj_uevent_env *env)
{
	add_uevent_var(env, "DEVMODE=%#o", 0666);
	return 0;
}

static char *pensieve_class_devnode(struct device *dev, umode_t *mode)
{
	if (mode != NULL) {
		*mode = 0777;
        }

	return NULL;
}

int create_char_devs(struct pensieve_driver_priv *driver_priv)
{
	int ret = -1;
	dev_t dev = -1;

	ret = alloc_chrdev_region(&dev, 0, 1, DEVICE_NAME);
        if (ret) {
          LOG_ERR("Failed to allocate char dev region. err: %d\n", ret);
          return ret;
        }
	driver_priv->dev_major = MAJOR(dev);

	// TODO: Move uevent stuff to udev rules.
	driver_priv->pensieve_class = class_create(THIS_MODULE, CLASS_NAME);
	driver_priv->pensieve_class->dev_uevent = pensieve_uevent;
	driver_priv->pensieve_class->devnode = pensieve_class_devnode;

	driver_priv->pensieve_device =
		device_create(driver_priv->pensieve_class, NULL,
			      MKDEV(driver_priv->dev_major, 0 /* minor */), NULL,
			      DEVICE_NAME);
	cdev_init(&driver_priv->cdev, &pensieve_fops);
        driver_priv->cdev.owner = THIS_MODULE;
        // At this point the device is visible to the universe.
	cdev_add(&driver_priv->cdev, MKDEV(driver_priv->dev_major, 0), 1);

	return 0;
}

void destroy_char_devs(struct pensieve_driver_priv *driver_priv)
{
	device_destroy(driver_priv->pensieve_class, MKDEV(driver_priv->dev_major, 0));
	class_unregister(driver_priv->pensieve_class);
	class_destroy(driver_priv->pensieve_class);
	unregister_chrdev_region(MKDEV(driver_priv->dev_major, 0), MINORMASK);
}

static int pensieve_open(struct inode *inode, struct file *file)
{
	file->private_data = get_driver_data();
	return 0;
}

static int pensieve_release(struct inode *inode, struct file *file)
{
	return 0;
}

static long pensieve_ioctl(struct file *file, unsigned int cmd,
			   unsigned long arg)
{
	struct pensieve_driver_priv *driver_priv = file->private_data;

	struct pensieve_ioctl_send buf = { 0 };
	struct pensieve_ioctl_send_data data = { 0 };
	void __user *argp = (void __user *)arg;
	void *kernel_addr = NULL;
	int id = -1;
	LOG_INFO("XXX: In IOCTL\n");
	switch (cmd) {
	case PENSIEVE_IOCTL_SEND: {
		LOG_INFO("XXX: IOCTL SEND\n");
		if (copy_from_user(&buf, argp, sizeof(buf)))
			return -EFAULT;
		LOG_INFO("XXX: addr: 0x%llx size: %llu\n", buf.guest_addr,
			buf.size);

		kernel_addr = kmalloc(buf.size, GFP_KERNEL);
		if (!kernel_addr)
			return -EFAULT;
		if (copy_from_user(kernel_addr, (void *)buf.guest_addr,
				   buf.size))
			return -EFAULT;

		// Each kernel memory needs to be stored till the guest
		// device indicates it doesn't need it any more.
		id = idr_alloc(&driver_priv->kernel_mem_map, kernel_addr,
			       KERNEL_MEM_MAP_ID_START, -1, GFP_KERNEL);
		if (id < KERNEL_MEM_MAP_ID_START) {
			LOG_ERR("Failed to allocate map entry for kernel memory");
			kfree(kernel_addr);
			return -EFAULT;
		}
		data.id = id;
		data.guest_phys_addr = virt_to_phys(kernel_addr);
		data.size = buf.size;
		LOG_INFO("XXX: Kernel VA: 0x%llx Kernel PA: 0x%llx kernel PA Raw: %llu ID:%d\n",
			kernel_addr, data.guest_phys_addr, data.guest_phys_addr,
			id);
		memcpy_toio(driver_priv->hwmem, &data, sizeof(data));
		break;
	}

	default:
		return -EINVAL;
	};

	return 0;
}

static ssize_t pensieve_read(struct file *file, char __user *buf, size_t count,
			     loff_t *offset)
{
	return -EIO;
}

static ssize_t pensieve_write(struct file *file, const char __user *buf,
			      size_t count, loff_t *offset)
{
	return -EIO;
}
