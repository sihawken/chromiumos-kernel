/*
 * Copyright (c) 2015 MediaTek Inc.
 * Author: PC Chen <pc.chen@mediatek.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#ifndef _VDEC_H264_HAL_H_
#define _VDEC_H264_HAL_H_

#include "mtk_vcodec_util.h"

#include "vdec_h264_decode.h"
#include "vdec_h264_header.h"
#include "vdec_h264_vpu.h"

bool h264_hal_dec_pic_complete(struct dec_prm *prm);
int h264_hal_get_err_msg(struct dec_prm *prm);
void h264_hal_get_ycbcr_crc(struct dec_prm *prm);
void vdec_r_misc(struct reg *base, unsigned int addr, unsigned int *out);
void h264_hal_set_prl_reg(struct vpu_fi *fi, struct p_ref_prm *ref_p);
void h264_hal_set_poc(struct vpu_fi *fi, struct poc_prm *poc_data);
void h264_hal_set_brl_reg(struct vpu_fi *fi, struct b_ref_prm *ref_b);
void h264_hal_set_sps_avld(struct vpu_fi *fi, struct sps_data *sps);
void h264_hal_set_pps_avld(struct vpu_fi *fi, bool usr_sm_present_flag,
			   bool *usr_sl_present_flag, struct pps_data *pps);
void h264_hal_set_shdr_avld1(struct vpu_fi *fi, struct slice_header *hdr);
void h264_hal_dec_start(struct vpu_fi *fi, struct dec_prm *prm);
void h264_hal_get_mbxy(struct dec_prm *prm, unsigned int *mbx,
		       unsigned int *mby);
void h264_hal_post_decode(struct dec_prm *prm);
void h264_hal_init_vdec(struct dec_prm *prm);
unsigned int h264_hal_read_hw_counter(struct dec_prm *prm);

#endif /* MTK_VDEC_DRV_H264_HAL_H */
