/*
 * Rockchip driver for CIF ISP 1.0
 * (Based on Intel driver for sofiaxxx)
 *
 * Copyright (C) 2015 Intel Mobile Communications GmbH
 * Copyright (C) 2017 Fuzhou Rockchip Electronics Co., Ltd.
 *
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/types.h>
#include <linux/videodev2.h>
#include <linux/wait.h>
#include <linux/workqueue.h>
#include <media/v4l2-device.h>
#include <media/v4l2-ioctl.h>
#include <media/videobuf2-core.h>
#include <media/videobuf2-vmalloc.h>	/* for ISP statistics */
#include "regs.h"
#include "rkisp1.h"
#include "isp_params.h"

void rkisp1_configure_isp(struct rkisp1_isp_params_vdev *params_vdev,
			  struct rkisp1_fmt *in_fmt,
			  enum v4l2_quantization quantization)
{

}

void rkisp1_disable_isp(struct rkisp1_isp_params_vdev *params_vdev)
{

}

#if 0
#define _GET_ 0
#define _SET_ 1
/*
 * Empirical rough (relative) times it takes to perform
 * given function.
 */
#define CIFISP_MODULE_DPCC_PROC_TIME     3
#define CIFISP_MODULE_BLS_PROC_TIME      10
#define CIFISP_MODULE_LSC_PROC_TIME      1747
#define CIFISP_MODULE_FLT_PROC_TIME      15
#define CIFISP_MODULE_BDM_PROC_TIME      1
#define CIFISP_MODULE_SDG_PROC_TIME      53
#define CIFISP_MODULE_GOC_PROC_TIME      1000
#define CIFISP_MODULE_CTK_PROC_TIME      772
#define CIFISP_MODULE_AWB_PROC_TIME      8
#define CIFISP_MODULE_HST_PROC_TIME      5
#define CIFISP_MODULE_AEC_PROC_TIME      5
#define CIFISP_MODULE_AWB_GAIN_PROC_TIME 2
#define CIFISP_MODULE_CPROC_PROC_TIME    5
#define CIFISP_MODULE_AFC_PROC_TIME      8
#define CIFISP_MODULE_IE_PROC_TIME       5
#define CIFISP_MODULE_DPF_TIME           5
#define CIFISP_MODULE_DPF_STRENGTH_TIME  2
#define CIFISP_MODULE_CSM_PROC_TIME      8
/* For Debugging only!!! */
#define CIFISP_MODULE_DEFAULT_VBLANKING_TIME 2000
#define cifisp_iowrite32(d, a)	iowrite32((u32)(d), isp_dev->base_addr + (a))
#define cifisp_ioread32(a)		ioread32(isp_dev->base_addr + (a))
#define cifisp_iowrite32OR(d, a) \
	iowrite32((ioread32(isp_dev->base_addr + (a)) | (u32)(d)), \
		(isp_dev->base_addr + (a)));
#define cifisp_iowrite32AND(d, a) \
	iowrite32((ioread32(isp_dev->base_addr + (a)) & (u32)(d)), \
		(isp_dev->base_addr + (a)));

#ifdef LOG_ISR_EXE_TIME
static unsigned int g_longest_isr_time;
#endif

#define CIFISP_MEAS_MODULES (CIFISP_MODULE_AWB | CIFISP_MODULE_AEC | \
			     CIFISP_MODULE_AFC | CIFISP_MODULE_HST)

static int cifisp_module_enabled(struct cif_isp10_isp_dev *isp_dev,
				 unsigned int module)
{
	if (module & CIFISP_MEAS_MODULES)
		return ! !(isp_dev->meas_cfgs.curr->module_ens & module);
	else
		return ! !(isp_dev->other_cfgs.curr->module_ens & module);
}

static void cifisp_enable_module(struct cif_isp10_isp_dev *isp_dev,
				 unsigned int module, int enable)
{
	unsigned int *updates, *new_ens;
	unsigned long lock_flags = 0;

	spin_lock_irqsave(&isp_dev->config_lock, lock_flags);

	if (cifisp_module_enabled(isp_dev, module) == enable)
		goto out;

	if (module & CIFISP_MEAS_MODULES) {
		new_ens = &isp_dev->meas_cfgs.last_or_new->module_ens;
		updates = &isp_dev->meas_cfgs.module_updates;
	} else {
		new_ens = &isp_dev->other_cfgs.last_or_new->module_ens;
		updates = &isp_dev->other_cfgs.module_updates;
	}

	if (enable)
		*new_ens |= module;
	else
		*new_ens &= ~module;
	*updates |= module;
out:
	spin_unlock_irqrestore(&isp_dev->config_lock, lock_flags);
}

/* ISP BP interface function */
static int cifisp_dpcc_param(struct cif_isp10_isp_dev *isp_dev,
			     bool flag, struct cifisp_dpcc_config *arg)
{
	unsigned long lock_flags = 0;
	unsigned int i;
	struct cifisp_dpcc_methods_config *method;
	int retval = 0;

	if (!arg) {
		CIFISP_DPRINT(CIFISP_ERROR, "arg is NULL: %s\n", __func__);

		return -EINVAL;
	}

	spin_lock_irqsave(&isp_dev->config_lock, lock_flags);

	if (flag == _GET_) {
		memcpy(arg,
		       &isp_dev->other_cfgs.curr->dpcc_config, sizeof(*arg));
		goto end;
	}

	if (memcmp(arg,
		   &isp_dev->other_cfgs.curr->dpcc_config, sizeof(*arg)) == 0) {
		CIFISP_DPRINT(CIFISP_DEBUG,
			      "same param in function: %s\n", __func__);
		goto end;
	}

	if (arg->mode > CIFISP_DPCC_MODE_MAX ||
	    arg->output_mode > CIFISP_DPCC_OUTPUTMODE_MAX ||
	    arg->set_use > CIFISP_DPCC_SETUSE_MAX ||
	    arg->ro_limits & CIFISP_DPCC_RO_LIMIT_RESERVED ||
	    arg->rnd_offs & CIFISP_DPCC_RND_OFFS_RESERVED) {
		CIFISP_DPRINT(CIFISP_ERROR,
			      "incompatible param in function: %s\n", __func__);
		retval = -EINVAL;
		goto end;
	}

	method = &arg->methods[i];
	for (i = 0; i < CIFISP_DPCC_METHODS_MAX; i++) {
		if ((method->method &
		     CIFISP_DPCC_METHODS_SET_RESERVED) ||
		    (method->line_thresh &
		     CIFISP_DPCC_LINE_THRESH_RESERVED) ||
		    (method->line_mad_fac &
		     CIFISP_DPCC_LINE_MAD_FAC_RESERVED) ||
		    (method->pg_fac &
		     CIFISP_DPCC_PG_FAC_RESERVED) ||
		    (method->rnd_thresh &
		     CIFISP_DPCC_RND_THRESH_RESERVED) ||
		    (method->rg_fac & CIFISP_DPCC_RG_FAC_RESERVED)) {
			CIFISP_DPRINT(CIFISP_ERROR,
				      "incompatible param in function: %s\n",
				      __func__);
			retval = -EINVAL;
			goto end;
		}
		method++;
	}

	memcpy(&isp_dev->other_cfgs.last_or_new->dpcc_config,
	       arg, sizeof(struct cifisp_dpcc_config));
	isp_dev->other_cfgs.module_updates |= CIFISP_MODULE_DPCC;
end:
	spin_unlock_irqrestore(&isp_dev->config_lock, lock_flags);

	return retval;
}

/* ISP black level subtraction interface function */
static int cifisp_bls_param(struct cif_isp10_isp_dev *isp_dev,
			    bool flag, struct cifisp_bls_config *arg)
{
	unsigned long lock_flags = 0;
	int retval = 0;

	if (!arg)
		return -EINVAL;

	spin_lock_irqsave(&isp_dev->config_lock, lock_flags);

	if (flag == _GET_) {
		memcpy(arg,
		       &isp_dev->other_cfgs.curr->bls_config, sizeof(*arg));
		goto end;
	}

	if (memcmp(arg,
		   &isp_dev->other_cfgs.curr->bls_config, sizeof(*arg)) == 0) {
		CIFISP_DPRINT(CIFISP_DEBUG,
			      "same param in function: %s\n", __func__);
		goto end;
	}

	if (arg->bls_window1.h_offs > CIFISP_BLS_START_H_MAX ||
	    arg->bls_window1.h_size > CIFISP_BLS_STOP_H_MAX ||
	    arg->bls_window1.v_offs > CIFISP_BLS_START_V_MAX ||
	    arg->bls_window1.v_size > CIFISP_BLS_STOP_V_MAX ||
	    arg->bls_window2.h_offs > CIFISP_BLS_START_H_MAX ||
	    arg->bls_window2.h_size > CIFISP_BLS_STOP_H_MAX ||
	    arg->bls_window2.v_offs > CIFISP_BLS_START_V_MAX ||
	    arg->bls_window2.v_size > CIFISP_BLS_STOP_V_MAX ||
	    arg->bls_samples > CIFISP_BLS_SAMPLES_MAX ||
	    arg->fixed_val.r > CIFISP_BLS_FIX_SUB_MAX ||
	    arg->fixed_val.gr > CIFISP_BLS_FIX_SUB_MAX ||
	    arg->fixed_val.gb > CIFISP_BLS_FIX_SUB_MAX ||
	    arg->fixed_val.b > CIFISP_BLS_FIX_SUB_MAX ||
	    arg->fixed_val.r < (s16) CIFISP_BLS_FIX_SUB_MIN ||
	    arg->fixed_val.gr < (s16) CIFISP_BLS_FIX_SUB_MIN ||
	    arg->fixed_val.gb < (s16) CIFISP_BLS_FIX_SUB_MIN ||
	    arg->fixed_val.b < (s16) CIFISP_BLS_FIX_SUB_MIN) {
		CIFISP_DPRINT(CIFISP_ERROR,
			      "incompatible param in function: %s\n", __func__);
		retval = -EINVAL;
		goto end;
	}

	memcpy(&isp_dev->other_cfgs.last_or_new->bls_config,
	       arg, sizeof(struct cifisp_bls_config));
	isp_dev->other_cfgs.module_updates |= CIFISP_MODULE_BLS;
end:
	spin_unlock_irqrestore(&isp_dev->config_lock, lock_flags);

	return retval;
}

/* ISP LS correction interface function */
static int cifisp_lsc_param(struct cif_isp10_isp_dev *isp_dev,
			    bool flag, struct cifisp_lsc_config *arg)
{
	int i;
	unsigned long lock_flags = 0;
	int retval = 0;

	if (!arg)
		return -EINVAL;

	spin_lock_irqsave(&isp_dev->config_lock, lock_flags);

	if (flag == _GET_) {
		memcpy(arg,
		       &isp_dev->other_cfgs.curr->lsc_config, sizeof(*arg));
		goto end;
	}

	if (memcmp(arg,
		   &isp_dev->other_cfgs.curr->lsc_config, sizeof(*arg)) == 0) {
		CIFISP_DPRINT(CIFISP_DEBUG,
			      "same param in function: %s\n", __func__);
		goto end;
	}

	for (i = 0; i < CIFISP_LSC_SIZE_TBL_SIZE; i++) {
		if ((*(arg->x_size_tbl + i) & CIFISP_LSC_SECT_SIZE_RESERVED) ||
		    (*(arg->y_size_tbl + i) & CIFISP_LSC_SECT_SIZE_RESERVED)) {
			CIFISP_DPRINT(CIFISP_ERROR,
				      "incompatible sect size x 0x%x y 0x%x in function: %s\n",
				      *(arg->x_size_tbl + i),
				      *(arg->y_size_tbl + i), __func__);
			retval = -EINVAL;
			goto end;
		}
	}

	for (i = 0; i < CIFISP_LSC_GRAD_TBL_SIZE; i++) {
		if ((*(arg->x_grad_tbl + i) & CIFISP_LSC_GRAD_RESERVED) ||
		    (*(arg->y_grad_tbl + i) & CIFISP_LSC_GRAD_RESERVED)) {
			CIFISP_DPRINT(CIFISP_ERROR,
				      "incompatible grad x 0x%x y 0x%xin function: %s\n",
				      *(arg->x_grad_tbl + i),
				      *(arg->y_grad_tbl + i), __func__);
			retval = -EINVAL;
			goto end;
		}
	}

	for (i = 0; i < CIFISP_LSC_DATA_TBL_SIZE; i++) {
		if ((*(arg->r_data_tbl + i) &
		     CIFISP_LSC_SAMPLE_RESERVED) ||
		    (*(arg->gr_data_tbl + i) &
		     CIFISP_LSC_SAMPLE_RESERVED) ||
		    (*(arg->gb_data_tbl + i) &
		     CIFISP_LSC_SAMPLE_RESERVED) ||
		    (*(arg->b_data_tbl + i) & CIFISP_LSC_SAMPLE_RESERVED)) {
			CIFISP_DPRINT(CIFISP_ERROR,
				      "incompatible sample r 0x%x gr 0x%x gb 0x%x b 0x%x in function: %s\n",
				      *(arg->r_data_tbl + i),
				      *(arg->gr_data_tbl + i),
				      *(arg->gb_data_tbl + i),
				      *(arg->b_data_tbl + i), __func__);
			retval = -EINVAL;
			goto end;
		}
	}

	memcpy(&isp_dev->other_cfgs.last_or_new->lsc_config,
	       arg, sizeof(struct cifisp_lsc_config));
	isp_dev->other_cfgs.module_updates |= CIFISP_MODULE_LSC;
end:
	spin_unlock_irqrestore(&isp_dev->config_lock, lock_flags);

	return retval;
}

/* ISP Filtering function */
static int cifisp_flt_param(struct cif_isp10_isp_dev *isp_dev,
			    bool flag, struct cifisp_flt_config *arg)
{
	unsigned long lock_flags = 0;
	int retval = 0;

	if (!arg)
		return -EINVAL;

	spin_lock_irqsave(&isp_dev->config_lock, lock_flags);

	if (flag == _GET_) {
		memcpy(arg,
		       &isp_dev->other_cfgs.curr->flt_config, sizeof(*arg));
		goto end;
	}

	if (memcmp(arg,
		   &isp_dev->other_cfgs.curr->flt_config, sizeof(*arg)) == 0) {
		CIFISP_DPRINT(CIFISP_DEBUG,
			      "same param in function: %s\n", __func__);
		goto end;
	}

	/* Parameter check */
	if (arg->mode > CIFISP_FLT_MODE_MAX ||
	    arg->grn_stage1 > CIFISP_FLT_GREEN_STAGE1_MAX ||
	    arg->chr_v_mode > CIFISP_FLT_CHROMA_MODE_MAX ||
	    arg->chr_h_mode > CIFISP_FLT_CHROMA_MODE_MAX ||
	    arg->thresh_sh0 & CIFISP_FLT_THREAD_RESERVED ||
	    arg->thresh_sh1 & CIFISP_FLT_THREAD_RESERVED ||
	    arg->thresh_bl0 & CIFISP_FLT_THREAD_RESERVED ||
	    arg->thresh_bl1 & CIFISP_FLT_THREAD_RESERVED ||
	    arg->fac_bl0 & CIFISP_FLT_FAC_RESERVED ||
	    arg->fac_bl1 & CIFISP_FLT_FAC_RESERVED ||
	    arg->fac_sh0 & CIFISP_FLT_FAC_RESERVED ||
	    arg->fac_sh1 & CIFISP_FLT_FAC_RESERVED ||
	    arg->fac_mid & CIFISP_FLT_FAC_RESERVED ||
	    arg->lum_weight & CIFISP_FLT_LUM_WEIGHT_RESERVED) {
		CIFISP_DPRINT(CIFISP_ERROR,
			      "incompatible param in function: %s\n", __func__);
		retval = -EINVAL;
		goto end;
	}

	memcpy(&isp_dev->other_cfgs.last_or_new->flt_config,
	       arg, sizeof(struct cifisp_flt_config));
	isp_dev->other_cfgs.module_updates |= CIFISP_MODULE_FLT;
end:
	spin_unlock_irqrestore(&isp_dev->config_lock, lock_flags);

	return retval;
}

/* ISP demosaic interface function */
static int cifisp_bdm_param(struct cif_isp10_isp_dev *isp_dev,
			    bool flag, struct cifisp_bdm_config *arg)
{
	unsigned long lock_flags = 0;
	int retval = 0;

	if (!arg)
		return -EINVAL;

	spin_lock_irqsave(&isp_dev->config_lock, lock_flags);

	if (flag == _GET_) {
		memcpy(arg,
		       &isp_dev->other_cfgs.curr->bdm_config, sizeof(*arg));
		goto end;
	}

	if (memcmp(arg,
		   &isp_dev->other_cfgs.curr->bdm_config, sizeof(*arg)) == 0) {
		CIFISP_DPRINT(CIFISP_DEBUG,
			      "same param in function: %s\n", __func__);
		goto end;
	}

	memcpy(&isp_dev->other_cfgs.last_or_new->bdm_config,
	       arg, sizeof(struct cifisp_bdm_config));
	isp_dev->other_cfgs.module_updates |= CIFISP_MODULE_BDM;
end:
	spin_unlock_irqrestore(&isp_dev->config_lock, lock_flags);

	return retval;
}

/* ISP GAMMA correction interface function */
static int cifisp_sdg_param(struct cif_isp10_isp_dev *isp_dev,
			    bool flag, struct cifisp_sdg_config *arg)
{
	unsigned long lock_flags = 0;
	unsigned int i;
	int retval = 0;

	if (!arg)
		return -EINVAL;

	spin_lock_irqsave(&isp_dev->config_lock, lock_flags);

	if (flag == _GET_) {
		memcpy(arg,
		       &isp_dev->other_cfgs.curr->sdg_config, sizeof(*arg));
		goto end;
	}

	if (memcmp(arg,
		   &isp_dev->other_cfgs.curr->sdg_config, sizeof(*arg)) == 0) {
		CIFISP_DPRINT(CIFISP_DEBUG,
			      "same param in function: %s\n", __func__);
		goto end;
	}

	if (arg->xa_pnts.gamma_dx0 & CIFISP_DEGAMMA_X_RESERVED ||
	    arg->xa_pnts.gamma_dx1 & CIFISP_DEGAMMA_X_RESERVED) {
		CIFISP_DPRINT(CIFISP_ERROR,
			      "incompatible param in function: %s\n", __func__);
		retval = -EINVAL;
		goto end;
	}

	for (i = 0; i < CIFISP_DEGAMMA_CURVE_SIZE; i++) {
		if ((arg->curve_b.gamma_y[i] & CIFISP_DEGAMMA_Y_RESERVED) ||
		    (arg->curve_r.gamma_y[i] & CIFISP_DEGAMMA_Y_RESERVED) ||
		    (arg->curve_g.gamma_y[i] & CIFISP_DEGAMMA_Y_RESERVED)) {
			CIFISP_DPRINT(CIFISP_ERROR,
				      "incompatible param in function: %s\n",
				      __func__);
			retval = -EINVAL;
			goto end;
		}
	}

	memcpy(&isp_dev->other_cfgs.last_or_new->sdg_config,
	       arg, sizeof(struct cifisp_sdg_config));
	isp_dev->other_cfgs.module_updates |= CIFISP_MODULE_SDG;
end:
	spin_unlock_irqrestore(&isp_dev->config_lock, lock_flags);

	return retval;
}

/* ISP GAMMA correction interface function */
static int cifisp_goc_param(struct cif_isp10_isp_dev *isp_dev,
			    bool flag, struct cifisp_goc_config *arg)
{
	unsigned long lock_flags = 0;
	int retval = 0;

	if (!arg)
		return -EINVAL;

	spin_lock_irqsave(&isp_dev->config_lock, lock_flags);

	if (flag == _GET_) {
		memcpy(arg,
		       &isp_dev->other_cfgs.curr->goc_config, sizeof(*arg));
		goto end;
	}

	if (memcmp(arg,
		   &isp_dev->other_cfgs.curr->goc_config, sizeof(*arg)) == 0) {
		CIFISP_DPRINT(CIFISP_DEBUG,
			      "same param in function: %s\n", __func__);
		goto end;
	}

	if (arg->mode > CIFISP_GOC_MODE_MAX) {
		CIFISP_DPRINT(CIFISP_ERROR,
			      "incompatible param 0x%x in  function: %s\n",
			      arg->mode, __func__);
		retval = -EINVAL;
		goto end;
	}

	memcpy(&isp_dev->other_cfgs.last_or_new->goc_config,
	       arg, sizeof(struct cifisp_goc_config));
	isp_dev->other_cfgs.module_updates |= CIFISP_MODULE_GOC;
end:
	spin_unlock_irqrestore(&isp_dev->config_lock, lock_flags);

	return retval;
}

/* ISP Cross Talk */
static int cifisp_ctk_param(struct cif_isp10_isp_dev *isp_dev,
			    bool flag, struct cifisp_ctk_config *arg)
{
	unsigned long lock_flags = 0;
	int retval = 0;

	if (!arg)
		return -EINVAL;

	spin_lock_irqsave(&isp_dev->config_lock, lock_flags);

	if (flag == _GET_) {
		memcpy(arg,
		       &isp_dev->other_cfgs.curr->ctk_config, sizeof(*arg));
		goto end;
	}

	if (memcmp(arg,
		   &isp_dev->other_cfgs.curr->ctk_config, sizeof(*arg)) == 0) {
		CIFISP_DPRINT(CIFISP_DEBUG,
			      "same param in function: %s\n", __func__);
		goto end;
	}

	/* Perform parameter check */
	if (arg->coeff0 & CIFISP_CTK_COEFF_RESERVED ||
	    arg->coeff1 & CIFISP_CTK_COEFF_RESERVED ||
	    arg->coeff2 & CIFISP_CTK_COEFF_RESERVED ||
	    arg->coeff3 & CIFISP_CTK_COEFF_RESERVED ||
	    arg->coeff4 & CIFISP_CTK_COEFF_RESERVED ||
	    arg->coeff5 & CIFISP_CTK_COEFF_RESERVED ||
	    arg->coeff6 & CIFISP_CTK_COEFF_RESERVED ||
	    arg->coeff7 & CIFISP_CTK_COEFF_RESERVED ||
	    arg->coeff8 & CIFISP_CTK_COEFF_RESERVED ||
	    arg->ct_offset_r & CIFISP_XTALK_OFFSET_RESERVED ||
	    arg->ct_offset_g & CIFISP_XTALK_OFFSET_RESERVED ||
	    arg->ct_offset_b & CIFISP_XTALK_OFFSET_RESERVED) {
		CIFISP_DPRINT(CIFISP_ERROR,
			      "incompatible param in function: %s\n", __func__);
		retval = -EINVAL;
		goto end;
	}

	memcpy(&isp_dev->other_cfgs.last_or_new->ctk_config,
	       arg, sizeof(struct cifisp_ctk_config));
	isp_dev->other_cfgs.module_updates |= CIFISP_MODULE_CTK;
end:
	spin_unlock_irqrestore(&isp_dev->config_lock, lock_flags);

	return retval;
}

/* ISP White Balance Mode */
static int cifisp_awb_meas_param(struct cif_isp10_isp_dev *isp_dev,
				 bool flag, struct cifisp_awb_meas_config *arg)
{
	unsigned long lock_flags = 0;
	int retval = 0;

	if (!arg)
		return -EINVAL;

	spin_lock_irqsave(&isp_dev->config_lock, lock_flags);

	if (flag == _GET_) {
		memcpy(arg,
		       &isp_dev->meas_cfgs.curr->awb_meas_config, sizeof(*arg));
		goto end;
	}

	if (memcmp(arg,
		   &isp_dev->meas_cfgs.curr->awb_meas_config,
		   sizeof(*arg)) == 0) {
		CIFISP_DPRINT(CIFISP_DEBUG,
			      "same param in function: %s\n", __func__);
		goto end;
	}

	if (arg->awb_mode > CIFISP_AWB_MODE_YCBCR ||
	    arg->awb_wnd.h_offs > CIFISP_AWB_WINDOW_OFFSET_MAX ||
	    arg->awb_wnd.v_offs > CIFISP_AWB_WINDOW_OFFSET_MAX ||
	    arg->awb_wnd.h_size > CIFISP_AWB_WINDOW_MAX_SIZE ||
	    arg->awb_wnd.v_size > CIFISP_AWB_WINDOW_MAX_SIZE ||
	    arg->frames > CIFISP_AWB_MAX_FRAMES) {
		CIFISP_DPRINT(CIFISP_ERROR,
			      "incompatible param in function: %s\n", __func__);
		retval = -EINVAL;
		goto end;
	}

	memcpy(&isp_dev->meas_cfgs.last_or_new->awb_meas_config,
	       arg, sizeof(struct cifisp_awb_meas_config));
	isp_dev->meas_cfgs.module_updates |= CIFISP_MODULE_AWB;
end:
	spin_unlock_irqrestore(&isp_dev->config_lock, lock_flags);

	return retval;
}

static int cifisp_awb_gain_param(struct cif_isp10_isp_dev *isp_dev,
				 bool flag, struct cifisp_awb_gain_config *arg)
{
	unsigned long lock_flags = 0;
	int retval = 0;

	if (!arg)
		return -EINVAL;

	spin_lock_irqsave(&isp_dev->config_lock, lock_flags);

	if (flag == _GET_) {
		memcpy(arg,
		       &isp_dev->other_cfgs.curr->awb_gain_config,
		       sizeof(*arg));
		goto end;
	}

	if (memcmp(arg,
		   &isp_dev->other_cfgs.curr->awb_gain_config,
		   sizeof(*arg)) == 0) {
		CIFISP_DPRINT(CIFISP_DEBUG,
			      "same param in function: %s\n", __func__);
		goto end;
	}

	if (arg->gain_red > CIFISP_AWB_GAINS_MAX_VAL ||
	    arg->gain_green_r > CIFISP_AWB_GAINS_MAX_VAL ||
	    arg->gain_green_b > CIFISP_AWB_GAINS_MAX_VAL ||
	    arg->gain_blue > CIFISP_AWB_GAINS_MAX_VAL) {
		CIFISP_DPRINT(CIFISP_ERROR,
			      "incompatible param in function: %s\n", __func__);
		retval = -EINVAL;
		goto end;
	}

	memcpy(&isp_dev->other_cfgs.last_or_new->awb_gain_config,
	       arg, sizeof(struct cifisp_awb_gain_config));
	isp_dev->other_cfgs.module_updates |= CIFISP_MODULE_AWB_GAIN;
end:
	spin_unlock_irqrestore(&isp_dev->config_lock, lock_flags);

	return retval;
}

static int cifisp_aec_param(struct cif_isp10_isp_dev *isp_dev,
			    bool flag, struct cifisp_aec_config *arg)
{
	unsigned long lock_flags = 0;
	int retval = 0;

	if (!arg)
		return -EINVAL;

	spin_lock_irqsave(&isp_dev->config_lock, lock_flags);

	if (flag == _GET_) {
		memcpy(arg, &isp_dev->meas_cfgs.curr->aec_config, sizeof(*arg));
		goto end;
	}

	if (memcmp(arg,
		   &isp_dev->meas_cfgs.curr->aec_config, sizeof(*arg)) == 0) {
		CIFISP_DPRINT(CIFISP_DEBUG,
			      "same param in function: %s\n", __func__);
		goto end;
	}

	if (arg->meas_window.h_offs > CIFISP_EXP_MAX_HOFFS ||
	    arg->meas_window.h_size > CIFISP_EXP_MAX_HSIZE ||
	    arg->meas_window.h_size < CIFISP_EXP_MIN_HSIZE ||
	    arg->meas_window.v_offs > CIFISP_EXP_MAX_VOFFS ||
	    arg->meas_window.v_size > CIFISP_EXP_MAX_VSIZE ||
	    arg->meas_window.v_size < CIFISP_EXP_MIN_VSIZE ||
	    arg->mode > CIFISP_EXP_MEASURING_MODE_1) {
		CIFISP_DPRINT(CIFISP_ERROR,
			      "incompatible param in function: %s\n", __func__);
		retval = -EINVAL;
		goto end;
	}

	memcpy(&isp_dev->meas_cfgs.last_or_new->aec_config,
	       arg, sizeof(struct cifisp_aec_config));
	isp_dev->meas_cfgs.module_updates |= CIFISP_MODULE_AEC;
end:
	spin_unlock_irqrestore(&isp_dev->config_lock, lock_flags);

	return retval;
}

static int cifisp_cproc_param(struct cif_isp10_isp_dev *isp_dev,
			      bool flag, struct cifisp_cproc_config *arg)
{
	unsigned long lock_flags = 0;
	int retval = 0;

	if (!arg)
		return -EINVAL;

	spin_lock_irqsave(&isp_dev->config_lock, lock_flags);

	if (flag == _GET_) {
		memcpy(arg,
		       &isp_dev->other_cfgs.curr->cproc_config, sizeof(*arg));
		goto end;
	}

	if (memcmp(arg,
		   &isp_dev->other_cfgs.curr->cproc_config,
		   sizeof(*arg)) == 0) {
		CIFISP_DPRINT(CIFISP_DEBUG,
			      "same param in function: %s\n", __func__);
		goto end;
	}

	if (arg->c_out_range & CIFISP_CPROC_CTRL_RESERVED ||
	    arg->y_out_range & CIFISP_CPROC_CTRL_RESERVED ||
	    arg->y_in_range & CIFISP_CPROC_CTRL_RESERVED ||
	    arg->contrast & CIFISP_CPROC_CONTRAST_RESERVED ||
	    arg->brightness & CIFISP_CPROC_BRIGHTNESS_RESERVED ||
	    arg->sat & CIFISP_CPROC_SATURATION_RESERVED ||
	    arg->hue & CIFISP_CPROC_HUE_RESERVED) {
		CIFISP_DPRINT(CIFISP_ERROR,
			      "incompatible param in function: %s\n", __func__);
		retval = -EINVAL;
		goto end;
	}

	memcpy(&isp_dev->other_cfgs.last_or_new->cproc_config,
	       arg, sizeof(struct cifisp_cproc_config));
	isp_dev->other_cfgs.module_updates |= CIFISP_MODULE_CPROC;
end:
	spin_unlock_irqrestore(&isp_dev->config_lock, lock_flags);

	return retval;
}

static int cifisp_hst_param(struct cif_isp10_isp_dev *isp_dev,
			    bool flag, struct cifisp_hst_config *arg)
{
	unsigned long lock_flags = 0;
	unsigned int i;
	int retval = 0;

	if (!arg)
		return -EINVAL;

	spin_lock_irqsave(&isp_dev->config_lock, lock_flags);

	if (flag == _GET_) {
		memcpy(arg, &isp_dev->meas_cfgs.curr->hst_config, sizeof(*arg));
		goto end;
	}

	if (memcmp(arg,
		   &isp_dev->meas_cfgs.curr->hst_config, sizeof(*arg)) == 0) {
		CIFISP_DPRINT(CIFISP_DEBUG,
			      "same param in function: %s\n", __func__);
		goto end;
	}

	if (arg->mode > CIFISP_HISTOGRAM_MODE_Y_HISTOGRAM ||
	    arg->histogram_predivider > CIFISP_MAX_HIST_PREDIVIDER ||
	    arg->meas_window.v_offs & CIFISP_HIST_WINDOW_OFFSET_RESERVED ||
	    arg->meas_window.h_offs & CIFISP_HIST_WINDOW_OFFSET_RESERVED ||
	    (arg->meas_window.v_size / (CIFISP_HIST_ROW_NUM - 1)) &
	    CIFISP_HIST_WINDOW_SIZE_RESERVED ||
	    (arg->meas_window.h_size / (CIFISP_HIST_COLUMN_NUM - 1)) &
	    CIFISP_HIST_WINDOW_SIZE_RESERVED) {
		CIFISP_DPRINT(CIFISP_ERROR,
			      "incompatible param in function: %s line: %d\n",
			      __func__, __LINE__);
		retval = -EINVAL;
		goto end;
	}

	for (i = 0; i < CIFISP_HISTOGRAM_WEIGHT_GRIDS_SIZE; i++) {
		if (arg->hist_weight[i] & CIFISP_HIST_WEIGHT_RESERVED) {
			CIFISP_DPRINT(CIFISP_ERROR,
				      "incompatible param in function: %s line: %d\n",
				      __func__, __LINE__);
			retval = -EINVAL;
			goto end;
		}
	}

	memcpy(&isp_dev->meas_cfgs.last_or_new->hst_config,
	       arg, sizeof(struct cifisp_hst_config));
	isp_dev->meas_cfgs.module_updates |= CIFISP_MODULE_HST;
end:
	spin_unlock_irqrestore(&isp_dev->config_lock, lock_flags);

	return retval;
}

static int cifisp_afc_param(struct cif_isp10_isp_dev *isp_dev,
			    bool flag, struct cifisp_afc_config *arg)
{
	unsigned long lock_flags = 0;
	int i;
	int retval = 0;

	if (!arg)
		return -EINVAL;

	spin_lock_irqsave(&isp_dev->config_lock, lock_flags);

	if (flag == _GET_) {
		memcpy(arg, &isp_dev->meas_cfgs.curr->afc_config, sizeof(*arg));
		goto end;
	}

	if (memcmp(arg,
		   &isp_dev->meas_cfgs.curr->afc_config, sizeof(*arg)) == 0) {
		CIFISP_DPRINT(CIFISP_DEBUG,
			      "same param in function: %s\n", __func__);
		goto end;
	}

	if (arg->num_afm_win > CIFISP_AFM_MAX_WINDOWS ||
	    arg->thres & CIFISP_AFC_THRES_RESERVED ||
	    arg->var_shift & CIFISP_AFC_VAR_SHIFT_RESERVED) {
		CIFISP_DPRINT(CIFISP_ERROR,
			      "incompatible param in function: %s\n", __func__);
		retval = -EINVAL;
		goto end;
	}

	for (i = 0; i < arg->num_afm_win; i++) {
		if (arg->afm_win[i].h_offs & CIFISP_AFC_WINDOW_X_RESERVED ||
		    arg->afm_win[i].h_offs < CIFISP_AFC_WINDOW_X_MIN ||
		    arg->afm_win[i].v_offs & CIFISP_AFC_WINDOW_Y_RESERVED ||
		    arg->afm_win[i].v_offs < CIFISP_AFC_WINDOW_Y_MIN ||
		    arg->afm_win[i].h_size & CIFISP_AFC_WINDOW_X_RESERVED ||
		    arg->afm_win[i].v_size & CIFISP_AFC_WINDOW_Y_RESERVED) {
			CIFISP_DPRINT(CIFISP_ERROR,
				      "incompatible param in function: %s\n",
				      __func__);
			retval = -EINVAL;
			goto end;
		}
	}

	memcpy(&isp_dev->meas_cfgs.last_or_new->afc_config,
	       arg, sizeof(struct cifisp_afc_config));
	isp_dev->meas_cfgs.module_updates |= CIFISP_MODULE_AFC;
end:
	spin_unlock_irqrestore(&isp_dev->config_lock, lock_flags);

	return retval;
}

static int cifisp_ie_param(struct cif_isp10_isp_dev *isp_dev,
			   bool flag, struct cifisp_ie_config *arg)
{
	unsigned long lock_flags = 0;
	int retval = 0;

	if (!arg)
		return -EINVAL;

	spin_lock_irqsave(&isp_dev->config_lock, lock_flags);

	if (flag == _GET_) {
		memcpy(arg, &isp_dev->other_cfgs.curr->ie_config, sizeof(*arg));
		goto end;
	}

	if (memcmp(arg,
		   &isp_dev->other_cfgs.curr->ie_config, sizeof(*arg)) == 0) {
		CIFISP_DPRINT(CIFISP_DEBUG,
			      "same param in function: %s\n", __func__);
		goto end;
	}

	if (arg->effect != V4L2_COLORFX_NONE &&
	    arg->effect != V4L2_COLORFX_BW &&
	    arg->effect != V4L2_COLORFX_SEPIA &&
	    arg->effect != V4L2_COLORFX_NEGATIVE &&
	    arg->effect != V4L2_COLORFX_EMBOSS &&
	    arg->effect != V4L2_COLORFX_SKETCH &&
	    arg->effect != V4L2_COLORFX_AQUA &&
	    arg->effect != V4L2_COLORFX_SET_CBCR) {
		CIFISP_DPRINT(CIFISP_ERROR,
			      "incompatible param in function: %s\n", __func__);
		retval = -EINVAL;
		goto end;
	}

	memcpy(&isp_dev->other_cfgs.last_or_new->ie_config,
	       arg, sizeof(struct cifisp_ie_config));
	isp_dev->other_cfgs.module_updates |= CIFISP_MODULE_IE;
end:
	spin_unlock_irqrestore(&isp_dev->config_lock, lock_flags);

	return retval;
}

/* ISP De-noise Pre-Filter(DPF) function */
static int cifisp_dpf_param(struct cif_isp10_isp_dev *isp_dev,
			    bool flag, struct cifisp_dpf_config *arg)
{
	unsigned long lock_flags = 0;
	unsigned int i;
	int retval = 0;

	if (!arg)
		return -EINVAL;

	spin_lock_irqsave(&isp_dev->config_lock, lock_flags);

	if (flag == _GET_) {
		memcpy(arg,
		       &isp_dev->other_cfgs.curr->dpf_config, sizeof(*arg));
		goto end;
	}

	if (memcmp(arg,
		   &isp_dev->other_cfgs.curr->dpf_config, sizeof(*arg)) == 0) {
		CIFISP_DPRINT(CIFISP_DEBUG,
			      "same param in function: %s\n", __func__);
		goto end;
	}

	/* Parameter check */
	if ((arg->gain.mode >= CIFISP_DPF_GAIN_USAGE_MAX) ||
	    (arg->gain.mode < CIFISP_DPF_GAIN_USAGE_DISABLED) ||
	    (arg->gain.nf_b_gain & CIFISP_DPF_NF_GAIN_RESERVED) ||
	    (arg->gain.nf_r_gain & CIFISP_DPF_NF_GAIN_RESERVED) ||
	    (arg->gain.nf_gr_gain & CIFISP_DPF_NF_GAIN_RESERVED) ||
	    (arg->gain.nf_gb_gain & CIFISP_DPF_NF_GAIN_RESERVED)) {
		CIFISP_DPRINT(CIFISP_ERROR,
			      "incompatible DPF GAIN param in function: %s\n",
			      __func__);
		retval = -EINVAL;
		goto end;
	}

	for (i = 0; i < CIFISP_DPF_MAX_SPATIAL_COEFFS; i++) {
		if ((arg->g_flt.spatial_coeff[i] >
		     CIFISP_DPF_SPATIAL_COEFF_MAX)) {
			CIFISP_DPRINT(CIFISP_ERROR,
				      "incompatible DPF G Spatial param in function: %s\n",
				      __func__);
			retval = -EINVAL;
			goto end;
		}

		if (arg->rb_flt.spatial_coeff[i] > CIFISP_DPF_SPATIAL_COEFF_MAX) {
			CIFISP_DPRINT(CIFISP_ERROR,
				      "incompatible DPF RB Spatial param in function: %s\n",
				      __func__);
			retval = -EINVAL;
			goto end;
		}
	}

	if ((arg->rb_flt.fltsize != CIFISP_DPF_RB_FILTERSIZE_9x9) &&
	    (arg->rb_flt.fltsize != CIFISP_DPF_RB_FILTERSIZE_13x9)) {
		CIFISP_DPRINT(CIFISP_ERROR,
			      "incompatible DPF RB filter size param in function: %s\n",
			      __func__);
		retval = -EINVAL;
		goto end;
	}

	for (i = 0; i < CIFISP_DPF_MAX_NLF_COEFFS; i++) {
		if (arg->nll.coeff[i] > CIFISP_DPF_NLL_COEFF_N_MAX) {
			CIFISP_DPRINT(CIFISP_ERROR,
				      "incompatible DPF NLL coeff param in function: %s\n",
				      __func__);
			retval = -EINVAL;
			goto end;
		}
	}

	if ((arg->nll.scale_mode != CIFISP_NLL_SCALE_LINEAR) &&
	    (arg->nll.scale_mode != CIFISP_NLL_SCALE_LOGARITHMIC)) {
		CIFISP_DPRINT(CIFISP_ERROR,
			      "incompatible DPF NLL scale mode param in function: %s\n",
			      __func__);
		retval = -EINVAL;
		goto end;
	}

	memcpy(&isp_dev->other_cfgs.last_or_new->dpf_config,
	       arg, sizeof(struct cifisp_dpf_config));
	isp_dev->other_cfgs.module_updates |= CIFISP_MODULE_DPF;
end:
	spin_unlock_irqrestore(&isp_dev->config_lock, lock_flags);

	return retval;
}

static int cifisp_dpf_strength_param(struct cif_isp10_isp_dev *isp_dev,
				     bool flag,
				     struct cifisp_dpf_strength_config *arg)
{
	unsigned long lock_flags = 0;
	int retval = 0;

	if (!arg)
		return -EINVAL;

	spin_lock_irqsave(&isp_dev->config_lock, lock_flags);

	if (flag == _GET_) {
		memcpy(arg,
		       &isp_dev->other_cfgs.curr->dpf_strength_config,
		       sizeof(*arg));
		goto end;
	}

	if (memcmp(arg,
		   &isp_dev->other_cfgs.curr->dpf_strength_config,
		   sizeof(*arg)) == 0) {
		CIFISP_DPRINT(CIFISP_DEBUG,
			      "same param in function: %s\n", __func__);
		goto end;
	}

	memcpy(&isp_dev->other_cfgs.last_or_new->dpf_strength_config,
	       arg, sizeof(struct cifisp_dpf_strength_config));
	isp_dev->other_cfgs.module_updates |= CIFISP_MODULE_DPF_STRENGTH;
end:
	spin_unlock_irqrestore(&isp_dev->config_lock, lock_flags);

	return retval;
}

/* DPCC */
static void cifisp_dpcc_config(const struct cif_isp10_isp_dev *isp_dev)
{
	const struct cifisp_dpcc_config *pconfig =
	    &isp_dev->other_cfgs.last_or_new->dpcc_config;
	unsigned int i;

	cifisp_iowrite32(pconfig->mode, CIF_ISP_DPCC_MODE);
	cifisp_iowrite32(pconfig->output_mode, CIF_ISP_DPCC_OUTPUT_MODE);
	cifisp_iowrite32(pconfig->set_use, CIF_ISP_DPCC_SET_USE);

	cifisp_iowrite32(pconfig->methods[0].method,
			 CIF_ISP_DPCC_METHODS_SET_1);
	cifisp_iowrite32(pconfig->methods[1].method,
			 CIF_ISP_DPCC_METHODS_SET_2);
	cifisp_iowrite32(pconfig->methods[2].method,
			 CIF_ISP_DPCC_METHODS_SET_3);
	for (i = 0; i < CIFISP_DPCC_METHODS_MAX; i++) {
		cifisp_iowrite32(pconfig->methods[i].line_thresh,
				 CIF_ISP_DPCC_LINE_THRESH_1 + 0x14 * i);
		cifisp_iowrite32(pconfig->methods[i].line_mad_fac,
				 CIF_ISP_DPCC_LINE_MAD_FAC_1 + 0x14 * i);
		cifisp_iowrite32(pconfig->methods[i].pg_fac,
				 CIF_ISP_DPCC_PG_FAC_1 + 0x14 * i);
		cifisp_iowrite32(pconfig->methods[i].rnd_thresh,
				 CIF_ISP_DPCC_RND_THRESH_1 + 0x14 * i);
		cifisp_iowrite32(pconfig->methods[i].rg_fac,
				 CIF_ISP_DPCC_RG_FAC_1 + 0x14 * i);
	}

	cifisp_iowrite32(pconfig->rnd_offs, CIF_ISP_DPCC_RND_OFFS);
	cifisp_iowrite32(pconfig->ro_limits, CIF_ISP_DPCC_RO_LIMITS);
}

static void cifisp_dpcc_en(const struct cif_isp10_isp_dev *isp_dev)
{
	cifisp_iowrite32OR(CIFISP_DPCC_ENA, CIF_ISP_DPCC_MODE);
}

static void cifisp_dpcc_end(const struct cif_isp10_isp_dev *isp_dev)
{
	cifisp_iowrite32(CIFISP_DPCC_DIS, CIF_ISP_DPCC_MODE);
}

/* Lens Shade Correction */

static void cifisp_lsc_end(const struct cif_isp10_isp_dev *isp_dev)
{
	cifisp_iowrite32(0, CIF_ISP_LSC_CTRL);
}

static bool cifisp_lsc_correct_matrix_config(struct cif_isp10_isp_dev *isp_dev)
{
	int i, n;
	unsigned int isp_lsc_status, sram_addr, isp_lsc_table_sel;
	unsigned int data;
	struct cifisp_lsc_config *pconfig =
	    &isp_dev->other_cfgs.last_or_new->lsc_config;

	isp_lsc_status = cifisp_ioread32(CIF_ISP_LSC_STATUS);
	sram_addr = (isp_lsc_status & 0x2U) ? 0U : 153U;	/* ( 17 * 18 ) >> 1 */

	cifisp_iowrite32(sram_addr, CIF_ISP_LSC_R_TABLE_ADDR);
	cifisp_iowrite32(sram_addr, CIF_ISP_LSC_GR_TABLE_ADDR);
	cifisp_iowrite32(sram_addr, CIF_ISP_LSC_GB_TABLE_ADDR);
	cifisp_iowrite32(sram_addr, CIF_ISP_LSC_B_TABLE_ADDR);

	/* program data tables (table size is 9 * 17 = 153) */
	for (n = 0; n < ((CIFISP_LSC_SECTORS_MAX + 1) *
			 (CIFISP_LSC_SECTORS_MAX + 1));
	     n += CIFISP_LSC_SECTORS_MAX + 1) {
		/*
		 * 17 sectors with 2 values in one DWORD = 9
		 * DWORDs (8 steps + 1 outside loop)
		 */
		for (i = 0; i < (CIFISP_LSC_SECTORS_MAX); i += 2) {
			data = CIFISP_LSC_TABLE_DATA(pconfig->r_data_tbl[n + i],
						     pconfig->r_data_tbl[n + i +
									 1]);
			cifisp_iowrite32(data, CIF_ISP_LSC_R_TABLE_DATA);

			data =
			    CIFISP_LSC_TABLE_DATA(pconfig->gr_data_tbl[n + i],
						  pconfig->gr_data_tbl[n + i +
								       1]);
			cifisp_iowrite32(data, CIF_ISP_LSC_GR_TABLE_DATA);

			data =
			    CIFISP_LSC_TABLE_DATA(pconfig->gb_data_tbl[n + i],
						  pconfig->gb_data_tbl[n + i +
								       1]);
			cifisp_iowrite32(data, CIF_ISP_LSC_GB_TABLE_DATA);

			data = CIFISP_LSC_TABLE_DATA(pconfig->b_data_tbl[n + i],
						     pconfig->b_data_tbl[n + i +
									 1]);
			cifisp_iowrite32(data, CIF_ISP_LSC_B_TABLE_DATA);
		}

		data =
		    CIFISP_LSC_TABLE_DATA(pconfig->r_data_tbl[n +
							      CIFISP_LSC_SECTORS_MAX],
					  /* isp_dev->lsc_config.r_data_tbl[n + i] */
					  0);
		cifisp_iowrite32(data, CIF_ISP_LSC_R_TABLE_DATA);

		data =
		    CIFISP_LSC_TABLE_DATA(pconfig->gr_data_tbl[n +
							       CIFISP_LSC_SECTORS_MAX],
					  /* isp_dev->lsc_config.gr_data_tbl[n + i] */
					  0);
		cifisp_iowrite32(data, CIF_ISP_LSC_GR_TABLE_DATA);

		data =
		    CIFISP_LSC_TABLE_DATA(pconfig->gb_data_tbl[n +
							       CIFISP_LSC_SECTORS_MAX],
					  /* isp_dev->lsc_config.gr_data_tbl[n + i] */
					  0);
		cifisp_iowrite32(data, CIF_ISP_LSC_GB_TABLE_DATA);

		data =
		    CIFISP_LSC_TABLE_DATA(pconfig->b_data_tbl[n +
							      CIFISP_LSC_SECTORS_MAX],
					  /* isp_dev->lsc_config.b_data_tbl[n + i] */
					  0);
		cifisp_iowrite32(data, CIF_ISP_LSC_B_TABLE_DATA);
	}

	isp_lsc_table_sel = (isp_lsc_status & 0x2U) ? 0U : 1U;
	cifisp_iowrite32(isp_lsc_table_sel, CIF_ISP_LSC_TABLE_SEL);
	return true;
}

static bool cifisp_lsc_config(struct cif_isp10_isp_dev *isp_dev)
{
	int i;
	unsigned int data;
	struct cifisp_lsc_config *pconfig =
	    &isp_dev->other_cfgs.last_or_new->lsc_config;

	if (pconfig->config_width != isp_dev->input_width ||
	    pconfig->config_height != isp_dev->input_height) {
		CIFISP_DPRINT(CIFISP_DEBUG,
			      "LSC config: lsc_w %d lsc_h %d act_w %d act_h %d\n",
			      pconfig->config_width,
			      pconfig->config_height,
			      isp_dev->input_width, isp_dev->input_height);
		return false;
	}

	CIFISP_DPRINT(CIFISP_DEBUG,
		      "LSC config: lsc_w %d lsc_h %d\n",
		      pconfig->config_width, pconfig->config_height);

	/* To config must be off */
	cifisp_iowrite32(0, CIF_ISP_LSC_CTRL);

	cifisp_lsc_correct_matrix_config(isp_dev);

	if (isp_dev->active_lsc_width !=
	    pconfig->config_width ||
	    isp_dev->active_lsc_height != pconfig->config_height) {
		for (i = 0; i < 4; i++) {
			/* program x size tables */
			data = CIFISP_LSC_SECT_SIZE(pconfig->x_size_tbl[i * 2],
						    pconfig->x_size_tbl[i * 2 +
									1]);
			cifisp_iowrite32(data, CIF_ISP_LSC_XSIZE_01 + i * 4);

			/* program x grad tables */
			data = CIFISP_LSC_SECT_SIZE(pconfig->x_grad_tbl[i * 2],
						    pconfig->x_grad_tbl[i * 2 +
									1]);
			cifisp_iowrite32(data, CIF_ISP_LSC_XGRAD_01 + i * 4);

			/* program y size tables */
			data = CIFISP_LSC_SECT_SIZE(pconfig->y_size_tbl[i * 2],
						    pconfig->y_size_tbl[i * 2 +
									1]);
			cifisp_iowrite32(data, CIF_ISP_LSC_YSIZE_01 + i * 4);

			/* program y grad tables */
			data = CIFISP_LSC_SECT_SIZE(pconfig->y_grad_tbl[i * 2],
						    pconfig->y_grad_tbl[i * 2 +
									1]);
			cifisp_iowrite32(data, CIF_ISP_LSC_YGRAD_01 + i * 4);
		}

		isp_dev->active_lsc_width = pconfig->config_width;
		isp_dev->active_lsc_height = pconfig->config_height;
	}

	cifisp_iowrite32(1, CIF_ISP_LSC_CTRL);

	return true;
}

static void cifisp_bls_get_meas(const struct cif_isp10_isp_dev *isp_dev,
				struct cifisp_stat_buffer *pbuf)
{
	const struct rkisp1_isp_subdev *isp_sdev =
	    container_of(isp_dev, struct rkisp1_isp_subdev, isp_dev);
	const struct rkisp1_fmt *in_fmt;

	in_fmt = &isp_sdev->in_fmt;
	if (CIF_PIX_FMT_BAYER_PAT_IS_BGGR(in_fmt)) {
		pbuf->params.ae.bls_val.meas_b =
		    cifisp_ioread32(CIF_ISP_BLS_A_MEASURED);
		pbuf->params.ae.bls_val.meas_gb =
		    cifisp_ioread32(CIF_ISP_BLS_B_MEASURED);
		pbuf->params.ae.bls_val.meas_gr =
		    cifisp_ioread32(CIF_ISP_BLS_C_MEASURED);
		pbuf->params.ae.bls_val.meas_r =
		    cifisp_ioread32(CIF_ISP_BLS_D_MEASURED);
	} else if (CIF_PIX_FMT_BAYER_PAT_IS_GBRG(in_fmt)) {
		pbuf->params.ae.bls_val.meas_gb =
		    cifisp_ioread32(CIF_ISP_BLS_A_MEASURED);
		pbuf->params.ae.bls_val.meas_b =
		    cifisp_ioread32(CIF_ISP_BLS_B_MEASURED);
		pbuf->params.ae.bls_val.meas_r =
		    cifisp_ioread32(CIF_ISP_BLS_C_MEASURED);
		pbuf->params.ae.bls_val.meas_gr =
		    cifisp_ioread32(CIF_ISP_BLS_D_MEASURED);
	} else if (CIF_PIX_FMT_BAYER_PAT_IS_GRBG(in_fmt)) {
		pbuf->params.ae.bls_val.meas_gr =
		    cifisp_ioread32(CIF_ISP_BLS_A_MEASURED);
		pbuf->params.ae.bls_val.meas_r =
		    cifisp_ioread32(CIF_ISP_BLS_B_MEASURED);
		pbuf->params.ae.bls_val.meas_b =
		    cifisp_ioread32(CIF_ISP_BLS_C_MEASURED);
		pbuf->params.ae.bls_val.meas_gb =
		    cifisp_ioread32(CIF_ISP_BLS_D_MEASURED);
	} else if (RKFMT_BAYER_PAT_IS_RGGB(in_fmt)) {
		pbuf->params.ae.bls_val.meas_r =
		    cifisp_ioread32(CIF_ISP_BLS_A_MEASURED);
		pbuf->params.ae.bls_val.meas_gr =
		    cifisp_ioread32(CIF_ISP_BLS_B_MEASURED);
		pbuf->params.ae.bls_val.meas_gb =
		    cifisp_ioread32(CIF_ISP_BLS_C_MEASURED);
		pbuf->params.ae.bls_val.meas_b =
		    cifisp_ioread32(CIF_ISP_BLS_D_MEASURED);
	}
}

static void cifisp_bls_config(const struct cif_isp10_isp_dev *isp_dev)
{
	const struct cifisp_bls_config *pconfig =
	    &isp_dev->other_cfgs.last_or_new->bls_config;
	const struct rkisp1_isp_subdev *isp_sdev =
	    container_of(isp_dev, struct rkisp1_isp_subdev, isp_dev);
	const struct rkisp1_fmt *in_fmt;
	u32 new_control = 0;

	in_fmt = &isp_sdev->in_fmt;

	/* fixed subtraction values */
	if (!pconfig->enable_auto) {
		const struct cifisp_bls_fixed_val *pval =
		    &isp_dev->other_cfgs.last_or_new->bls_config.fixed_val;

		if (CIF_PIX_FMT_BAYER_PAT_IS_BGGR(in_fmt)) {
			cifisp_iowrite32(pval->r, CIF_ISP_BLS_D_FIXED);
			cifisp_iowrite32(pval->gr, CIF_ISP_BLS_C_FIXED);
			cifisp_iowrite32(pval->gb, CIF_ISP_BLS_B_FIXED);
			cifisp_iowrite32(pval->b, CIF_ISP_BLS_A_FIXED);
		} else if (CIF_PIX_FMT_BAYER_PAT_IS_GBRG(in_fmt)) {
			cifisp_iowrite32(pval->r, CIF_ISP_BLS_C_FIXED);
			cifisp_iowrite32(pval->gr, CIF_ISP_BLS_D_FIXED);
			cifisp_iowrite32(pval->gb, CIF_ISP_BLS_A_FIXED);
			cifisp_iowrite32(pval->b, CIF_ISP_BLS_B_FIXED);
		} else if (CIF_PIX_FMT_BAYER_PAT_IS_GRBG(in_fmt)) {
			cifisp_iowrite32(pval->r, CIF_ISP_BLS_B_FIXED);
			cifisp_iowrite32(pval->gr, CIF_ISP_BLS_A_FIXED);
			cifisp_iowrite32(pval->gb, CIF_ISP_BLS_D_FIXED);
			cifisp_iowrite32(pval->b, CIF_ISP_BLS_C_FIXED);
		} else if (RKFMT_BAYER_PAT_IS_RGGB(in_fmt)) {
			cifisp_iowrite32(pval->r, CIF_ISP_BLS_A_FIXED);
			cifisp_iowrite32(pval->gr, CIF_ISP_BLS_B_FIXED);
			cifisp_iowrite32(pval->gb, CIF_ISP_BLS_C_FIXED);
			cifisp_iowrite32(pval->b, CIF_ISP_BLS_D_FIXED);
		}

		new_control = CIFISP_BLS_MODE_FIXED;
		cifisp_iowrite32(new_control, CIF_ISP_BLS_CTRL);
	} else {
		if (pconfig->en_windows & 2) {
			cifisp_iowrite32(pconfig->bls_window2.h_offs,
					 CIF_ISP_BLS_H2_START);
			cifisp_iowrite32(pconfig->bls_window2.h_size,
					 CIF_ISP_BLS_H2_STOP);
			cifisp_iowrite32(pconfig->bls_window2.v_offs,
					 CIF_ISP_BLS_V2_START);
			cifisp_iowrite32(pconfig->bls_window2.v_size,
					 CIF_ISP_BLS_V2_STOP);
			new_control |= CIFISP_BLS_WINDOW_2;
		}

		if (pconfig->en_windows & 1) {
			cifisp_iowrite32(pconfig->bls_window1.h_offs,
					 CIF_ISP_BLS_H1_START);
			cifisp_iowrite32(pconfig->bls_window1.h_size,
					 CIF_ISP_BLS_H1_STOP);
			cifisp_iowrite32(pconfig->bls_window1.v_offs,
					 CIF_ISP_BLS_V1_START);
			cifisp_iowrite32(pconfig->bls_window1.v_size,
					 CIF_ISP_BLS_V1_STOP);
			new_control |= CIFISP_BLS_WINDOW_1;
		}

		cifisp_iowrite32(pconfig->bls_samples, CIF_ISP_BLS_SAMPLES);

		new_control |= CIFISP_BLS_MODE_MEASURED;

		cifisp_iowrite32(new_control, CIF_ISP_BLS_CTRL);
	}
}

static void cifisp_bls_en(const struct cif_isp10_isp_dev *isp_dev)
{
	cifisp_iowrite32OR(CIFISP_BLS_ENA, CIF_ISP_BLS_CTRL);
}

static void cifisp_bls_end(const struct cif_isp10_isp_dev *isp_dev)
{
	cifisp_iowrite32(CIFISP_BLS_DIS, CIF_ISP_BLS_CTRL);
}

																						/* Gamma correction */
static void cifisp_sdg_config(const struct cif_isp10_isp_dev *isp_dev)
{
	const struct cifisp_sdg_config *pconfig =
	    &isp_dev->other_cfgs.last_or_new->sdg_config;
	unsigned int i;

	cifisp_iowrite32(pconfig->xa_pnts.gamma_dx0, CIF_ISP_GAMMA_DX_LO);
	cifisp_iowrite32(pconfig->xa_pnts.gamma_dx1, CIF_ISP_GAMMA_DX_HI);

	for (i = 0; i < CIFISP_DEGAMMA_CURVE_SIZE; i++) {
		cifisp_iowrite32(pconfig->curve_r.gamma_y[i],
				 CIF_ISP_GAMMA_R_Y0 + i * 4);
		cifisp_iowrite32(pconfig->curve_g.gamma_y[i],
				 CIF_ISP_GAMMA_G_Y0 + i * 4);
		cifisp_iowrite32(pconfig->curve_b.gamma_y[i],
				 CIF_ISP_GAMMA_B_Y0 + i * 4);
	}
}

static void cifisp_sdg_en(const struct cif_isp10_isp_dev *isp_dev)
{
	cifisp_iowrite32OR(CIF_ISP_CTRL_ISP_GAMMA_IN_ENA, CIF_ISP_CTRL);
}

static void cifisp_sdg_end(const struct cif_isp10_isp_dev *isp_dev)
{
	cifisp_iowrite32AND(~CIF_ISP_CTRL_ISP_GAMMA_IN_ENA, CIF_ISP_CTRL);
}

static void cifisp_goc_config(const struct cif_isp10_isp_dev *isp_dev)
{
	int i;
	const struct cifisp_goc_config *pconfig =
	    &isp_dev->other_cfgs.last_or_new->goc_config;

	cifisp_iowrite32AND(~CIF_ISP_CTRL_ISP_GAMMA_OUT_ENA, CIF_ISP_CTRL);

	cifisp_iowrite32(pconfig->mode, CIF_ISP_GAMMA_OUT_MODE);
	for (i = 0; i < CIFISP_GAMMA_OUT_MAX_SAMPLES; i++)
		cifisp_iowrite32(pconfig->gamma_y[i],
				 CIF_ISP_GAMMA_OUT_Y_0 + i * 4);
}

static void cifisp_goc_en(const struct cif_isp10_isp_dev *isp_dev)
{
	cifisp_iowrite32OR(CIF_ISP_CTRL_ISP_GAMMA_OUT_ENA, CIF_ISP_CTRL);
}

static void cifisp_goc_end(const struct cif_isp10_isp_dev *isp_dev)
{
	cifisp_iowrite32AND(~CIF_ISP_CTRL_ISP_GAMMA_OUT_ENA, CIF_ISP_CTRL);
}

static void cifisp_bdm_config(const struct cif_isp10_isp_dev *isp_dev)
{
	const struct cifisp_bdm_config *pconfig =
	    &isp_dev->other_cfgs.last_or_new->bdm_config;

	/*set demosaic threshold */
	cifisp_iowrite32(pconfig->demosaic_th, CIF_ISP_DEMOSAIC);
}

static void cifisp_bdm_en(const struct cif_isp10_isp_dev *isp_dev)
{
	cifisp_iowrite32AND(~CIFISP_BDM_BYPASS_EN(1), CIF_ISP_DEMOSAIC);
}

static void cifisp_bdm_end(const struct cif_isp10_isp_dev *isp_dev)
{
	cifisp_iowrite32(0, CIF_ISP_DEMOSAIC);
}

static void cifisp_flt_config(const struct cif_isp10_isp_dev *isp_dev)
{
	const struct cifisp_flt_config *pconfig =
	    &isp_dev->other_cfgs.last_or_new->flt_config;

	cifisp_iowrite32(pconfig->thresh_bl0, CIF_ISP_FILT_THRESH_BL0);
	cifisp_iowrite32(pconfig->thresh_bl1, CIF_ISP_FILT_THRESH_BL1);
	cifisp_iowrite32(pconfig->thresh_sh0, CIF_ISP_FILT_THRESH_SH0);
	cifisp_iowrite32(pconfig->thresh_sh1, CIF_ISP_FILT_THRESH_SH1);
	cifisp_iowrite32(pconfig->fac_bl0, CIF_ISP_FILT_FAC_BL0);
	cifisp_iowrite32(pconfig->fac_bl1, CIF_ISP_FILT_FAC_BL1);
	cifisp_iowrite32(pconfig->fac_mid, CIF_ISP_FILT_FAC_MID);
	cifisp_iowrite32(pconfig->fac_sh0, CIF_ISP_FILT_FAC_SH0);
	cifisp_iowrite32(pconfig->fac_sh1, CIF_ISP_FILT_FAC_SH1);
	cifisp_iowrite32(pconfig->lum_weight, CIF_ISP_FILT_LUM_WEIGHT);

	cifisp_iowrite32(CIFISP_FLT_MODE(pconfig->mode) |
			 CIFISP_FLT_CHROMA_V_MODE(pconfig->chr_v_mode) |
			 CIFISP_FLT_CHROMA_H_MODE(pconfig->chr_h_mode) |
			 CIFISP_FLT_GREEN_STAGE1(pconfig->grn_stage1),
			 CIF_ISP_FILT_MODE);
}

static void cifisp_flt_en(const struct cif_isp10_isp_dev *isp_dev)
{
	cifisp_iowrite32OR(CIFISP_FLT_ENA, CIF_ISP_FILT_MODE);
}

static void cifisp_flt_end(const struct cif_isp10_isp_dev *isp_dev)
{
	cifisp_iowrite32(CIFISP_FLT_DIS, CIF_ISP_FILT_MODE);
}

																								/* Auto White Balance */
static void cifisp_awb_gain_config(const struct cif_isp10_isp_dev *isp_dev)
{
	const struct cifisp_awb_gain_config *pconfig =
	    &isp_dev->other_cfgs.last_or_new->awb_gain_config;

	cifisp_iowrite32(CIFISP_AWB_GAIN_R_SET(pconfig->gain_green_r) |
			 pconfig->gain_green_b, CIF_ISP_AWB_GAIN_G);

	cifisp_iowrite32(CIFISP_AWB_GAIN_R_SET(pconfig->gain_red) |
			 pconfig->gain_blue, CIF_ISP_AWB_GAIN_RB);
}

static void cifisp_awb_meas_config(const struct cif_isp10_isp_dev *isp_dev)
{
	const struct cifisp_awb_meas_config *pconfig =
	    &isp_dev->meas_cfgs.last_or_new->awb_meas_config;
	unsigned int awb_prob = 0;

	/* based on the mode,configure the awb module */
	if (pconfig->awb_mode == CIFISP_AWB_MODE_RGB) {
		awb_prob = CIFISP_AWB_MODE_RGB_EN;
	} else {
		if (pconfig->enable_ymax_cmp)
			awb_prob = CIFISP_AWB_YMAX_CMP_EN;

		/* Reference Cb and Cr */
		cifisp_iowrite32(CIFISP_AWB_REF_CR_SET(pconfig->awb_ref_cr) |
				 pconfig->awb_ref_cb, CIF_ISP_AWB_REF);
		/* Yc Threshold */
		cifisp_iowrite32(CIFISP_AWB_MAX_Y_SET(pconfig->max_y) |
				 CIFISP_AWB_MIN_Y_SET(pconfig->min_y) |
				 CIFISP_AWB_MAX_CS_SET(pconfig->max_csum) |
				 pconfig->min_c, CIF_ISP_AWB_THRESH);
	}

	/* Common Configuration */
	cifisp_iowrite32(awb_prob, CIF_ISP_AWB_PROP);
	/* window offset */
	cifisp_iowrite32(pconfig->awb_wnd.v_offs, CIF_ISP_AWB_WND_V_OFFS);
	cifisp_iowrite32(pconfig->awb_wnd.h_offs, CIF_ISP_AWB_WND_H_OFFS);
	/* AWB window size */
	cifisp_iowrite32(pconfig->awb_wnd.v_size, CIF_ISP_AWB_WND_V_SIZE);
	cifisp_iowrite32(pconfig->awb_wnd.h_size, CIF_ISP_AWB_WND_H_SIZE);
	/* Number of frames */
	cifisp_iowrite32(pconfig->frames, CIF_ISP_AWB_FRAMES);
}

static void cifisp_awb_meas_en(struct cif_isp10_isp_dev *isp_dev)
{
	const struct cifisp_awb_meas_config *pconfig =
	    &isp_dev->meas_cfgs.last_or_new->awb_meas_config;
	u32 reg_val = cifisp_ioread32(CIF_ISP_AWB_PROP);

	/* switch off */
	reg_val &= 0xFFFFFFFC;

	if (pconfig->awb_mode == CIFISP_AWB_MODE_RGB)
		reg_val |= CIFISP_AWB_MODE_RGB_EN;
	else
		reg_val |= CIFISP_AWB_MODE_YCBCR_EN;

	cifisp_iowrite32(reg_val, CIF_ISP_AWB_PROP);

	isp_dev->active_meas |= CIF_ISP_AWB_DONE;

	/* Measurements require AWB block be active. */
	cifisp_iowrite32OR(CIF_ISP_CTRL_ISP_AWB_ENA, CIF_ISP_CTRL);
}

static void cifisp_awb_meas_end(struct cif_isp10_isp_dev *isp_dev)
{
	u32 reg_val = cifisp_ioread32(CIF_ISP_AWB_PROP);

	/* switch off */
	reg_val &= 0xFFFFFFFC;

	cifisp_iowrite32(reg_val, CIF_ISP_AWB_PROP);

	isp_dev->active_meas &= ~CIF_ISP_AWB_DONE;

	if (!(isp_dev->meas_cfgs.last_or_new->module_ens & CIFISP_MODULE_AWB))
		cifisp_iowrite32AND(~CIF_ISP_CTRL_ISP_AWB_ENA, CIF_ISP_CTRL);
}

static void cifisp_awb_gain_en(const struct cif_isp10_isp_dev *isp_dev)
{
	cifisp_iowrite32OR(CIF_ISP_CTRL_ISP_AWB_ENA, CIF_ISP_CTRL);
}

static void cifisp_awb_gain_end(const struct cif_isp10_isp_dev *isp_dev)
{
	if (!(isp_dev->meas_cfgs.last_or_new->module_ens & CIFISP_MODULE_AWB))
		cifisp_iowrite32AND(~CIF_ISP_CTRL_ISP_AWB_ENA, CIF_ISP_CTRL);
}

/* Auto Exposure */

static void cifisp_aec_config(const struct cif_isp10_isp_dev *isp_dev)
{
	const struct cifisp_aec_config *pconfig =
	    &isp_dev->meas_cfgs.last_or_new->aec_config;
	unsigned int block_hsize, block_vsize;

	cifisp_iowrite32(CIFISP_EXP_CTRL_AUTOSTOP(pconfig->autostop) |
			 CIFISP_EXP_CTRL_MEASMODE(pconfig->mode),
			 CIF_ISP_EXP_CTRL);

	cifisp_iowrite32(pconfig->meas_window.h_offs, CIF_ISP_EXP_H_OFFSET);
	cifisp_iowrite32(pconfig->meas_window.v_offs, CIF_ISP_EXP_V_OFFSET);

	block_hsize = pconfig->meas_window.h_size / CIFISP_EXP_COLUMN_NUM - 1;
	block_vsize = pconfig->meas_window.v_size / CIFISP_EXP_ROW_NUM - 1;

	cifisp_iowrite32(CIFISP_EXP_HSIZE(block_hsize), CIF_ISP_EXP_H_SIZE);
	cifisp_iowrite32(CIFISP_EXP_VSIZE(block_vsize), CIF_ISP_EXP_V_SIZE);
}

static void cifisp_aec_en(struct cif_isp10_isp_dev *isp_dev)
{
	isp_dev->active_meas |= CIF_ISP_EXP_END;

	cifisp_iowrite32OR(CIFISP_EXP_ENA, CIF_ISP_EXP_CTRL);
}

static void cifisp_aec_end(struct cif_isp10_isp_dev *isp_dev)
{
	cifisp_iowrite32(0, CIF_ISP_EXP_CTRL);

	isp_dev->active_meas &= ~CIF_ISP_EXP_END;
}

																			/* X-Talk Matrix */
static void cifisp_ctk_config(const struct cif_isp10_isp_dev *isp_dev)
{
	/* Nothing to do */
}

static void cifisp_ctk_en(const struct cif_isp10_isp_dev *isp_dev)
{
	const struct cifisp_ctk_config *pconfig =
	    &isp_dev->other_cfgs.last_or_new->ctk_config;

	cifisp_iowrite32(pconfig->coeff0, CIF_ISP_CT_COEFF_0);
	cifisp_iowrite32(pconfig->coeff1, CIF_ISP_CT_COEFF_1);
	cifisp_iowrite32(pconfig->coeff2, CIF_ISP_CT_COEFF_2);
	cifisp_iowrite32(pconfig->coeff3, CIF_ISP_CT_COEFF_3);
	cifisp_iowrite32(pconfig->coeff4, CIF_ISP_CT_COEFF_4);
	cifisp_iowrite32(pconfig->coeff5, CIF_ISP_CT_COEFF_5);
	cifisp_iowrite32(pconfig->coeff6, CIF_ISP_CT_COEFF_6);
	cifisp_iowrite32(pconfig->coeff7, CIF_ISP_CT_COEFF_7);
	cifisp_iowrite32(pconfig->coeff8, CIF_ISP_CT_COEFF_8);
	cifisp_iowrite32(pconfig->ct_offset_r, CIF_ISP_CT_OFFSET_R);
	cifisp_iowrite32(pconfig->ct_offset_g, CIF_ISP_CT_OFFSET_G);
	cifisp_iowrite32(pconfig->ct_offset_b, CIF_ISP_CT_OFFSET_B);
}

static void cifisp_ctk_end(const struct cif_isp10_isp_dev *isp_dev)
{
	/* Write back the default values. */
	cifisp_iowrite32(0x80, CIF_ISP_CT_COEFF_0);
	cifisp_iowrite32(0, CIF_ISP_CT_COEFF_1);
	cifisp_iowrite32(0, CIF_ISP_CT_COEFF_2);
	cifisp_iowrite32(0, CIF_ISP_CT_COEFF_3);
	cifisp_iowrite32(0x80, CIF_ISP_CT_COEFF_4);
	cifisp_iowrite32(0, CIF_ISP_CT_COEFF_5);
	cifisp_iowrite32(0, CIF_ISP_CT_COEFF_6);
	cifisp_iowrite32(0, CIF_ISP_CT_COEFF_7);
	cifisp_iowrite32(0x80, CIF_ISP_CT_COEFF_8);

	cifisp_iowrite32(0, CIF_ISP_CT_OFFSET_R);
	cifisp_iowrite32(0, CIF_ISP_CT_OFFSET_G);
	cifisp_iowrite32(0, CIF_ISP_CT_OFFSET_B);
}

											/* CPROC */
static void cifisp_cproc_config(const struct cif_isp10_isp_dev *isp_dev,
				enum v4l2_quantization quantization)
{
	const struct cifisp_cproc_config *pconfig =
	    &isp_dev->other_cfgs.last_or_new->cproc_config;
	const struct cifisp_ie_config *ie_pconfig =
	    &isp_dev->other_cfgs.last_or_new->ie_config;

	cifisp_iowrite32(pconfig->contrast, CIF_C_PROC_CONTRAST);
	cifisp_iowrite32(pconfig->hue, CIF_C_PROC_HUE);
	cifisp_iowrite32(pconfig->sat, CIF_C_PROC_SATURATION);
	cifisp_iowrite32(pconfig->brightness, CIF_C_PROC_BRIGHTNESS);

	if ((quantization != V4L2_QUANTIZATION_FULL_RANGE) ||
	    (ie_pconfig->effect != V4L2_COLORFX_NONE)) {
		cifisp_iowrite32(~(CIF_C_PROC_YOUT_FULL |
				   CIF_C_PROC_YIN_FULL |
				   CIF_C_PROC_COUT_FULL), CIF_C_PROC_CTRL);
	} else {
		cifisp_iowrite32OR((CIF_C_PROC_YOUT_FULL |
				    CIF_C_PROC_YIN_FULL |
				    CIF_C_PROC_COUT_FULL), CIF_C_PROC_CTRL);
	}
}

static void cifisp_cproc_en(const struct cif_isp10_isp_dev *isp_dev)
{
	cifisp_iowrite32OR(CIFISP_CPROC_EN, CIF_C_PROC_CTRL);
}

static void cifisp_cproc_end(const struct cif_isp10_isp_dev *isp_dev)
{
	cifisp_iowrite32AND(~CIFISP_CPROC_EN, CIF_C_PROC_CTRL);
}

static void cifisp_afc_config(const struct cif_isp10_isp_dev *isp_dev)
{
	const struct cifisp_afc_config *pconfig =
	    &isp_dev->meas_cfgs.last_or_new->afc_config;
	int num_of_win = pconfig->num_afm_win, i;

	/* Switch off to configure. Enabled during normal flow in frame isr. */
	cifisp_iowrite32(0, CIF_ISP_AFM_CTRL);

	for (i = 0; i < num_of_win; i++) {
		cifisp_iowrite32(CIFISP_AFC_WINDOW_X(pconfig->afm_win[0].h_offs)
				 | CIFISP_AFC_WINDOW_Y(pconfig->afm_win[0].
						       v_offs),
				 CIF_ISP_AFM_LT_A + i * 8);
		cifisp_iowrite32(CIFISP_AFC_WINDOW_X
				 (pconfig->afm_win[0].h_size +
				  pconfig->afm_win[0].
				  h_offs) | CIFISP_AFC_WINDOW_Y(pconfig->
								afm_win[0].
								v_size +
								pconfig->
								afm_win[0].
								v_offs),
				 CIF_ISP_AFM_RB_A + i * 8);
	}
	cifisp_iowrite32(pconfig->thres, CIF_ISP_AFM_THRES);
	cifisp_iowrite32(pconfig->var_shift, CIF_ISP_AFM_VAR_SHIFT);
}

static void cifisp_afc_en(struct cif_isp10_isp_dev *isp_dev)
{
	isp_dev->active_meas |= CIF_ISP_AFM_FIN;

	cifisp_iowrite32(CIFISP_AFC_ENA, CIF_ISP_AFM_CTRL);
}

static void cifisp_afc_end(struct cif_isp10_isp_dev *isp_dev)
{
	cifisp_iowrite32(CIFISP_AFC_DIS, CIF_ISP_AFM_CTRL);
	isp_dev->active_meas &= ~CIF_ISP_AFM_FIN;
}

static void cifisp_hst_config(const struct cif_isp10_isp_dev *isp_dev)
{
	const struct cifisp_hst_config *pconfig =
	    &isp_dev->meas_cfgs.last_or_new->hst_config;
	unsigned int block_hsize, block_vsize;

	cifisp_iowrite32(CIFISP_HIST_PREDIV_SET(pconfig->histogram_predivider),
			 CIF_ISP_HIST_PROP);
	cifisp_iowrite32(pconfig->meas_window.h_offs, CIF_ISP_HIST_H_OFFS);
	cifisp_iowrite32(pconfig->meas_window.v_offs, CIF_ISP_HIST_V_OFFS);

	block_hsize = pconfig->meas_window.h_size / CIFISP_HIST_COLUMN_NUM - 1;
	block_vsize = pconfig->meas_window.v_size / CIFISP_HIST_ROW_NUM - 1;

	cifisp_iowrite32(block_hsize, CIF_ISP_HIST_H_SIZE);
	cifisp_iowrite32(block_vsize, CIF_ISP_HIST_V_SIZE);

	cifisp_iowrite32(CIFISP_HIST_WEIGHT_SET(pconfig->hist_weight[0],
						pconfig->hist_weight[1],
						pconfig->hist_weight[2],
						pconfig->hist_weight[3]),
			 CIF_ISP_HIST_WEIGHT_00TO30);
	cifisp_iowrite32(CIFISP_HIST_WEIGHT_SET
			 (pconfig->hist_weight[4], pconfig->hist_weight[5],
			  pconfig->hist_weight[6], pconfig->hist_weight[7]),
			 CIF_ISP_HIST_WEIGHT_40TO21);
	cifisp_iowrite32(CIFISP_HIST_WEIGHT_SET
			 (pconfig->hist_weight[8], pconfig->hist_weight[9],
			  pconfig->hist_weight[10], pconfig->hist_weight[11]),
			 CIF_ISP_HIST_WEIGHT_31TO12);
	cifisp_iowrite32(CIFISP_HIST_WEIGHT_SET
			 (pconfig->hist_weight[12], pconfig->hist_weight[13],
			  pconfig->hist_weight[14], pconfig->hist_weight[15]),
			 CIF_ISP_HIST_WEIGHT_22TO03);
	cifisp_iowrite32(CIFISP_HIST_WEIGHT_SET
			 (pconfig->hist_weight[16], pconfig->hist_weight[17],
			  pconfig->hist_weight[18], pconfig->hist_weight[19]),
			 CIF_ISP_HIST_WEIGHT_13TO43);
	cifisp_iowrite32(CIFISP_HIST_WEIGHT_SET
			 (pconfig->hist_weight[20], pconfig->hist_weight[21],
			  pconfig->hist_weight[22], pconfig->hist_weight[23]),
			 CIF_ISP_HIST_WEIGHT_04TO34);
	cifisp_iowrite32(CIFISP_HIST_WEIGHT_SET
			 (pconfig->hist_weight[24], 0, 0, 0),
			 CIF_ISP_HIST_WEIGHT_44);
}

static void cifisp_hst_en(struct cif_isp10_isp_dev *isp_dev)
{
	const struct cifisp_hst_config *pconfig =
	    &isp_dev->meas_cfgs.last_or_new->hst_config;

	isp_dev->active_meas |= CIF_ISP_HIST_MEASURE_RDY;

	cifisp_iowrite32OR(pconfig->mode, CIF_ISP_HIST_PROP);
}

static void cifisp_hst_end(struct cif_isp10_isp_dev *isp_dev)
{
	/* Disable measurement */
	cifisp_iowrite32(CIFISP_HISTOGRAM_MODE_DISABLE, CIF_ISP_HIST_PROP);

	isp_dev->active_meas &= ~CIF_ISP_HIST_MEASURE_RDY;
}

static void cifisp_ie_config(const struct cif_isp10_isp_dev *isp_dev)
{
	const struct cifisp_ie_config *pconfig =
	    &isp_dev->other_cfgs.last_or_new->ie_config;

	switch (pconfig->effect) {
	case V4L2_COLORFX_SET_CBCR:
		cifisp_iowrite32(pconfig->eff_tint, CIF_IMG_EFF_TINT);
		break;
		/*
		 * Color selection is similar to water color(AQUA):
		 * grayscale + selected color w threshold
		 */
	case V4L2_COLORFX_AQUA:
		cifisp_iowrite32(pconfig->color_sel, CIF_IMG_EFF_COLOR_SEL);
		break;
	case V4L2_COLORFX_EMBOSS:
		cifisp_iowrite32(pconfig->eff_mat_1, CIF_IMG_EFF_MAT_1);
		cifisp_iowrite32(pconfig->eff_mat_2, CIF_IMG_EFF_MAT_2);
		cifisp_iowrite32(pconfig->eff_mat_3, CIF_IMG_EFF_MAT_3);
		break;
	case V4L2_COLORFX_SKETCH:
		cifisp_iowrite32(pconfig->eff_mat_3, CIF_IMG_EFF_MAT_3);
		cifisp_iowrite32(pconfig->eff_mat_4, CIF_IMG_EFF_MAT_4);
		cifisp_iowrite32(pconfig->eff_mat_5, CIF_IMG_EFF_MAT_5);
		break;
	default:
		break;
	}
}

static void cifisp_ie_en(const struct cif_isp10_isp_dev *isp_dev)
{
	const struct cifisp_ie_config *pconfig =
	    &isp_dev->other_cfgs.last_or_new->ie_config;
	enum rkisp1_image_effect effect;

	switch (pconfig->effect) {
	case V4L2_COLORFX_SEPIA:
	case V4L2_COLORFX_SET_CBCR:
		effect = RKISP1_IE_SEPIA;
		break;
	case V4L2_COLORFX_BW:
		effect = RKISP1_IE_BW;
		break;
	case V4L2_COLORFX_NEGATIVE:
		effect = RKISP1_IE_NEGATIVE;
		break;
	case V4L2_COLORFX_EMBOSS:
		effect = RKISP1_IE_EMBOSS;
		break;
	case V4L2_COLORFX_SKETCH:
		effect = RKISP1_IE_SKETCH;
		break;
	case V4L2_COLORFX_AQUA:
		effect = RKISP1_IE_C_SEL;
		break;
	case V4L2_COLORFX_NONE:
	default:
		effect = RKISP1_IE_NONE;
		break;
	}
	if (effect < RKISP1_IE_NONE) {
		cifisp_iowrite32OR(CIF_ICCL_IE_CLK, CIF_ICCL);
		cifisp_iowrite32(CIF_IMG_EFF_CTRL_ENABLE |
				 effect << 1, CIF_IMG_EFF_CTRL);
		cifisp_iowrite32OR(CIF_IMG_EFF_CTRL_CFG_UPD, CIF_IMG_EFF_CTRL);
	} else if (effect == RKISP1_IE_NONE) {
		cifisp_iowrite32AND(~CIF_IMG_EFF_CTRL_ENABLE, CIF_IMG_EFF_CTRL);
		cifisp_iowrite32AND(~CIF_ICCL_IE_CLK, CIF_ICCL);
	}
}

static void cifisp_ie_end(const struct cif_isp10_isp_dev *isp_dev)
{
	/* Disable measurement */
	cifisp_iowrite32AND(~CIF_IMG_EFF_CTRL_ENABLE, CIF_IMG_EFF_CTRL);
	cifisp_iowrite32AND(~CIF_ICCL_IE_CLK, CIF_ICCL);
}

static void cifisp_csm_config(const struct cif_isp10_isp_dev *isp_dev,
			      enum v4l2_quantization quantization)
{
	const struct cifisp_ie_config *pconfig =
	    &isp_dev->other_cfgs.last_or_new->ie_config;

	if ((quantization != V4L2_QUANTIZATION_FULL_RANGE) ||
	    ((pconfig->effect != V4L2_COLORFX_NONE) &&
	     (isp_dev->other_cfgs.
	      last_or_new->module_ens & CIFISP_MODULE_CPROC))) {
		/* Limit range conversion */
		cifisp_iowrite32(0x21, CIF_ISP_CC_COEFF_0);
		cifisp_iowrite32(0x40, CIF_ISP_CC_COEFF_1);
		cifisp_iowrite32(0xd, CIF_ISP_CC_COEFF_2);
		cifisp_iowrite32(0x1ed, CIF_ISP_CC_COEFF_3);
		cifisp_iowrite32(0x1db, CIF_ISP_CC_COEFF_4);
		cifisp_iowrite32(0x38, CIF_ISP_CC_COEFF_5);
		cifisp_iowrite32(0x38, CIF_ISP_CC_COEFF_6);
		cifisp_iowrite32(0x1d1, CIF_ISP_CC_COEFF_7);
		cifisp_iowrite32(0x1f7, CIF_ISP_CC_COEFF_8);
		cifisp_iowrite32AND(~CIF_ISP_CTRL_ISP_CSM_Y_FULL_ENA,
				    CIF_ISP_CTRL);
		cifisp_iowrite32AND(~CIF_ISP_CTRL_ISP_CSM_C_FULL_ENA,
				    CIF_ISP_CTRL);
	} else {
		cifisp_iowrite32(0x26, CIF_ISP_CC_COEFF_0);
		cifisp_iowrite32(0x4b, CIF_ISP_CC_COEFF_1);
		cifisp_iowrite32(0xf, CIF_ISP_CC_COEFF_2);
		cifisp_iowrite32(0x1ea, CIF_ISP_CC_COEFF_3);
		cifisp_iowrite32(0x1d6, CIF_ISP_CC_COEFF_4);
		cifisp_iowrite32(0x40, CIF_ISP_CC_COEFF_5);
		cifisp_iowrite32(0x40, CIF_ISP_CC_COEFF_6);
		cifisp_iowrite32(0x1ca, CIF_ISP_CC_COEFF_7);
		cifisp_iowrite32(0x1f6, CIF_ISP_CC_COEFF_8);
		cifisp_iowrite32OR(CIF_ISP_CTRL_ISP_CSM_Y_FULL_ENA,
				   CIF_ISP_CTRL);
		cifisp_iowrite32OR(CIF_ISP_CTRL_ISP_CSM_C_FULL_ENA,
				   CIF_ISP_CTRL);
	}
}

/* DPF */
static void cifisp_dpf_config(const struct cif_isp10_isp_dev *isp_dev)
{
	const struct cifisp_dpf_config *pconfig =
	    &isp_dev->other_cfgs.last_or_new->dpf_config;
	unsigned int isp_dpf_mode;
	unsigned int i;
	unsigned int spatial_coeff;

	isp_dpf_mode = 0;

	switch (pconfig->gain.mode) {
	case CIFISP_DPF_GAIN_USAGE_DISABLED:
		break;
	case CIFISP_DPF_GAIN_USAGE_NF_GAINS:
		isp_dpf_mode |=
		    CIFISP_DPF_MODE_USE_NF_GAIN | CIFISP_DPF_MODE_AWB_GAIN_COMP;
		break;
	case CIFISP_DPF_GAIN_USAGE_LSC_GAINS:
		isp_dpf_mode |= CIFISP_DPF_MODE_LSC_GAIN_COMP;
		break;
	case CIFISP_DPF_GAIN_USAGE_NF_LSC_GAINS:
		isp_dpf_mode |=
		    CIFISP_DPF_MODE_USE_NF_GAIN | CIFISP_DPF_MODE_AWB_GAIN_COMP
		    | CIFISP_DPF_MODE_LSC_GAIN_COMP;
		break;
	case CIFISP_DPF_GAIN_USAGE_AWB_GAINS:
		isp_dpf_mode |= CIFISP_DPF_MODE_AWB_GAIN_COMP;
		break;
	case CIFISP_DPF_GAIN_USAGE_AWB_LSC_GAINS:
		isp_dpf_mode |=
		    CIFISP_DPF_MODE_LSC_GAIN_COMP |
		    CIFISP_DPF_MODE_AWB_GAIN_COMP;
		break;
	default:
		break;
	}
	isp_dpf_mode |=
	    CIFISP_DPF_MODE_NLL_SEGMENTATION(pconfig->nll.scale_mode);
	isp_dpf_mode |= CIFISP_DPF_MODE_RB_FLTSIZE(pconfig->rb_flt.fltsize);

	if (!pconfig->rb_flt.r_enable)
		isp_dpf_mode |= CIFISP_DPF_MODE_R_FLT_DIS;
	if (!pconfig->rb_flt.b_enable)
		isp_dpf_mode |= CIFISP_DPF_MODE_B_FLT_DIS;
	if (!pconfig->g_flt.gb_enable)
		isp_dpf_mode |= CIFISP_DPF_MODE_GB_FLT_DIS;
	if (!pconfig->g_flt.gr_enable)
		isp_dpf_mode |= CIFISP_DPF_MODE_GR_FLT_DIS;

	cifisp_iowrite32(isp_dpf_mode, CIF_ISP_DPF_MODE);
	cifisp_iowrite32(pconfig->gain.nf_b_gain, CIF_ISP_DPF_NF_GAIN_B);
	cifisp_iowrite32(pconfig->gain.nf_r_gain, CIF_ISP_DPF_NF_GAIN_R);
	cifisp_iowrite32(pconfig->gain.nf_gb_gain, CIF_ISP_DPF_NF_GAIN_GB);
	cifisp_iowrite32(pconfig->gain.nf_gr_gain, CIF_ISP_DPF_NF_GAIN_GR);

	for (i = 0; i < CIFISP_DPF_MAX_NLF_COEFFS; i++) {
		cifisp_iowrite32(pconfig->nll.coeff[i],
				 CIF_ISP_DPF_NULL_COEFF_0 + i * 4);
	}

	spatial_coeff = pconfig->g_flt.spatial_coeff[0] |
	    ((unsigned int)pconfig->g_flt.spatial_coeff[1] << 8) |
	    ((unsigned int)pconfig->g_flt.spatial_coeff[2] << 16) |
	    ((unsigned int)pconfig->g_flt.spatial_coeff[3] << 24);
	cifisp_iowrite32(spatial_coeff, CIF_ISP_DPF_S_WEIGHT_G_1_4);
	spatial_coeff = pconfig->g_flt.spatial_coeff[4] |
	    ((unsigned int)pconfig->g_flt.spatial_coeff[5] << 8);
	cifisp_iowrite32(spatial_coeff, CIF_ISP_DPF_S_WEIGHT_G_5_6);
	spatial_coeff = pconfig->rb_flt.spatial_coeff[0] |
	    ((unsigned int)pconfig->rb_flt.spatial_coeff[1] << 8) |
	    ((unsigned int)pconfig->rb_flt.spatial_coeff[2] << 16) |
	    ((unsigned int)pconfig->rb_flt.spatial_coeff[3] << 24);
	cifisp_iowrite32(spatial_coeff, CIF_ISP_DPF_S_WEIGHT_RB_1_4);
	spatial_coeff = pconfig->rb_flt.spatial_coeff[4] |
	    ((unsigned int)pconfig->rb_flt.spatial_coeff[5] << 8);
	cifisp_iowrite32(spatial_coeff, CIF_ISP_DPF_S_WEIGHT_RB_5_6);
}

static void cifisp_dpf_strength_config(const struct cif_isp10_isp_dev *isp_dev)
{
	const struct cifisp_dpf_strength_config *pconfig =
	    &isp_dev->other_cfgs.last_or_new->dpf_strength_config;

	cifisp_iowrite32(pconfig->b, CIF_ISP_DPF_STRENGTH_B);
	cifisp_iowrite32(pconfig->g, CIF_ISP_DPF_STRENGTH_G);
	cifisp_iowrite32(pconfig->r, CIF_ISP_DPF_STRENGTH_R);
}

static void cifisp_dpf_en(struct cif_isp10_isp_dev *isp_dev)
{
	cifisp_iowrite32OR(CIFISP_DPF_MODE_EN, CIF_ISP_DPF_MODE);
}

static void cifisp_dpf_end(struct cif_isp10_isp_dev *isp_dev)
{
	cifisp_iowrite32AND(~CIFISP_DPF_MODE_EN, CIF_ISP_DPF_MODE);
}

/* ========================================================== */


/* ddl@rock-chips.com: v1.0.8 */ static int cifisp_reset(struct file *file)
{
	struct cif_isp10_isp_dev *isp_dev =
	    video_get_drvdata(video_devdata(file));

	memset(isp_dev->other_cfgs.cfgs, 0, sizeof(isp_dev->other_cfgs.cfgs));
	memset(isp_dev->meas_cfgs.cfgs, 0, sizeof(isp_dev->meas_cfgs.cfgs));

	isp_dev->other_cfgs.last_or_new = &isp_dev->other_cfgs.cfgs[0];
	isp_dev->other_cfgs.curr = &isp_dev->other_cfgs.cfgs[1];
	isp_dev->other_cfgs.module_updates = 0;

	isp_dev->meas_cfgs.last_or_new = &isp_dev->meas_cfgs.cfgs[0];
	isp_dev->meas_cfgs.curr = &isp_dev->meas_cfgs.cfgs[1];
	isp_dev->meas_cfgs.module_updates = 0;
	isp_dev->active_lsc_width = 0;
	isp_dev->active_lsc_height = 0;

	isp_dev->streamon = false;
	isp_dev->active_meas = 0;
	isp_dev->frame_id = 0;
	isp_dev->cif_ism_cropping = false;
	return 0;
}

static inline void cifisp_other_config_swap(struct cif_isp10_isp_dev *isp_dev)
{
	struct cifisp_isp_other_cfg *new_cfg;

	new_cfg = isp_dev->other_cfgs.last_or_new;
	new_cfg->s_frame_id = isp_dev->frame_id;
	isp_dev->other_cfgs.last_or_new = isp_dev->other_cfgs.curr;
	isp_dev->other_cfgs.curr = new_cfg;
}

/* Not called when the camera active, thus not isr protection. */
void cifisp_configure_isp(struct cif_isp10_isp_dev *isp_dev,
			  struct rkisp1_fmt *in_fmt,
			  enum v4l2_quantization quantization)
{
	unsigned int *other_ens, *other_updates;
	unsigned int *meas_ens, *meas_updates;

	CIFISP_DPRINT(CIFISP_DEBUG, "%s\n", __func__);

	mutex_lock(&isp_dev->mutex);
	spin_lock(&isp_dev->config_lock);

	other_ens = &isp_dev->other_cfgs.last_or_new->module_ens;
	other_updates = &isp_dev->other_cfgs.module_updates;
	meas_ens = &isp_dev->meas_cfgs.last_or_new->module_ens;
	meas_updates = &isp_dev->meas_cfgs.module_updates;
	isp_dev->quantization = quantization;
	if (CIF_PIX_FMT_IS_RAW_BAYER(in_fmt)) {
		if (*other_ens & CIFISP_MODULE_DPCC) {
			cifisp_dpcc_config(isp_dev);
			cifisp_dpcc_en(isp_dev);
			*other_updates &= ~CIFISP_MODULE_DPCC;
		}

		if (*other_ens & CIFISP_MODULE_LSC) {
			if (cifisp_lsc_config(isp_dev))
				*other_updates &= ~CIFISP_MODULE_LSC;
		}

		if (*other_ens & CIFISP_MODULE_BLS) {
			cifisp_bls_config(isp_dev);
			cifisp_bls_en(isp_dev);
			*other_updates &= ~CIFISP_MODULE_BLS;
		}

		if (*other_ens & CIFISP_MODULE_SDG) {
			cifisp_sdg_config(isp_dev);
			cifisp_sdg_en(isp_dev);
			*other_updates &= ~CIFISP_MODULE_SDG;
		}

		if (*other_ens & CIFISP_MODULE_GOC) {
			cifisp_goc_config(isp_dev);
			cifisp_goc_en(isp_dev);
			*other_updates &= ~CIFISP_MODULE_GOC;
		}

		if (*other_ens & CIFISP_MODULE_BDM) {
			cifisp_bdm_config(isp_dev);
			cifisp_bdm_en(isp_dev);
			*other_updates &= ~CIFISP_MODULE_BDM;
		}

		if (*other_ens & CIFISP_MODULE_FLT) {
			cifisp_flt_config(isp_dev);
			cifisp_flt_en(isp_dev);
			*other_updates &= ~CIFISP_MODULE_FLT;
		}

		if (*other_ens & CIFISP_MODULE_AWB_GAIN) {
			cifisp_awb_gain_config(isp_dev);
			cifisp_awb_gain_en(isp_dev);
			*other_updates &= ~CIFISP_MODULE_AWB_GAIN;
		}

		if (*other_ens & CIFISP_MODULE_CTK) {
			cifisp_ctk_config(isp_dev);
			cifisp_ctk_en(isp_dev);
			*other_updates &= ~CIFISP_MODULE_CTK;
		}

		if (*other_ens & CIFISP_MODULE_CPROC) {
			cifisp_cproc_config(isp_dev, quantization);
			cifisp_cproc_en(isp_dev);
			*other_updates &= ~CIFISP_MODULE_CPROC;
		}

		if (*other_ens & CIFISP_MODULE_IE) {
			cifisp_ie_config(isp_dev);
			cifisp_ie_en(isp_dev);
			*other_updates &= ~CIFISP_MODULE_IE;
		}

		cifisp_csm_config(isp_dev, quantization);

		if (*other_ens & CIFISP_MODULE_DPF) {
			cifisp_dpf_config(isp_dev);
			cifisp_dpf_strength_config(isp_dev);
			cifisp_dpf_en(isp_dev);
			*other_updates &= ~(CIFISP_MODULE_DPF |
					    CIFISP_MODULE_DPF_STRENGTH);
		}

		if (*meas_ens & CIFISP_MODULE_AFC) {
			cifisp_afc_config(isp_dev);
			cifisp_afc_en(isp_dev);
			*meas_updates &= ~CIFISP_MODULE_AFC;
		}

		if (*meas_ens & CIFISP_MODULE_AWB) {
			cifisp_awb_meas_config(isp_dev);
			cifisp_awb_meas_en(isp_dev);
			*meas_updates &= ~CIFISP_MODULE_AWB;
		}

		if (*meas_ens & CIFISP_MODULE_AEC) {
			cifisp_aec_config(isp_dev);
			cifisp_aec_en(isp_dev);
			*meas_updates &= ~CIFISP_MODULE_AEC;
		}

		if (*meas_ens & CIFISP_MODULE_HST) {
			cifisp_hst_config(isp_dev);
			cifisp_hst_en(isp_dev);
			*meas_updates &= ~CIFISP_MODULE_HST;
		}
	} else {
		/* Disable modules for yuv */
		cifisp_dpcc_end(isp_dev);
		*other_updates &= ~CIFISP_MODULE_DPCC;

		cifisp_lsc_end(isp_dev);
		*other_updates &= ~CIFISP_MODULE_LSC;

		cifisp_bls_end(isp_dev);
		*other_updates &= ~CIFISP_MODULE_BLS;

		cifisp_sdg_end(isp_dev);
		*other_updates &= ~CIFISP_MODULE_SDG;

		cifisp_goc_end(isp_dev);
		*other_updates &= ~CIFISP_MODULE_GOC;

		cifisp_bdm_end(isp_dev);
		*other_updates &= ~CIFISP_MODULE_BDM;

		cifisp_flt_end(isp_dev);
		*other_updates &= ~CIFISP_MODULE_FLT;

		cifisp_awb_meas_end(isp_dev);
		*meas_updates &= ~CIFISP_MODULE_AWB;

		cifisp_awb_gain_end(isp_dev);
		*other_updates &= ~CIFISP_MODULE_AWB_GAIN;

		cifisp_aec_end(isp_dev);
		*meas_updates &= ~CIFISP_MODULE_AEC;

		cifisp_ctk_end(isp_dev);
		*other_updates &= ~CIFISP_MODULE_CTK;

		cifisp_dpf_end(isp_dev);
		*other_updates &= ~CIFISP_MODULE_DPF;

		/* cproc can be used for yuv in reduced range */
		if (*other_ens & CIFISP_MODULE_CPROC) {
			cifisp_cproc_config(isp_dev, false);
			cifisp_cproc_en(isp_dev);
			*other_updates &= ~CIFISP_MODULE_CPROC;
		}

		cifisp_hst_end(isp_dev);
		*meas_updates &= ~CIFISP_MODULE_HST;

		cifisp_afc_end(isp_dev);
		*meas_updates &= ~CIFISP_MODULE_AFC;
		/* ie can be used for yuv */
		if (*other_ens & CIFISP_MODULE_IE) {
			cifisp_ie_config(isp_dev);
			cifisp_ie_en(isp_dev);
			*other_updates &= ~CIFISP_MODULE_IE;
		} else {
			cifisp_ie_end(isp_dev);
		}
	}

	cifisp_meas_config_swap(isp_dev);
	cifisp_other_config_swap(isp_dev);

	memcpy(isp_dev->other_cfgs.last_or_new,
	       isp_dev->other_cfgs.curr, sizeof(struct cifisp_isp_other_cfg));
	memcpy(isp_dev->meas_cfgs.last_or_new,
	       isp_dev->meas_cfgs.curr, sizeof(struct cifisp_isp_meas_cfg));

	spin_unlock(&isp_dev->config_lock);
	mutex_unlock(&isp_dev->mutex);
}

/* Not called when the camera active, thus not isr protection. */
void cifisp_disable_isp(struct cif_isp10_isp_dev *isp_dev)
{
	CIFISP_DPRINT(CIFISP_DEBUG, "%s\n", __func__);

	mutex_lock(&isp_dev->mutex);

	cifisp_dpcc_end(isp_dev);
	cifisp_lsc_end(isp_dev);
	cifisp_bls_end(isp_dev);
	cifisp_sdg_end(isp_dev);
	cifisp_goc_end(isp_dev);
	cifisp_bdm_end(isp_dev);
	cifisp_flt_end(isp_dev);
	cifisp_awb_meas_end(isp_dev);
	cifisp_awb_gain_end(isp_dev);
	cifisp_aec_end(isp_dev);
	cifisp_ctk_end(isp_dev);
	cifisp_cproc_end(isp_dev);
	cifisp_hst_end(isp_dev);
	cifisp_afc_end(isp_dev);
	cifisp_ie_end(isp_dev);
	cifisp_dpf_end(isp_dev);

	/*
	 * Isp isn't active, isp interrupt isn't enabled, spin_lock is enough;
	 */
	spin_lock(&isp_dev->config_lock);

	isp_dev->other_cfgs.last_or_new->module_ens = 0;
	isp_dev->meas_cfgs.last_or_new->module_ens = 0;

	/*
	 * 1. Swap last_or_new and curr pointer;
	 * 2. Sync last_or_new and curr configuration;
	 */
	cifisp_meas_config_swap(isp_dev);
	cifisp_other_config_swap(isp_dev);

	memcpy(isp_dev->other_cfgs.last_or_new,
	       isp_dev->other_cfgs.curr, sizeof(struct cifisp_isp_other_cfg));
	memcpy(isp_dev->meas_cfgs.last_or_new,
	       isp_dev->meas_cfgs.curr, sizeof(struct cifisp_isp_meas_cfg));

	spin_unlock(&isp_dev->config_lock);

	mutex_unlock(&isp_dev->mutex);
}

static inline bool cifisp_isp_isr_other_config(struct cif_isp10_isp_dev
					       *isp_dev,
					       unsigned int *time_left)
{
	unsigned int time_in = *time_left;
	bool config_chk;
	unsigned int *ens;

	ens = &isp_dev->other_cfgs.last_or_new->module_ens;

	if (isp_dev->other_cfgs.module_updates & CIFISP_MODULE_DPCC) {
		/*update dpc config */
		cifisp_dpcc_config(isp_dev);

		if (*ens & CIFISP_MODULE_DPCC)
			cifisp_dpcc_en(isp_dev);
		else
			cifisp_dpcc_end(isp_dev);

		isp_dev->other_cfgs.module_updates &= ~CIFISP_MODULE_DPCC;

		*time_left -= CIFISP_MODULE_DPCC_PROC_TIME;

		CIFISP_DPRINT(CIFISP_DEBUG, "dpcc time-left :%d\n", *time_left);
	}

	if ((isp_dev->other_cfgs.module_updates &
	     CIFISP_MODULE_BLS) && *time_left >= CIFISP_MODULE_BLS_PROC_TIME) {
		/* update bls config */
		cifisp_bls_config(isp_dev);

		if (*ens & CIFISP_MODULE_BLS)
			cifisp_bls_en(isp_dev);
		else
			cifisp_bls_end(isp_dev);

		isp_dev->other_cfgs.module_updates &= ~CIFISP_MODULE_BLS;

		*time_left -= CIFISP_MODULE_BLS_PROC_TIME;
		CIFISP_DPRINT(CIFISP_DEBUG, "bls time-left :%d\n", *time_left);
	}

	if ((isp_dev->other_cfgs.module_updates &
	     CIFISP_MODULE_SDG) && *time_left >= CIFISP_MODULE_SDG_PROC_TIME) {
		/* update sdg config */
		cifisp_sdg_config(isp_dev);

		if (*ens & CIFISP_MODULE_SDG)
			cifisp_sdg_en(isp_dev);
		else
			cifisp_sdg_end(isp_dev);

		isp_dev->other_cfgs.module_updates &= ~CIFISP_MODULE_SDG;

		*time_left -= CIFISP_MODULE_SDG_PROC_TIME;
		CIFISP_DPRINT(CIFISP_DEBUG, "sdg time-left :%d\n", *time_left);
	}

	if ((isp_dev->other_cfgs.module_updates &
	     CIFISP_MODULE_LSC) && *time_left >= CIFISP_MODULE_LSC_PROC_TIME) {
		/* update lsc config */
		bool res = true;

		if (*ens & CIFISP_MODULE_LSC) {
			if (!cifisp_lsc_config(isp_dev))
				res = false;
		} else {
			cifisp_lsc_end(isp_dev);
		}

		if (res)
			isp_dev->other_cfgs.module_updates &=
			    ~CIFISP_MODULE_LSC;

		*time_left -= CIFISP_MODULE_LSC_PROC_TIME;
		CIFISP_DPRINT(CIFISP_DEBUG, "lsc time-left :%d\n", *time_left);
	}

	if ((isp_dev->other_cfgs.module_updates &
	     CIFISP_MODULE_AWB_GAIN) &&
	    *time_left >= CIFISP_MODULE_AWB_GAIN_PROC_TIME) {
		/* update awb gains */
		cifisp_awb_gain_config(isp_dev);

		if (*ens & CIFISP_MODULE_AWB_GAIN)
			cifisp_awb_gain_en(isp_dev);
		else
			cifisp_awb_gain_end(isp_dev);

		isp_dev->other_cfgs.module_updates &= ~CIFISP_MODULE_AWB_GAIN;

		*time_left -= CIFISP_MODULE_AWB_GAIN_PROC_TIME;
		CIFISP_DPRINT(CIFISP_DEBUG,
			      "awb-g time-left :%d\n", *time_left);
	}

	if ((isp_dev->other_cfgs.module_updates &
	     CIFISP_MODULE_BDM) && *time_left >= CIFISP_MODULE_BDM_PROC_TIME) {
		/* update bdm config */
		cifisp_bdm_config(isp_dev);

		if (*ens & CIFISP_MODULE_BDM)
			cifisp_bdm_en(isp_dev);
		else
			cifisp_bdm_end(isp_dev);

		isp_dev->other_cfgs.module_updates &= ~CIFISP_MODULE_BDM;

		*time_left -= CIFISP_MODULE_BDM_PROC_TIME;
		CIFISP_DPRINT(CIFISP_DEBUG, "bdm time-left :%d\n", *time_left);
	}

	if ((isp_dev->other_cfgs.module_updates &
	     CIFISP_MODULE_FLT) && *time_left >= CIFISP_MODULE_FLT_PROC_TIME) {
		/* update filter config */
		cifisp_flt_config(isp_dev);

		if (*ens & CIFISP_MODULE_FLT)
			cifisp_flt_en(isp_dev);
		else
			cifisp_flt_end(isp_dev);

		isp_dev->other_cfgs.module_updates &= ~CIFISP_MODULE_FLT;

		*time_left -= CIFISP_MODULE_FLT_PROC_TIME;
		CIFISP_DPRINT(CIFISP_DEBUG, "flt time-left :%d\n", *time_left);
	}

	if ((isp_dev->other_cfgs.module_updates &
	     CIFISP_MODULE_CTK) && *time_left >= CIFISP_MODULE_CTK_PROC_TIME) {
		/* update ctk config */
		cifisp_ctk_config(isp_dev);

		if (*ens & CIFISP_MODULE_CTK)
			cifisp_ctk_en(isp_dev);
		else
			cifisp_ctk_end(isp_dev);

		isp_dev->other_cfgs.module_updates &= ~CIFISP_MODULE_CTK;

		*time_left -= CIFISP_MODULE_CTK_PROC_TIME;
		CIFISP_DPRINT(CIFISP_DEBUG, "ctk time-left :%d\n", *time_left);
	}

	if ((isp_dev->other_cfgs.module_updates &
	     CIFISP_MODULE_GOC) && *time_left >= CIFISP_MODULE_GOC_PROC_TIME) {
		/* update goc config */
		cifisp_goc_config(isp_dev);

		if (*ens & CIFISP_MODULE_GOC)
			cifisp_goc_en(isp_dev);
		else
			cifisp_goc_end(isp_dev);

		isp_dev->other_cfgs.module_updates &= ~CIFISP_MODULE_IE;

		*time_left -= CIFISP_MODULE_GOC_PROC_TIME;
		CIFISP_DPRINT(CIFISP_DEBUG, "goc time-left :%d\n", *time_left);
	}

	if ((isp_dev->other_cfgs.module_updates &
	     CIFISP_MODULE_CPROC) &&
	    *time_left >= CIFISP_MODULE_CPROC_PROC_TIME) {
		/* update cprc config */
		cifisp_cproc_config(isp_dev, isp_dev->quantization);

		cifisp_csm_config(isp_dev, isp_dev->quantization);

		if (*ens & CIFISP_MODULE_CPROC)
			cifisp_cproc_en(isp_dev);
		else
			cifisp_cproc_end(isp_dev);

		isp_dev->other_cfgs.module_updates &= ~CIFISP_MODULE_CPROC;

		*time_left -= CIFISP_MODULE_CPROC_PROC_TIME;
		CIFISP_DPRINT(CIFISP_DEBUG,
			      "cproc time-left :%d\n", *time_left);
	}

	if ((isp_dev->other_cfgs.module_updates &
	     CIFISP_MODULE_IE) && *time_left >= CIFISP_MODULE_IE_PROC_TIME) {
		/* update ie config */
		cifisp_ie_config(isp_dev);

		if (*ens & CIFISP_MODULE_IE)
			cifisp_ie_en(isp_dev);
		else
			cifisp_ie_end(isp_dev);

		isp_dev->other_cfgs.module_updates &= ~CIFISP_MODULE_IE;

		*time_left -= CIFISP_MODULE_IE_PROC_TIME;
		CIFISP_DPRINT(CIFISP_DEBUG, "ie time-left :%d\n", *time_left);
	}

	if ((isp_dev->other_cfgs.module_updates &
	     CIFISP_MODULE_DPF) && *time_left >= CIFISP_MODULE_DPF_TIME) {
		/* update dpf  config */
		cifisp_dpf_config(isp_dev);

		if (*ens & CIFISP_MODULE_DPF)
			cifisp_dpf_en(isp_dev);
		else
			cifisp_dpf_end(isp_dev);

		isp_dev->other_cfgs.module_updates &= ~CIFISP_MODULE_DPF;

		*time_left -= CIFISP_MODULE_DPF_TIME;
		CIFISP_DPRINT(CIFISP_DEBUG, "dpf time-left :%d\n", *time_left);
	}

	if ((isp_dev->other_cfgs.module_updates &
	     CIFISP_MODULE_DPF_STRENGTH) &&
	    *time_left >= CIFISP_MODULE_DPF_STRENGTH_TIME) {
		if (*ens & CIFISP_MODULE_DPF) {
			/* update dpf strength config */
			cifisp_dpf_strength_config(isp_dev);
			cifisp_dpf_en(isp_dev);
		} else {
			cifisp_dpf_end(isp_dev);
		}

		isp_dev->other_cfgs.module_updates &=
		    ~CIFISP_MODULE_DPF_STRENGTH;

		*time_left -= CIFISP_MODULE_DPF_STRENGTH_TIME;
		CIFISP_DPRINT(CIFISP_DEBUG,
			      "dpf strength time-left :%d\n", *time_left);
	}

	config_chk = time_in > *time_left;
	if (config_chk)
		cifisp_other_config_swap(isp_dev);

	return config_chk;
}

static inline bool cifisp_isp_isr_meas_config(struct cif_isp10_isp_dev *isp_dev,
					      unsigned int *time_left)
{
	unsigned int time_in = *time_left;
	bool config_chk;
	unsigned int *ens;

	ens = &isp_dev->meas_cfgs.last_or_new->module_ens;

	if (isp_dev->meas_cfgs.module_updates & CIFISP_MODULE_AWB) {
		/* update awb config */
		cifisp_awb_meas_config(isp_dev);

		if (*ens & CIFISP_MODULE_AWB)
			cifisp_awb_meas_en(isp_dev);
		else
			cifisp_awb_meas_end(isp_dev);

		isp_dev->meas_cfgs.module_updates &= ~CIFISP_MODULE_AWB;
		*time_left -= CIFISP_MODULE_AWB_PROC_TIME;
	}

	if (isp_dev->meas_cfgs.module_updates & CIFISP_MODULE_AFC) {
		/* update afc config */
		cifisp_afc_config(isp_dev);

		if (*ens & CIFISP_MODULE_AFC)
			cifisp_afc_en(isp_dev);
		else
			cifisp_afc_end(isp_dev);

		isp_dev->meas_cfgs.module_updates &= ~CIFISP_MODULE_AFC;
		*time_left -= CIFISP_MODULE_AFC_PROC_TIME;
	}

	if (isp_dev->meas_cfgs.module_updates & CIFISP_MODULE_HST) {
		/* update hst config */
		cifisp_hst_config(isp_dev);

		if (*ens & CIFISP_MODULE_HST)
			cifisp_hst_en(isp_dev);
		else
			cifisp_hst_end(isp_dev);

		isp_dev->meas_cfgs.module_updates &= ~CIFISP_MODULE_HST;
		*time_left -= CIFISP_MODULE_HST_PROC_TIME;
	}

	if (isp_dev->meas_cfgs.module_updates & CIFISP_MODULE_AEC) {
		/* update aec config */
		cifisp_aec_config(isp_dev);

		if (*ens & CIFISP_MODULE_AEC)
			cifisp_aec_en(isp_dev);
		else
			cifisp_aec_end(isp_dev);

		isp_dev->meas_cfgs.module_updates &= ~CIFISP_MODULE_AEC;
		*time_left -= CIFISP_MODULE_AEC_PROC_TIME;
	}

	config_chk = time_in > *time_left;
	if (config_chk)
		cifisp_meas_config_swap(isp_dev);

	return config_chk;
}

int register_cifisp_device(struct cif_isp10_isp_dev *isp_dev,
			   struct video_device *vdev_cifisp,
			   struct v4l2_device *v4l2_dev,
			   void __iomem * cif_reg_baseaddress)
{
	int ret;
	struct rkisp1_vdev_node *node = vdev_to_node(vdev_cifisp);

	isp_dev->base_addr = cif_reg_baseaddress;
	WARN_ON(!(isp_dev->base_addr));

	INIT_LIST_HEAD(&isp_dev->stat);
	spin_lock_init(&isp_dev->irq_lock);
	spin_lock_init(&isp_dev->config_lock);
	strlcpy(vdev_cifisp->name, ISP_VDEV_NAME, sizeof(vdev_cifisp->name));
	vdev_cifisp->vfl_type = V4L2_CAP_VIDEO_CAPTURE;
	video_set_drvdata(vdev_cifisp, isp_dev);
	vdev_cifisp->ioctl_ops = &cifisp_ioctl;
	vdev_cifisp->fops = &cifisp_fops;

	/*
	 * This might not release all resources,
	 * but unregistering is anyway not going to happen.
	 */
	vdev_cifisp->release = cifisp_release;
	mutex_init(&isp_dev->mutex);
	/*
	 * Provide a mutex to v4l2 core. It will be used
	 * to protect all fops and v4l2 ioctls.
	 */
	vdev_cifisp->lock = &isp_dev->mutex;
	vdev_cifisp->v4l2_dev = v4l2_dev;

	cif_isp10_init_vb2_queue(&isp_dev->vb2_vidq, isp_dev);

	vdev_cifisp->queue = &isp_dev->vb2_vidq;

	ret = media_entity_init(&vdev_cifisp->entity, 1, &node->pad, 0);
	if (ret)
		goto err;

	//have drv data ?
	video_set_drvdata(vdev_cifisp, isp_dev);

	ret = video_register_device(vdev_cifisp, VFL_TYPE_GRABBER, -1);
	if (ret < 0) {
		dev_err(&vdev_cifisp->dev,
			"could not register Video for Linux device\n");
		goto e_init_vdev_ent;
	}

	CIFISP_DPRINT(CIFISP_DEBUG,
		      "%s: CIFISP vdev minor =  %d\n",
		      __func__, vdev_cifisp->minor);

	isp_dev->readout_wq =
	    alloc_workqueue("measurement_queue",
			    WQ_UNBOUND | WQ_MEM_RECLAIM, 1);

	if (!isp_dev->readout_wq) {
		ret = -ENOMEM;
		goto e_r_vdev;
	}

	isp_dev->v_blanking_us = CIFISP_MODULE_DEFAULT_VBLANKING_TIME;

	return 0;
e_r_vdev:
	video_unregister_device(vdev_cifisp);
e_init_vdev_ent:
	media_entity_cleanup(&vdev_cifisp->entity);
err:
	return ret;
}

void unregister_cifisp_device(struct video_device *vdev_cifisp)
{
	video_unregister_device(vdev_cifisp);
	media_entity_cleanup(&vdev_cifisp->entity);
}
#endif



