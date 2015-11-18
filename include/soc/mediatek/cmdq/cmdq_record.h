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

#ifndef __CMDQ_RECORD_H__
#define __CMDQ_RECORD_H__

#include <linux/platform_device.h>
#include <linux/types.h>

#include "cmdq_def.h"
#include "cmdq_event.h"

struct cmdq_task;
struct cmdq_context;

struct cmdq_rec {
	struct cmdq_context	*cqctx;
	u64			engine_flag;
	int			scenario;
	u32			block_size; /* command size */
	void			*buf_ptr;
	u32			buf_size;
	/* running task after flush or start loop */
	struct cmdq_task	*running_task_ptr;
	/*
	 * HW thread priority
	 * high priority implies prefetch
	 */
	enum cmdq_hw_thread_priority	priority;
	bool			finalized;
	u32			prefetch_count;
};

/**
 * cmdq_rec_create() - create command queue recorder handle
 * @pdev:	platform device
 * @scenario:	command queue scenario
 * @handle_ptr:	command queue recorder handle pointer to retrieve cmdq_rec
 *
 * Return: 0 for success; else the error code is returned
 */
int cmdq_rec_create(struct platform_device *pdev,
		    enum cmdq_scenario scenario,
		    struct cmdq_rec **handle_ptr);

/**
 * cmdq_rec_reset() - reset command queue recorder commands
 * @handle:	the command queue recorder handle
 *
 * Return: 0 for success; else the error code is returned
 */
int cmdq_rec_reset(struct cmdq_rec *handle);

/**
 * cmdq_rec_disable_prefetch() - Append mark command to disable prefetch on
 *				 purpose. We don't have enable function since
 *				 prefetch is decided automatically.
 * @handle:	the command queue recorder handle
 *
 * Return: 0 for success; else the error code is returned
 */
int cmdq_rec_disable_prefetch(struct cmdq_rec *handle);

/**
 * cmdq_rec_write() - append write command to the command queue recorder
 * @handle:	the command queue recorder handle
 * @value:	the specified target register value
 * @addr:	the specified target register physical address
 *
 * Return: 0 for success; else the error code is returned
 */
int cmdq_rec_write(struct cmdq_rec *handle, u32 value, u32 addr);

/**
 * cmdq_rec_write_mask() - append write command with mask to the command queue
 *			   recorder
 * @handle:	the command queue recorder handle
 * @value:	the specified target register value
 * @addr:	the specified target register physical address
 * @mask:	the specified target register mask
 *
 * Return: 0 for success; else the error code is returned
 */
int cmdq_rec_write_mask(struct cmdq_rec *handle, u32 value,
			u32 addr, u32 mask);

/**
 * cmdq_rec_wait() - append wait command to the command queue recorder
 * @handle:	the command queue recorder handle
 * @event:	the desired event type to "wait and CLEAR"
 *
 * Return: 0 for success; else the error code is returned
 */
int cmdq_rec_wait(struct cmdq_rec *handle, enum cmdq_event event);

/**
 * cmdq_rec_flush() - trigger CMDQ to execute the recorded commands
 * @handle:	the command queue recorder handle
 *
 * Return: 0 for success; else the error code is returned
 *
 * Trigger CMDQ to execute the recorded commands. Note that this is a
 * synchronous flush function. When the function returned, the recorded
 * commands have been done.
 */
int cmdq_rec_flush(struct cmdq_rec *handle);

/**
 * cmdq_rec_flush_async() - trigger CMDQ to asynchronously execute the
 *			    recorded commands
 * @handle:	the command queue recorder handle
 *
 * Return: 0 for successfully start execution; else the error code is returned
 *
 * Trigger CMDQ to asynchronously execute the recorded commands. Note that this
 * is an ASYNC function. When the function returned, it may or may not be
 * finished. There is no way to retrieve the result.
 */
int cmdq_rec_flush_async(struct cmdq_rec *handle);

/**
 * cmdq_rec_flush_async_callback() - trigger CMDQ to asynchronously execute
 *				     the recorded commands and call back after
 *				     this flush is finished
 * @handle:	the command queue recorder handle
 * @callback:	called after flush is done
 * @data:	this data will pass back to callback
 *
 * Return: 0 for success; else the error code is returned
 *
 * Trigger CMDQ to asynchronously execute the recorded commands and call back
 * after this flush is finished. Note that this is an ASYNC function. When the
 * function returned, it may or may not be finished. The callback function is
 * called after all commands are done.
 */
int cmdq_rec_flush_async_callback(struct cmdq_rec *handle,
				  cmdq_async_flush_cb callback,
				  void *data);

/**
 * cmdq_rec_flush_async_isr_cb() - trigger CMDQ to asynchronously execute
 *				   the recorded commands and call back after
 *				   ISR is finished and this flush is finished
 * @handle:	the command queue recorder handle
 * @isr_cb:	called by ISR in the end of CMDQ ISR
 * @isr_data:	this data will pass back to isr_cb
 * @done_cb:	called after flush is done
 * @done_data:	this data will pass back to done_cb
 *
 * Return: 0 for success; else the error code is returned
 *
 * Trigger CMDQ to asynchronously execute the recorded commands and call back
 * after ISR is finished and this flush is finished. Note that this is an ASYNC
 * function. When the function returned, it may or may not be finished. The ISR
 * callback function is called in the end of ISR, and  the done callback
 * function is called after all commands are done.
 */
int cmdq_rec_flush_async_isr_cb(struct cmdq_rec *handle,
				cmdq_async_flush_cb isr_cb,
				void *isr_data,
				cmdq_async_flush_cb done_cb,
				void *done_data);

/**
 * cmdq_rec_dump_command() - dump command buffer to kernel log for debug
 *
 * @handle:	the command queue recorder handle
 *
 * Return: 0 for success; else the error code is returned
 */
int cmdq_rec_dump_command(struct cmdq_rec *handle);

/**
 * cmdq_rec_destroy() - destroy command queue recorder handle
 * @handle:	the command queue recorder handle
 */
void cmdq_rec_destroy(struct cmdq_rec *handle);

#endif	/* __CMDQ_RECORD_H__ */
