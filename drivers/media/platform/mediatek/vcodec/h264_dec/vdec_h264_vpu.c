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

#include "mtk_vpu_core.h"

#include "vdec_h264_vpu.h"
#include "vdec_h264_decode.h"
#include "vdec_h264_ipi.h"

static const struct vpu_shmem sh_mem[] = {
	/* VDEC_SHMEM_SPS_BULK */
	{
		.size	   = sizeof(struct sps_data) * MAX_H264_SPS_COUNT,
		.direction = DMA_FROM_DEVICE,
	},
	/* VDEC_SHMEM_PPS_BULK */
	{
		.size	   = sizeof(struct pps_data) * MAX_H264_PPS_COUNT,
		.direction = DMA_FROM_DEVICE,
	},
	/* VDEC_SHMEM_HDR_BS */
	{
		.size	   = HDR_PARSING_BUF_SZ,
		.direction = DMA_TO_DEVICE,
	},
	/* VDEC_SHMEM_SLICE_HDR */
	{
		.size	   = sizeof(struct slice_header),
		.direction = DMA_FROM_DEVICE,
	},
	/* VDEC_SHMEM_VPU_FI */
	{
		.size	   = sizeof(struct vpu_fi),
		.direction = DMA_TO_DEVICE,
	},
};

static void handle_init_ack_msg(void *data)
{
	struct vdec_h264_ipi_init_ack *msg;
	struct vdec_h264_inst *inst;
	struct vpu_shmem *mem;
	unsigned long *ap_va;
	unsigned long *ap_pa;
	unsigned long vpu_addr;
	void *va;
	int i;

	pr_debug("%s()->\n", __func__);

	msg = (struct vdec_h264_ipi_init_ack *)data;
	inst = (struct vdec_h264_inst *)msg->vdec_inst;

	pr_debug("vdec_inst = 0x%lx\n", msg->vdec_inst);

	memcpy((void *)inst->vpu.shmem, (void *)sh_mem,
	       sizeof(struct vpu_shmem) * VDEC_SHMEM_MAX);

	mem = inst->vpu.shmem;
	for (i = 0; i < VDEC_SHMEM_MAX; i++) {
		/* mapping VPU address to virtual address */
		vpu_addr = (unsigned long)msg->shmem_addr[i];
		ap_va = vpu_mapping_dm_addr(inst->dev, (uintptr_t *)vpu_addr);
		ap_pa = vpu_mapping_ext_mem_addr(inst->dev, ap_va);
		mem->va = (void *)ap_va;
		pr_debug("shmem[%d] va@0x%p, pa@0x%p\n", i, ap_va, ap_pa);
		mem++;
	}

	va = inst->vpu.shmem[VDEC_SHMEM_VPU_FI].va;
	inst->vpu.fi = (struct vpu_fi *)va;

	va = inst->vpu.shmem[VDEC_SHMEM_SLICE_HDR].va;
	inst->prm->hdr = (struct slice_header *)va;

	va = inst->vpu.shmem[VDEC_SHMEM_HDR_BS].va;
	inst->vpu.hdr_buf = (unsigned char *)va;

	inst->vpu.id = msg->inst_id;

	pr_debug("vpu_id = %d\n", inst->vpu.id);
}

static void handle_parse_sps_ack_msg(void *data)
{
	struct vdec_h264_ipi_parse_sps_ack *msg;
	struct vdec_h264_inst *inst;
	uintptr_t *ap_addr;
	unsigned long vpu_addr;

	pr_debug("%s()->\n", __func__);

	msg = (struct vdec_h264_ipi_parse_sps_ack *)data;
	inst = (struct vdec_h264_inst *)msg->vdec_inst;

	vpu_addr = (unsigned long)msg->sps_addr;
	ap_addr = vpu_mapping_dm_addr(inst->dev, (uintptr_t *)vpu_addr);
	inst->cur_sps = (struct sps_data *)ap_addr;
}

static void handle_parse_pps_ack_msg(void *data)
{
	struct vdec_h264_ipi_parse_pps_ack *msg;
	struct vdec_h264_inst *inst;
	uintptr_t *ap_addr;
	unsigned long vpu_addr;

	pr_debug("%s()->\n", __func__);

	msg = (struct vdec_h264_ipi_parse_pps_ack *)data;
	inst = (struct vdec_h264_inst *)msg->vdec_inst;

	vpu_addr = (unsigned long)msg->pps_addr;
	ap_addr = vpu_mapping_dm_addr(inst->dev, (uintptr_t *)vpu_addr);
	inst->cur_pps = (struct pps_data *)ap_addr;
}

static void handle_parse_slice_hdr_ack_msg(void *data)
{
	struct vdec_h264_ipi_parse_slice_hdr_ack *msg;
	struct vdec_h264_inst *inst;

	pr_debug("%s()->\n", __func__);

	msg = (struct vdec_h264_ipi_parse_slice_hdr_ack *)data;
	inst = (struct vdec_h264_inst *)msg->vdec_inst;
}

static void h264_dec_vpu_ipi_handler(void *data, unsigned int len,
				     void *priv)
{
	unsigned int msg_id = *(unsigned int *)data;
	struct vdec_h264_ipi_comm_ack *msg;
	struct vdec_h264_inst *inst;

	msg = (struct vdec_h264_ipi_comm_ack *)data;
	inst = (struct vdec_h264_inst *)msg->vdec_inst;

	pr_debug("%s()-> msg_id=0x%x\n", __func__, msg_id);

	if (msg->status != VDEC_IPI_MSG_STATUS_OK) {
		inst->vpu.failure = msg->status;
	} else {
		inst->vpu.failure = 0;

		switch (msg_id) {
		case VPU_IPIMSG_INIT_ACK:
			handle_init_ack_msg(data);
			break;

		case VPU_IPIMSG_PARSE_SPS_ACK:
			handle_parse_sps_ack_msg(data);
			break;

		case VPU_IPIMSG_PARSE_PPS_ACK:
			handle_parse_pps_ack_msg(data);
			break;

		case VPU_IPIMSG_PARSE_SLICE_HDR_ACK:
			handle_parse_slice_hdr_ack_msg(data);
			break;

		default:
			break;
		}
	}

	inst->vpu.signaled = 1;
	wake_up_interruptible(&inst->vpu.wq);
}

static int h264_dec_vpu_wait_ack(struct vdec_h264_vpu_inst *vpu,
				 unsigned int ms)
{
	int ret;

	ret = wait_event_interruptible_timeout(vpu->wq,
					       vpu->signaled == 1,
					       msecs_to_jiffies(ms));
	if (0 == ret) {
		pr_err("wait vpu ack time out !\n");
		return 1;
	} else if (-ERESTARTSYS == ret) {
		pr_err("wait m32 ack interrupted by a signal\n");
		return 1;
	}

	vpu->signaled = 0;
	return 0;
}

static int h264_dec_vpu_send_msg(void *msg, struct vdec_h264_vpu_inst *vpu)
{
	int err;
	unsigned int wait = 1;

	err = vpu_ipi_send(vpu->dev, IPI_VDEC_H264, msg, VPU_IPI_MSG_LEN, wait);
	if (err != 0) {
		pr_err("vpu_ipi_send fail status=%d\n", err);
		return -EBUSY;
	}

	if (h264_dec_vpu_wait_ack(vpu, 2000))
		return -EBUSY;

	return 0;
}

int vdec_h264_vpu_init(void *vdec_inst)
{
	struct vdec_h264_ipi_init msg;
	struct vdec_h264_inst *inst = (struct vdec_h264_inst *)vdec_inst;
	int err;

	pr_debug("%s()->\n", __func__);

	init_waitqueue_head(&inst->vpu.wq);
	inst->vpu.signaled = 0;
	inst->vpu.failure = 0;
	inst->vpu.dev = inst->dev;

	err = vpu_ipi_registration(inst->vpu.dev, IPI_VDEC_H264,
				   h264_dec_vpu_ipi_handler, "vdec_h264",
				   NULL);

	if (err != 0) {
		pr_err("vpu_ipi_registration fail status=%d\n", err);
		return -EBUSY;
	}

	msg.msg_id	= AP_IPIMSG_INIT;
	msg.ctx_id	= inst->ctx_id;
	msg.vdec_inst   = (unsigned long)inst;

	pr_debug("msg.vdec_inst = 0x%lx\n", msg.vdec_inst);

	err = h264_dec_vpu_send_msg((void *)&msg, &inst->vpu);

	if (!err && inst->vpu.failure != VDEC_IPI_MSG_STATUS_OK)
		err = inst->vpu.failure;

	pr_debug("<-%s() ret=%d\n", __func__, err);
	return err;
}

int vdec_h264_vpu_parse_sps(void *vdec_inst, unsigned int hdr_sz,
			    unsigned int bs_pa)
{
	struct vdec_h264_ipi_parse_sps msg;
	struct vdec_h264_inst *inst = (struct vdec_h264_inst *)vdec_inst;
	int err = 0;

	pr_debug("%s()->\n", __func__);

	msg.msg_id	= AP_IPIMSG_PARSE_SPS;
	msg.inst_id	= inst->vpu.id;
	msg.hdr_sz	= hdr_sz;
	msg.bs_pa	= bs_pa;

	err = h264_dec_vpu_send_msg((void *)&msg, &inst->vpu);

	if (!err && inst->vpu.failure != VDEC_IPI_MSG_STATUS_OK)
		err = inst->vpu.failure;

	pr_debug("<-%s() ret=%d\n", __func__, err);
	return err;
}

int vdec_h264_vpu_parse_pps(void *vdec_inst, unsigned int hdr_sz)
{
	struct vdec_h264_ipi_parse_pps msg;
	struct vdec_h264_inst *inst = (struct vdec_h264_inst *)vdec_inst;
	int err = 0;

	pr_debug("%s()->\n", __func__);

	msg.msg_id	= AP_IPIMSG_PARSE_PPS;
	msg.inst_id	= inst->vpu.id;
	msg.hdr_sz	= hdr_sz;

	err = h264_dec_vpu_send_msg((void *)&msg, &inst->vpu);

	if (!err && inst->vpu.failure != VDEC_IPI_MSG_STATUS_OK)
		err = inst->vpu.failure;

	pr_debug("<-%s() ret=%d\n", __func__, err);
	return err;
}

int vdec_h264_vpu_parse_slice_hdr(void *vdec_inst, unsigned int nal_type,
				  unsigned int nal_ref_idc,
				  unsigned int bs_pa, unsigned int bs_sz,
				  unsigned int pred_buf_pa)
{
	struct vdec_h264_ipi_parse_slice_hdr msg;
	struct vdec_h264_inst *inst = (struct vdec_h264_inst *)vdec_inst;
	int err = 0;

	pr_debug("%s()->\n", __func__);

	msg.msg_id	= AP_IPIMSG_PARSE_SLICE_HDR;
	msg.inst_id	= inst->vpu.id;
	msg.nal_type	= nal_type;
	msg.nal_ref_idc = nal_ref_idc;
	msg.bs_pa	= bs_pa;
	msg.bs_sz	= bs_sz;
	msg.pred_buf_pa = pred_buf_pa;

	err = h264_dec_vpu_send_msg((void *)&msg, &inst->vpu);

	if (!err && inst->vpu.failure != VDEC_IPI_MSG_STATUS_OK)
		err = inst->vpu.failure;

	pr_debug("<-%s() ret=%d\n", __func__, err);
	return err;
}

int vdec_h264_vpu_dec_start(void *vdec_inst, unsigned int sps_id,
			    unsigned int pps_id)
{
	struct vdec_h264_ipi_dec_start msg;
	struct vdec_h264_inst *inst = (struct vdec_h264_inst *)vdec_inst;
	int err = 0;

	pr_debug("%s()->\n", __func__);

	msg.msg_id	= AP_IPIMSG_DEC_START;
	msg.inst_id	= inst->vpu.id;
	msg.sps_id	= sps_id;
	msg.pps_id	= pps_id;

	err = h264_dec_vpu_send_msg((void *)&msg, &inst->vpu);

	if (!err && inst->vpu.failure != VDEC_IPI_MSG_STATUS_OK)
		err = inst->vpu.failure;

	pr_debug("<-%s() ret=%d\n", __func__, err);
	return err;
}

int vdec_h264_vpu_deinit(void *vdec_inst)
{
	struct vdec_h264_ipi_deinit msg;
	struct vdec_h264_inst *inst = (struct vdec_h264_inst *)vdec_inst;
	int err = 0;

	pr_debug("%s()->\n", __func__);

	msg.msg_id	= AP_IPIMSG_DEINIT;
	msg.inst_id	= inst->vpu.id;

	err = h264_dec_vpu_send_msg((void *)&msg, &inst->vpu);

	if (!err && inst->vpu.failure != VDEC_IPI_MSG_STATUS_OK)
		err = inst->vpu.failure;

	pr_debug("<-%s() ret=%d\n", __func__, err);
	return err;
}
