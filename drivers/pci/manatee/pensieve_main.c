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
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/pci.h>
#include <linux/spinlock.h>

#include "pensieve_chardev.h"
#include "pensieve_common.h"
#include "pensieve_log.h"

#define DRIVER_VERSION "0.1"
#define DRIVER_DESCRIPTION "pensieve guest-to-host memory forwarder"
#define DRIVER_COPYRIGHT "Copyright (c) 2021 Google Inc."

static struct pci_device_id pensieve_id_table[] = {
	{ PCI_DEVICE(PENSIEVE_VENDOR_ID, PENSIEVE_DEVICE_ID) },
	{
		0,
	}
};

MODULE_DEVICE_TABLE(pci, pensieve_id_table);

// Holds all driver private state.
struct pensieve_driver_priv *driver_priv = NULL;

struct pensieve_driver_priv* get_driver_data(void) {
  return driver_priv;
}

static int pensieve_probe(struct pci_dev *pdev,
			  const struct pci_device_id *ent);
static void pensieve_remove(struct pci_dev *pdev);

static struct pci_driver pensieve_pci_driver = { .name = DRIVER_NAME,
						 .id_table = pensieve_id_table,
						 .probe = pensieve_probe,
						 .remove = pensieve_remove };

static int __init pensieve_init(void)
{
	pr_info("Loading pensieve driver");
	return pci_register_driver(&pensieve_pci_driver);
}

static void __exit pensieve_exit(void)
{
	pci_unregister_driver(&pensieve_pci_driver);
}

static void pci_read_irq(struct pci_dev *dev)
{
	u8 b;
	pci_read_config_byte(dev, PCI_INTERRUPT_PIN, &b);
	dev->pin = b;
	pci_read_config_byte(dev, PCI_INTERRUPT_LINE, &b);
	dev->irq = b;
	pr_info("XXX: pci_read_irq %u %u\n", dev->pin, dev->irq);
}

static irqreturn_t pensieve_irq(int irq, void *cookie)
{
	pr_info("XXX: In IRQ irq=%d cookie=%px\n", irq, cookie);
	return IRQ_HANDLED;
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

static int setup_irq_handler(struct pci_dev *pdev)
{
	pci_read_irq(pdev);
	pr_info("XXX: PIN=%u IRQ=%u\n", pdev->pin, pdev->irq);
	if (request_irq(pdev->irq, pensieve_irq, IRQF_SHARED, DRIVER_NAME,
			(void *)3)) {
		pr_err("XXX: Pensieve IRQ can't be installed\n");
		return -EIO;
	}

	return 0;
}

void release_device(struct pci_dev *pdev)
{
	pci_release_region(pdev, pci_select_bars(pdev, IORESOURCE_MEM));
	pci_disable_device(pdev);
}

static int init_driver_priv(struct pensieve_driver_priv *driver_priv,
			 unsigned long mmio_start, unsigned long mmio_len)
{
	driver_priv->hwmem = ioremap(mmio_start, mmio_len);
	if (!driver_priv->hwmem) {
		pr_err("Failed to ioremap BAR");
		return -EIO;
	}

	pr_info("pensieve mapped resource 0x%lx to 0x%px\n", mmio_start,
		driver_priv->hwmem);
	idr_init(&driver_priv->kernel_mem_map);
	spin_lock_init(&driver_priv->lock);
	return 0;
}

static int pensieve_probe(struct pci_dev *pdev, const struct pci_device_id *ent)
{
	int bar = -1;
	int ret = -1;
	unsigned long mmio_start = 0;
	unsigned long mmio_len = 0;

	ret = read_device_config(pdev);
	if (ret) {
		LOG_ERR("Failed to read device config. err: %d\n", ret);
		return ret;
	}

	bar = pci_select_bars(pdev, IORESOURCE_MEM);
	LOG_INFO("Device availale MEM BAR are 0x%x\n", bar);

	ret = pci_enable_device_mem(pdev);
	if (ret) {
		LOG_ERR("Failed to enable device memory. err: %d\n", ret);
		return ret;
	}

	ret = pci_request_region(pdev, bar, DRIVER_NAME);
	if (ret) {
		pci_disable_device(pdev);
		LOG_ERR("Failed to request region. err: %d\n", ret);
		return ret;
	}

	mmio_start = pci_resource_start(pdev, 0 /* bar */);
	mmio_len = pci_resource_len(pdev, 0 /* bar */);
	LOG_INFO("Device resource 0: start at 0x%lx with length %lu\n",
		 mmio_start, mmio_len);

	ret = setup_irq_handler(pdev);
	if (ret) {
		release_device(pdev);
		LOG_ERR("Failed to setup IRQ. err: %d\n", ret);
		return ret;
	}


	driver_priv = kzalloc(sizeof(struct pensieve_driver_priv), GFP_KERNEL);
	if (!driver_priv) {
		release_device(pdev);
		LOG_ERR("Failed to alloc private data space\n");
		return -ENOMEM;
	}

	ret = init_driver_priv(driver_priv, mmio_start, mmio_len);
	if (ret) {
		LOG_ERR("Failed to initialize private data. err: %d\n", ret);
		release_device(pdev);
		return ret;
	}
	pci_set_drvdata(pdev, driver_priv);

        // At this point the device is visible and all code flows should be SMP
        // safe.
	create_char_devs(driver_priv);
	return 0;
}

static void pensieve_remove(struct pci_dev *pdev)
{
	struct pensieve_driver_priv *driver_priv = pci_get_drvdata(pdev);
	destroy_char_devs(driver_priv);

	if (driver_priv) {
		if (driver_priv->hwmem) {
			iounmap(driver_priv->hwmem);
		}
		idr_destroy(&driver_priv->kernel_mem_map);
		kfree(driver_priv);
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
