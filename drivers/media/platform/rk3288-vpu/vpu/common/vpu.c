/*-----------------------------------------------------------------------------
--                                                                           --
--       This software is confidential and proprietary and may be used       --
--        only as expressly authorized by a licensing agreement from         --
--                                                                           --
--                            Rockchip Products Oy.                          --
--                                                                           --
--                   (C) COPYRIGHT 2013 ROCKCHIP PRODUCTS OY                 --
--                            ALL RIGHTS RESERVED                            --
--                                                                           --
--                 The entire notice above must be reproduced                --
--                  on all copies and should not be removed.                 --
--                                                                           --
-------------------------------------------------------------------------------
--
--  Description : System Wrapper Layer for Linux. Polling version.
--
-----------------------------------------------------------------------------
--
--  Version control information, please leave untouched.
--
--
-----------------------------------------------------------------------------*/
#define LOG_TAG "vpu"

#include <linux/slab.h>
#include <linux/vmalloc.h>
#include <linux/delay.h>
#include <linux/sched.h>

#include "vpu_global.h"
#include "include/vpu_type.h"
#include "vcodec_service.h"
#include "include/vpu.h"

static struct vpu_component *vpu_get_component(enum VPU_WORK_TYPE type);

/** vpu registers api */
int vpu_client_init(enum VPU_CLIENT_TYPE type)
{
	int session = vcodec_create_session();

	if (session != 0)
		vcodec_set_client_type(type, session);

	return session;
}

RK_S32 vpu_client_release(int socket)
{
	return vcodec_reclaim_session(socket);
}

RK_S32 vpu_client_send_reg(int socket, RK_U32 *regs, RK_U32 nregs)
{
	struct vpu_req req;

	nregs *= sizeof(RK_U32);
	req.req = regs;
	req.size = nregs;

	return vcodec_set_reg(&req, socket);
}

RK_S32 vpu_client_wait_result(int socket, RK_U32 *regs, RK_U32 nregs,
			      enum VPU_CMD_TYPE *cmd, RK_S32 *len)
{
	struct vpu_req req;
	int ret;

	nregs *= sizeof(RK_U32);
	req.req = regs;
	req.size = nregs;

	ret = vcodec_get_reg(&req, socket);
	if (ret) {
		VPU_DRV_ERR("VPUClient: ioctl VPU_IOC_GET_REG failed ret %d\n",
			    ret);
		*cmd = VPU_SEND_CONFIG_ACK_FAIL;
	} else {
		*cmd = VPU_SEND_CONFIG_ACK_OK;
	}
	return ret;
}

RK_S32 vpu_client_get_hw_cfg(int socket, RK_U32 *cfg, RK_U32 cfg_size)
{
	struct vpu_req req;

	req.req = cfg;
	req.size = cfg_size;

	return vcodec_get_hwcfg(&req, socket);
}

RK_S32 vpu_client_get_iommu_status()
{
	return 0;
}

static RK_S32 video_fill_hdr(RK_U8 *dst, RK_U8 *src, RK_U32 size,
			     RK_U32 time, RK_U32 type, RK_U32 num)
{
	struct VPU_BITSTREAM h;

	if ((NULL == dst) || (NULL == src)) {
		VPU_DRV_ERR("video_fill_hdr fail, input parameter invalid\n");
		return -1;
	}

	h._start_code = BSWAP(VPU_BITSTREAM_START_CODE);
	h._slice_length = BSWAP(size);
	h._slice_time.time_low = time;
	h._slice_time.time_high = 0;
	h._slice_type = BSWAP(type);
	h._slice_num = BSWAP(num);
	h._res[0] = 0;
	h._res[1] = 0;

	memcpy(dst, &h, sizeof(struct VPU_BITSTREAM));
	memcpy((uint8_t *)(dst + sizeof(struct VPU_BITSTREAM)), src, size);

	return 0;
}

/** vpu work api */
static void rockchip_vpu_task_func(struct work_struct *work)
{
	RK_U32 len = 0;
	int ret;
	int i;
	RK_U8 *strm = NULL;
	struct VPU_FRAME *frm = NULL;
	struct rk_video_work *my_work = container_of(work,
						     struct rk_video_work,
						     my_work);
	switch (my_work->ictx->type) {
	case VIDEO_WORK_TYPE_H264_DEC:
	case VIDEO_WORK_TYPE_VP8_DEC:
		{
			struct vpu_work_decode *dec_in
			    = (struct vpu_work_decode *)my_work->param;
			struct rk_vcodec_ctx *ctx
			    = (struct rk_vcodec_ctx *)my_work->ictx;
			RK_S64 time_id = (RK_S64) dec_in->input.time_id;
			struct vpu_work_done_input_ex ex;
			RK_U32 input_len = dec_in->input.len;

			if (ctx->type == VIDEO_WORK_TYPE_VP8_DEC) {
				strm = vmalloc(sizeof(struct VPU_BITSTREAM)
					       + dec_in->input.len);
				if (strm == NULL) {
					VPU_DRV_ERR("allocate failed\n");
					goto fail;
				}

				if (0 > video_fill_hdr(strm,
						       dec_in->input.
						       cookie.strm, input_len,
						       dec_in->input.time_id, 0,
						       0)) {
					VPU_DRV_ERR("fill header failed\n");
					goto fail;
				}

				input_len += sizeof(struct VPU_BITSTREAM);
			} else {
				strm = dec_in->input.cookie.strm;
			}

			do {
				frm = kzalloc(sizeof(struct VPU_FRAME),
					      GFP_KERNEL);
				if (frm == NULL) {
					VPU_DRV_ERR("allocate frame failed\n");
					goto fail;
				}

				len = 0;

				ret = ctx->dec_ops->dec_oneframe(ctx,
								 (RK_U8 *)frm,
								 &len, strm,
								 &input_len,
								 &time_id);
				if (ret < 0) {
					VPU_DRV_ERR("dec failed\n");
					goto fail;
				}

				if (len == sizeof(struct VPU_FRAME)) {
					struct vpu_work_done_pic_out pic;
					pic.frm = frm;
					pic.priv = ctx->priv;
					ctx->work_done
					    (VPU_WORK_DONE_TYPE_PIC_OUT, &pic);
				}
			} while (input_len > 3 &&
				 ctx->type == VIDEO_WORK_TYPE_H264_DEC);

			if (strm && ctx->type == VIDEO_WORK_TYPE_VP8_DEC)
				vfree(strm);

			ex.priv = dec_in->priv_in;
			ctx->work_done(VPU_WORK_DONE_TYPE_INPUT_EX, &ex);
		}
		break;
	case VIDEO_WORK_TYPE_H264_ENC:
	case VIDEO_WORK_TYPE_VP8_ENC:
		{
			struct vpu_work_encode *enc_in
			    = (struct vpu_work_encode *)my_work->param;
			struct rk_vcodec_ctx *ctx
			    = (struct rk_vcodec_ctx *)my_work->ictx;

			RK_U32 tm;
			bool sync;

			RK_U8 *outbuf = vmalloc(1 << 20);
			RK_U32 outlen = 0;

			ret = ctx->enc_ops->enc_oneframe(ctx, outbuf, &outlen,
							 enc_in->
							 planes[0].cookie.
							 phy_addr,
							 enc_in->
							 planes[1].cookie.
							 phy_addr,
							 enc_in->
							 planes[2].cookie.
							 phy_addr, &tm, &sync);
			if (ret < 0) {
				VPU_DRV_ERR("enc failed\n");
				break;
			}

			{
				struct vpu_work_done_strm_out strm_out;
				strm_out.strm = outbuf;
				strm_out.len = outlen;
				strm_out.priv = enc_in->priv_in;
				strm_out.key_frame = sync;

				ctx->work_done(VPU_WORK_DONE_TYPE_STRM_OUT,
					       &strm_out);

				vfree(outbuf);
			}

			switch (enc_in->type) {
			case RK_VIDEO_IO_TYPE_TRAN:
				for (i = 0; i < 3; i++) {
					struct vpumem_linear *vpumem
					    =
					    (struct vpumem_linear *)
					    enc_in->planes[i].priv_trans;
					if (vpumem) {
						vpu_free_linear(vpumem);
						kfree(vpumem);
					}
				}
			case RK_VIDEO_IO_TYPE_PHYS:
				{
					struct vpu_work_done_input_ex ex;
					ex.priv = enc_in->priv_in;
					ctx->work_done
					    (VPU_WORK_DONE_TYPE_INPUT_EX, &ex);
				}
				break;
			default:
				break;
			}
		}
		break;
	default:
		VPU_DRV_ERR("unknown vpu work type %d\n", my_work->ictx->type);
		break;
	}

	kfree(my_work->param);
	kfree(my_work);

	atomic_dec(&my_work->ictx->work_cnt);
	wake_up(&my_work->ictx->wait);

	return;

fail:
	if (strm != NULL && my_work->ictx->type == VIDEO_WORK_TYPE_VP8_DEC)
		vfree(strm);

	kfree(frm);

	kfree(my_work->param);
	kfree(my_work);

	atomic_dec(&my_work->ictx->work_cnt);
	wake_up(&my_work->ictx->wait);
}

static RK_S32 vpu_init_work(enum VPU_WORK_TYPE work_type,
	RK_S32 (*work_done)(enum VPU_WORK_DONE_TYPE done_type,
			    void *output),
			    void *param)
{
	RK_S32 ret = 0;
	struct rk_vcodec_ctx *ctx = NULL;
	struct vpu_component *comp = NULL;

	comp = vpu_get_component(work_type);

	if (comp == NULL) {
		VPU_DRV_ERR("can not find vpu compoennt type %d\n", work_type);
		return -ENOENT;
	}

	ctx = comp->ops->alloc_ctx();

	if (ctx == NULL) {
		VPU_DRV_ERR("create vpu context failed\n");
		return -ENOMEM;
	}

	if (work_type < VIDEO_WORK_TYPE_H264_ENC) {
		struct vpu_init_work_param_decoder *dec_param =
		    (struct vpu_init_work_param_decoder *)param;
		if (dec_param == NULL) {
			VPU_DRV_ERR("_invalidate paramter\n");
			return -EINVAL;
		}

		ctx->priv = dec_param->priv;
		ret = ctx->dec_ops->init(ctx);
		dec_param->vpu_ctx = ctx;
	} else {
		struct vpu_init_work_param_encoder *enc_param =
		    (struct vpu_init_work_param_encoder *)param;
		if (enc_param == NULL) {
			VPU_DRV_ERR("_invalidate paramter\n");
			return -EINVAL;
		}

		ctx->priv = enc_param->priv;
		ret =
		    ctx->enc_ops->init(ctx, enc_param->enc_parms,
				       enc_param->a_out_buffer,
				       enc_param->a_output_length);
		enc_param->vpu_ctx = ctx;
	}

	if (ret < 0) {
		VPU_DRV_ERR("vpu init failed\n");
		comp->ops->free_ctx(ctx);
		return -EINVAL;
	}

	ctx->vpu_wq = create_singlethread_workqueue("vpu work queue");
	if (ctx->vpu_wq == NULL) {
		VPU_DRV_ERR("create vpu work queue failed\n");
		comp->ops->free_ctx(ctx);
		return -EINVAL;
	}

	atomic_set(&ctx->work_cnt, 0);
	init_waitqueue_head(&ctx->wait);

	ctx->work_done = work_done;
	ctx->type = work_type;

	return 0;
}

static RK_S32 vpu_send_cmd(struct rk_vcodec_ctx *ctx, enum VPU_API_CMD cmd,
			   void *param_in, void *param_out)
{
	switch (ctx->type) {
	case VIDEO_WORK_TYPE_H264_DEC:
	case VIDEO_WORK_TYPE_VP8_DEC:
		return ctx->dec_ops->perform(ctx, cmd, param_in, param_out);
	case VIDEO_WORK_TYPE_H264_ENC:
		return ctx->enc_ops->perform(ctx, cmd, param_in, param_out);
	default:
		return -1;
	}
}

static RK_S32 vpu_send_work(struct rk_vcodec_ctx *ctx, void *param)
{
	int ret = 0;
	struct rk_video_work *work = NULL;

	work = kzalloc(sizeof(struct rk_video_work), GFP_KERNEL);
	if (work == NULL) {
		VPU_DRV_ERR("allocate failed\n");
		return -ENOMEM;
	}

	INIT_WORK(&work->my_work, rockchip_vpu_task_func);
	work->ictx = ctx;

	switch (ctx->type) {
	case VIDEO_WORK_TYPE_H264_DEC:
	case VIDEO_WORK_TYPE_VP8_DEC:
		{
			struct vpu_work_decode *input
			    = kzalloc(sizeof(struct vpu_work_decode),
				      GFP_KERNEL);

			memcpy(input, param, sizeof(struct vpu_work_decode));
			work->param = input;
		}
		break;
	case VIDEO_WORK_TYPE_H264_ENC:
	case VIDEO_WORK_TYPE_VP8_ENC:
		{
			struct vpu_work_encode *input
			    = kzalloc(sizeof(struct vpu_work_encode),
				      GFP_KERNEL);
			if (input == NULL) {
				VPU_DRV_ERR("allocate failed\n");
				return -ENOMEM;
			}

			memcpy(input, param, sizeof(struct vpu_work_encode));
			if (input->type == RK_VIDEO_IO_TYPE_VIRT) {
				int i;
				for (i = 0; i < 3; i++) {
					struct vpumem_linear *vpumem;

					if (input->planes[i].len == 0)
						continue;

					vpumem =
					    kzalloc(sizeof
						    (struct vpumem_linear),
						    GFP_KERNEL);
					if (vpumem == NULL) {
						VPU_DRV_ERR
						    ("allocate failed\n");
						return -ENOMEM;
					}

					if (0 >
					    vpu_malloc_linear(vpumem,
							      input->
							      planes[i].len)) {
						VPU_DRV_ERR
						    ("allocate failed\n");
						kfree(vpumem);
						return -ENOMEM;
					}

					memcpy(vpumem->vir_addr,
					       input->planes[i].cookie.strm,
					       input->planes[i].len);

					input->planes[i].cookie.phy_addr =
					    vpumem->phy_addr;
					input->planes[i].priv_trans = vpumem;
				}
				input->type = RK_VIDEO_IO_TYPE_TRAN;
			}
			work->param = input;
		}
		break;
	default:
		VPU_DRV_ERR("unknown vpu work type %d\n", ctx->type);
		kfree(work);
		return -1;
	}

	ret = queue_work(ctx->vpu_wq, &work->my_work);
	if (ret < 0) {
		VPU_DRV_ERR("queue work failed\n");
		kfree(work);
	}

	atomic_inc(&ctx->work_cnt);

	return 0;
}

static RK_S32 vpu_finish_work(struct rk_vcodec_ctx *ctx)
{
	int ret;
	struct VPU_FRAME *frm = NULL;
	RK_U32 len = 0;

	ret =
	    wait_event_timeout(ctx->wait, atomic_read(&ctx->work_cnt) == 0,
			       msecs_to_jiffies(1000));
	if (atomic_read(&ctx->work_cnt) != 0) {
		VPU_DRV_ERR("error occur\n");
		return -EINVAL;
	}

	switch (ctx->type) {
	case VIDEO_WORK_TYPE_H264_DEC:
		while (1) {
			frm = kzalloc(sizeof(struct VPU_FRAME), GFP_KERNEL);
			len = 0;
			if (ctx->
			    dec_ops->flush_oneframe(ctx, (RK_U8 *)frm, &len)) {
				kfree(frm);
				break;
			} else {
				VPU_DRV_DBG("flush one frame frome dpb\n");

				if (len == sizeof(struct VPU_FRAME)) {
					struct vpu_work_done_pic_out pic;
					pic.frm = frm;
					pic.priv = ctx->priv;
					ctx->work_done
					    (VPU_WORK_DONE_TYPE_PIC_OUT, &pic);
				}
			}
		}
		break;
	default:
		break;
	}

	return 0;
}

static RK_S32 vpu_deinit_work(struct rk_vcodec_ctx *ctx)
{
	struct vpu_component *comp = NULL;

	if (ctx == NULL) {
		VPU_DRV_ERR("_invalidate input parameter\n");
		return -EINVAL;
	}

	comp = vpu_get_component(ctx->type);

	if (comp == NULL) {
		VPU_DRV_ERR("can not find vpu compoennt type %d\n", ctx->type);
		return -EINVAL;
	}

	destroy_workqueue(ctx->vpu_wq);

	if (ctx->type == VIDEO_WORK_TYPE_H264_DEC) {
		ctx->dec_ops->deinit(ctx);
		comp->ops->free_ctx(ctx);
	}

	return 0;
}

struct vpu_ops vpu_ops_impl = {
	.init = vpu_init_work,
	.send_cmd = vpu_send_cmd,
	.send_work = vpu_send_work,
	.finish_work = vpu_finish_work,
	.deinit = vpu_deinit_work,
};

struct vpu_ops *rk_vpu_get_ops()
{
	return &vpu_ops_impl;
}

/** vpu component api */
struct vpu_codec_global {
	struct list_head comp_list;
};

struct vpu_codec_global vpu_gbl;

RK_S32 vpu_component_register(struct vpu_component *comp)
{
	if (comp == NULL)
		return -EINVAL;

	INIT_LIST_HEAD(&comp->vpu_lnk);
	list_add_tail(&comp->vpu_lnk, &vpu_gbl.comp_list);

	return 0;
}

void vpu_component_unregister(struct vpu_component *comp)
{
	if (comp == NULL)
		return;

	list_del_init(&comp->vpu_lnk);
}

static struct vpu_component *vpu_get_component(enum VPU_WORK_TYPE type)
{
	struct vpu_component *comp, *n;

	list_for_each_entry_safe(comp, n, &vpu_gbl.comp_list, vpu_lnk) {
		if (comp->type == type)
			break;
	}

	if (comp == NULL || comp->type != type) {
		VPU_DRV_ERR("unknown work type %d\n", type);
		return NULL;
	}

	return comp;
}

static int __init vpu_global_init(void)
{
	INIT_LIST_HEAD(&vpu_gbl.comp_list);

	return 0;
}

static void __exit vpu_global_exit(void)
{
}

module_init(vpu_global_init);
module_exit(vpu_global_exit);
