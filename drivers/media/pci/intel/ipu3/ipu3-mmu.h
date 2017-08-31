/*
 * Copyright (c) 2017 Intel Corporation.
 * Copyright (C) 2017 Google, Inc.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License version
 * 2 as published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 */

#ifndef __IPU3_MMU_H
#define __IPU3_MMU_H

#include <linux/iova.h>
#include <linux/iommu.h>

struct ipu3_mmu_domain {
	struct iommu_domain domain;

	struct ipu3_mmu *mmu;
	spinlock_t lock;

	void *dummy_page;
	u32 dummy_page_pteval;

	u32 *dummy_l2pt;
	u32 dummy_l2pt_pteval;

	u32 **l2pts;
};

struct ipu3_mmu {
	struct device *dev;
	struct bus_type *bus;
	void __iomem *base;
	struct iommu_group *group;
	struct iommu_ops ops;
	struct ipu3_mmu_domain *domain;
	struct iova_domain iova_domain;

	u32 *l1pt;
};

struct ipu3_mmu *ipu3_mmu_init(struct device *parent, void __iomem *base,
			       struct bus_type *bus);
void ipu3_mmu_exit(struct ipu3_mmu *mmu);
void ipu3_mmu_suspend(struct ipu3_mmu *mmu);
void ipu3_mmu_resume(struct ipu3_mmu *mmu);

static inline struct ipu3_mmu *to_ipu3_mmu(struct device *dev)
{
	const struct iommu_ops *iommu_ops = dev->bus->iommu_ops;

	return container_of(iommu_ops, struct ipu3_mmu, ops);
}

#endif
