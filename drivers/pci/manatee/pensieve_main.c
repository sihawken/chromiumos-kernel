/*
   pensieve_main.c
        - "pensieve" represents an emulated MMIO based PCI device that
          effectively forwards guest physical memory to the host.
	- This file contains the entry point of the driver which reads
          the device configuration and sets up the virtual memory mapped
          to available BARs.
        - Writing to the BAR of this device results in the emulated host
          device getting information about guest physical memory.
        - The guest user interacts with the device via a character
          device exposed in pensieve_chardev.c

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

#include <linux/init.h>
#include <linux/module.h>
#include <linux/pci.h>

#include "pensieve_chardev.h"
#include "pensieve_common.h"

#define DRIVER_NAME "pensieve"
#define DRIVER_VERSION "0.1"
#define DRIVER_DESCRIPTION "pensieve guest-to-host memory forwarder"
#define DRIVER_COPYRIGHT "Copyright (c) 2021 Google Inc."

static struct pci_device_id pensieve_id_table[] = {
	{ PCI_DEVICE(PENSIEVE_VENDOR_ID, PENSIEVE_DEVICE_ID) },
	{0,}
};

MODULE_DEVICE_TABLE(pci, pensieve_id_table);

static int pensieve_probe(struct pci_dev *pdev, const struct pci_device_id *ent);
static void pensieve_remove(struct pci_dev *pdev);

static struct pci_driver pensieve_pci_driver = {
	.name = DRIVER_NAME,
	.id_table = pensieve_id_table,
	.probe = pensieve_probe,
	.remove = pensieve_remove
};

static int __init pensieve_init(void)
{
        pr_info("Loading pensieve driver");
	return pci_register_driver(&pensieve_pci_driver);
}

static void __exit pensieve_exit(void)
{
	pci_unregister_driver(&pensieve_pci_driver);
}

int read_device_config(struct pci_dev *pdev)
{
	u16 vendor, device, status_reg, command_reg;

	pci_read_config_word(pdev, PCI_VENDOR_ID, &vendor);
	pci_read_config_word(pdev, PCI_DEVICE_ID, &device);

	pr_info("Device vid: 0x%X  pid: 0x%X\n", vendor, device);

	pci_read_config_word(pdev, PCI_STATUS, &status_reg);

	pr_info("Device status reg: 0x%X\n", status_reg);


	pci_read_config_word(pdev, PCI_COMMAND, &command_reg);

	if (command_reg | PCI_COMMAND_MEMORY) {
		pr_info("Device supports memory access\n");

		return 0;
	}

	pr_err("Device doesn't supports memory access!");

	return -EIO;
}

void release_device(struct pci_dev *pdev)
{
	pci_release_region(pdev, pci_select_bars(pdev, IORESOURCE_MEM));
	pci_disable_device(pdev);
}

static int pensieve_probe(struct pci_dev *pdev, const struct pci_device_id *ent)
{
	int bar, err;	
	unsigned long mmio_start,mmio_len;
	struct pensieve_driver_priv *drv_priv;

	if (read_device_config(pdev) < 0) {
		pr_err("Failed to read device config\n");
		return -EIO;
	}

	bar = pci_select_bars(pdev, IORESOURCE_MEM);

	pr_info("Device availale MEM BAR are 0x%x\n", bar);

	err = pci_enable_device_mem(pdev);

	if (err) {
		pr_err("Failed to enable device memory. err: %d\n", err);
		return err;
	}

	err = pci_request_region(pdev, bar, DRIVER_NAME);

	if (err) {
		pci_disable_device(pdev);
                pr_err("Failed to request region. err: %d", err);
		return err;
	}

	mmio_start = pci_resource_start(pdev, 0);
	mmio_len   = pci_resource_len(pdev, 0);

	pr_info("LIR device resource 0: start at 0x%lx with length %lu\n", mmio_start, mmio_len);

	drv_priv = kzalloc(sizeof(struct pensieve_driver_priv), GFP_KERNEL);

	if (!drv_priv) {
		release_device(pdev);
                pr_err("Failed to alloc private data space");
		return -ENOMEM;
	}

	drv_priv->hwmem = ioremap(mmio_start, mmio_len);

	if (!drv_priv->hwmem) {
		release_device(pdev);
                pr_err("Failed to ioremap BAR");
		return -EIO;
	}

	pr_info("pensieve mapped resource 0x%lx to 0x%px\n", mmio_start, drv_priv->hwmem);

       idr_init(&drv_priv->kernel_mem_map);

	create_char_devs(drv_priv);

	pci_set_drvdata(pdev, drv_priv);

	return 0;
}

static void pensieve_remove(struct pci_dev *pdev)
{
	struct pensieve_driver_priv *drv_priv = pci_get_drvdata(pdev);

	destroy_char_devs();

	if (drv_priv) {
		if (drv_priv->hwmem) {
			iounmap(drv_priv->hwmem);
		}

                idr_destroy(&drv_priv->kernel_mem_map);

		kfree(drv_priv);
	}

	release_device(pdev);

	pr_info("Unloaded %s\n", DRIVER_DESCRIPTION);
}

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Abhishek Bhardwaj <abhishekbh@chromium.org>");
MODULE_DESCRIPTION(DRIVER_DESCRIPTION);
MODULE_VERSION(DRIVER_VERSION);

module_init(pensieve_init);
module_exit(pensieve_exit);

