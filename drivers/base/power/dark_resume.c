/* Copyright (C) 2013 Google, Inc.
 *
 * Author:
 *      Derek Basehore <dbasehore@chromium.org>
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/device.h>
#include <linux/export.h>
#include <linux/pm_dark_resume.h>
#include <linux/spinlock.h>
#include <linux/types.h>

#include "power.h"

LIST_HEAD(source_list);

static DEFINE_SPINLOCK(source_list_lock);
static bool dark_resume;

void dev_dark_resume_init(struct device *dev, struct dev_dark_resume *ddr)
{
	dev->power.ddr = ddr;
	if (!ddr)
		return;

	ddr->dev = dev;
	ddr->is_source = false;
	ddr->caused_resume = NULL;
	INIT_LIST_HEAD(&ddr->list_node);
}
EXPORT_SYMBOL_GPL(dev_dark_resume_init);

void dev_dark_resume_set_callback(struct device *dev,
				  bool (*caused_resume)(struct device *dev))
{
	dev->power.ddr->caused_resume = caused_resume;
}
EXPORT_SYMBOL_GPL(dev_dark_resume_set_callback);

/**
 * dev_dark_resume_set_source - Set whether a device is a dark resume source.
 * @dev: the struct that contains a pointer to the device we are either adding
 * or removing as a dark resume source
 * @is_source: Set the device to a source if true and remove as source if false
 */
int dev_dark_resume_set_source(struct device *dev, bool is_source)
{
	if (!dev->power.ddr)
		return -EINVAL;

	spin_lock(&source_list_lock);
	if (is_source == dev->power.ddr->is_source) {
		spin_unlock(&source_list_lock);
		return -EINVAL;
	}

	if (is_source)
		list_add(&dev->power.ddr->list_node, &source_list);
	else
		list_del(&dev->power.ddr->list_node);

	dev->power.ddr->is_source = is_source;
	spin_unlock(&source_list_lock);
	return 0;
}
EXPORT_SYMBOL_GPL(dev_dark_resume_set_source);

void dev_dark_resume_set_active(struct device *dev, bool is_active)
{
	dev->power.use_dark_resume = is_active;
}
EXPORT_SYMBOL_GPL(dev_dark_resume_set_active);

/**
 * pm_dark_resume_check - This goes through all of the listed devices that can
 * cause a resume. There should, in practice, end up being few (if not one) of
 * these.
 *
 * Only call this function once upon resume. Some drivers may not want to call
 * the caused_resume callback more than once because of time or other issues
 * such as clear on read registers.
 */
bool pm_dark_resume_check(void)
{
	struct dev_dark_resume *ddr;

	spin_lock(&source_list_lock);
	list_for_each_entry(ddr, &source_list, list_node) {
		if (ddr->caused_resume && ddr->caused_resume(ddr->dev)) {
			spin_unlock(&source_list_lock);
			dark_resume = true;
			return dark_resume;
		}
	}
	spin_unlock(&source_list_lock);
	dark_resume = false;
	return dark_resume;
}
EXPORT_SYMBOL_GPL(pm_dark_resume_check);

bool pm_dark_resume_active(void)
{
	return dark_resume;
}
EXPORT_SYMBOL_GPL(pm_dark_resume_active);

int dev_dark_resume_expose(struct device *dev)
{
	return dark_resume_sysfs_add(dev);
}
EXPORT_SYMBOL_GPL(dev_dark_resume_expose);

void dev_dark_resume_hide(struct device *dev)
{
	dark_resume_sysfs_remove(dev);
}
EXPORT_SYMBOL_GPL(dev_dark_resume_hide);
