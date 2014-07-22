#ifndef _FRAME_H_
#define _FRAME_H_

#include "vpu_global.h"
#include "include/vpu_mem.h"
#include "vpu_mem_pool/tsemaphore.h"

struct framemanager_ops {
	RK_S32(*init) (void *ctx, RK_U32 framenum);
	RK_S32(*deinit) (void *ctx);
	struct VPU_FRAME *(*get_frame) (void *ctx, RK_U32 size, void *priv);
	 RK_S32(*malloc_frame) (void *ctx, struct VPU_FRAME *frame, RK_U32 size,
				void *priv);
	 RK_S32(*free_frame) (void *ctx, struct VPU_FRAME *frame);
	void (*push_empty) (void *ctx, struct VPU_FRAME *frame);
	void (*push_display) (void *ctx, struct VPU_FRAME *frame);
	struct VPU_FRAME *(*get_display) (void *ctx);
	void (*employ_frame) (void *ctx, struct VPU_FRAME *frame);
};

struct framemanager {
	struct VPU_FRAME *_frm_buf_base;
	RK_U32 frame_num;
	struct VPU_FRAME *empty_head;
	struct VPU_FRAME *empty_end;
	struct tsem_t empty_cnt;
	struct VPU_FRAME *display_head;
	struct VPU_FRAME *display_end;
	RK_U32 display_cnt;
	struct framemanager_ops *ops;
};

struct framemanager *create_framemanager_inst(void);
void release_framemanager_inst(struct framemanager *inst);
#endif
