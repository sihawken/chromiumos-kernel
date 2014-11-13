#include <linux/slab.h>
#include <linux/vmalloc.h>
#include <linux/sched.h>
#include <linux/stddef.h>

#include "rk3288_vpu_util.h"

struct rk_video_work {
	struct work_struct my_work;
	struct rk3288_vpu_context *ctx;
	struct rk3288_vpu_run_data *data;
};

#if 0
void rk3288_vpu_prepare_destination(struct rk3288_vpu_context *ctx,
		void *dst, size_t dst_size,
		struct v4l2_priv_ctrl_xxx_dst_hdr *header)
{
	/***
	 * TODO:
	 * process ctrl buffers
	 ***/
}
#endif

int rk3288_vpu_init(struct rk3288_vpu_dev *dev,
		struct rk3288_vpu_context *ctx,
		enum vpu_codec_mode type)
{
	enum VPU_CLIENT_TYPE client_type;

	memset(ctx, 0, sizeof(struct rk3288_vpu_context));
	ctx->dev = dev;
	ctx->type = type;

	ctx->work_queue = create_singlethread_workqueue("vpu work queue");
	if (ctx->work_queue == NULL) {
		vpu_err("create vpu work queue failed\n");
		goto failed;
	}

	ctx->session_id = vcodec_create_session();
	if (!ctx->session_id) {
		vpu_err("failed to create session!\n");
		goto failed;
	}

	switch (type) {
		case RK_VPU_CODEC_H264E:
		case RK_VPU_CODEC_VP8E:
			client_type = VPU_ENC;
			break;
		case RK_VPU_CODEC_H264D:
		case RK_VPU_CODEC_VP8D:
			client_type = VPU_DEC;
			break;
		default:
			client_type = VPU_TYPE_BUTT;
	}
	vcodec_set_client_type(client_type, ctx->session_id);

	return 0;

failed:

	rk3288_vpu_deinit(ctx);
	return -EINVAL;
}

void rk3288_vpu_deinit(struct rk3288_vpu_context *ctx)
{
	if (ctx->session_id) {
		vcodec_reclaim_session(ctx->session_id);
		ctx->session_id = 0;
	}

	if (ctx->work_queue != NULL) {
		destroy_workqueue(ctx->work_queue);
		ctx->work_queue = NULL;
	}
}

static void rockchip_vpu_task_func(struct work_struct *work)
{
	struct rk_video_work *my_work = container_of(work,
			struct rk_video_work,
			my_work);
	struct rk3288_vpu_context *ctx = my_work->ctx;
	struct rk3288_vpu_run_data *data = my_work->data;

	int ret = 0;

	/***
	 * TODO:
	 * (switch-case by type)
	 * 1,process rk3288_vpu_run_data, generate regs
	 * 2,send regs to hw(vcodec_set_reg)
	 * 3,get new regs from hw(vcodec_get_reg)
	 * 4,update rk3288_vpu_run_data
	 ***/
	rk3288_vpu_run_done(ctx, data, ret);
	kfree(my_work);
}

void rk3288_vpu_run(struct rk3288_vpu_context *ctx,
		struct rk3288_vpu_run_data *data)
{
	struct rk_video_work *work = NULL;

	work = kzalloc(sizeof(struct rk_video_work), GFP_KERNEL);
	if (work == NULL) {
		vpu_err("allocate failed\n");
		rk3288_vpu_run_done(ctx, data, -ENOMEM);
		return;
	}

	work->ctx = ctx;
	work->data = data;

	INIT_WORK(&work->my_work, rockchip_vpu_task_func);
	queue_work(ctx->work_queue, &work->my_work);
}
