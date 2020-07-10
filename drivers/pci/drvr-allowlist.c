// SPDX-License-Identifier: GPL-2.0
/*
 * Allowlist of PCI drivers that are allowed to bind to external devices
 */

#include <linux/ctype.h>
#include <linux/module.h>
#include <linux/pci.h>

/* Maximum number of drivers in allowlist */
#define ALLOWLIST_SIZE		128

/* Parameter to disable allowlist */
static bool trust_external_pci_devices;
core_param(trust_external_pci_devices, trust_external_pci_devices, bool, 0444);

/* Driver allowlist */
static const char *allowlist[ALLOWLIST_SIZE];
static DECLARE_RWSEM(allowlist_sem);

static ssize_t drivers_allowlist_show(struct bus_type *bus, char *buf)
{
	size_t count = 0;
	unsigned int i;

	down_read(&allowlist_sem);
	for (i = 0; i < ALLOWLIST_SIZE && allowlist[i]; i++) {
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

static ssize_t drivers_allowlist_store(struct bus_type *bus, const char *buf,
				       size_t count)
{
	unsigned int i;
	ssize_t ret = count;
	char *drv;
	bool found = false;
	char op;

	/* Accept "+<drivername>" or "-<drivername>" */
	if (count < 2 || (buf[0] != '+' && buf[0] != '-'))
		return -EINVAL;

	op = buf[0];

	drv = kstrndup(buf + 1, count - 1, GFP_KERNEL);
	if (!drv)
		return -ENOMEM;

	/* Remove any trailing white spaces */
	strim(drv);
	if (!*drv) {
		ret = -EINVAL;
		goto out_kfree;
	}

	/* Driver names cannot have special characters */
	for (i = 0; i < strlen(drv); i++)
		if (!isalnum(drv[i])) {
			ret = -EINVAL;
			goto out_kfree;
		}

	down_write(&allowlist_sem);

	/* Lookup in the allowlist */
	for (i = 0; i < ALLOWLIST_SIZE && allowlist[i]; i++) {
		if (!strcmp(drv, allowlist[i])) {
			found = true;
			break;
		}
	}

	if (op == '+') {
		/* Add a driver to the allowlist */
		if (found) {
			/* Entry already exists */
			ret = -EEXIST;
		} else if (i < ALLOWLIST_SIZE) {
			/* Not found, array has room for new entry - insert it*/
			allowlist[i] = drv;
			up_write(&allowlist_sem);
			return ret;
		} else {
			/* Not found, but no space for new entry */
			ret = -ENOSPC;
		}
	} else {
		/* Remove a driver from the allowlist */
		if (found) {
			/* Delete the driver entry */
			kfree(allowlist[i]);
			/* Shift all entries down by 1 */
			while (allowlist[i + 1] && i + 1 < ALLOWLIST_SIZE) {
				allowlist[i] = allowlist[i + 1];
				i++;
			}
			/* Clear the last (duplicate) entry */
			allowlist[i] = NULL;
		} else {
			ret = -ENOENT;
		}
	}
	up_write(&allowlist_sem);
out_kfree:
	kfree(drv);
	return ret;
}
static BUS_ATTR_RW(drivers_allowlist);

static int drivers_allowlist_init(void)
{
	if (trust_external_pci_devices)
		return 0;

	return bus_create_file(&pci_bus_type, &bus_attr_drivers_allowlist);
}
late_initcall(drivers_allowlist_init);

static bool driver_is_allowed(const char *name)
{
	unsigned int i;

	down_read(&allowlist_sem);
	for (i = 0; i < ALLOWLIST_SIZE && allowlist[i]; i++) {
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
