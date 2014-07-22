/*
 * Samsung S5P Multi Format Codec v 5.0
 *
 * This file contains definitions of enums and structs used by the codec
 * driver.
 *
 * Copyright (C) 2011 Samsung Electronics Co., Ltd.
 * Kamil Debski, <k.debski@samsung.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by the
 * Free Software Foundation; either version 2 of the
 * License, or (at your option) any later version
 */

#ifndef rk3288_VPU_COMMON_H_
#define rk3288_VPU_COMMON_H_

#include <linux/platform_device.h>
#include <linux/videodev2.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-device.h>
#include <media/v4l2-ioctl.h>
#include <media/videobuf2-core.h>

#include "vpu/common/vpu_global.h"
#include "vpu/common/vpu_mem_pool/vpu_mem_pool.h"

/* Definitions related to MFC memory */

/* Offset base used to differentiate between CAPTURE and OUTPUT
*  while mmaping */
#define DST_QUEUE_OFF_BASE      (TASK_SIZE / 2)

#include <media/videobuf2-dma-contig.h>

static inline dma_addr_t rk3288_mfc_mem_cookie(void *a, void *b)
{
	/* Same functionality as the vb2_dma_contig_plane_paddr */
	dma_addr_t *paddr = vb2_dma_contig_memops.cookie(b);

	return *paddr;
}

/* MFC definitions */
#define MFC_MAX_EXTRA_DPB       5
#define MFC_MAX_BUFFERS		32
#define MFC_NUM_CONTEXTS	4
/* Interrupt timeout */
#define MFC_INT_TIMEOUT		2000
/* Busy wait timeout */
#define MFC_BW_TIMEOUT		500
/* Watchdog interval */
#define MFC_WATCHDOG_INTERVAL   1000
/* After how many executions watchdog should assume lock up */
#define MFC_WATCHDOG_CNT        10
#define MFC_NO_INSTANCE_SET	-1
#define MFC_ENC_CAP_PLANE_COUNT	1
#define MFC_ENC_OUT_PLANE_COUNT	1	/*2 */
#define STUFF_BYTE		4
#define MFC_MAX_CTRLS		70

#define RK3288_MFC_CODEC_NONE		-1
#define RK3288_MFC_CODEC_H264_DEC		0
#define RK3288_MFC_CODEC_H264_MVC_DEC	1
#define RK3288_MFC_CODEC_VC1_DEC		2
#define RK3288_MFC_CODEC_MPEG4_DEC		3
#define RK3288_MFC_CODEC_MPEG2_DEC		4
#define RK3288_MFC_CODEC_H263_DEC		5
#define RK3288_MFC_CODEC_VC1RCV_DEC	6
#define RK3288_MFC_CODEC_VP8_DEC		7

#define RK3288_MFC_CODEC_H264_ENC		20
#define RK3288_MFC_CODEC_H264_MVC_ENC		21
#define RK3288_MFC_CODEC_VP8_ENC		22
#define RK3288_MFC_CODEC_H263_ENC		23

#define RK3288_MFC_R2H_CMD_EMPTY			0
#define RK3288_MFC_R2H_CMD_SYS_INIT_RET		1
#define RK3288_MFC_R2H_CMD_OPEN_INSTANCE_RET	2
#define RK3288_MFC_R2H_CMD_SEQ_DONE_RET		3
#define RK3288_MFC_R2H_CMD_INIT_BUFFERS_RET	4
#define RK3288_MFC_R2H_CMD_CLOSE_INSTANCE_RET	6
#define RK3288_MFC_R2H_CMD_SLEEP_RET		7
#define RK3288_MFC_R2H_CMD_WAKEUP_RET		8
#define RK3288_MFC_R2H_CMD_COMPLETE_SEQ_RET	9
#define RK3288_MFC_R2H_CMD_DPB_FLUSH_RET		10
#define RK3288_MFC_R2H_CMD_NAL_ABORT_RET		11
#define RK3288_MFC_R2H_CMD_FW_STATUS_RET		12
#define RK3288_MFC_R2H_CMD_FRAME_DONE_RET		13
#define RK3288_MFC_R2H_CMD_FIELD_DONE_RET		14
#define RK3288_MFC_R2H_CMD_SLICE_DONE_RET		15
#define RK3288_MFC_R2H_CMD_ENC_BUFFER_FUL_RET	16
#define RK3288_MFC_R2H_CMD_ERR_RET			32

/**
 * enum rk3288_mfc_fmt_type - type of the pixelformat
 */
enum rk3288_vpu_fmt_type {
	MFC_FMT_DEC,
	MFC_FMT_ENC,
	MFC_FMT_RAW,
};

/**
 * enum rk3288_mfc_inst_type - The type of an MFC instance.
 */
enum rk3288_mfc_inst_type {
	MFCINST_INVALID,
	VPUINST_DECODER,
	VPUINST_ENCODER,
};

/**
 * enum rk3288_mfc_inst_state - The state of an MFC instance.
 */
enum rk3288_mfc_inst_state {
	MFCINST_FREE = 0,
	MFCINST_INIT = 100,
	MFCINST_GOT_INST,
	MFCINST_HEAD_PARSED,
	MFCINST_HEAD_PRODUCED,
	MFCINST_BUFS_SET,
	MFCINST_RUNNING,
	MFCINST_FINISHING,
	MFCINST_FINISHED,
	MFCINST_RETURN_INST,
	MFCINST_ERROR,
	MFCINST_ABORT,
	MFCINST_FLUSH,
	MFCINST_RES_CHANGE_INIT,
	MFCINST_RES_CHANGE_FLUSH,
	MFCINST_RES_CHANGE_END,
};

/**
 * enum rk3288_mfc_queue_state - The state of buffer queue.
 */
enum rk3288_mfc_queue_state {
	QUEUE_FREE,
	QUEUE_BUFS_REQUESTED,
	QUEUE_BUFS_QUERIED,
	QUEUE_BUFS_MMAPED,
};

/**
 * enum rk3288_mfc_decode_arg - type of frame decoding
 */
enum rk3288_mfc_decode_arg {
	MFC_DEC_FRAME,
	MFC_DEC_LAST_FRAME,
	MFC_DEC_RES_CHANGE,
};

#define MFC_BUF_FLAG_USED	(1 << 0)
#define MFC_BUF_FLAG_EOS	(1 << 1)

struct rk3288_vpu_ctx;

/**
 * struct rk3288_mfc_buf - MFC buffer
 */
struct rk3288_vpu_buf {
	struct list_head list;
	struct vb2_buffer *b;

	int flags;
	void *priv;
};

struct rk3288_mfc_buf_size {
	unsigned int fw;
	unsigned int cpb;
	void *priv;
};

struct rk3288_mfc_buf_align {
	unsigned int base;
};

struct rk3288_mfc_variant {
	unsigned int version;
	unsigned int port_num;
	struct rk3288_mfc_buf_size *buf_size;
	struct rk3288_mfc_buf_align *buf_align;
	char *fw_name;
};

/**
 * struct rk3288_mfc_dev - The struct containing driver internal parameters.
 *
 * @v4l2_dev:		v4l2_device
 * @vfd_dec:		video device for decoding
 * @vfd_enc:		video device for encoding
 * @plat_dev:		platform device
 * @mem_dev_l:		child device of the left memory bank (0)
 * @mem_dev_r:		child device of the right memory bank (1)
 * @regs_base:		base address of the MFC hw registers
 * @irq:		irq resource
 * @dec_ctrl_handler:	control framework handler for decoding
 * @enc_ctrl_handler:	control framework handler for encoding
 * @variant:		MFC hardware variant information
 * @num_inst:		couter of active MFC instances
 * @irqlock:		lock for operations on videobuf2 queues
 * @condlock:		lock for changing/checking if a context is ready to be
 *			processed
 * @mfc_mutex:		lock for video_device
 * @int_cond:		variable used by the waitqueue
 * @int_type:		type of last interrupt
 * @int_err:		error number for last interrupt
 * @queue:		waitqueue for waiting for completion of device commands
 * @fw_size:		size of firmware
 * @fw_virt_addr:	virtual firmware address
 * @bank1:		address of the beginning of bank 1 memory
 * @bank2:		address of the beginning of bank 2 memory
 * @hw_lock:		used for hardware locking
 * @ctx:		array of driver contexts
 * @curr_ctx:		number of the currently running context
 * @ctx_work_bits:	used to mark which contexts are waiting for hardware
 * @watchdog_cnt:	counter for the watchdog
 * @watchdog_workqueue:	workqueue for the watchdog
 * @watchdog_work:	worker for the watchdog
 * @alloc_ctx:		videobuf2 allocator contexts for two memory banks
 * @enter_suspend:	flag set when entering suspend
 * @ctx_buf:		common context memory (MFCv6)
 * @warn_start:		hardware error code from which warnings start
 * @mfc_ops:		ops structure holding HW operation function pointers
 * @mfc_cmds:		cmd structure holding HW commands function pointers
 *
 */
struct rk3288_vpu_dev {
	struct v4l2_device v4l2_dev;
	struct video_device *vfd_dec;
	struct video_device *vfd_enc;
	struct platform_device *plat_dev;
	struct v4l2_ctrl_handler dec_ctrl_handler;
	struct v4l2_ctrl_handler enc_ctrl_handler;
	struct mutex vpu_mutex;	/* video_device lock */
	void *alloc_ctx;
	struct vpu_ops *vpu_ops_impl;
	struct rk3288_mfc_hw_cmds *mfc_cmds;
};

struct rk3288_vpu_time_elem {
	struct timeval timestamp;
	struct v4l2_timecode timecode;
	struct list_head list;
};

/**
 * struct rk3288_mfc_ctx - This struct contains the instance context
 *
 * @dev:		pointer to the rk3288_mfc_dev of the device
 * @fh:			struct v4l2_fh
 * @num:		number of the context that this structure describes
 * @int_cond:		variable used by the waitqueue
 * @int_type:		type of the last interrupt
 * @int_err:		error number received from MFC hw in the interrupt
 * @queue:		waitqueue that can be used to wait for this context to
 *			finish
 * @src_fmt:		source pixelformat information
 * @dst_fmt:		destination pixelformat information
 * @vq_src:		vb2 queue for source buffers
 * @vq_dst:		vb2 queue for destination buffers
 * @src_queue:		driver internal queue for source buffers
 * @dst_queue:		driver internal queue for destination buffers
 * @src_queue_cnt:	number of buffers queued on the source internal queue
 * @dst_queue_cnt:	number of buffers queued on the dest internal queue
 * @type:		type of the instance - decoder or encoder
 * @state:		state of the context
 * @inst_no:		number of hw instance associated with the context
 * @img_width:		width of the image that is decoded or encoded
 * @img_height:		height of the image that is decoded or encoded
 * @buf_width:		width of the buffer for processed image
 * @buf_height:		height of the buffer for processed image
 * @luma_size:		size of a luma plane
 * @chroma_size:	size of a chroma plane
 * @mv_size:		size of a motion vectors buffer
 * @consumed_stream:	number of bytes that have been used so far from the
 *			decoding buffer
 * @dpb_flush_flag:	flag used to indicate that a DPB buffers are being
 *			flushed
 * @head_processed:	flag mentioning whether the header data is processed
 *			completely or not
 * @bank1:		handle to memory allocated for temporary buffers from
 *			memory bank 1
 * @bank2:		handle to memory allocated for temporary buffers from
 *			memory bank 2
 * @capture_state:	state of the capture buffers queue
 * @output_state:	state of the output buffers queue
 * @src_bufs:		information on allocated source buffers
 * @dst_bufs:		information on allocated destination buffers
 * @sequence:		counter for the sequence number for v4l2
 * @dec_dst_flag:	flags for buffers queued in the hardware
 * @dec_src_buf_size:	size of the buffer for source buffers in decoding
 * @codec_mode:		number of codec mode used by MFC hw
 * @slice_interface:	slice interface flag
 * @loop_filter_mpeg4:	loop filter for MPEG4 flag
 * @display_delay:	value of the display delay for H264
 * @display_delay_enable:	display delay for H264 enable flag
 * @after_packed_pb:	flag used to track buffer when stream is in
 *			Packed PB format
 * @sei_fp_parse:	enable/disable parsing of frame packing SEI information
 * @dpb_count:		count of the DPB buffers required by MFC hw
 * @total_dpb_count:	count of DPB buffers with additional buffers
 *			requested by the application
 * @ctx:		context buffer information
 * @dsc:		descriptor buffer information
 * @shm:		shared memory buffer information
 * @mv_count:		number of MV buffers allocated for decoding
 * @enc_params:		encoding parameters for MFC
 * @enc_dst_buf_size:	size of the buffers for encoder output
 * @luma_dpb_size:	dpb buffer size for luma
 * @chroma_dpb_size:	dpb buffer size for chroma
 * @me_buffer_size:	size of the motion estimation buffer
 * @tmv_buffer_size:	size of temporal predictor motion vector buffer
 * @frame_type:		used to force the type of the next encoded frame
 * @ref_queue:		list of the reference buffers for encoding
 * @ref_queue_cnt:	number of the buffers in the reference list
 * @c_ops:		ops for encoding
 * @ctrls:		array of controls, used when adding controls to the
 *			v4l2 control framework
 * @ctrl_handler:	handler for v4l2 framework
 */
struct rk3288_vpu_ctx {
	struct rk3288_vpu_dev *dev;
	struct v4l2_fh fh;

	struct rk3288_vpu_fmt *src_fmt;
	struct rk3288_vpu_fmt *dst_fmt;

	struct vb2_queue vq_src;
	struct vb2_queue vq_dst;

	struct list_head src_queue;
	struct list_head dst_queue;

	unsigned int src_queue_cnt;
	unsigned int dst_queue_cnt;

	enum rk3288_mfc_inst_state state;

	/* Image parameters */
	int img_width;
	int img_height;
	int buf_width;
	int buf_height;

	int luma_size;
	int chroma_size;
	int mv_size;

	enum rk3288_mfc_queue_state capture_state;
	enum rk3288_mfc_queue_state output_state;

	struct rk3288_vpu_buf src_bufs[MFC_MAX_BUFFERS];
	int src_bufs_cnt;
	struct rk3288_vpu_buf dst_bufs[MFC_MAX_BUFFERS];
	int dst_bufs_cnt;

	size_t dec_src_buf_size;

	/* Control values */
	int codec_mode;
	int slice_interface;
	int loop_filter_mpeg4;
	int display_delay;
	int display_delay_enable;
	int after_packed_pb;
	int sei_fp_parse;

	int pb_count;
	int total_dpb_count;

	/*struct rk3288_mfc_enc_params enc_params; */
	struct vpu_enc_param enc_parms;

	size_t enc_dst_buf_size;

	struct v4l2_ctrl *ctrls[MFC_MAX_CTRLS];
	struct v4l2_ctrl_handler ctrl_handler;

	struct rk_vcodec_ctx *vpu_ctx;
	struct vpu_display_mem_pool *pool;

	uint8_t *enc_init_buf;
	uint32_t enc_init_bytesused;
};

/*
 * struct rk3288_vpu_fmt - structure used to store information about
 * pixelformats used by the VPU
 */
struct rk3288_vpu_fmt {
	char *name;
	u32 fourcc;
	u32 codec_mode;
	enum rk3288_vpu_fmt_type type;
	u32 num_planes;
};

/**
 * struct mfc_control -	structure used to store information about MFC controls
 *			it is used to initialize the control framework.
 */
struct mfc_control {
	__u32 id;
	enum v4l2_ctrl_type type;
	__u8 name[32];		/* Whatever */
	__s32 minimum;		/* Note signedness */
	__s32 maximum;
	__s32 step;
	__u32 menu_skip_mask;
	__s32 default_value;
	__u32 flags;
	__u32 reserved[2];
	__u8 is_volatile;
};

/* Macro for making hardware specific calls */
#define rk3288_vpu_srv_call(f, op, args...) \
	((f && f->op) ? f->op(args) : -ENODEV)

#define fh_to_ctx(__fh) container_of(__fh, struct rk3288_vpu_ctx, fh)
#define ctrl_to_ctx(__ctrl) \
	container_of((__ctrl)->handler, struct rk3288_vpu_ctx, ctrl_handler)

#endif				/* rk3288_VPU_COMMON_H_ */
