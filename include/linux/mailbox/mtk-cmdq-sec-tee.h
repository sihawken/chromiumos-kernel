/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

#ifndef __MTK_CMDQ_SEC_TEE_H__
#define __MTK_CMDQ_SEC_TEE_H__

#include <linux/types.h>
#include <linux/delay.h>
#include <linux/tee_drv.h>

/* context for tee vendor */
struct cmdq_sec_tee_context {
	/* Universally Unique Identifier of secure world */
	uint8_t			uuid[TEE_IOCTL_UUID_LEN];
	struct tee_context	*tee_context; /* basic context */
	uint32_t		session; /* session handle */
	struct tee_shm 		*shared_mem; /* shared memory */
};

void cmdq_sec_setup_tee_context(struct cmdq_sec_tee_context *tee);
s32 cmdq_sec_init_context(struct cmdq_sec_tee_context *tee);
s32 cmdq_sec_allocate_wsm(struct cmdq_sec_tee_context *tee, void **wsm_buffer, u32 size);
s32 cmdq_sec_free_wsm(struct cmdq_sec_tee_context *tee, void **wsm_buffer);
s32 cmdq_sec_open_session(struct cmdq_sec_tee_context *tee, void *wsm_buffer);
s32 cmdq_sec_execute_session(struct cmdq_sec_tee_context *tee, u32 cmd, s32 timeout_ms);

#endif	/* __MTK_CMDQ_SEC_TEE_H__ */
