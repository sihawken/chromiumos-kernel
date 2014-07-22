#ifndef __VPU_H__
#define __VPU_H__

#include <linux/workqueue.h>
#include <linux/mm.h>

#include "vpu_type.h"
#include "../vpu_global.h"

struct rk_video_work {
	struct work_struct my_work;

	struct rk_vcodec_ctx *ictx;
	void *priv;
	void *param; /* @param prototype according to VPU_WORK_TYPE */
};

RK_S32 vpu_client_init(enum VPU_CLIENT_TYPE type);
RK_S32 vpu_client_release(int socket);
RK_S32 vpu_client_send_reg(int socket, RK_U32 *regs, RK_U32 nregs);
RK_S32 vpu_client_wait_result(int socket, RK_U32 *regs, RK_U32 nregs,
			      enum VPU_CMD_TYPE *cmd, RK_S32 *len);
RK_S32 vpu_client_get_hw_cfg(int socket, RK_U32 *cfg, RK_U32 cfg_size);
RK_S32 vpu_client_get_iommu_status(void);

struct vpu_component_ops {
	struct rk_vcodec_ctx *(*alloc_ctx) (void);
	void (*free_ctx) (struct rk_vcodec_ctx *ctx);
};

struct vpu_component {
	enum VPU_WORK_TYPE type;
	struct vpu_component_ops *ops;
	struct list_head vpu_lnk;
};

RK_S32 vpu_component_register(struct vpu_component *comp);
void vpu_component_unregister(struct vpu_component *comp);

#define ctx_to_codec(ctx, type) container_of(ctx, type, ctx)

#endif				/* __VPU_H__ */
