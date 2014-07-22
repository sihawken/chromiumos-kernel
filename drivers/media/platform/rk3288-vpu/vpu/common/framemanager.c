/*****************************************************************************
		 File:
		frame.cpp
	Desription:
		frame management
	Author:
		Luo Ning
		Jian Huan
		2010-12-8 21:30:24
 *****************************************************************************/
#include <linux/slab.h>

#include "framemanager.h"

/*****************************************************************************
	Func:
		init
	Description:
		init frame
	Notice:
		allocate and initialize frame manager structure
		@framenum indicate the maximum frame number to allocate.
	Author:
		Jian Huan
		2010-12-6 15:19:53
 *****************************************************************************/
static void framemanager_push_empty(void *ctx, struct VPU_FRAME *frame);
static RK_S32 framemanager_init(void *ctx, RK_U32 framenum)
{
	struct framemanager *fmgr = (struct framemanager *)ctx;
	RK_U32 i;

	fmgr->_frm_buf_base = kzalloc(framenum * sizeof(struct VPU_FRAME),
			      GFP_KERNEL);
	if (fmgr->_frm_buf_base == NULL)
		return VPU_ERR;

	for (i = 0; i < framenum; i++)
		framemanager_push_empty(ctx, &fmgr->_frm_buf_base[i]);

	fmgr->frame_num = framenum;

	return VPU_OK;
}

/*****************************************************************************
	Func:
		push_empty
	Description:
		push empty frame struct to manager
	Notice:
		push the empty frame to framemanager queue
	Author:
		Jesan
		2010-12-13 15:10:00
 *****************************************************************************/
static void framemanager_push_empty(void *ctx, struct VPU_FRAME *frame)
{
	struct framemanager *fmgr = (struct framemanager *)ctx;
	if (tsem_read(&fmgr->empty_cnt)) {
		fmgr->empty_end->next_frame = frame;
		fmgr->empty_end = frame;
	} else {
		fmgr->empty_head = frame;
		fmgr->empty_end = frame;
	}
	frame->employ_cnt = 0;
	frame->next_frame = NULL;
	tsem_up(&fmgr->empty_cnt);
}

/*****************************************************************************
	Func:
		deinit
	Description:
		deinit frame manage structer
	Notice:
		release framemanager structure
	Author:
		Jian Huan
		2010-12-6 15:19:53
 *****************************************************************************/
static RK_S32 framemanager_deinit(void *ctx)
{
	struct framemanager *fmgr = (struct framemanager *)ctx;
	kfree(fmgr->_frm_buf_base);

	/*tsem_deinit(&fmgr->empty_cnt); */

	fmgr->_frm_buf_base = NULL;

	fmgr->frame_num = 0;

	return VPU_OK;
}

/*****************************************************************************
	Func:
		get_frame
	Description:
		malloc linear frame buffer and linked to related struct
		VPU_FRAME
	Author:
		Jian Huan
		Jesan
		2010-12-8  21:46:30
		2010-12-13 15:16:30
 *****************************************************************************/
static struct VPU_FRAME *framemanager_get_frame(void *ctx,
	RK_U32 size, void *priv)
{
	struct framemanager *fmgr = (struct framemanager *)ctx;
	struct VPU_FRAME *frame = NULL;
	RK_S32 status;
	RK_S32 timeout = 0x10;

	if (-ETIMEDOUT == tsem_timed_down(&fmgr->empty_cnt, timeout * 5)) {
		VPU_DRV_ERR("time out\n");
		return NULL;
	}

	frame = fmgr->empty_head;
	status = fmgr->ops->malloc_frame(ctx, frame, size, priv);

	if (status != VPU_OK)
		return NULL;
	if (frame->next_frame) {
		fmgr->empty_head = frame->next_frame;
		/*fmgr->empty_cnt--; */
	} else {
		fmgr->empty_head = NULL;
		fmgr->empty_end = NULL;
		/*fmgr->empty_cnt = 0; */
		tsem_reset(&fmgr->empty_cnt);
	}

	frame->employ_cnt = 1;
	return frame;
}

static void framemanager_push_display(void *ctx, struct VPU_FRAME *frame)
{
	struct framemanager *fmgr = (struct framemanager *)ctx;
	if (fmgr->display_cnt) {
		fmgr->display_end->next_frame = frame;
		fmgr->display_end = frame;
	} else {
		fmgr->display_head = frame;
		fmgr->display_end = frame;
	}
	frame->employ_cnt++;
	frame->next_frame = NULL;
	fmgr->display_cnt++;
}

static void framemanager_employ_frame(void *ctx, struct VPU_FRAME *frame)
{
	if (frame)
		frame->employ_cnt++;
}

static struct VPU_FRAME *framemanager_get_display(void *ctx)
{
	struct framemanager *fmgr = (struct framemanager *)ctx;
	struct VPU_FRAME *frame = NULL;

	if (fmgr->display_cnt) {
		frame = fmgr->display_head;
		if (frame->next_frame) {
			fmgr->display_head = frame->next_frame;
		} else {
			fmgr->display_head = NULL;
			fmgr->display_end = NULL;
		}
		fmgr->display_cnt--;
	}
	return frame;
}

/*****************************************************************************
	Func:
		malloc_frame
	Description:
		malloc a new empty frame
	Return:
		VPU_OK:		malloc sucessfully
		VPU_ERR:	malloc failed
	Author:
		Jian Huan
		2010-12-7 17:29:53
 *****************************************************************************/
static RK_S32 framemanager_malloc_frame(void *ctx, struct VPU_FRAME *frame,
					RK_U32 size, void *priv)
{
	RK_S32 status;
	/*RK_S32      timeout = 0xFF; */
	do {
		if (priv != NULL) {
			status =
			    vpu_malloc_from_pool(&frame->vpumem, size, priv);
			if (status != VPU_OK)
				return status;
		} else {
			status = vpu_malloc_linear(&frame->vpumem, size);
		}
		/*if(status != VPU_OK)
		   {
		   usleep(5000);
		   if(timeout-- < 0)
		   return status;
		   } */
	} while (status != VPU_OK);

	return status;
}

/*****************************************************************************
	Func:
		free_frame
	Description:
		malloc a new empty frame
	Return:
		VPU_OK:		malloc sucessfully
		VPU_ERR:	malloc failed
	Author:
		Jian Huan
		Jesan
		2010-12-7 17:29:53
		2010-12-13 15:30:30
 *****************************************************************************/
static RK_S32 framemanager_free_frame(void *ctx, struct VPU_FRAME *frame)
{
	struct framemanager *fmgr = (struct framemanager *)ctx;
	if (!frame)
		return 0;

	if (frame->employ_cnt <= 1) {
		/*if (frame->vpumem.offset)*/
		vpu_free_linear(&frame->vpumem);
		memset(frame, 0, sizeof(struct VPU_FRAME));
		fmgr->ops->push_empty(ctx, frame);
	} else {
		frame->employ_cnt--;
	}

	return VPU_OK;
}

static struct framemanager_ops frmmgr_ops = {
	.init = framemanager_init,
	.deinit = framemanager_deinit,
	.get_frame = framemanager_get_frame,
	.malloc_frame = framemanager_malloc_frame,
	.free_frame = framemanager_free_frame,
	.push_empty = framemanager_push_empty,
	.push_display = framemanager_push_display,
	.get_display = framemanager_get_display,
	.employ_frame = framemanager_employ_frame
};

struct framemanager *create_framemanager_inst()
{
	struct framemanager *ctx =
	    kzalloc(sizeof(struct framemanager), GFP_KERNEL);

	tsem_init(&ctx->empty_cnt, 0);

	ctx->ops = &frmmgr_ops;

	return ctx;
}

void release_framemanager_inst(struct framemanager *inst)
{
	RK_U32 i;

	if (inst->_frm_buf_base) {
		for (i = 0; i < inst->frame_num; i++) {
			if (inst->_frm_buf_base[i].vpumem.vir_addr)
				vpu_free_linear(&inst->_frm_buf_base[i].vpumem);
		}
		kfree(inst->_frm_buf_base);
	}

	kfree(inst);
}
