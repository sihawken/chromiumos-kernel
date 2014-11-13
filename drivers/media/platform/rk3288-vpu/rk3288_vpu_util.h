#ifndef _RK3288_VPU_UTIL_
#define _RK3288_VPU_UTIL_

#include <linux/types.h>
#include <linux/kernel.h>
#include "vpu/include/vpu_type.h"
#include "vpu/vcodec_service.h"

#define DEBUG

#ifdef DEBUG
extern int debug;

#define vpu_debug(level, fmt, args...)				\
	do {							\
		if (debug >= level)				\
			pr_info("%s:%d: " fmt,	                \
				 __func__, __LINE__, ##args);	\
	} while (0)
#else
#define vpu_debug(level, fmt, args...)
#endif

#define vpu_debug_enter()   vpu_debug(0, "enter\n")

#define vpu_debug_enter_t(type)		\
			do { \
				if (type == \
				    V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) { \
					vpu_debug(0, "enter dst\n"); \
				} else { \
					vpu_debug(0, "enter src\n"); \
				} \
			} while (0)

#define vpu_debug_leave() vpu_debug(0, "leave\n")

#define vpu_err(fmt, args...)				\
		pr_err("%s:%d: " fmt, __func__, __LINE__, ##args)

enum vpu_codec_mode {
	RK_VPU_CODEC_NONE = -1,
	RK_VPU_CODEC_H264D,
	RK_VPU_CODEC_VP8D,
	RK_VPU_CODEC_H264E,
	RK_VPU_CODEC_VP8E
};

/**
 * struct rk3288_vpu_run - Information about scheduled decoder/encoder run
 * for code programming the hardware.
 *
 * @priv_buf:    DMA address of buffer with private per-run information (RW)
 * @src_buf:        DMA
 * @dst_buf:        DMA addresses of destination data
 */
struct rk3288_vpu_run_data {
	/* This buffer will contain only the data that are prepared by userspace
	   “library” and passed by “plugin” with configuration store. */
	dma_addr_t priv_src_buf;
	dma_addr_t priv_dst_buf;

	dma_addr_t src_buf;
	dma_addr_t dst_buf; // header is being copied here before running

	size_t src_size;
	size_t dst_size;

	size_t hdr_size;

	void *cpu_parameters; // FIXME: type
	size_t cpu_param_size;

	// Everything that is needed by hardware code should be added here.
};

enum xxx_dst_header_type {
	VP8_KEYFRAME_HDR,
	VP8_PFRAME_HDR,
};

struct v4l2_priv_ctrl_vp8_dst_hdr {
	enum xxx_dst_header_type type;
	union {
		struct vp8_keyframe_hdr *keyfrm_hdr;
		struct vp8_pframe_hdr *pframe_hdr;
		u8 reserved[255];
	};
};

struct rk3288_vpu_context {
	struct rk3288_vpu_dev *dev;

	/*maybe init a global work_queue in rk3288_vpu_dev*/
	struct workqueue_struct *work_queue;

	enum vpu_codec_mode type;
	uint32_t session_id;
};

#if 0
void rk3288_vpu_prepare_destination(struct rk3288_vpu_context *ctx,
		void *dst, size_t dst_size,
		struct v4l2_priv_ctrl_xxx_dst_hdr *header);
#endif

int rk3288_vpu_init(struct rk3288_vpu_dev *dev,
		struct rk3288_vpu_context *ctx,
		enum vpu_codec_mode type);

void rk3288_vpu_deinit(struct rk3288_vpu_context *ctx);

void rk3288_vpu_run(struct rk3288_vpu_context *ctx,
		struct rk3288_vpu_run_data *data);

void rk3288_vpu_run_done(struct rk3288_vpu_context *ctx,
		struct rk3288_vpu_run_data *data, int result);

#endif /*_RK3288_VPU_UTIL_*/
