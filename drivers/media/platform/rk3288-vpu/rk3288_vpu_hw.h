/*
 * Rockchip RK3288 VPU codec driver
 *
 * Copyright (c) 2014 Rockchip Electronics Co., Ltd.
 *	Alpha Lin <Alpha.Lin@rock-chips.com>
 *
 * Copyright (C) 2014 Google, Inc.
 *	Tomasz Figa <tfiga@chromium.org>
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#ifndef _RK3288_VPU_HW_
#define _RK3288_VPU_HW_

#include <linux/types.h>
#include <linux/kernel.h>

struct rk3288_vpu_dev;
struct rk3288_vpu_ctx;

int rk3288_vpu_hw_probe(struct rk3288_vpu_dev *vpu);
void rk3288_vpu_hw_remove(struct rk3288_vpu_dev *vpu);

int rk3288_vpu_init(struct rk3288_vpu_ctx *ctx);
void rk3288_vpu_deinit(struct rk3288_vpu_ctx *ctx);

size_t rk3288_vpu_process_destination(struct rk3288_vpu_ctx *ctx,
				      void *dst, size_t dst_size);

void rk3288_vpu_run(struct rk3288_vpu_ctx *ctx);

void rk3288_vpu_decode(struct rk3288_vpu_dev *vpu, const u32 *regs);

#endif /*_RK3288_VPU_HW_*/
