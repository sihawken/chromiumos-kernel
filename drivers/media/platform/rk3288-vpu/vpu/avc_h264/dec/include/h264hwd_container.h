/*----------------------------------------------------------------------------
--                                                                           --
--       This software is confidential and proprietary and may be used       --
--        only as expressly authorized by a licensing agreement from         --
--                                                                           --
--                            Rockchip Products Oy.                          --
--                                                                           --
--                   (C) COPYRIGHT 2006 ROCKCHIP PRODUCTS OY                --
--                            ALL RIGHTS RESERVED                            --
--                                                                           --
--                 The entire notice above must be reproduced                --
--                  on all copies and should not be removed.                 --
--                                                                           --
------------------------------------------------------------------------------
--
--
------------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/

#ifndef H264HWD_CONTAINER_H
#define H264HWD_CONTAINER_H

/*----------------------------------------------------------------------------
    1. Include headers
-----------------------------------------------------------------------------*/

#include "h264hwd_storage.h"
#include "h264hwd_util.h"
#include "refbuffer.h"
#include "deccfg.h"

/*----------------------------------------------------------------------------
    2. Module defines
-----------------------------------------------------------------------------*/
enum H264DEC_STATUS {
	H264DEC_UNINITIALIZED,
	H264DEC_INITIALIZED,
	H264DEC_BUFFER_EMPTY,
	H264DEC_NEW_HEADERS,
	H264DEC_SYNC_STREAM,
};

/*----------------------------------------------------------------------------
    3. Data types
-----------------------------------------------------------------------------*/

/* stream interface */
struct dec_stream_t {
	const u8 *p_hw_stream_start;
	u32 hw_stream_start_bus;
	u32 hw_bit_pos;
	u32 hw_length;
	u32 stream_pos_updated;
};

/* asic interface */
struct _dec_asic_buffers_t {
	struct vpumem_linear cabac_init;
	u32 out_phy_addr;
	u32 out_vir_addr;
	u32 ref_pic_list[16];
	u32 max_ref_frm;
	u32 filter_disable;
	s32 chroma_qp_index_offset;
	s32 chroma_qp_index_offset2;
	/*u32 disable_out_writing;*/
	u32 enable_dmv_and_poc;
};

struct dec_container_t {
	const void *checksum;
	enum H264DEC_STATUS dec_stat;
	int socket;		/* VPU client handle or socket */

	const u8 *p_hw_stream_start;
	u32 hw_stream_start_bus;
	u32 hw_stream_start_offset;
	u32 hw_bit_pos;
	u32 hw_length;
	u32 stream_pos_updated;

	u32 gaps_checked_for_this;
	u32 packet_decoded;

	struct storage_t storage;	/* h264bsd storage */
	struct _dec_asic_buffers_t asic_buff[1];
	u32 ref_buf_support;
	u32 h264_profile_support;
	u32 max_dec_pic_width;
	struct ref_buffer_t ref_buffer_ctrl;

	u32 h264_regs[DEC_X170_REGISTERS];

	s32 h264hw_status[2];	/*for pic conceal*/
	s32 h264hwdec_len[2];
	s32 h264hw_frame_len[2];

	u32 dommco5;
	u32 ts_en;
	u32 disable_mvc;	/* default 0*/
	struct vpumem_linear *stream_mem;
};

/*----------------------------------------------------------------------------
    4. Function prototypes
-----------------------------------------------------------------------------*/

#endif				/* #ifdef H264HWD_CONTAINER_H */
