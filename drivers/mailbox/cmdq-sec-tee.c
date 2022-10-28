// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

#include <linux/soc/mediatek/mtk-cmdq.h>
#include <linux/math64.h>
#include <linux/sched/clock.h>

#include "linux/mailbox/cmdq-sec-tee.h"

#define UUID_STR "09010000000000000000000000000000"

/* lock to protect atomic secure task execution */
static DEFINE_MUTEX(gCmdqSecExecLock);

/***********add from k2  START ***********/
void cmdq_sec_lock_secure_path(void)
{
	mutex_lock(&gCmdqSecExecLock);
	smp_mb();	/*memory barrier*/
}

void cmdq_sec_unlock_secure_path(void)
{
	mutex_unlock(&gCmdqSecExecLock);
}

void cmdq_sec_setup_tee_context(struct cmdq_sec_tee_context *tee)
{
	/* 09010000 0000 0000 0000000000000000 */
	memset(tee->uuid, 0, sizeof(tee->uuid));
	tee->uuid[0] = 0x9;
	tee->uuid[1] = 0x1;
}

#if IS_ENABLED(CONFIG_TEE)
static int tee_dev_match(struct tee_ioctl_version_data *t, const void *v)
{
#if IS_ENABLED(CONFIG_OPTEE)
	if (t->impl_id == TEE_IMPL_ID_OPTEE)
		return 1;
#endif
	return 0;
}
#endif

s32 cmdq_sec_init_context(struct cmdq_sec_tee_context *tee)
{
	s32 status;

#if IS_ENABLED(CONFIG_TEE)
	tee->tee_context = tee_client_open_context(NULL, tee_dev_match, NULL, NULL);
#endif
	if (tee->tee_context)
		status = 0;
	else
		status = -EINVAL;

	pr_info("[%s][%d]status=%d\n", __func__, __LINE__, status);

	return status;
}

s32 cmdq_sec_deinit_context(struct cmdq_sec_tee_context *tee)
{
#if IS_ENABLED(CONFIG_TEE)
	if (tee)
		tee_client_close_context(tee->tee_context);
#endif
	return 0;
}

s32 cmdq_sec_allocate_wsm(struct cmdq_sec_tee_context *tee, void **wsm_buffer, u32 size)
{
	void *buffer;

	if (!wsm_buffer)
		return -EINVAL;

	if (!size)
		size = 8;

	buffer = kmalloc(size, GFP_KERNEL);
	if (buffer == NULL)
		return -EINVAL;

#if IS_ENABLED(CONFIG_TEE)
	tee->shared_mem = tee_shm_register_kernel_buf(tee->tee_context,
						      (unsigned long)buffer,
						      size);
#endif
	if (tee->shared_mem == NULL) {
		kfree(buffer);
		return -EINVAL;
	}

	*wsm_buffer = buffer;

	return 0;
}

s32 cmdq_sec_free_wsm(struct cmdq_sec_tee_context *tee, void **wsm_buffer)
{
	if (!wsm_buffer)
		return -EINVAL;

#if IS_ENABLED(CONFIG_TEE)
	tee_shm_put(tee->shared_mem);
#endif
	tee->shared_mem = NULL;
	kfree(*wsm_buffer);
	*wsm_buffer = NULL;

	return 0;
}

s32 cmdq_sec_open_session(struct cmdq_sec_tee_context *tee, void *wsm_buffer)
{
	struct tee_ioctl_open_session_arg osarg;
	struct tee_param params;
	int rc = 0;

	if (!wsm_buffer)
		return -EINVAL;

	memset(&params, 0, sizeof(struct tee_param));

	memset(&osarg, 0, sizeof(osarg));
	osarg.num_params = 1;
	memcpy(osarg.uuid, tee->uuid, sizeof(osarg.uuid));
	osarg.clnt_login = 0;
#if IS_ENABLED(CONFIG_TEE)
	rc = tee_client_open_session(tee->tee_context, &osarg, &params);
#endif
	if (rc)
		return -EINVAL;

	if (!osarg.ret)
		tee->session = osarg.session;

	return 0;
}

s32 cmdq_sec_close_session(struct cmdq_sec_tee_context *tee)
{
#if IS_ENABLED(CONFIG_TEE)
	tee_client_close_session(tee->tee_context, tee->session);
#endif
	return 0;
}

s32 cmdq_sec_execute_session(struct cmdq_sec_tee_context *tee, u32 cmd, s32 timeout_ms)
{
	s32 status;
	struct tee_ioctl_invoke_arg ivarg;
	struct tee_param params;
	u64 ts = sched_clock();
	int rc = 0;

	cmdq_sec_lock_secure_path();

	memset(&params, 0, sizeof(struct tee_param));
	params.attr = TEE_IOCTL_PARAM_ATTR_TYPE_MEMREF_INOUT;
	params.u.memref.shm = tee->shared_mem;
	params.u.memref.shm_offs = 0;
	params.u.memref.size = tee->shared_mem->size;

	memset(&ivarg, 0, sizeof(ivarg));
	ivarg.num_params = 1;
	ivarg.session = tee->session;
	ivarg.func = cmd;

#if IS_ENABLED(CONFIG_TEE)
	rc = tee_client_invoke_func(tee->tee_context, &ivarg, &params);
#endif
	if (rc) {
		pr_err("tee_client_invoke_func failed, ret=%d\n", rc);
		return -EINVAL;
	}

	status = ivarg.ret;

	cmdq_sec_unlock_secure_path();

	ts = div_u64(sched_clock() - ts, 1000000);

	if (status != 0)
		pr_err(	"[SEC]execute: TEEC_InvokeCommand:%u err:%d cost:%lluus", cmd, status, ts);
	else if (ts > timeout_ms)
		pr_err(	"[SEC]execute: TEEC_InvokeCommand:%u ret:%d cost:%lluus", cmd, status, ts);
	else
		pr_debug("[SEC]execute: TEEC_InvokeCommand:%u ret:%d cost:%lluus", cmd, status, ts);

	return status;
}

