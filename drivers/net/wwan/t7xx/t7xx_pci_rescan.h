/* SPDX-License-Identifier: GPL-2.0-only
 *
 * Copyright (c) 2021, MediaTek Inc.
 * Copyright (c) 2021-2022, Intel Corporation.
 */

#ifndef __T7XX_PCI_RESCAN_H__
#define __T7XX_PCI_RESCAN_H__

#include <linux/acpi.h>

#define MTK_RESCAN_WQ "mtk_rescan_wq"

#define DELAY_RESCAN_MTIME 1000
#define RESCAN_RETRIES 35

struct t7xx_acpi_handle_list {
	struct list_head list;
	acpi_handle handle;
};

struct remove_rescan_context {
#ifdef CONFIG_ACPI
	struct list_head list;
#endif
	struct work_struct	 service_task;
	struct workqueue_struct *pcie_rescan_wq;
	spinlock_t		dev_lock; /* protects device */
	struct pci_dev		*dev;
	int			rescan_done;
};

void t7xx_pci_dev_rescan(void);
void t7xx_rescan_queue_work(struct pci_dev *pdev);
int t7xx_rescan_init(void);
void t7xx_rescan_deinit(void);
void t7xx_rescan_done(struct pci_dev *pdev);

#ifdef CONFIG_ACPI
int t7xx_rescan_init_sysfs(struct device_driver *drv);
void t7xx_rescan_remove_sysfs(struct device_driver *drv);
#else
int t7xx_rescan_init_sysfs(struct device_driver *drv) { return 0; };
void t7xx_rescan_remove_sysfs(struct device_driver *drv) { return; };
#endif

#endif	/* __T7XX_PCI_RESCAN_H__ */
