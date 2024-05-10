/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

#ifndef MTK_IMGSYS_SCP_H
#define MTK_IMGSYS_SCP_H

#include <linux/remoteproc/mtk_scp.h>
#include "mtk-img-ipi.h"
#include "mtk_imgsys-dev.h"

#define SCP_TIMEOUT_MS          4000U
#define SCP_SHARE_BUF_SIZE      576 //ipi_share_buffer_size in mtk_scp.c

enum isp_rsv_mem_id_t {
	DIP_MEM_FOR_HW_ID,
	IMG_MEM_FOR_HW_ID = DIP_MEM_FOR_HW_ID, /*shared buffer for ipi_param*/
	/*need replace DIP_MEM_FOR_HW_ID & DIP_MEM_FOR_SW_ID*/
	WPE_MEM_C_ID,	/*module cq buffer*/
	WPE_MEM_T_ID,	/*module tdr buffer*/
	TRAW_MEM_C_ID,	/*module cq buffer*/
	TRAW_MEM_T_ID,	/*module tdr buffer*/
	DIP_MEM_C_ID,	/*module cq buffer*/
	DIP_MEM_T_ID,	/*module tdr buffer*/
	PQDIP_MEM_C_ID,	/*module cq buffer*/
	PQDIP_MEM_T_ID,	/*module tdr buffer*/
	ADL_MEM_C_ID,	/*module cq buffer*/
	ADL_MEM_T_ID,	/*module tdr buffer*/
	IMG_MEM_G_ID,	/*gce cmd buffer*/
	NUMS_MEM_ID,
};

/*
 * hcp ID definition
 */
enum hcp_id {
	HCP_INIT_ID = 0,
	HCP_ISP_CMD_ID,
	HCP_ISP_FRAME_ID,
	HCP_DIP_INIT_ID,
	HCP_IMGSYS_INIT_ID = HCP_DIP_INIT_ID,
	HCP_DIP_FRAME_ID,
	HCP_IMGSYS_FRAME_ID = HCP_DIP_FRAME_ID,
	HCP_DIP_HW_TIMEOUT_ID,
	HCP_IMGSYS_HW_TIMEOUT_ID = HCP_DIP_HW_TIMEOUT_ID,
	HCP_IMGSYS_SW_TIMEOUT_ID,
	HCP_DIP_DEQUE_DUMP_ID,
	HCP_IMGSYS_DEQUE_DONE_ID,
	HCP_IMGSYS_DEINIT_ID,
	HCP_IMGSYS_IOVA_FDS_ADD_ID,
	HCP_IMGSYS_IOVA_FDS_DEL_ID,
	HCP_IMGSYS_UVA_FDS_ADD_ID,
	HCP_IMGSYS_UVA_FDS_DEL_ID,
	HCP_IMGSYS_SET_CONTROL_ID,
	HCP_IMGSYS_GET_CONTROL_ID,
	HCP_IMGSYS_CLEAR_HWTOKEN_ID,
	HCP_FD_CMD_ID,
	HCP_FD_FRAME_ID,
	HCP_RSC_INIT_ID,
	HCP_RSC_FRAME_ID,
	HCP_MAX_ID,
};

struct object_id {
	union {
		struct send {
			u32 hcp: 5;
			u32 ack: 1;
			u32 req: 10;
			u32 seq: 16;
		} __packed send;

		u32 cmd;
	};
} __packed;

/**
 * struct share_buf - DTCM (Data Tightly-Coupled Memory) buffer shared with
 *                    RED and HCP
 *
 * @id:             hcp id
 * @len:            share buffer length
 * @share_buf:      share buffer data
 */
struct share_buf {
	u32 id;
	u32 len;
	u8 share_data[SCP_SHARE_BUF_SIZE];
	struct object_id info;
};

int isp_release_working_buffer(struct mtk_imgsys_dev *imgsys_dev);
int isp_allocate_working_buffer(struct mtk_imgsys_dev *imgsys_dev);
int isp_get_init_info(struct img_init_info *info);
void *isp_get_reserve_mem_virt(unsigned int id);
phys_addr_t isp_get_reserve_mem_size(unsigned int id);
int imgsys_scp_init(struct mtk_imgsys_dev *imgsys_dev, scp_ipi_handler_t imgsys_scp_handler);
void imgsys_scp_deinit(struct mtk_imgsys_dev *imgsys_dev);
int imgsys_scp_send(struct mtk_imgsys_dev *imgsys_dev,
			     enum hcp_id id, void *buf,
			     unsigned int len, int req_fd,
			     unsigned int wait);

#endif /* MTK_IMGSYS_SCP_H */
