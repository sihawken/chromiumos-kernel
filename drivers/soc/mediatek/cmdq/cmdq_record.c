/*
 * Copyright (c) 2015 MediaTek Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/delay.h>
#include <linux/errno.h>
#include <linux/memory.h>
#include <linux/platform_device.h>
#include <linux/slab.h>

#include "cmdq_core.h"
#include "cmdq_debug.h"
#include "cmdq_platform.h"
#include "cmdq_record.h"
#include "cmdq_reg.h"
#include "cmdq_subsys.h"

static int cmdq_rec_realloc_cmd_buffer(struct cmdq_rec *handle, u32 size)
{
	void *new_buf;

	if (size <= handle->buf_size)
		return 0;

	new_buf = kzalloc(size, GFP_KERNEL);
	if (!new_buf)
		return -ENOMEM;

	if (handle->buf_ptr && handle->block_size > 0)
		memcpy(new_buf, handle->buf_ptr, handle->block_size);

	kfree(handle->buf_ptr);
	handle->buf_ptr = new_buf;
	handle->buf_size = size;

	return 0;
}

static struct cmdq_context *cmdq_rec_get_valid_ctx(struct cmdq_rec *handle)
{
	if (!handle) {
		pr_err("cmdq handle is NULL\n");
		return NULL;
	}

	if (!handle->cqctx)
		pr_err("cmdq context is NULL\n");

	return handle->cqctx;
}

static int cmdq_rec_stop_running_task(struct cmdq_rec *handle)
{
	int status;

	status = cmdq_core_release_task(handle->running_task_ptr);
	handle->running_task_ptr = NULL;
	return status;
}

int cmdq_rec_create(struct platform_device *pdev,
		    enum cmdq_scenario scenario,
		    struct cmdq_rec **handle_ptr)
{
	struct cmdq_rec *handle;
	struct cmdq_context *cqctx;
	struct device *dev = &pdev->dev;

	cqctx = platform_get_drvdata(pdev);
	if (!cqctx) {
		dev_err(dev, "cmdq context is NULL\n");
		return -EINVAL;
	}

	CMDQ_API("scenario=%d pid=%d\n", scenario, current->pid);

	if (scenario < 0 || scenario >= CMDQ_MAX_SCENARIO_COUNT) {
		dev_err(dev, "unknown scenario type %d\n", scenario);
		return -EINVAL;
	}

	handle = kzalloc(sizeof(u8 *) * sizeof(struct cmdq_rec),
			 GFP_KERNEL);
	if (!handle)
		return -ENOMEM;

	handle->cqctx = platform_get_drvdata(pdev);
	handle->scenario = scenario;
	handle->buf_ptr = NULL;
	handle->buf_size = 0;
	handle->block_size = 0;
	handle->engine_flag = cmdq_rec_flag_from_scenario(cqctx, scenario);
	handle->priority = CMDQ_THR_PRIO_NORMAL;
	handle->prefetch_count = 0;
	handle->finalized = false;
	handle->running_task_ptr = NULL;

	if (cmdq_rec_realloc_cmd_buffer(handle,
					CMDQ_INITIAL_CMD_BLOCK_SIZE)) {
		dev_err(dev, "alloc cmd buffer fail\n");
		kfree(handle);
		return -ENOMEM;
	}

	*handle_ptr = handle;

	CMDQ_API("success! handle=0x%p\n", handle);

	return 0;
}

static int cmdq_rec_mark(struct cmdq_rec *handle);

int cmdq_append_command(struct cmdq_rec *handle, enum cmdq_code code,
			u32 arg_a, u32 arg_b)
{
	int subsys;
	u32 *cmd_ptr;
	struct cmdq_context *cqctx;
	struct device *dev;

	/* subsys encoding position is different among platforms */
	const u32 subsys_bit = CMDQ_SUBSYS_LSB;

	if (!cmdq_rec_get_valid_ctx(handle))
		return -EFAULT;

	cqctx = handle->cqctx;
	dev = &cqctx->pdev->dev;
	cmd_ptr = (u32 *)((u8 *)handle->buf_ptr + handle->block_size);

	if (handle->finalized) {
		dev_err(dev,
			"already finalized record(cannot add more command)");
		dev_err(dev, "handle=0x%p, pid=%d\n", handle, current->pid);
		return -EBUSY;
	}

	/*
	 * check if we have sufficient buffer size
	 * we leave a 4 instruction (8 bytes each) margin.
	 */
	if ((handle->block_size + 32) >= handle->buf_size)
		if (cmdq_rec_realloc_cmd_buffer(handle,
						handle->buf_size * 2))
			return -ENOMEM;

	/*
	 * force insert MARKER if prefetch memory is full
	 * GCE deadlocks if we don't do so
	 */
	if (CMDQ_CODE_EOC != code &&
	    cmdq_core_should_enable_prefetch(handle->scenario)) {
		if (handle->prefetch_count >= CMDQ_MAX_PREFETCH_INSTUCTION) {
			CMDQ_MSG("%d > MAX_PREFETCH_INSTUCTION, ",
				 handle->prefetch_count);
			CMDQ_MSG("force insert disable prefetch marker\n");

			/* Mark END of prefetch section */
			cmdq_rec_disable_prefetch(handle);
			/* BEGING of next prefetch section */
			cmdq_rec_mark(handle);
		} else {
			/* prefetch enabled marker exist */
			if (handle->prefetch_count >= 1) {
				++handle->prefetch_count;
				CMDQ_MSG("handle->prefetch_count: %d, %s, %d\n",
					 handle->prefetch_count,
					 __func__, __LINE__);
			}
		}
	}

	/*
	 * we must re-calculate current PC
	 * because we may already insert MARKER inst.
	 */
	cmd_ptr = (u32 *)((u8 *)handle->buf_ptr + handle->block_size);

	CMDQ_MSG("0x%p CMD: 0x%p, op: 0x%02x, arg_a: 0x%08x, arg_b: 0x%08x\n",
		 handle, cmd_ptr, code, arg_a, arg_b);

	switch (code) {
	case CMDQ_CODE_READ:
		/*
		 * arg_a is the HW register address to read from
		 * arg_b is the register id to read into
		 * bit 54: arg_b type, 1 for GPR
		 */
		subsys = cmdq_subsys_from_phys_addr(cqctx, arg_a);
		*cmd_ptr++ = arg_b;
		*cmd_ptr++ = (CMDQ_CODE_READ << 24) | (arg_a & 0xffff) |
			     ((subsys & 0x1f) << subsys_bit) | (2 << 21);
		break;
	case CMDQ_CODE_MOVE:
		*cmd_ptr++ = arg_b;
		*cmd_ptr++ = CMDQ_CODE_MOVE << 24 | (arg_a & 0xffffff);
		break;
	case CMDQ_CODE_WRITE:
		subsys = cmdq_subsys_from_phys_addr(cqctx, arg_a);
		if (-1 == subsys) {
			dev_err(dev,
				"unsupported memory base address 0x%08x\n",
				arg_a);
			return -EFAULT;
		}

		*cmd_ptr++ = arg_b;
		*cmd_ptr++ = (CMDQ_CODE_WRITE << 24) | (arg_a & 0x0ffff) |
			     ((subsys & 0x01f) << subsys_bit);
		break;
	case CMDQ_CODE_JUMP:
		*cmd_ptr++ = arg_b;
		*cmd_ptr++ = (CMDQ_CODE_JUMP << 24) | (arg_a & 0x0ffffff);
		break;
	case CMDQ_CODE_WFE:
		/*
		 * bit 0-11: wait_value, 1
		 * bit 15: to_wait, true
		 * bit 31: to_update, true
		 * bit 16-27: update_value, 0
		 */
		*cmd_ptr++ = ((1 << 31) | (1 << 15) | 1);
		*cmd_ptr++ = (CMDQ_CODE_WFE << 24) | arg_a;
		break;
	case CMDQ_CODE_EOC:
		*cmd_ptr++ = arg_b;
		*cmd_ptr++ = (CMDQ_CODE_EOC << 24) | (arg_a & 0x0ffffff);
		break;
	default:
		return -EFAULT;
	}

	handle->block_size += CMDQ_INST_SIZE;

	return 0;
}

int cmdq_rec_reset(struct cmdq_rec *handle)
{
	struct cmdq_context *cqctx = cmdq_rec_get_valid_ctx(handle);

	if (!cqctx)
		return -EFAULT;

	CMDQ_API("handle=0x%p pid=%d\n", handle, current->pid);

	if (handle->running_task_ptr)
		cmdq_rec_stop_running_task(handle);

	handle->block_size = 0;
	handle->prefetch_count = 0;
	handle->finalized = false;

	return 0;
}

static int cmdq_rec_mark(struct cmdq_rec *handle)
{
	int status;

	/*
	 * bit 53: non-suspendable. set to 1 because we don't want
	 * CPU suspend this thread during pre-fetching.
	 * If CPU change PC, then there will be a mess,
	 * because prefetch buffer is not properly cleared.
	 * bit 48: do not increase CMD_COUNTER
	 *         (because this is not the end of the task)
	 * bit 20: prefetch_marker
	 * bit 17: prefetch_marker_en
	 * bit 16: prefetch_en
	 * bit 0:  irq_en (set to 0 since we don't want EOC interrupt)
	 */
	status = cmdq_append_command(handle, CMDQ_CODE_EOC,
				     (0x1 << (53 - 32)) | (0x1 << (48 - 32)),
				     0x00130000);
	if (status)
		return status;

	/*
	 * if we're in a prefetch region,
	 * this ends the region so set count to 0.
	 * otherwise we start the region by setting count to 1.
	 */
	handle->prefetch_count = 1;

	return 0;
}

int cmdq_rec_write(struct cmdq_rec *handle, u32 value, u32 addr)
{
	struct cmdq_context *cqctx = cmdq_rec_get_valid_ctx(handle);

	if (!cqctx)
		return -EFAULT;

	CMDQ_API("handle=0x%p pid=%d\n", handle, current->pid);

	return cmdq_append_command(handle, CMDQ_CODE_WRITE, addr, value);
}

int cmdq_rec_write_mask(struct cmdq_rec *handle, u32 value,
			u32 addr, u32 mask)
{
	int status;
	struct cmdq_context *cqctx = cmdq_rec_get_valid_ctx(handle);

	if (!cqctx)
		return -EFAULT;

	CMDQ_API("handle=0x%p pid=%d\n", handle, current->pid);

	if (mask != 0xffffffff) {
		status = cmdq_append_command(handle, CMDQ_CODE_MOVE, 0, ~mask);
		if (0 != status)
			return status;

		addr = addr | 0x1;
	}

	status = cmdq_append_command(handle, CMDQ_CODE_WRITE, addr, value);
	if (status)
		return status;

	return 0;
}

int cmdq_rec_wait(struct cmdq_rec *handle, enum cmdq_event event)
{
	struct cmdq_context *cqctx = cmdq_rec_get_valid_ctx(handle);

	if (!cqctx)
		return -EFAULT;

	CMDQ_API("handle=0x%p pid=%d\n", handle, current->pid);

	if (event == CMDQ_SYNC_TOKEN_INVALID || event >= CMDQ_SYNC_TOKEN_MAX ||
	    event < 0)
		return -EINVAL;

	return cmdq_append_command(handle, CMDQ_CODE_WFE, event, 0);
}

int cmdq_rec_disable_prefetch(struct cmdq_rec *handle)
{
	int status = 0;
	struct cmdq_context *cqctx = cmdq_rec_get_valid_ctx(handle);

	if (!cqctx)
		return -EFAULT;

	CMDQ_API("handle=0x%p pid=%d\n", handle, current->pid);

	if (!handle->finalized) {
		if (handle->prefetch_count > 0) {
			u32 arg_a, arg_b;

			/*
			 * with prefetch threads we should end with
			 * bit 48: no_inc_exec_cmds_cnt = 1
			 * bit 20: prefetch_mark = 1
			 * bit 17: prefetch_mark_en = 0
			 * bit 16: prefetch_en = 0
			 */
			arg_b = 0x00100000;
			arg_a = (0x1 << 16); /* not increse execute counter */
			/* since we're finalized, no more prefetch */
			handle->prefetch_count = 0;
			status = cmdq_append_command(handle, CMDQ_CODE_EOC,
						     arg_a, arg_b);
		}

		if (status)
			return status;
	}

	CMDQ_MSG("cmdq_rec_disable_prefetch, status:%d\n", status);
	return status;
}

int cmdq_rec_finalize_command(struct cmdq_rec *handle, bool loop)
{
	int status = 0;
	struct device *dev;

	if (!cmdq_rec_get_valid_ctx(handle))
		return -EFAULT;

	dev = &handle->cqctx->pdev->dev;

	if (!handle->finalized) {
		u32 arg_b;

		if ((handle->prefetch_count > 0) &&
		    cmdq_core_should_enable_prefetch(handle->scenario)) {
			dev_err(dev, "not insert prefetch disble marker ");
			dev_err(dev, "if prefetch enabled, prefetch_count:%d\n",
				handle->prefetch_count);
			cmdq_rec_dump_command(handle);

			status = -EFAULT;
			return status;
		}

		/* insert EOF instruction */
#ifdef DISABLE_LOOP_IRQ
		if (loop)
			/* no generate IRQ for loop thread to save power */
			arg_b = 0x0;
		else
#endif
			/* generate IRQ for each command iteration */
			arg_b = 0x1;
		status = cmdq_append_command(handle, CMDQ_CODE_EOC, 0, arg_b);
		if (status)
			return status;

		/* JUMP to loop to begin or as a scheduling mark(8) */
		status = cmdq_append_command(handle, CMDQ_CODE_JUMP, 0,
					     /* not absolute */
					     loop ? -handle->block_size : 8);
		if (status)
			return status;

		handle->finalized = true;
	}

	return status;
}

int cmdq_rec_flush(struct cmdq_rec *handle)
{
	int status;
	struct cmdq_command desc = { 0 };
	struct cmdq_context *cqctx = cmdq_rec_get_valid_ctx(handle);

	if (!cqctx)
		return -EFAULT;

	CMDQ_API("handle=0x%p pid=%d\n", handle, current->pid);

	status = cmdq_rec_finalize_command(handle, false);
	if (status)
		return status;

	CMDQ_MSG("Submit task scenario: %d, priority: %d, engine: 0x%llx, ",
		 handle->scenario, handle->priority, handle->engine_flag);
	CMDQ_MSG("buffer: 0x%p, size: %d\n",
		 handle->buf_ptr, handle->block_size);

	desc.cqctx = handle->cqctx;
	desc.scenario = handle->scenario;
	desc.priority = handle->priority;
	desc.engine_flag = handle->engine_flag;
	desc.va_base = handle->buf_ptr;
	desc.block_size = handle->block_size;
	return cmdq_core_submit_task(&desc);
}

int cmdq_rec_flush_async(struct cmdq_rec *handle)
{
	int status;
	struct cmdq_command desc = { 0 };
	struct cmdq_task *task;
	struct cmdq_context *cqctx = cmdq_rec_get_valid_ctx(handle);

	if (!cqctx)
		return -EFAULT;

	CMDQ_API("handle=0x%p pid=%d\n", handle, current->pid);

	status = cmdq_rec_finalize_command(handle, false);
	if (status)
		return status;

	desc.cqctx = handle->cqctx;
	desc.scenario = handle->scenario;
	desc.priority = handle->priority;
	desc.engine_flag = handle->engine_flag;
	desc.va_base = handle->buf_ptr;
	desc.block_size = handle->block_size;

	status = cmdq_core_submit_task_async(&desc, &task);

	CMDQ_MSG("%s scenario: %d, priority: %d, engine: 0x%llx, ",
		 __func__, handle->scenario, handle->priority,
		 handle->engine_flag);
	CMDQ_MSG("buffer: 0x%p, size: %d\n",
		 handle->buf_ptr, handle->block_size);

	if (task) {
		task->flush_cb = NULL;
		task->flush_data = NULL;
	}

	/* insert the task into auto-release queue */
	if (task)
		status = cmdq_core_auto_release_task(task);
	else
		status = -ENOMEM;

	return status;
}

static int cmdq_rec_flush_async_cb(struct cmdq_rec *handle,
				   cmdq_async_flush_cb isr_cb,
				   void *isr_data,
				   cmdq_async_flush_cb done_cb,
				   void *done_data)
{
	int status;
	struct cmdq_command desc = { 0 };
	struct cmdq_task *task;

	status = cmdq_rec_finalize_command(handle, false);
	if (status)
		return status;

	desc.cqctx = handle->cqctx;
	desc.scenario = handle->scenario;
	desc.priority = handle->priority;
	desc.engine_flag = handle->engine_flag;
	desc.va_base = handle->buf_ptr;
	desc.block_size = handle->block_size;

	status = cmdq_core_submit_task_async(&desc, &task);

	/*
	 * insert the callback here.
	 * note that, the task may be already completed at this point.
	 */
	if (task) {
		task->isr_cb = isr_cb;
		task->isr_data = isr_data;
		task->flush_cb = done_cb;
		task->flush_data = done_data;
	}

	CMDQ_MSG("%s scenario: %d, priority: %d, engine: 0x%llx, ",
		 __func__, handle->scenario, handle->priority,
		 handle->engine_flag);
	CMDQ_MSG("buffer: 0x%p, size: %d\n",
		 handle->buf_ptr, handle->block_size);

	/* insert the task into auto-release queue */
	if (task)
		status = cmdq_core_auto_release_task(task);
	else
		status = -ENOMEM;

	return status;
}

int cmdq_rec_flush_async_callback(struct cmdq_rec *handle,
				  cmdq_async_flush_cb callback,
				  void *data)
{
	struct cmdq_context *cqctx = cmdq_rec_get_valid_ctx(handle);

	if (!cqctx)
		return -EFAULT;

	CMDQ_API("handle=0x%p pid=%d\n", handle, current->pid);
	return cmdq_rec_flush_async_cb(handle, NULL, NULL, callback, data);
}

int cmdq_rec_flush_async_isr_cb(struct cmdq_rec *handle,
				cmdq_async_flush_cb isr_cb,
				void *isr_data,
				cmdq_async_flush_cb done_cb,
				void *done_data)
{
	struct cmdq_context *cqctx = cmdq_rec_get_valid_ctx(handle);

	if (!cqctx)
		return -EFAULT;

	CMDQ_API("handle=0x%p pid=%d\n", handle, current->pid);
	return cmdq_rec_flush_async_cb(handle, isr_cb, isr_data,
				       done_cb, done_data);
}

/* debug */
int cmdq_rec_dump_command(struct cmdq_rec *handle)
{
	int status = 0;
	struct cmdq_task *task;
	struct cmdq_context *cqctx = cmdq_rec_get_valid_ctx(handle);

	if (NULL == cqctx)
		return -EFAULT;

	CMDQ_API("handle=0x%p pid=%d\n", handle, current->pid);

	task = handle->running_task_ptr;
	if (task) {
		/* running, so dump from core task direct */
		status = cmdq_core_debug_dump_command(task);
	} else {
		/* not running, dump from rec->buf_ptr */
		const u32 *cmd_ptr = NULL;
		static char text_buf[128] = { 0 };
		int i = 0;

		CMDQ_LOG("======REC 0x%p command buffer:\n", handle->buf_ptr);
		print_hex_dump(KERN_ERR, "", DUMP_PREFIX_ADDRESS, 16, 4,
			       handle->buf_ptr, handle->block_size, false);

		CMDQ_LOG("======REC 0x%p command buffer END\n",
			 handle->buf_ptr);
		CMDQ_LOG("REC 0x%p command buffer TRANSLATED:\n",
			 handle->buf_ptr);
		for (i = 0, cmd_ptr = handle->buf_ptr; i < handle->block_size;
		     i += 8, cmd_ptr += 2) {
			cmdq_core_parse_instruction(cmd_ptr, text_buf, 128);
			CMDQ_LOG("%s", text_buf);
		}
		CMDQ_LOG("======REC 0x%p command END\n", handle->buf_ptr);

		return 0;
	}

	return status;
}

void cmdq_rec_destroy(struct cmdq_rec *handle)
{
	struct cmdq_context *cqctx = cmdq_rec_get_valid_ctx(handle);

	if (!cqctx)
		return;

	CMDQ_API("handle=0x%p pid=%d\n", handle, current->pid);

	if (handle->running_task_ptr)
		cmdq_rec_stop_running_task(handle);

	/* free command buffer */
	kfree(handle->buf_ptr);
	handle->buf_ptr = NULL;

	/* free command handle */
	kfree(handle);
}
