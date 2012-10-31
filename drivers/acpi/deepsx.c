/*
 *  Deep SX Mode Power Management ACPI driver.
 *
 *  Enables a deeper level of 'off' in
 *  Intel 6 Series Chipset and Intel C200 Series Chipsets.
 *  May save another few watts of power, depending upon
 *  implementation details, when the machine is otherwise 'off'.
 *
 *  This module creates a simple subdirectory in sysfs called
 *  /sys/firmware/deepsx. In that directory a file, 'state',
 *  is created. An integer can be written to or read from this file.
 *  A value of '1' means enabled, '0' means disabled.
 *  This may seem counter-intuitive: when the mode is 'enabled' fewer
 *  power wells will be on and less power will be drawn.
 *
 * ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or (at
 *  your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful, but
 *  WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *  General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License along
 *  with this program; if not, write to the Free Software Foundation, Inc.,
 *  59 Temple Place, Suite 330, Boston, MA 02111-1307 USA.
 *
 * ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
 */


#include <linux/kernel.h>
#include <linux/ctype.h>
#include <linux/string.h>
#include <linux/slab.h>
#include <linux/sysfs.h>
#include <linux/module.h>
#include <linux/init.h>
#include <linux/kobject.h>
#include <linux/acpi.h>

MODULE_LICENSE("GPL");


static int deepsx_state;


/*
 * This design uses attribute groups. It allows for easy expansion to additional
 * attributes by putting them in the group list and expanding the _show and
 * _store functions.
 */
static ssize_t attr_show(struct kobject *kobj, struct kobj_attribute *attr,
			char *buf)
{
	int value = 0;

	if (strcmp(attr->attr.name, "state") == 0)
		value = deepsx_state;

	return sprintf(buf, "%d\n", value);
}

static ssize_t attr_store(struct kobject *kobj, struct kobj_attribute *attr,
		       const char *buf, size_t count)
{
	acpi_status rc;
	char *method = NULL;

	/* get the apply value */
	sscanf(buf, "%du", &deepsx_state);

	/* get the attribute the value is applied to */
	if (strcmp(attr->attr.name, "state") == 0) {
		if (deepsx_state == 0)
			method = "\\DPSD"; /* disable */
		else
			method = "\\DPSE"; /* enable */

		printk(KERN_INFO "deepsx. Calling ACPI %s.\n", method);
		rc = acpi_evaluate_object(NULL, method, NULL, NULL);
		if (ACPI_FAILURE(rc)) {
			printk(KERN_ERR "deepsx. ACPI %s call failed: %s\n",
				method, acpi_format_exception(rc));
		}
	}

	return count;
}

static struct kobj_attribute state_attribute =
	__ATTR(state, 0666, attr_show, attr_store);


/*
 * Attribute group so they can be created and destroyed together.
 */
static struct attribute *attrs[] = {
	&state_attribute.attr,
	NULL,		/* NULL terminate the list */
};

/*
 * Unnamed attribute group to put all attributes directly in kobject dir.
 */
static struct attribute_group attr_group = {
	.attrs = attrs,
};

static struct kobject *deepsx_kobj;

static int __init deepsx_init(void)
{
	int rc;

	/*
	 * Create simple kobject at /sys/firmware/deepsx
	 * No uevent will be sent to userspace.
	 */
	deepsx_kobj = kobject_create_and_add("deepsx", firmware_kobj);
	if (!deepsx_kobj)
		return -ENOMEM;

	/* Create the files associated with this kobject */
	rc = sysfs_create_group(deepsx_kobj, &attr_group);
	if (rc)
		kobject_put(deepsx_kobj);

	deepsx_state = 0;

	printk(KERN_INFO "deepsx. Module loaded successfully.\n");

	return rc;
}

static void __exit deepsx_exit(void)
{
	kobject_put(deepsx_kobj);
	printk(KERN_INFO "deepsx. Module unloaded successfully.\n");
}

MODULE_AUTHOR("Walter Murphy <wmurphy@google.com>");
module_init(deepsx_init);
module_exit(deepsx_exit);

