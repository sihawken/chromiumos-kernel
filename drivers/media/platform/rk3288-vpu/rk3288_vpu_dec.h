/*
 * linux/drivers/media/platform/rk3288-vpu/rk3288_vpu_dec.h
 *
 * Copyright (C) 2014 Rockchip Electronics Co., Ltd.
 *		http://www.rock-chips.com/
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#ifndef RK3288_VPU_DEC_H_
#define RK3288_VPU_DEC_H_

struct vb2_ops *get_dec_queue_ops(void);
const struct v4l2_ioctl_ops *get_dec_v4l2_ioctl_ops(void);
struct rk3288_vpu_fmt *get_dec_def_fmt(bool src);
int rk3288_vpu_dec_ctrls_setup(struct rk3288_vpu_ctx *ctx);
void rk3288_vpu_dec_ctrls_delete(struct rk3288_vpu_ctx *ctx);
void rk3288_vpu_dec_init(struct rk3288_vpu_ctx *ctx);

#endif				/* RK3288_VPU_DEC_H_ */
