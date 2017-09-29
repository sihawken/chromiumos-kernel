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

struct device;

struct device *ipu3_mmu_init(struct device *parent, void __iomem *base);
void ipu3_mmu_exit(struct device *dev);
void ipu3_mmu_suspend(struct device *dev);
void ipu3_mmu_resume(struct device *dev);

#endif
