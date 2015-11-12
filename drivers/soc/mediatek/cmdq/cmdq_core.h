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

#ifndef __CMDQ_CORE_H__
#define __CMDQ_CORE_H__

#include <linux/atomic.h>
#include <linux/clk.h>
#include <linux/clk-provider.h>
#include <linux/device.h>
#include <linux/list.h>
#include <linux/mutex.h>
#include <linux/printk.h>
#include <linux/platform_device.h>
#include <linux/spinlock.h>
#include <linux/time.h>

#include "cmdq_def.h"
#include "cmdq_device.h"
#include "cmdq_event.h"

#define CMDQ_MAX_THREAD_COUNT		16

/*
 * HW thread < CMDQ_MAX_HIGH_PRIORITY_THREAD_COUNT
 * is high-priority thread for display.
 */
#define CMDQ_MAX_HIGH_PRIORITY_THREAD_COUNT	6

#define CMDQ_MAX_RETRY_COUNT		1
#define CMDQ_MAX_TASK_IN_THREAD		16

/*
 * Maximum prefetch buffer size.
 * Unit is instructions.
 */
#define CMDQ_MAX_PREFETCH_INSTUCTION	240

#define CMDQ_INITIAL_CMD_BLOCK_SIZE	PAGE_SIZE
#define CMDQ_EMERGENCY_BLOCK_SIZE	(256 * 1024)
#define CMDQ_EMERGENCY_BLOCK_NUM	4
#define CMDQ_INST_SIZE			8 /* instruction is 64-bit */

#define CMDQ_MAX_LOOP_COUNT		1000000
#define CMDQ_MIN_AGE_VALUE		5

/*
 * cmdq_thread cookie value is from 0 to CMDQ_MAX_COOKIE_VALUE.
 * And, this value also be used as MASK.
 */
#define CMDQ_MAX_COOKIE_VALUE		0xffff
#define CMDQ_COOKIE_MASK		CMDQ_MAX_COOKIE_VALUE

#define CMDQ_ARG_A_SUBSYS_MASK		0x001f0000

#define CMDQ_DEFAULT_TIMEOUT_MS		1000
#define CMDQ_ACQUIRE_THREAD_TIMEOUT_MS	2000
#define CMDQ_PREALARM_TIMEOUT_MS	200
#define CMDQ_PREALARM_RETRY_COUNT	5

#define CMDQ_INVALID_THREAD		-1

#define CMDQ_DRIVER_DEVICE_NAME		"mtk_cmdq"

#define CMDQ_U32_PTR(x)			((u32 *)(unsigned long)x)

enum cmdq_eng {
	CMDQ_ENG_DISP_UFOE = 0,
	CMDQ_ENG_DISP_AAL,
	CMDQ_ENG_DISP_COLOR0,
	CMDQ_ENG_DISP_COLOR1,
	CMDQ_ENG_DISP_RDMA0,
	CMDQ_ENG_DISP_RDMA1,
	CMDQ_ENG_DISP_RDMA2,
	CMDQ_ENG_DISP_WDMA0,
	CMDQ_ENG_DISP_WDMA1,
	CMDQ_ENG_DISP_OVL0,
	CMDQ_ENG_DISP_OVL1,
	CMDQ_ENG_DISP_GAMMA,
	CMDQ_ENG_DISP_DSI0_CMD,
	CMDQ_ENG_DISP_DSI1_CMD,
	CMDQ_MAX_ENGINE_COUNT	/* ALWAYS keep at the end */
};

struct cmdq_command {
	struct cmdq_context	*cqctx;
	u32			scenario;
	/* task priority (NOT HW thread priority) */
	u32			priority;
	/* bit flag of used engines */
	u64			engine_flag;
	/*
	 * pointer of instruction buffer
	 * Use 64-bit for compatibility.
	 * This must point to an 64-bit aligned u32 array
	 */
	u64			va_base;
	/* size of instruction buffer, in bytes. */
	u32			block_size;
};

enum cmdq_clk {
	CMDQ_CLK_INFRA_GCE,
	CMDQ_CLK_NUM
};

enum cmdq_code {
	/* These are actual HW op code. */
	CMDQ_CODE_MOVE = 0x02,
	CMDQ_CODE_WRITE = 0x04,
	CMDQ_CODE_JUMP = 0x10,
	CMDQ_CODE_WFE = 0x20,	/* wait for event (and clear) */
	CMDQ_CODE_EOC = 0x40,	/* end of command */
};

enum cmdq_task_state {
	TASK_STATE_IDLE,	/* free task */
	TASK_STATE_BUSY,	/* task running on a thread */
	TASK_STATE_KILLED,	/* task process being killed */
	TASK_STATE_ERROR,	/* task execution error */
	TASK_STATE_DONE,	/* task finished */
	TASK_STATE_WAITING,	/* allocated but waiting for available thread */
};

struct cmdq_emergency_buffer {
	bool			used;
	void			*va;
	dma_addr_t		pa;
};

struct cmdq_task {
	struct cmdq_context	*cqctx;
	struct list_head	list_entry;

	/* state for task life cycle */
	enum cmdq_task_state	task_state;
	/* virtual address of command buffer */
	u32			*va_base;
	/* physical address of command buffer */
	dma_addr_t		mva_base;
	/* size of allocated command buffer */
	u32			buf_size;
	/* It points to an emergency buf if this task use it. */
	struct cmdq_emergency_buffer *emergency_buf;

	int			scenario;
	int			priority;
	u64			engine_flag;
	u32			command_size;
	u32			*cmd_end;
	int			reorder;
	/* HW thread ID; CMDQ_INVALID_THREAD if not running */
	int			thread;
	/* flag of IRQ received */
	int			irq_flag;
	/* async flush isr callback */
	cmdq_async_flush_cb	isr_cb;
	/* async flush isr callback data */
	void			*isr_data;
	/* async flush callback */
	cmdq_async_flush_cb	flush_cb;
	/* async flush callback data */
	void			*flush_data;
	/* work item when auto release is used */
	struct work_struct	auto_release_work;

	unsigned long long	submit; /* submit time */

	pid_t			caller_pid;
	char			caller_name[TASK_COMM_LEN];
};

struct cmdq_engine {
	int	curr_owner;
};

struct cmdq_thread {
	u32			task_count;
	u32			wait_cookie;
	u32			next_cookie;
	struct cmdq_task	*cur_task[CMDQ_MAX_TASK_IN_THREAD];

	/*
	 * true: thread is available to dispatch a task
	 * false: not available
	 *
	 * Thread increase task_count when attatch a task to it.
	 * Prevent 2 tasks, which uses different engines,
	 * acquire same HW thread.
	 *
	 * We need to align task attachment,
	 * so use lock to ensure atomic access.
	 */
	bool			allow_dispatch;
};

struct cmdq_write_addr {
	struct list_head	list_node;
	u32			count;
	void			*va;
	dma_addr_t		pa;
	pid_t			user;
};

struct cmdq_context {
	struct platform_device	*pdev;
	struct notifier_block	pm_notifier;

	/* device info */
	struct cmdq_device	cqdev;

	/*
	 * task information
	 * task_cache: struct cmdq_task object cache
	 * task_free_list: unused free tasks
	 * task_active_list: active tasks
	 * task_consume_wait_queue_item: task consumption work item
	 * task_auto_release_wq: auto-release workqueue
	 * task_consume_wq: task consumption workqueue (for queued tasks)
	 */
	struct kmem_cache	*task_cache;
	struct list_head	task_free_list;
	struct list_head	task_active_list;
	struct list_head	task_wait_list;
	struct work_struct	task_consume_wait_queue_item;
	struct workqueue_struct	*task_auto_release_wq;
	struct workqueue_struct	*task_consume_wq;
	u16			task_count[CMDQ_MAX_THREAD_COUNT];

	/* basic information */
	struct cmdq_engine	engine[CMDQ_MAX_ENGINE_COUNT];
	struct cmdq_thread	thread[CMDQ_MAX_THREAD_COUNT];

	/* mutex, spinlock, atomic */
	struct mutex		task_mutex;	/* for task list */
	struct mutex		clock_mutex;	/* for clock operation */
	spinlock_t		thread_lock;	/* for cmdq hardware thread */
	atomic_t		thread_usage;
	spinlock_t		exec_lock;	/* for exec task */

	/* suspend */
	bool			suspended;

	/* emergency buffer */
	spinlock_t			emergency_lock;
	struct cmdq_emergency_buffer	emergency_buf[CMDQ_EMERGENCY_BLOCK_NUM];

	/*
	 * notification
	 * wait_queue: for task done
	 * thread_dispatch_queue: for thread acquiring
	 */
	wait_queue_head_t	wait_queue[CMDQ_MAX_THREAD_COUNT];
	wait_queue_head_t	thread_dispatch_queue;

	/* ccf */
	struct clk		*clk_map[CMDQ_CLK_NUM];
};

struct cmdq_context *cmdq_core_initialize(struct platform_device *pdev);
void cmdq_core_deinitialize(struct platform_device *pdev);

int cmdq_suspend(struct device *dev);
int cmdq_resume(struct device *dev);
int cmdq_core_resumed_notifier(struct cmdq_context *cqctx);

void cmdq_core_handle_irq(struct cmdq_context *cqctx, int tid);

/* create CMDQ task and block wait for its completion */
int cmdq_core_submit_task(struct cmdq_command *command_desc);

/*
 * Create CMDQ task and no block wait for its completion.
 */
int cmdq_core_submit_task_async(struct cmdq_command *cmd_desc,
				struct cmdq_task **task_out);

int cmdq_core_wait_and_release_task(struct cmdq_task *task,
				    long timeout_jiffies);

int cmdq_core_release_task(struct cmdq_task *task);

/*
 * Register the task in the auto-release queue.
 * It will be released upon finishing.
 * You MUST NOT perform further operations on this task.
 */
int cmdq_core_auto_release_task(struct cmdq_task *task);

/* immediately set CMDQ event to 1 by CPU */
void cmdq_core_set_event(void __iomem *gce_base_va,
			 enum cmdq_event event);

int cmdq_subsys_from_phys_addr(struct cmdq_context *cqctx,
			       u32 phys_addr);

void cmdq_core_add_consume_task(struct cmdq_context *cqctx);

int cmdq_core_get_clk_map(struct cmdq_context *cqctx);
int cmdq_core_enable_ccf_clk(struct cmdq_context *cqctx,
			     enum cmdq_clk clk_enum);
int cmdq_core_disable_ccf_clk(struct cmdq_context *cqctx,
			      enum cmdq_clk clk_enum);

const char *cmdq_core_get_event_name(enum cmdq_event event);
void cmdq_core_reset_hw_events(struct cmdq_context *cqctx);

#endif	/* __CMDQ_CORE_H__ */
