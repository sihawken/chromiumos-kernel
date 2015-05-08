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

#ifndef __VDEC_H264_IPI_H__
#define __VDEC_H264_IPI_H__

#define VPU_IPI_MSG_LEN				(48)

enum vdec_h264_ipi_msgid {
	AP_IPIMSG_INIT			= 0xA000,
	AP_IPIMSG_PARSE_SPS		= 0xA001,
	AP_IPIMSG_PARSE_PPS		= 0xA002,
	AP_IPIMSG_PARSE_SLICE_HDR	= 0xA003,
	AP_IPIMSG_DEC_START		= 0xA004,
	AP_IPIMSG_DEINIT		= 0xA005,

	VPU_IPIMSG_INIT_ACK		= 0xB000,
	VPU_IPIMSG_PARSE_SPS_ACK	= 0xB001,
	VPU_IPIMSG_PARSE_PPS_ACK	= 0xB002,
	VPU_IPIMSG_PARSE_SLICE_HDR_ACK	= 0xB003,
	VPU_IPIMSG_DEC_START_ACK	= 0xB004,
	VPU_IPIMSG_DEINIT_ACK		= 0xB005,
};

enum vdec_h264_ipi_msg_status {
	VDEC_IPI_MSG_STATUS_OK		= 0,
	VDEC_IPI_MSG_STATUS_FAIL	= -1,
	VDEC_IPI_MSG_STATUS_MAX_INST    = -2,
	VDEC_IPI_MSG_STATUS_ILSEQ	= -3,
	VDEC_IPI_MSG_STATUS_INVALID_ID  = -4,
	VDEC_IPI_MSG_STATUS_DMA_FAIL    = -5,
};

enum vdec_h264_shmem {
	VDEC_SHMEM_SPS_BULK		= 0,
	VDEC_SHMEM_PPS_BULK		= 1,
	VDEC_SHMEM_HDR_BS		= 2,
	VDEC_SHMEM_SLICE_HDR		= 3,
	VDEC_SHMEM_VPU_FI		= 4,
	VDEC_SHMEM_MAX			= 5
};

/**
 * struct vdec_h264_ipi_init - AP_IPIMSG_INIT message format
 * @msg_id: [in] AP_IPIMSG_INIT
 * @ctx_id: [in] V4L2 ctx id
 * @vdec_inst: [in/out] AP vdec_h264_inst address
 */
struct vdec_h264_ipi_init {
	unsigned int msg_id;
	unsigned int ctx_id;
	unsigned long vdec_inst;
	unsigned int reserved[8];
};

/**
 * struct vdec_h264_ipi_dec_start - AP_IPIMSG_DEC_START message format
 * @msg_id  : [in] AP_IPIMSG_DEC_START
 * @inst_id : [in] VPU decoder instance id
 * @sps_id  : [in] SPS id
 * @pps_id  : [in] PPS id
 */
struct vdec_h264_ipi_dec_start {
	unsigned int msg_id;
	unsigned int inst_id;
	unsigned int sps_id;
	unsigned int pps_id;
	unsigned int reserved[8];
};

/**
 * struct vdec_h264_ipi_parse_sps - format of AP_IPIMSG_PARSE_SPS
 * @msg_id  : [in] AP_IPIMSG_PARSE_SPS
 * @inst_id : [in] VPU decoder instance id
 * @hdr_sz  : [in] SPS size
 * @bs_pa   : [in] bitstream physical address
 */
struct vdec_h264_ipi_parse_sps {
	unsigned int msg_id;
	unsigned int inst_id;
	unsigned int hdr_sz;
	unsigned int bs_pa;
	unsigned int reserved[8];
};

/**
 * struct vdec_h264_ipi_parse_pps - format of AP_IPIMSG_PARSE_PPS
 * @msg_id  : [in] AP_IPIMSG_PARSE_PPS
 * @inst_id : [in] VPU decoder instance id
 * @hdr_sz  : [in] PPS size
 */
struct vdec_h264_ipi_parse_pps {
	unsigned int msg_id;
	unsigned int inst_id;
	unsigned int hdr_sz;
	unsigned int reserved[9];
};

/**
 * struct vdec_h264_ipi_parse_slice_hdr - format of AP_IPIMSG_PARSE_SLICE_HDR
 * @msg_id      : [in] AP_IPIMSG_PARSE_SLICE_HDR
 * @inst_id     : [in] VPU decoder instance id
 * @nal_type    : [in] NALU type
 * @nal_ref_idc : [in] nal_ref_idc
 * @bs_pa       : [in] Slice physical address
 * @bs_sz       : [in] Slice data size
 * @pred_buf_pa : [in] Prediction buffer physical address
 */
struct vdec_h264_ipi_parse_slice_hdr {
	unsigned int msg_id;
	unsigned int inst_id;
	unsigned int nal_type;
	unsigned int nal_ref_idc;
	unsigned int bs_pa;
	unsigned int bs_sz;
	unsigned int pred_buf_pa;
	unsigned int reserved[5];
};

/**
 * struct vdec_h264_ipi_deinit - format of AP_IPIMSG_DEINIT
 * @msg_id  : [in] AP_IPIMSG_DEINIT
 * @inst_id : [in] VPU decoder instance id
 */
struct vdec_h264_ipi_deinit {
	unsigned int msg_id;
	unsigned int inst_id;
	unsigned int reserved[10];
};

/**
 * struct vdec_h264_ipi_init_ack - format of VPU_IPIMSG_INIT_ACK
 * @msg_id      : [in] VPU_IPIMSG_INIT_ACK
 * @status      : [out] VPU exeuction result
 * @vdec_inst   : [out] AP vdec_h264_inst address
 * @inst_id     : [out] VPU decoder instance id
 * @shmem_addr  : [out] VPU shared memory  address
 */
struct vdec_h264_ipi_init_ack {
	unsigned int msg_id;
	int status;
	unsigned long vdec_inst;
	unsigned int inst_id;
	unsigned int shmem_addr[VDEC_SHMEM_MAX];
	unsigned int reserved[2];
};

/**
 * struct vdec_h264_ipi_dec_start_ack - format of VPU_IPIMSG_DEC_START_ACK
 * @msg_id      : [in] VPU_IPIMSG_DEC_START_ACK
 * @status      : [out] VPU exeuction result
 * @vdec_inst   : [out] AP vdec_h264_inst address
 */
struct vdec_h264_ipi_dec_start_ack {
	unsigned int msg_id;
	int status;
	unsigned long vdec_inst;
	unsigned int reserved[8];
};

/**
 * struct vdec_h264_ipi_parse_sps_ack - format of VPU_IPIMSG_PARSE_SPS_ACK
 * @msg_id      : [in] VPU_IPIMSG_PARSE_SPS_ACK
 * @status      : [out] VPU exeuction result
 * @vdec_inst   : [out] AP vdec_h264_inst address
 * @sps_addr    : [out] SPS buffer address
 */
struct vdec_h264_ipi_parse_sps_ack {
	unsigned int msg_id;
	int status;
	unsigned long vdec_inst;
	unsigned int sps_addr;
	unsigned int reserved[7];
};

/**
 * struct vdec_h264_ipi_parse_pps_ack - format of VPU_IPIMSG_PARSE_PPS_ACK
 * @msg_id      : [in] VPU_IPIMSG_PARSE_PPS_ACK
 * @status      : [out] VPU exeuction result
 * @vdec_inst   : [out] AP vdec_h264_inst address
 * @pps_addr    : [out] PPS buffer address
 */
struct vdec_h264_ipi_parse_pps_ack {
	unsigned int msg_id;
	int status;
	unsigned long vdec_inst;
	unsigned int pps_addr;
	unsigned int reserved[7];
};

/**
 * struct vdec_h264_ipi_parse_slice_hdr_ack - format of
 *						VPU_IPIMSG_PARSE_SLICE_HDR_ACK
 * @msg_id      : [in] VPU_IPIMSG_PARSE_SLICE_HDR_ACK
 * @status      : [out] VPU exeuction result
 * @vdec_inst   : [out] AP vdec_h264_inst address
 */
struct vdec_h264_ipi_parse_slice_hdr_ack {
	unsigned int msg_id;
	int status;
	unsigned long vdec_inst;
	unsigned int reserved[8];
};

/**
 * struct vdec_h264_ipi_deinit_ack - format of VPU_IPIMSG_DEINIT_ACK
 * @msg_id      : [in] VPU_IPIMSG_DEINIT_ACK
 * @status      : [out] VPU exeuction result
 * @vdec_inst   : [out] AP vdec_h264_inst address
 */
struct vdec_h264_ipi_deinit_ack {
	unsigned int msg_id;
	int status;
	unsigned long vdec_inst;
	unsigned int reserved[8];
};

struct vdec_h264_ipi_comm_ack {
	unsigned int msg_id;
	int status;
	unsigned long vdec_inst;
	unsigned int reserved[8];
};

#endif
