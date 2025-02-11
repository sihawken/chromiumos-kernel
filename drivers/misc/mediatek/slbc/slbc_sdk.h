/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2025 MediaTek Inc.
 */
#ifndef _SLBC_SDK_H_
#define _SLBC_SDK_H_

#include "slbc_ops.h"

#if IS_ENABLED(CONFIG_MTK_SLBC)
int slbc_force_cache(enum slc_ach_uid uid, unsigned int size);
int slbc_force_cache_ratio(enum slc_ach_uid uid, unsigned int ratio);
int slbc_ceil(enum slc_ach_uid uid, unsigned int ceil);
int slbc_total_ceil(unsigned int ceil);
int slbc_window(unsigned int window);
int slbc_disable_dcc(bool disable);
int slbc_disable_slc(bool disable);
int slbc_cg_priority(bool gpu_first);
int slbc_get_cache_size(enum slc_ach_uid uid);
int slbc_get_cache_hit_rate(enum slc_ach_uid uid);
int slbc_get_cache_hit_bw(enum slc_ach_uid uid);
int slbc_get_cache_usage(int *cpu, int *gpu, int *other);
#else
static inline int slbc_force_cache(enum slc_ach_uid uid, unsigned int size) { return -ENODEV; }
static inline int slbc_force_cache_ratio(enum slc_ach_uid uid, unsigned int ratio) { return -ENODEV; }
static inline int slbc_ceil(enum slc_ach_uid uid, unsigned int ceil) { return -ENODEV; }
static inline int slbc_total_ceil(unsigned int ceil) { return -ENODEV; }
static inline int slbc_window(unsigned int window) { return -ENODEV; }
static inline int slbc_disable_dcc(bool disable) { return -ENODEV; }
static inline int slbc_disable_slc(bool disable) { return -ENODEV; }
static inline int slbc_cg_priority(bool gpu_first) { return -ENODEV; }
static inline int slbc_get_cache_size(enum slc_ach_uid uid) { return -ENODEV; }
static inline int slbc_get_cache_hit_rate(enum slc_ach_uid uid) { return -ENODEV; }
static inline int slbc_get_cache_hit_bw(enum slc_ach_uid uid) { return -ENODEV; }
static inline int slbc_get_cache_usage(int *cpu, int *gpu, int *other) { return -ENODEV; }
#endif /* CONFIG_MTK_SLBC */

#endif /* _SLBC_SDK_H_ */
