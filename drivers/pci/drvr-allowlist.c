// SPDX-License-Identifier: GPL-2.0
/*
 * Allowlist of PCI drivers that are allowed to bind to external devices
 */

#include <linux/module.h>
#include <linux/pci.h>

#define ALLOWLIST_SIZE		128

static bool trust_external_pci_devices;
core_param(trust_external_pci_devices, trust_external_pci_devices, bool, 0444);

static const char *allowlist[ALLOWLIST_SIZE];
static DECLARE_RWSEM(allowlist_sem);

static ssize_t drivers_allowlist_show(struct bus_type *bus, char *buf)
{
	size_t count = 0;
	unsigned int i;

	down_read(&allowlist_sem);
	for (i = 0; i < ARRAY_SIZE(allowlist) && allowlist[i]; i++) {
		if (count + strlen(allowlist[i]) < PAGE_SIZE - 15) {
			count += snprintf(buf + count, PAGE_SIZE - count,
					  "%s\n", allowlist[i]);
		} else {
			count += snprintf(buf + count, PAGE_SIZE - count,
					  "<truncated>\n");
			break;
		}
	}
	up_read(&allowlist_sem);
	return count;
}
static BUS_ATTR_RO(drivers_allowlist);

static ssize_t drivers_allowlist_add_store(struct bus_type *bus,
					   const char *buf,
					   size_t count)
{
	unsigned int i;
	ssize_t ret = count;
	char *drv;

	drv = strim((char *)buf);
	if (!count || !strnlen(drv, count))
		return -EINVAL;

	drv = kstrndup(drv, count, GFP_KERNEL);
	if (!drv)
		return -ENOMEM;

	down_write(&allowlist_sem);

	for (i = 0; i < ARRAY_SIZE(allowlist) && allowlist[i]; i++) {
		if (!strcmp(drv, allowlist[i])) {
			kfree(drv);
			ret = -EEXIST;
			goto out;
		}
	}

	if (i < ARRAY_SIZE(allowlist))
		allowlist[i] = drv;
	else
		ret = -ENOSPC;

out:
	up_write(&allowlist_sem);
	return ret;
}
static BUS_ATTR_WO(drivers_allowlist_add);

static ssize_t drivers_allowlist_remove_store(struct bus_type *bus,
					      const char *buf,
					      size_t count)
{
	unsigned int i;
	ssize_t ret = count;
	bool found = false;
	char *drv;

	drv = strim((char *)buf);
	if (!count || !strnlen(drv, count))
		return -EINVAL;

	down_write(&allowlist_sem);

	for (i = 0; i < ARRAY_SIZE(allowlist) && allowlist[i]; i++) {
		if (!strcmp(drv, allowlist[i])) {
			found = true;
			break;
		}
	}

	if (found) {
		/* Delete the driver entry */
		kfree(allowlist[i]);
		/* Shift all entries down by 1, to fill up the emptry space */
		while (allowlist[i + 1] && i + 1 < ARRAY_SIZE(allowlist)) {
			allowlist[i] = allowlist[i + 1];
			i++;
		}
		/* Clear the last (duplicate) entry */
		allowlist[i] = NULL;
	} else {
		ret = -ENOENT;
	}

	up_write(&allowlist_sem);
	return ret;
}
static BUS_ATTR_WO(drivers_allowlist_remove);

static int drivers_allowlist_init(void)
{
	int ret = 0;

	if (trust_external_pci_devices)
		return 0;

	ret = bus_create_file(&pci_bus_type,
			      &bus_attr_drivers_allowlist);
	if (ret)
		return ret;

	ret = bus_create_file(&pci_bus_type,
			      &bus_attr_drivers_allowlist_add);
	if (ret)
		return ret;

	ret = bus_create_file(&pci_bus_type,
			      &bus_attr_drivers_allowlist_remove);
	return ret;
}
late_initcall(drivers_allowlist_init);

static bool driver_is_allowed(const char *name)
{
	unsigned int i;

	down_read(&allowlist_sem);
	for (i = 0; i < ARRAY_SIZE(allowlist) && allowlist[i]; i++) {
		if (!strcmp(name, allowlist[i])) {
			up_read(&allowlist_sem);
			return true;
		}
	}
	up_read(&allowlist_sem);
	return false;
}

bool drv_allowed_for_untrusted_devs(struct device_driver *drv)
{
	if (trust_external_pci_devices || driver_is_allowed(drv->name))
		return true;

	return false;
}
