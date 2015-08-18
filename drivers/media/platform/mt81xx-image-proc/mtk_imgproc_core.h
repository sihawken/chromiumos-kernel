/*
 * Copyright (c) 2015 MediaTek Inc.
 * Author: Houlong Wei <houlong.wei@mediatek.com>
 *         Ming Hsiu Tsai <minghsiu.tsai@mediatek.com>
 *
 * This program is free software; you can redistribute it and/or
 * modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */


#ifndef MT_IMAGE_PROCESSOR_CORE_H_
#define MT_IMAGE_PROCESSOR_CORE_H_

#include <linux/delay.h>
#include <linux/sched.h>
#include <linux/spinlock.h>
#include <linux/types.h>
#include <linux/videodev2.h>
#include <linux/io.h>
#include <linux/pm_runtime.h>
#include <linux/interrupt.h>
#include <media/videobuf2-core.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-device.h>
#include <media/v4l2-mem2mem.h>
#include <media/v4l2-mediabus.h>
#include <media/videobuf2-dma-contig.h>
#include <media/videobuf2-vmalloc.h>

#include "mtk_imgproc_vpu.h"


#define IMGPROC_MODULE_NAME		"mtk_imgproc"

#define IMGPROC_SHUTDOWN_TIMEOUT	((100*HZ)/1000)
#define IMGPROC_MAX_DEVS		4
#define IMGPROC_MAX_CTRL_NUM		10
#define IMGPROC_SC_ALIGN_4		4
#define IMGPROC_SC_ALIGN_2		2
#define DEFAULT_CSC_EQ			1
#define DEFAULT_CSC_RANGE		1

#define IMGPROC_PARAMS			(1 << 0)
#define IMGPROC_SRC_FMT			(1 << 1)
#define IMGPROC_DST_FMT			(1 << 2)
#define IMGPROC_CTX_M2M			(1 << 3)
#define IMGPROC_CTX_STOP_REQ		(1 << 6)
#define	IMGPROC_CTX_ABORT		(1 << 7)

enum imgproc_dev_flags {
	/* for global */
	ST_SUSPEND,

	/* for m2m node */
	ST_M2M_OPEN,
	ST_M2M_RUN,
	ST_M2M_PEND,
	ST_M2M_SUSPENDED,
	ST_M2M_SUSPENDING,
};

enum imgproc_irq {
	IMGPROC_IRQ_DONE,
	IMGPROC_IRQ_OVERRUN
};

enum imgproc_color_fmt {
	IMGPROC_RGB = 0x1,
	IMGPROC_YUV420 = 0x2,
	IMGPROC_YUV422 = 0x4,
	IMGPROC_YUV444 = 0x8,
};

enum imgproc_yuv_fmt {
	IMGPROC_LSB_Y = 0x10,
	IMGPROC_LSB_C,
	IMGPROC_CBCR = 0x20,
	IMGPROC_CRCB,
};

#define fh_to_ctx(__fh) container_of(__fh, struct imgproc_ctx, fh)
#define is_rgb(x) (!!((x) & 0x1))
#define is_yuv420(x) (!!((x) & 0x2))
#define is_yuv422(x) (!!((x) & 0x4))

#define imgproc_m2m_active(dev)	test_bit(ST_M2M_RUN, &(dev)->state)
#define imgproc_m2m_pending(dev) test_bit(ST_M2M_PEND, &(dev)->state)
#define imgproc_m2m_opened(dev)	test_bit(ST_M2M_OPEN, &(dev)->state)

#define ctrl_to_ctx(__ctrl) \
	container_of((__ctrl)->handler, struct imgproc_ctx, ctrl_handler)

/**
 * struct imgproc_fmt - the driver's internal color format data
 * @mbus_code: Media Bus pixel code, -1 if not applicable
 * @name: format description
 * @pixelformat: the fourcc code for this format, 0 if not applicable
 * @yorder: Y/C order
 * @corder: Chrominance order control
 * @num_planes: number of physically non-contiguous data planes
 * @nr_comp: number of physically contiguous data planes
 * @depth: per plane driver's private 'number of bits per pixel'
 * @flags: flags indicating which operation mode format applies to
 */
struct imgproc_fmt {
	enum v4l2_mbus_pixelcode	mbus_code;
	char				*name;
	u32				pixelformat;
	u32				color;
	u32				yorder;
	u32				corder;
	u16				num_planes;
	u16				num_comp;
	u8				depth[VIDEO_MAX_PLANES];
	u32				flags;
};

/**
 * struct imgproc_addr - the image processor physical address set
 * @y:	 luminance plane address
 * @cb:	 Cb plane address
 * @cr:	 Cr plane address
 */
struct imgproc_addr {
	dma_addr_t y;
	dma_addr_t cb;
	dma_addr_t cr;
};

/* struct imgproc_ctrls - the image processor control set
 * @rotate: rotation degree
 * @hflip: horizontal flip
 * @vflip: vertical flip
 * @global_alpha: the alpha value of current frame
 */
struct imgproc_ctrls {
	struct v4l2_ctrl *rotate;
	struct v4l2_ctrl *hflip;
	struct v4l2_ctrl *vflip;
	struct v4l2_ctrl *global_alpha;
};


/**
 * struct imgproc_frame - source/target frame properties
 * @f_width:	SRC : SRCIMG_WIDTH, DST : OUTPUTDMA_WHOLE_IMG_WIDTH
 * @f_height:	SRC : SRCIMG_HEIGHT, DST : OUTPUTDMA_WHOLE_IMG_HEIGHT
 * @crop:	cropped(source)/scaled(destination) size
 * @payload:	image size in bytes (w x h x bpp)
 * @pitch:	bytes per line of image in memory
 * @addr:	image frame buffer physical addresses
 * @fmt:	color format pointer
 * @colorspace: value indicating v4l2_colorspace
 * @alpha:	frame's alpha value
 */
struct imgproc_frame {
	u32				f_width;
	u32				f_height;
	struct v4l2_rect		crop;
	unsigned long			payload[VIDEO_MAX_PLANES];
	unsigned int			pitch[VIDEO_MAX_PLANES];
	struct imgproc_addr		addr;
	const struct imgproc_fmt	*fmt;
	u32				colorspace;
	u8				alpha;
};

struct imgproc_ctx;

/**
 * struct imgproc_m2m_device - v4l2 memory-to-memory device data
 * @vfd: the video device node for v4l2 m2m mode
 * @m2m_dev: v4l2 memory-to-memory device data
 * @ctx: hardware context data
 * @refcnt: the reference counter
 */
struct imgproc_m2m_device {
	struct video_device	*vfd;
	struct v4l2_m2m_dev	*m2m_dev;
	struct imgproc_ctx	*ctx;
	int			refcnt;
};

/**
 *  struct imgproc_pix_max - image pixel size limits in various IP configurations
 *
 *  @org_scaler_bypass_w: max pixel width when the scaler is disabled
 *  @org_scaler_bypass_h: max pixel height when the scaler is disabled
 *  @org_scaler_input_w: max pixel width when the scaler is enabled
 *  @org_scaler_input_h: max pixel height when the scaler is enabled
 *  @real_rot_dis_w: max pixel src cropped height with the rotator is off
 *  @real_rot_dis_h: max pixel src croppped width with the rotator is off
 *  @real_rot_en_w: max pixel src cropped width with the rotator is on
 *  @real_rot_en_h: max pixel src cropped height with the rotator is on
 *  @target_rot_dis_w: max pixel dst scaled width with the rotator is off
 *  @target_rot_dis_h: max pixel dst scaled height with the rotator is off
 *  @target_rot_en_w: max pixel dst scaled width with the rotator is on
 *  @target_rot_en_h: max pixel dst scaled height with the rotator is on
 */
struct imgproc_pix_max {
	u16 org_scaler_bypass_w;
	u16 org_scaler_bypass_h;
	u16 org_scaler_input_w;
	u16 org_scaler_input_h;
	u16 real_rot_dis_w;
	u16 real_rot_dis_h;
	u16 real_rot_en_w;
	u16 real_rot_en_h;
	u16 target_rot_dis_w;
	u16 target_rot_dis_h;
	u16 target_rot_en_w;
	u16 target_rot_en_h;
};

/**
 *  struct imgproc_pix_min - image pixel size limits in various IP configurations
 *
 *  @org_w: minimum source pixel width
 *  @org_h: minimum source pixel height
 *  @real_w: minimum input crop pixel width
 *  @real_h: minimum input crop pixel height
 *  @target_rot_dis_w: minimum output scaled pixel height when rotator is off
 *  @target_rot_dis_h: minimum output scaled pixel height when rotator is off
 *  @target_rot_en_w: minimum output scaled pixel height when rotator is on
 *  @target_rot_en_h: minimum output scaled pixel height when rotator is on
 */
struct imgproc_pix_min {
	u16 org_w;
	u16 org_h;
	u16 real_w;
	u16 real_h;
	u16 target_rot_dis_w;
	u16 target_rot_dis_h;
	u16 target_rot_en_w;
	u16 target_rot_en_h;
};

struct imgproc_pix_align {
	u16 org_h;
	u16 org_w;
	u16 offset_h;
	u16 real_w;
	u16 real_h;
	u16 target_w;
	u16 target_h;
};

/**
 * struct imgproc_variant - image processor variant information
 */
struct imgproc_variant {
	struct imgproc_pix_max		*pix_max;
	struct imgproc_pix_min		*pix_min;
	struct imgproc_pix_align	*pix_align;
	u16				in_buf_cnt;
	u16				out_buf_cnt;
	u16				h_sc_up_max;
	u16				v_sc_up_max;
	u16				h_sc_down_max;
	u16				v_sc_down_max;
};

struct imgproc_hw_clks {
	struct clk *rdma0_clk;
	struct clk *rdma1_clk;
	struct clk *rsz0_clk;
	struct clk *rsz1_clk;
	struct clk *rsz2_clk;
	struct clk *wdma_clk;
	struct clk *wrot0_clk;
	struct clk *wrot1_clk;
	struct clk *mutex_clk;
};

/**
 * struct imgproc_dev - abstraction for image processor entity
 * @slock:	the spinlock protecting this data structure
 * @lock:	the mutex protecting this data structure
 * @pdev:	pointer to the image processor platform device
 * @variant:	the IP variant information
 * @id:		image processor device index (0..IMGPROC_MAX_DEVS)
 * @clks:	clocks required for image processor operation
 * @irq_queue:	interrupt handler waitqueue
 * @m2m:	memory-to-memory V4L2 device information
 * @state:	flags used to synchronize m2m and capture mode operation
 * @alloc_ctx:	videobuf2 memory allocator context
 * @vdev:	video device for image processor instance
 * @larb:	clocks required for image processor operation
 * @workqueue:	decode work queue
 */
struct imgproc_dev {
	spinlock_t			slock;
	struct mutex			lock;
	struct platform_device		*pdev;
	struct imgproc_variant		*variant;
	u16				id;
	struct imgproc_hw_clks		clks;
	wait_queue_head_t		irq_queue;
	struct imgproc_m2m_device	m2m;
	unsigned long			state;
	struct vb2_alloc_ctx		*alloc_ctx;
	struct video_device		vdev;
	struct v4l2_device		v4l2_dev;
	struct device			*larb[2];
	struct workqueue_struct		*workqueue;
};

/**
 * imgproc_ctx - the device context data
 * @s_frame:		source frame properties
 * @d_frame:		destination frame properties
 * @flags:		additional flags for image conversion
 * @state:		flags to keep track of user configuration
 * @rotation:		rotates the image by specified angle
 * @hflip:		mirror the picture horizontally
 * @vflip:		mirror the picture vertically
 * @imgproc_dev:	the image processor device this context applies to
 * @m2m_ctx:		memory-to-memory device context
 * @fh:			v4l2 file handle
 * @ctrl_handler:	v4l2 controls handler
 * @ctrls		image processor control set
 * @ctrls_rdy:		true if the control handler is initialized
 * @vpu:		VPU instance
 * @work:		worker for image processing
 */
struct imgproc_ctx {
	struct imgproc_frame		s_frame;
	struct imgproc_frame		d_frame;
	u32				flags;
	u32				state;
	int				rotation;
	unsigned int			hflip:1;
	unsigned int			vflip:1;
	struct imgproc_dev		*imgproc_dev;
	struct v4l2_m2m_ctx		*m2m_ctx;
	struct v4l2_fh			fh;
	struct v4l2_ctrl_handler	ctrl_handler;
	struct imgproc_ctrls		ctrls;
	bool				ctrls_rdy;

	struct imgproc_vpu		vpu;
	struct work_struct		work;
};

int imgproc_register_m2m_device(struct imgproc_dev *imgproc);
void imgproc_unregister_m2m_device(struct imgproc_dev *imgproc);
void imgproc_m2m_job_finish(struct imgproc_ctx *ctx, int vb_state);

u32 get_plane_size(struct imgproc_frame *fr, unsigned int plane);
const struct imgproc_fmt *imgproc_get_format(int index);
const struct imgproc_fmt *imgproc_find_fmt(u32 *pixelformat, u32 *mbus_code,
					   u32 index);
int imgproc_enum_fmt_mplane(struct v4l2_fmtdesc *f);
int imgproc_try_fmt_mplane(struct imgproc_ctx *ctx, struct v4l2_format *f);
void imgproc_set_frame_size(struct imgproc_frame *frame, int width, int height);
int imgproc_g_fmt_mplane(struct imgproc_ctx *ctx, struct v4l2_format *f);
void imgproc_check_crop_change(u32 tmp_w, u32 tmp_h, u32 *w, u32 *h);
int imgproc_try_crop(struct imgproc_ctx *ctx, struct v4l2_crop *cr);
int imgproc_check_scaler_ratio(struct imgproc_variant *var, int sw, int sh,
			       int dw, int dh, int rot);
int imgproc_ctrls_create(struct imgproc_ctx *ctx);
void imgproc_ctrls_delete(struct imgproc_ctx *ctx);
int imgproc_prepare_addr(struct imgproc_ctx *ctx, struct vb2_buffer *vb,
		     struct imgproc_frame *frame, struct imgproc_addr *addr);

struct imgproc_frame *imgproc_ctx_get_frame(struct imgproc_ctx *ctx,
					    enum v4l2_buf_type type);

void imgproc_hw_set_input_addr(struct imgproc_ctx *ctx,
			       struct imgproc_addr *addr);
void imgproc_hw_set_output_addr(struct imgproc_ctx *ctx,
				struct imgproc_addr *addr);
void imgproc_hw_set_in_size(struct imgproc_ctx *ctx);
void imgproc_hw_set_in_image_format(struct imgproc_ctx *ctx);
void imgproc_hw_set_out_size(struct imgproc_ctx *ctx);
void imgproc_hw_set_out_image_format(struct imgproc_ctx *ctx);
void imgproc_hw_set_rotation(struct imgproc_ctx *ctx);
void imgproc_hw_set_global_alpha(struct imgproc_ctx *ctx);
void imgproc_hw_set_sfr_update(struct imgproc_ctx *ctx);

int imgproc_process_done(void *priv);


#endif /* MT_IMAGE_PROCESSOR_CORE_H_ */
