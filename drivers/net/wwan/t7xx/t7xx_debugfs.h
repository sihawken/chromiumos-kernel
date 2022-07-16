/* SPDX-License-Identifier: GPL-2.0-only
 *
 * Copyright (c) 2022, MediaTek Inc.
 * Copyright (c) 2022, Intel Corporation.
 */

#ifndef __T7XX_DEBUGFS_H__
#define __T7XX_DEBUGFS_H__

#include "t7xx_pci.h"

#ifdef CONFIG_WWAN_DEBUGFS
void t7xx_debugfs_init(struct t7xx_pci_dev *t7xx_dev);
void t7xx_debugfs_deinit(struct t7xx_pci_dev *t7xx_dev);
#else
static inline void t7xx_debugfs_init(struct t7xx_pci_dev *t7xx_dev) {}
static inline void t7xx_debugfs_deinit(struct t7xx_pci_dev *t7xx_dev) {}
#endif

#endif /*__T7XX_DEBUGFS_H__*/
