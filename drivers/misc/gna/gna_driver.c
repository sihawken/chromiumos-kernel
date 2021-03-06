// SPDX-License-Identifier: GPL-2.0-only
// Copyright(c) 2017-2021 Intel Corporation

#define pr_fmt(fmt) KBUILD_MODNAME " " fmt

#include <linux/module.h>
#include <linux/pci.h>

#include "gna_device.h"
#include "gna_driver.h"

/* recovery timeout in seconds */
int recovery_timeout = 60;
module_param(recovery_timeout, int, 0644);
MODULE_PARM_DESC(recovery_timeout, "Recovery timeout");

struct gna_driver_private gna_drv_priv;

struct class *gna_class;

static struct pci_driver gna_driver = {
	.name = GNA_DRV_NAME,
	.id_table = gna_pci_ids,
	.probe = gna_probe,
	.remove = gna_remove,
};

static char *gna_devnode(struct device *dev, umode_t *mode)
{
	if (mode)
		*mode = 0666;

	return kasprintf(GFP_KERNEL, "%s", dev_name(dev));
}

static int __init gna_drv_init(void)
{
	int ret;

	mutex_init(&gna_drv_priv.lock);

	gna_class = class_create(THIS_MODULE, "gna");
	if (IS_ERR(gna_class)) {
		pr_err("class device create failed\n");
		return PTR_ERR(gna_class);
	}
	gna_class->devnode = gna_devnode;

	ret = alloc_chrdev_region(&gna_drv_priv.devt, 0, GNA_MAX_DEVICES, "gna");
	if (ret) {
		pr_err("could not get major number\n");
		goto err_destroy_class;
	}

	pr_debug("major %d\n", MAJOR(gna_drv_priv.devt));
	pr_debug("minor %d\n", MINOR(gna_drv_priv.devt));

	gna_drv_priv.minor = MINOR(gna_drv_priv.devt);

	ret = pci_register_driver(&gna_driver);
	if (ret) {
		pr_err("pci register driver failed\n");
		goto err_unreg_chdev;
	}

	return 0;

err_unreg_chdev:
	unregister_chrdev_region(gna_drv_priv.devt, GNA_MAX_DEVICES);

err_destroy_class:
	class_destroy(gna_class);

	return ret;
}

static void __exit gna_drv_exit(void)
{
	pci_unregister_driver(&gna_driver);
	unregister_chrdev_region(gna_drv_priv.devt, GNA_MAX_DEVICES);
	class_destroy(gna_class);
}

module_init(gna_drv_init);
module_exit(gna_drv_exit);

MODULE_AUTHOR("Intel Corporation");
MODULE_DESCRIPTION("Intel(R) Gaussian & Neural Accelerator (Intel(R) GNA) Driver");
MODULE_VERSION(GNA_DRV_VER);
MODULE_LICENSE("GPL");
