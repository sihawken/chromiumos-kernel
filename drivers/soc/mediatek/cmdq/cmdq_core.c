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

#include <linux/atomic.h>
#include <linux/clk.h>
#include <linux/clk-provider.h>
#include <linux/delay.h>
#include <linux/dma-mapping.h>
#include <linux/errno.h>
#include <linux/ftrace.h>
#include <linux/kernel.h>
#include <linux/kthread.h>
#include <linux/memory.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/sched.h>
#include <linux/seq_file.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/uaccess.h>
#include <linux/vmalloc.h>
#include <linux/workqueue.h>

#include "cmdq_core.h"
#include "cmdq_device.h"
#include "cmdq_platform.h"
#include "cmdq_reg.h"
#include "cmdq_subsys.h"

static void cmdq_core_handle_error(struct cmdq_context *cqctx,
				   int thread,
				   int value);

static void cmdq_core_handle_done(struct cmdq_context *cqctx,
				  int thread,
				  int value);

static void cmdq_core_consume_waiting_list(struct work_struct *work);

static bool cmdq_core_verfiy_command_end(const struct cmdq_task *task);

static void cmdq_core_invalidate_hw_fetched_buffer(void __iomem *gce_base_va,
						   int thread);

static u32 cmdq_get_cookie_cnt(void __iomem *gce_base_va, int tid)
{
	u32 cnt;

	cnt = cmdq_reg_read1_calc_offset
		(gce_base_va, CMDQ_THR_EXEC_CNT_OFFSET, tid);
	cnt &= CMDQ_COOKIE_MASK;
	return cnt;
}

static bool cmdq_core_init_emergency_buffer(struct cmdq_context *cqctx)
{
	int i, j;
	bool ret = true;
	struct device *dev = &cqctx->pdev->dev;
	struct cmdq_emergency_buffer *buf;

	memset(cqctx->emergency_buf, 0, sizeof(cqctx->emergency_buf));

	for (i = 0; i < ARRAY_SIZE(cqctx->emergency_buf); i++) {
		buf = &cqctx->emergency_buf[i];
		buf->va = dma_alloc_coherent(dev,
					     CMDQ_EMERGENCY_BLOCK_SIZE,
					     &buf->pa,
					     GFP_KERNEL);
		if (!buf->va) {
			dev_err(dev, "failed to alloc emergency buffer\n");
			ret = false;
			goto fail_alloc;
		}
		buf->used = false;
	}

fail_alloc:
	if (!ret) {
		for (j = 0; j < i ; j++) {
			buf = &cqctx->emergency_buf[i];
			dma_free_coherent(dev,
					  CMDQ_EMERGENCY_BLOCK_SIZE,
					  buf->va,
					  buf->pa);
		}
		memset(cqctx->emergency_buf, 0, sizeof(cqctx->emergency_buf));
	}

	return ret;
}

static bool cmdq_core_uninit_emergency_buffer(struct cmdq_context *cqctx)
{
	int i;
	struct device *dev = &cqctx->pdev->dev;
	struct cmdq_emergency_buffer *buf;

	for (i = 0; i < ARRAY_SIZE(cqctx->emergency_buf); i++) {
		buf = &cqctx->emergency_buf[i];
		dma_free_coherent(dev, CMDQ_EMERGENCY_BLOCK_SIZE,
				  buf->va, buf->pa);
		if (buf->used)
			dev_err(dev,
				"emergency buffer %d, 0x%p, 0x%p still in use\n",
				i, buf->va, &buf->pa);
	}
	memset(&cqctx->emergency_buf[0], 0, sizeof(cqctx->emergency_buf));

	return true;
}

/* allocate from emergency buffer */
static struct cmdq_emergency_buffer *
cmdq_core_alloc_emergency_buffer(struct cmdq_context *cqctx)
{
	int i;
	struct cmdq_emergency_buffer *buf = NULL;

	spin_lock(&cqctx->emergency_lock);
	for (i = 0; i < ARRAY_SIZE(cqctx->emergency_buf); i++) {
		/* find a free emergency buffer */
		if (!cqctx->emergency_buf[i].used &&
		    cqctx->emergency_buf[i].va) {
			buf = &cqctx->emergency_buf[i];
			buf->used = true;
			break;
		}
	}
	spin_unlock(&cqctx->emergency_lock);

	return buf;
}

/* free to emergency buffer */
static void cmdq_core_free_emergency_buffer(struct cmdq_context *cqctx,
					    struct cmdq_emergency_buffer *buf)
{
	spin_lock(&cqctx->emergency_lock);
	buf->used = false;
	spin_unlock(&cqctx->emergency_lock);
}

int cmdq_subsys_from_phys_addr(struct cmdq_context *cqctx, u32 phys_addr)
{
	const u32 msb = phys_addr >> 16;
	int subsys_id = cmdq_subsys_base_addr_to_id(msb);
	struct device *dev = &cqctx->pdev->dev;

	if (subsys_id == -1)
		dev_err(dev,
			"unrecognized subsys, msb=0x%04x, phys_addr:0x%08x\n",
			msb, phys_addr);

	return subsys_id;
}

/* for kmemcache, initialize variables of struct cmdq_task (without buffers) */
static void cmdq_core_task_ctor(void *param)
{
	struct cmdq_task *task = param;

	memset(task, 0, sizeof(*task));
	INIT_LIST_HEAD(&task->list_entry);
	task->task_state = TASK_STATE_IDLE;
	task->thread = CMDQ_INVALID_THREAD;
}

static void cmdq_task_free_task_command_buffer(struct cmdq_task *task)
{
	struct cmdq_context *cqctx = task->cqctx;
	struct device *dev = &cqctx->pdev->dev;

	if (task->va_base) {
		if (task->emergency_buf)
			cmdq_core_free_emergency_buffer(cqctx,
							task->emergency_buf);
		else
			dma_free_coherent(dev, task->buf_size,
					  task->va_base, task->mva_base);

		task->va_base = NULL;
		task->mva_base = 0;
		task->buf_size = 0;
		task->command_size = 0;
		task->cmd_end = NULL;
		task->emergency_buf = NULL;
	}
}

/*
 * Ensures size of command buffer of the given task
 * Existing buffer will be copied to new buffer.
 * This buffer is guaranteed to be physically continuous.
 * returns -ENOMEM if cannot allocate new buffer
 */
static int cmdq_core_task_realloc_buffer_size(struct cmdq_task *task,
					      u32 size)
{
	void *new_buf;
	dma_addr_t new_mva_base;
	u32 cmd_size;
	u32 *cmd_end;
	struct cmdq_context *cqctx = task->cqctx;
	struct device *dev = &cqctx->pdev->dev;
	struct cmdq_emergency_buffer *ebuf = NULL;

	if (task->va_base && task->buf_size >= size) {
		/* buffer size is already good, do nothing. */
		return 0;
	}

	/* allocate new buffer, try if we can alloc without reclaim */
	new_buf = dma_alloc_coherent(dev,
				     size,
				     &new_mva_base,
				     GFP_KERNEL | __GFP_NO_KSWAPD);

	/* if failed, try emergency buffer */
	if (!new_buf && size <= CMDQ_EMERGENCY_BLOCK_SIZE)
		ebuf = cmdq_core_alloc_emergency_buffer(cqctx);
	if (ebuf) {
		new_buf = ebuf->va;
		new_mva_base = ebuf->pa;
	}

	/* if failed, finally try reclaim */
	if (!new_buf)
		new_buf = dma_alloc_coherent(dev, size, &new_mva_base,
					     GFP_KERNEL);

	if (!new_buf) {
		dev_err(dev, "realloc cmd buffer of size %d failed\n", size);
		return -ENOMEM;
	}

	memset(new_buf, 0, size);

	/* copy and release old buffer */
	if (task->va_base)
		memcpy(new_buf, task->va_base, task->buf_size);

	/*
	 * we should keep track of cmd_end and cmd_size
	 * since they are cleared in free command buffer
	 */
	cmd_end = task->cmd_end;
	cmd_size = task->command_size;
	cmdq_task_free_task_command_buffer(task);

	/* attach the new buffer */
	task->va_base = (u32 *)new_buf;
	task->mva_base = new_mva_base;
	task->buf_size = size;
	task->cmd_end = cmd_end;
	task->command_size = cmd_size;
	task->emergency_buf = ebuf;

	return 0;
}

/* allocate and initialize struct cmdq_task and its command buffer */
static struct cmdq_task *cmdq_core_task_create(struct cmdq_context *cqctx)
{
	struct cmdq_task *task;
	int status;
	struct device *dev = &cqctx->pdev->dev;

	task = kmem_cache_alloc(cqctx->task_cache, GFP_KERNEL);
	task->cqctx = cqctx;
	status = cmdq_core_task_realloc_buffer_size
			(task, CMDQ_INITIAL_CMD_BLOCK_SIZE);
	if (status < 0) {
		dev_err(dev, "allocate command buffer failed\n");
		kmem_cache_free(cqctx->task_cache, task);
		task = NULL;
	}
	return task;
}

static void cmdq_core_reset_cmdq_engine(struct cmdq_context *cqctx)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(cqctx->engine); i++)
		cqctx->engine[i].curr_owner = CMDQ_INVALID_THREAD;
}

static void cmdq_core_reset_cmdq_thread(struct cmdq_context *cqctx)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(cqctx->thread); i++)
		cqctx->thread[i].allow_dispatch = true;
}

struct cmdq_context *cmdq_core_initialize(struct platform_device *pdev)
{
	int i;
	struct cmdq_context *cqctx;

	cqctx = devm_kzalloc(&pdev->dev, sizeof(*cqctx), GFP_KERNEL);

	/* save pdev */
	cqctx->pdev = pdev;

	/* initial cmdq device related data */
	if (cmdq_dev_init(cqctx)) {
		dev_err(&pdev->dev, "failed to init cmdq device\n");
		goto fail_dev;
	}

	/* initial mutex, spinlock, atomic */
	mutex_init(&cqctx->task_mutex);
	mutex_init(&cqctx->clock_mutex);
	spin_lock_init(&cqctx->thread_lock);
	atomic_set(&cqctx->thread_usage, 0);
	spin_lock_init(&cqctx->exec_lock);
	spin_lock_init(&cqctx->emergency_lock);

	/* initial wait queue for notification */
	for (i = 0; i < ARRAY_SIZE(cqctx->wait_queue); i++)
		init_waitqueue_head(&cqctx->wait_queue[i]);
	init_waitqueue_head(&cqctx->thread_dispatch_queue);

	/* some fields has non-zero initial value */
	cmdq_core_reset_cmdq_engine(cqctx);
	cmdq_core_reset_cmdq_thread(cqctx);

	/* create task pool */
	cqctx->task_cache =
		kmem_cache_create(CMDQ_DRIVER_DEVICE_NAME "_task",
				  sizeof(struct cmdq_task),
				  __alignof__(struct cmdq_task),
				  SLAB_POISON | SLAB_HWCACHE_ALIGN |
				  SLAB_RED_ZONE,
				  &cmdq_core_task_ctor);

	/* initialize task lists */
	INIT_LIST_HEAD(&cqctx->task_free_list);
	INIT_LIST_HEAD(&cqctx->task_active_list);
	INIT_LIST_HEAD(&cqctx->task_wait_list);
	INIT_WORK(&cqctx->task_consume_wait_queue_item,
		  cmdq_core_consume_waiting_list);

	/* initialize emergency buffer */
	if (!cmdq_core_init_emergency_buffer(cqctx)) {
		dev_err(&pdev->dev, "failed to init emergency buf\n");
		goto fail_emergency_buf;
	}

	cqctx->task_auto_release_wq =
		alloc_ordered_workqueue("%s", WQ_MEM_RECLAIM | WQ_HIGHPRI,
					"cmdq_auto_release");
	cqctx->task_consume_wq =
		alloc_ordered_workqueue("%s", WQ_MEM_RECLAIM | WQ_HIGHPRI,
					"cmdq_task");

	return cqctx;

fail_emergency_buf:
	destroy_workqueue(cqctx->task_auto_release_wq);
	destroy_workqueue(cqctx->task_consume_wq);
	kmem_cache_destroy(cqctx->task_cache);

fail_dev:
	devm_kfree(&pdev->dev, cqctx);

	return NULL;
}

/* This func should be inside cqctx->task_mutex mutex */
static void cmdq_core_release_task_unlocked(struct cmdq_task *task)
{
	struct cmdq_context *cqctx = task->cqctx;

	task->task_state = TASK_STATE_IDLE;
	task->thread = CMDQ_INVALID_THREAD;

	cmdq_task_free_task_command_buffer(task);

	/* remove from active/waiting list */
	list_del_init(&task->list_entry);
	/* insert into free list. Currently we don't shrink free list. */
	list_add_tail(&task->list_entry, &cqctx->task_free_list);
}

static void cmdq_core_release_task_internal(struct cmdq_task *task)
{
	struct cmdq_context *cqctx = task->cqctx;

	mutex_lock(&cqctx->task_mutex);
	cmdq_core_release_task_unlocked(task);
	mutex_unlock(&cqctx->task_mutex);
}

static struct cmdq_task *cmdq_core_find_free_task(struct cmdq_context *cqctx)
{
	struct cmdq_task *task;

	mutex_lock(&cqctx->task_mutex);

	/*
	 * Pick from free list first;
	 * create one if there is no free entry.
	 */
	if (list_empty(&cqctx->task_free_list)) {
		task = cmdq_core_task_create(cqctx);
	} else {
		task = list_first_entry(&cqctx->task_free_list,
					struct cmdq_task, list_entry);
		/* remove from free list */
		list_del_init(&task->list_entry);
	}

	mutex_unlock(&cqctx->task_mutex);

	return task;
}

static void cmdq_core_reorder_task_array(struct cmdq_thread *cq_td,
					 int prev_id)
{
	int loop, next_id, search_loop, search_id;
	int reorder_count = 0;

	next_id = prev_id + 1;
	for (loop = 1; loop < (CMDQ_MAX_TASK_IN_THREAD - 1);
	     loop++, next_id++) {
		if (next_id >= CMDQ_MAX_TASK_IN_THREAD)
			next_id = 0;

		if (cq_td->cur_task[next_id])
			break;

		search_id = next_id + 1;
		for (search_loop = (loop + 1);
		     search_loop < CMDQ_MAX_TASK_IN_THREAD;
		     search_loop++, search_id++) {
			if (search_id >= CMDQ_MAX_TASK_IN_THREAD)
				search_id = 0;

			if (cq_td->cur_task[search_id]) {
				cq_td->cur_task[next_id] =
					cq_td->cur_task[search_id];
				cq_td->cur_task[search_id] = NULL;
				if ((search_loop - loop) > reorder_count)
					reorder_count = search_loop - loop;

				break;
			}
		}

		if ((cq_td->cur_task[next_id]->cmd_end[0] == 0x10000000) &&
		    (cq_td->cur_task[next_id]->cmd_end[-1] == 0x00000008)) {
			/* We reached the last task */
			break;
		}
	}

	cq_td->next_cookie -= reorder_count;
}

static int cmdq_core_sync_command(struct cmdq_task *task,
				  struct cmdq_command *cmd_desc)
{
	int status = 0;
	struct cmdq_context *cqctx = task->cqctx;
	struct device *dev = &cqctx->pdev->dev;
	u32 size;

	size = task->command_size + CMDQ_INST_SIZE;
	status = cmdq_core_task_realloc_buffer_size(task, size);
	if (status < 0) {
		dev_err(dev, "failed to realloc command buffer\n");
		dev_err(dev, "task=0x%p, request size=%d\n", task, size);
		return status;
	}

	/* copy the commands to our DMA buffer */
	memcpy(task->va_base,
	       CMDQ_U32_PTR(cmd_desc->va_base),
	       cmd_desc->block_size);

	/* re-adjust cmd_end according to command_size */
	size = task->command_size / sizeof(task->va_base[0]);
	task->cmd_end = task->va_base + size - 1;

	return status;
}

static struct cmdq_task *cmdq_core_acquire_task(struct cmdq_command *cmd_desc)
{
	int status;
	struct cmdq_task *task;
	struct cmdq_context *cqctx = cmd_desc->cqctx;
	struct device *dev = &cqctx->pdev->dev;

	task = cmdq_core_find_free_task(cqctx);
	if (!task) {
		dev_err(dev, "can't acquire task info\n");
		return NULL;
	}

	/* initialize field values */
	task->scenario = cmd_desc->scenario;
	task->priority = cmd_desc->priority;
	task->engine_flag = cmd_desc->engine_flag;
	task->task_state = TASK_STATE_WAITING;
	task->reorder = 0;
	task->thread = CMDQ_INVALID_THREAD;
	task->irq_flag = 0x0;
	task->command_size = cmd_desc->block_size;

	/* store caller info for debug */
	if (current) {
		task->caller_pid = current->pid;
		memcpy(task->caller_name, current->comm,
		       sizeof(current->comm));
	}

	status = cmdq_core_sync_command(task, cmd_desc);
	if (status < 0) {
		dev_err(dev, "fail to sync command\n");
		cmdq_core_release_task_internal(task);
		return NULL;
	}

	/* insert into waiting list to process */
	mutex_lock(&cqctx->task_mutex);
	if (task) {
		struct list_head *in_item = &cqctx->task_wait_list;
		struct cmdq_task *cq_tsk = NULL;
		struct list_head *p = NULL;

		task->submit = sched_clock();

		/*
		 * add to waiting list, keep it sorted by priority
		 * so that we add high-priority tasks first.
		 */
		list_for_each(p, &cqctx->task_wait_list) {
			cq_tsk = list_entry(p, struct cmdq_task, list_entry);
			/*
			 * keep the list sorted.
			 * higher priority tasks are inserted
			 * in front of the queue
			 */
			if (cq_tsk->priority < task->priority)
				break;

			in_item = p;
		}

		list_add(&task->list_entry, in_item);
	}
	mutex_unlock(&cqctx->task_mutex);

	return task;
}

static int cmdq_core_enable_common_clock_locked(struct cmdq_context *cqctx,
						const bool enable)
{
	int ret = 0;
	struct device *dev = &cqctx->pdev->dev;

	/* CMDQ(GCE) clock */
	if (enable) {
		if (atomic_read(&cqctx->thread_usage) == 0) {
			ret = cmdq_core_enable_gce_clock_locked_impl
				(cqctx, enable);
			if (ret) {
				dev_err(dev, "failed to enable clk\n");
				goto back;
			}
			cmdq_core_reset_hw_events(cqctx);
		}
		atomic_inc(&cqctx->thread_usage);
	} else {
		atomic_dec(&cqctx->thread_usage);
		if (atomic_read(&cqctx->thread_usage) <= 0)
			ret = cmdq_core_enable_gce_clock_locked_impl
				(cqctx, enable);
			if (ret)
				dev_err(dev, "failed to disable clk\n");
	}

back:
	return ret;
}

static int cmdq_core_enable_clock(struct cmdq_context *cqctx)
{
	return cmdq_core_enable_common_clock_locked(cqctx, true);
}

static int cmdq_core_disable_clock(struct cmdq_context *cqctx)
{
	return cmdq_core_enable_common_clock_locked(cqctx, false);
}

static int cmdq_core_find_a_free_hw_thread(struct cmdq_context *cqctx,
					   u32 scenario)
{
	struct cmdq_thread *cqtd;
	int tid;
	u32 next_cookie;
	struct device *dev = &cqctx->pdev->dev;

	cqtd = cqctx->thread;
	tid = cmdq_core_get_thread_index_from_scenario(scenario);

	/*
	 * Currently, we only support disp,
	 * so it's error if tid is CMDQ_INVALID_THREAD.
	 */
	if (tid == CMDQ_INVALID_THREAD) {
		dev_err(dev, "got CMDQ_INVALID_THREAD!!!\n");
		return tid;
	}

	/*
	 * make sure the found thread has enough space for the task;
	 * cmdq_thread->cur_task has size limitation.
	 */
	if (cqtd[tid].task_count >= CMDQ_MAX_TASK_IN_THREAD)
		tid = CMDQ_INVALID_THREAD;

	next_cookie = cqtd[tid].next_cookie % CMDQ_MAX_TASK_IN_THREAD;
	if (cqtd[tid].cur_task[next_cookie])
		tid = CMDQ_INVALID_THREAD;

	return tid;
}

static int cmdq_core_acquire_thread(struct cmdq_context *cqctx, u32 scenario)
{
	int tid;

	mutex_lock(&cqctx->clock_mutex);
	tid = cmdq_core_find_a_free_hw_thread(cqctx, scenario);
	if (tid != CMDQ_INVALID_THREAD)
		cmdq_core_enable_clock(cqctx);
	mutex_unlock(&cqctx->clock_mutex);

	return tid;
}

void cmdq_core_add_consume_task(struct cmdq_context *cqctx)
{
	if (!work_pending(&cqctx->task_consume_wait_queue_item))
		queue_work(cqctx->task_consume_wq,
			   &cqctx->task_consume_wait_queue_item);
}

static void cmdq_core_release_thread(struct cmdq_task *task)
{
	const int thread = task->thread;
	struct cmdq_context *cqctx = task->cqctx;

	if (thread == CMDQ_INVALID_THREAD)
		return;

	mutex_lock(&cqctx->clock_mutex);
	task->thread = CMDQ_INVALID_THREAD;
	cmdq_core_disable_clock(cqctx);
	mutex_unlock(&cqctx->clock_mutex);
}

static int cmdq_core_suspend_hw_thread(struct cmdq_context *cqctx, int thread)
{
	int i;
	u32 enabled;
	void __iomem *gce_base_va = cqctx->cqdev.base_va;
	struct device *dev = &cqctx->pdev->dev;
	u32 t_status;

	if (thread == CMDQ_INVALID_THREAD) {
		dev_err(dev, "suspend invalid thread\n");
		return -EFAULT;
	}

	/* write suspend bit */
	cmdq_reg_writel_calc_offset
		(0x01, gce_base_va, CMDQ_THR_SUSPEND_TASK_OFFSET, thread);

	/* If already disabled, treat as suspend successful. */
	enabled = cmdq_reg_read1_calc_offset
		(gce_base_va, CMDQ_THR_ENABLE_TASK_OFFSET, thread);
	if (!(enabled & 0x01))
		return 0;

	t_status = 0;
	for (i = 0; i < CMDQ_MAX_LOOP_COUNT; i++) {
		t_status = cmdq_reg_read1_calc_offset
			(gce_base_va, CMDQ_THR_CURR_STATUS_OFFSET, thread);
		t_status &= 0x2;
		if (t_status)
			break;
	}
	if (!t_status) {
		dev_err(dev, "Suspend HW thread %d failed\n", thread);
		return -EFAULT;
	}

	return 0;
}

static void cmdq_core_resume_hw_thread(void __iomem *gce_base_va,
				       int thread)
{
	cmdq_reg_writel_calc_offset
		(0x00, gce_base_va, CMDQ_THR_SUSPEND_TASK_OFFSET, thread);
}

static int cmdq_core_reset_hw_thread(struct cmdq_context *cqctx, int thread)
{
	int loop = 0;
	void __iomem *gce_base_va = cqctx->cqdev.base_va;
	struct device *dev = &cqctx->pdev->dev;

	cmdq_reg_writel_calc_offset
		(0x01, gce_base_va, CMDQ_THR_WARM_RESET_OFFSET, thread);
	while (1) {
		u32 wr;

		wr = cmdq_reg_read1_calc_offset
			(gce_base_va, CMDQ_THR_WARM_RESET_OFFSET, thread);
		if (wr != 0x1)
			break;

		if (loop > CMDQ_MAX_LOOP_COUNT) {
			dev_err(dev, "Reset HW thread %d failed\n", thread);
			return -EFAULT;
		}
		loop++;
	}

	cmdq_reg_writel_offset(0x3200,
			       gce_base_va,
			       CMDQ_THR_SLOT_CYCLES_OFFSET);
	return 0;
}

static int cmdq_core_disable_hw_thread(struct cmdq_context *cqctx,
				       int thread)
{
	void __iomem *gce_base_va = cqctx->cqdev.base_va;

	cmdq_core_reset_hw_thread(cqctx, thread);
	cmdq_reg_writel_calc_offset
		(0x00, gce_base_va, CMDQ_THR_ENABLE_TASK_OFFSET, thread);
	return 0;
}

static u32 *cmdq_core_get_pc(const struct cmdq_task *task,
			     u32 thread, u32 insts[2])
{
	unsigned long pc_pa;
	u8 *pc_va;
	struct cmdq_context *cqctx;
	void __iomem *gce_base_va;

	memset(insts, 0, sizeof(u32) * 2);

	if ((!task) ||
	    (!task->va_base) ||
	    (thread == CMDQ_INVALID_THREAD)) {
		pr_err("cmdq get pc failed since invalid param, task 0x%p, task->va_base:0x%p, thread:%d\n",
		       task, task->va_base, thread);
		return NULL;
	}

	cqctx = task->cqctx;
	gce_base_va = cqctx->cqdev.base_va;

	pc_pa = cmdq_reg_read1_calc_offset
		(gce_base_va, CMDQ_THR_CURR_ADDR_OFFSET, thread) | 0L;
	pc_va = (u8 *)task->va_base + (pc_pa - task->mva_base);

	if (((u8 *)task->va_base <= pc_va) &&
	    (pc_va <= (u8 *)task->cmd_end)) {
		if (pc_va < (u8 *)task->cmd_end) {
			/*
			 * If PC points to start of CMD,
			 * - 8 causes access violation
			 */
			insts[0] = cmdq_reg_readl_offset(pc_va, 0);
			insts[1] = cmdq_reg_readl_offset(pc_va, 4);
		} else {
			insts[0] = cmdq_reg_readl_offset(pc_va, -8);
			insts[1] = cmdq_reg_readl_offset(pc_va, -4);
		}
	} else {
		/* invalid PC address */
		return NULL;
	}

	return (u32 *)pc_va;
}

static u32 cmdq_core_subsys_to_reg_addr(u32 arg_a)
{
	const u32 bit = CMDQ_SUBSYS_LSB;
	const int id = (arg_a & CMDQ_ARG_A_SUBSYS_MASK) >> bit;
	const u32 offset = (arg_a & 0xffff);
	u32 ba = cmdq_subsys_id_to_base_addr(id);

	return (ba << bit) | offset;
}

static const char *cmdq_core_parse_op(u32 op_code)
{
	switch (op_code) {
	case CMDQ_CODE_WRITE:
		return "WRIT";
	case CMDQ_CODE_WFE:
		return "SYNC";
	case CMDQ_CODE_MOVE:
		return "MASK";
	case CMDQ_CODE_JUMP:
		return "JUMP";
	case CMDQ_CODE_EOC:
		return "MARK";
	}
	return NULL;
}

static bool cmdq_core_verfiy_command_desc_end(struct cmdq_command *cmd_desc)
{
	u32 *cmd_end;
	bool valid = true;
	struct device *dev = &cmd_desc->cqctx->pdev->dev;

	/* make sure we have sufficient command to parse */
	if (!CMDQ_U32_PTR(cmd_desc->va_base) ||
	    cmd_desc->block_size < (2 * CMDQ_INST_SIZE))
		return false;

	cmd_end = CMDQ_U32_PTR(cmd_desc->va_base) +
		  (cmd_desc->block_size / sizeof(u32)) - 1;

	/* make sure the command is ended by EOC + JUMP */
	if ((cmd_end[-3] & 0x1) != 1) {
		dev_err(dev,
			"[CMD] command desc 0x%p does not throw IRQ (%08x:%08x), pEnd:0x%p(0x%p, %d)\n",
			cmd_desc, cmd_end[-3], cmd_end[-2], cmd_end,
			CMDQ_U32_PTR(cmd_desc->va_base), cmd_desc->block_size);
		valid = false;
	}
	if (((cmd_end[-2] & 0xff000000) >> 24) != CMDQ_CODE_EOC ||
	    ((cmd_end[0] & 0xff000000) >> 24) != CMDQ_CODE_JUMP) {
		dev_err(dev, "[CMD] command desc 0x%p does not end in EOC+JUMP",
			cmd_desc);
		dev_err(dev, " (%08x:%08x, %08x:%08x), pEnd:0x%p(0x%p, %d)\n",
			cmd_end[-3], cmd_end[-2], cmd_end[-1], cmd_end[0],
			cmd_end, CMDQ_U32_PTR(cmd_desc->va_base),
			cmd_desc->block_size);
		valid = false;
	}

	if (!valid)
		dev_err(dev, "INVALID command desc 0x%p\n", cmd_desc);

	return valid;
}

static bool cmdq_core_verfiy_command_end(const struct cmdq_task *task)
{
	bool valid = true;
	struct device *dev = &task->cqctx->pdev->dev;

	/* make sure we have sufficient command to parse */
	if (!task->va_base || task->command_size < (2 * CMDQ_INST_SIZE))
		return false;

	/* make sure the command is ended by EOC + JUMP */
	if ((task->cmd_end[-3] & 0x1) != 1) {
		dev_err(dev,
			"[CMD] task 0x%p does not throw IRQ (%08x:%08x)\n",
			task, task->cmd_end[-3], task->cmd_end[-2]);
		valid = false;
	}
	if (((task->cmd_end[-2] & 0xFF000000) >> 24) != CMDQ_CODE_EOC ||
	    ((task->cmd_end[0] & 0xFF000000) >> 24) != CMDQ_CODE_JUMP) {
		dev_err(dev,
			"[CMD] task 0x%p does not end in EOC+JUMP (%08x:%08x, %08x:%08x)\n",
			task, task->cmd_end[-3], task->cmd_end[-2],
			task->cmd_end[-1], task->cmd_end[0]);
		valid = false;
	}

	if (!valid)
		dev_err(dev, "INVALID task 0x%p\n", task);

	return valid;
}

static void cmdq_core_parse_error(struct cmdq_task *task, u32 thread,
				  const char **module_name, int *flag,
				  u32 *inst_a, u32 *inst_b)
{
	u32 insts[2] = { 0 };
	const char *module;
	int irq_flag = task->irq_flag;

	do {
		/*
		 * other cases, use instruction to judge
		 * because scenario / HW flag are not sufficient
		 */
		if (cmdq_core_get_pc(task, thread, insts)) {
			u32 op, arg_a, arg_b;
			u32 addr;

			op = (insts[1] & 0xff000000) >> 24;
			arg_a = insts[1] & (~0xff000000);
			arg_b = insts[0];

			switch (op) {
			case CMDQ_CODE_WRITE:
				addr = cmdq_core_subsys_to_reg_addr(arg_a);
				module = cmdq_core_parse_module_from_reg_addr(addr);
				break;
			case CMDQ_CODE_WFE:
				/* arg_a is the event id */
				module = cmdq_core_module_from_event_id
						((enum cmdq_event)arg_a,
						 arg_a, arg_b);
				break;
			case CMDQ_CODE_MOVE:
			case CMDQ_CODE_JUMP:
			case CMDQ_CODE_EOC:
			default:
				module = "CMDQ";
				break;
			}
			break;
		}

		module = "CMDQ";
		break;
	} while (0);

	/* fill output parameter */
	*module_name = module;
	*flag = irq_flag;
	*inst_a = insts[1];
	*inst_b = insts[0];
}

static int
cmdq_core_insert_task_from_thread_array_by_cookie(struct cmdq_task *task,
						  struct cmdq_thread *cqtd,
						  const int cookie,
						  const bool reset_hw_thread)
{
	if (!task || !cqtd) {
		pr_err("invalid param, task[0x%p], thread[0x%p], cookie[%d], reset[%d]\n",
		       task, cqtd, cookie, reset_hw_thread);
		return -EFAULT;
	}

	if (reset_hw_thread) {
		cqtd->wait_cookie = cookie;
		cqtd->next_cookie = cookie + 1;
		if (cqtd->next_cookie > CMDQ_MAX_COOKIE_VALUE)
			cqtd->next_cookie = 0;

		/*
		 * task_count must start from 0.
		 * if we are the first task, set to 1.
		 */
		cqtd->task_count = 1;
	} else {
		cqtd->next_cookie += 1;
		if (cqtd->next_cookie > CMDQ_MAX_COOKIE_VALUE)
			cqtd->next_cookie = 0;

		cqtd->task_count++;
	}

	/* genernal part */
	cqtd->cur_task[cookie % CMDQ_MAX_TASK_IN_THREAD] = task;
	cqtd->allow_dispatch = true;

	return 0;
}

static int cmdq_core_remove_task_from_thread_array_by_cookie
	(struct cmdq_thread *cqtd, int index, enum cmdq_task_state new_state)
{
	struct cmdq_task *task;
	int tid;
	struct device *dev;

	if ((!cqtd) || (index >= CMDQ_MAX_TASK_IN_THREAD) ||
	    (0 > index)) {
		pr_err("remove task from thread array, invalid param. THR[0x%p], task_slot[%d], new_state[%d]\n",
		       cqtd, index, new_state);
		return -EINVAL;
	}

	task = cqtd->cur_task[index];
	if (!task) {
		pr_err("remove fail, task_slot[%d] on thread[0x%p] is NULL\n",
		       index, cqtd);
		return -EINVAL;
	}
	dev = &task->cqctx->pdev->dev;

	/*
	 * note timing to switch a task to done_status(_ERROR, _KILLED, _DONE)
	 * is aligned with thread's taskcount change
	 * check task status to prevent double clean-up thread's taskcount
	 */
	if (task->task_state != TASK_STATE_BUSY) {
		dev_err(dev,
			"remove task, task_status err[%d]. THR[0x%p], task_slot[%d], target task state[%d]\n",
			task->task_state, cqtd, index, new_state);
		return -EINVAL;
	}

	tid = task->thread;
	task->task_state = new_state;
	cqtd->cur_task[index] = NULL;
	cqtd->task_count--;

	if ((int)cqtd->task_count < 0) {
		dev_err(dev,
			"task count < 0 after cmdq_core_remove_task_from_thread_array_by_cookie\n");
		dev_err(dev, "thread[%d], index=%d\n", tid, index);
		/* for error handle */
		cqtd->task_count = 0;
	}

	return 0;
}

static int cmdq_core_force_remove_task_from_thread(struct cmdq_task *task,
						   int tid)
{
	int status;
	int cookie;
	struct cmdq_task *exec_tsk;
	struct cmdq_context *cqctx = task->cqctx;
	struct cmdq_thread *cqtd = &cqctx->thread[tid];
	void __iomem *gce_base_va = cqctx->cqdev.base_va;

	status = cmdq_core_suspend_hw_thread(cqctx, tid);

	cmdq_reg_writel_calc_offset
		(0, gce_base_va, CMDQ_THR_INST_CYCLES_OFFSET, tid);

	/* The cookie of the task currently being processed */
	cookie = cmdq_get_cookie_cnt(gce_base_va, tid) + 1;

	exec_tsk = cqtd->cur_task[cookie % CMDQ_MAX_TASK_IN_THREAD];
	if (exec_tsk != NULL && exec_tsk == task) {
		dma_addr_t eoc_pa = task->mva_base + task->command_size - 16;

		/* The task is executed now, set the PC to EOC for bypass */
		cmdq_reg_writel_calc_offset
			(eoc_pa, gce_base_va, CMDQ_THR_CURR_ADDR_OFFSET, tid);

		cqtd->cur_task[cookie % CMDQ_MAX_TASK_IN_THREAD] = NULL;
		task->task_state = TASK_STATE_KILLED;
	} else {
		int index;
		int loop;

		loop = cqtd->task_count;
		for (index = (cookie % CMDQ_MAX_TASK_IN_THREAD); loop > 0;
		     loop--, index++) {
			if (index >= CMDQ_MAX_TASK_IN_THREAD)
				index = 0;

			exec_tsk = cqtd->cur_task[index];
			if (!exec_tsk)
				continue;

			if ((exec_tsk->cmd_end[0] == 0x10000000) &&
			    (exec_tsk->cmd_end[-1] == 0x00000008)) {
				/* reached the last task */
				break;
			} else if (exec_tsk->cmd_end[-1] == task->mva_base) {
				/* fake EOC command */
				exec_tsk->cmd_end[-1] = 0x00000001;
				exec_tsk->cmd_end[0] = 0x40000000;

				/* bypass the task */
				exec_tsk->cmd_end[1] = task->cmd_end[-1];
				exec_tsk->cmd_end[2] = task->cmd_end[0];

				index += 1;
				if (index >= CMDQ_MAX_TASK_IN_THREAD)
					index = 0;

				cqtd->cur_task[index] = NULL;
				task->task_state = TASK_STATE_KILLED;
				status = 0;
				break;
			}
		}
	}

	return status;
}

static struct cmdq_task *
cmdq_core_search_task_by_pc(u32 thread_pc,
			    const struct cmdq_thread *cqtd)
{
	struct cmdq_task *task;
	int i;

	for (i = 0; i < CMDQ_MAX_TASK_IN_THREAD; ++i) {
		task = cqtd->cur_task[i];
		if (task &&
		    thread_pc >= task->mva_base &&
		    thread_pc <= (task->mva_base + task->command_size)) {
			break;
		}
	}

	return task;
}

/*
 * Implementation of wait task done
 * Return:
 *     wait time of wait_event_timeout() kernel API
 *     . =0, for timeout elapsed,
 *     . >0, remain jiffies if condition passed
 *
 * Note process will go to sleep with state TASK_UNINTERRUPTIBLE until
 * the condition[task done] passed or timeout happened.
 */
static int
cmdq_core_wait_task_done_with_timeout_impl(struct cmdq_task *task,
					   int tid)
{
	int wait_q;
	int retry;
	const unsigned long out = msecs_to_jiffies(CMDQ_PREALARM_TIMEOUT_MS);
	struct cmdq_context *cqctx = task->cqctx;
	struct device *dev = &cqctx->pdev->dev;

	/*
	 * timeout wait & make sure this task is finished.
	 * task->task_state flag is updated in IRQ handlers
	 * (cmdq_core_handle_done)
	 */
	retry = 0;
	wait_q = wait_event_timeout(cqctx->wait_queue[tid],
				    (task->task_state != TASK_STATE_BUSY &&
				     task->task_state != TASK_STATE_WAITING),
				    out);

	/* if SW-timeout, pre-alarm hang instructions */
	while (wait_q == 0 && retry < CMDQ_PREALARM_RETRY_COUNT) {
		dev_warn(dev, "timeout retry(%d), task[0x%p]\n", retry, task);
		++retry;
		/* wait again */
		wait_q = wait_event_timeout
				(cqctx->wait_queue[tid],
				 (task->task_state != TASK_STATE_BUSY &&
				  task->task_state != TASK_STATE_WAITING),
				 out);
	}

	return wait_q;
}

static int cmdq_core_handle_wait_task_result_impl(struct cmdq_task *task,
						  int tid,
						  const int wait_q)
{
	int status = 0;
	int index;
	unsigned long flags;
	bool is_err = false;
	bool throw_err = false;
	const char *module = NULL;
	u32 inst_a = 0, inst_b = 0;
	u32 irq_flag;
	struct cmdq_context *cqctx = task->cqctx;
	void __iomem *gce_base_va = cqctx->cqdev.base_va;
	struct device *dev = &cqctx->pdev->dev;
	struct cmdq_thread *cqtd = &cqctx->thread[tid];

	/*
	 * Note that although we disable IRQ, HW continues to execute
	 * so it's possible to have pending IRQ
	 */
	spin_lock_irqsave(&cqctx->exec_lock, flags);

	do {
		struct cmdq_task *next_tsk;
		struct cmdq_task *prev_tsk;
		int cookie;
		unsigned long thread_pc;

		if (task->task_state == TASK_STATE_DONE)
			break;

		dev_err(dev,
			"task(0x%p) state is not TASK_STATE_DONE, but %d.\n",
			task, task->task_state);

		/*
		 * Oops, tha tasks is not done.
		 * We have several possible error scenario:
		 * 1. task still running (hang / timeout)
		 * 2. IRQ pending (done or error/timeout IRQ)
		 * 3. task's SW thread has been signaled (e.g. SIGKILL)
		 */

		/*
		 * suspend HW thread first,
		 * so that we work in a consistent state
		 */
		status = cmdq_core_suspend_hw_thread(cqctx, tid);
		if (status < 0)
			throw_err = true;

		/* The cookie of the task currently being processed */
		cookie = cmdq_get_cookie_cnt(gce_base_va, tid) + 1;
		thread_pc = cmdq_reg_read1_calc_offset
			(gce_base_va, CMDQ_THR_CURR_ADDR_OFFSET, tid) | 0L;

		/* process any pending IRQ */
		irq_flag = cmdq_reg_read1_calc_offset
			(gce_base_va, CMDQ_THR_IRQ_STATUS_OFFSET, tid);
		if (irq_flag & 0x12)
			cmdq_core_handle_error(cqctx,
					       tid,
					       irq_flag);
		else if (irq_flag & 0x01)
			cmdq_core_handle_done(cqctx,
					      tid,
					      irq_flag);

		cmdq_reg_writel_calc_offset(~irq_flag, gce_base_va,
					    CMDQ_THR_IRQ_STATUS_OFFSET, tid);

		/* check if this task has finished after handling pending IRQ */
		if (task->task_state == TASK_STATE_DONE)
			break;

		/* Then decide we are SW timeout or SIGNALed (not an error) */
		if (!wait_q) {
			/* SW timeout and no IRQ received */
			is_err = true;
			dev_err(dev, "SW timeout of task 0x%p on tid %d\n",
				task, tid);
			throw_err = true;
			cmdq_core_parse_error(task, tid, &module, &irq_flag,
					      &inst_a, &inst_b);
			status = -ETIMEDOUT;
		} else if (wait_q < 0) {
			/*
			 * Task is killed.
			 * Not an error, but still need to remove.
			 */
			is_err = false;

			if (wait_q == -ERESTARTSYS)
				dev_err(dev,
					"Task 0x%p KILLED by wait_q = -ERESTARTSYS\n",
					task);
			else if (wait_q == -EINTR)
				dev_err(dev,
					"Task 0x%p KILLED by wait_q = -EINTR\n",
					task);
			else
				dev_err(dev,
					"Task 0x%p KILLED by wait_q = %d\n",
					task, wait_q);

			status = wait_q;
		}

		if (task->task_state == TASK_STATE_ERROR) {
			/* do nothing */
		} else if (task->task_state == TASK_STATE_BUSY) {
			/*
			 * if task_state is BUSY,
			 * this means we did not reach EOC,
			 * did not have error IRQ.
			 * - remove the task from thread.cur_task[]
			 * - and decrease thread.task_count
			 * NOTE: after this,
			 * the cur_task will not contain link to task anymore.
			 * and task should become TASK_STATE_ERROR
			 */

			/* we find our place in cqtd->cur_task[]. */
			for (index = 0; index < CMDQ_MAX_TASK_IN_THREAD;
			     ++index) {
				if (cqtd->cur_task[index] == task) {
					/* update task_count and cur_task[] */
					cmdq_core_remove_task_from_thread_array_by_cookie
						(cqtd, index, is_err ?
						 TASK_STATE_ERROR :
						 TASK_STATE_KILLED);
					break;
				}
			}
		}

		next_tsk = NULL;

		/* find task's jump destination or no next task*/
		if (task->cmd_end[0] == 0x10000001)
			next_tsk = cmdq_core_search_task_by_pc
					(task->cmd_end[-1], cqtd);

		/*
		 * Then, we try remove task from the chain of cqtd->cur_task.
		 * . if HW PC falls in task range
		 * . HW EXEC_CNT += 1
		 * . thread.wait_cookie += 1
		 * . set HW PC to next task head
		 * . if not, find previous task
		 *                (whose jump address is task->mva_base)
		 * . check if HW PC points is not at the EOC/JUMP end
		 * . change jump to fake EOC(no IRQ)
		 * . insert jump to next task head and increase cmd buffer size
		 * . if there is no next task, set HW End Address
		 */
		if (task->cmd_end && thread_pc >= task->mva_base &&
		    thread_pc <= (task->mva_base + task->command_size)) {
			if (next_tsk) {
				/* cookie already +1 */
				cmdq_reg_writel_calc_offset
					(cookie, gce_base_va,
					 CMDQ_THR_EXEC_CNT_OFFSET,
					 tid);
				cqtd->wait_cookie = cookie + 1;
				cmdq_reg_writel_calc_offset
					(next_tsk->mva_base,
					 gce_base_va,
					 CMDQ_THR_CURR_ADDR_OFFSET,
					 tid);
			}
		} else {
			prev_tsk = NULL;
			for (index = 0; index < CMDQ_MAX_TASK_IN_THREAD;
			     ++index) {
				prev_tsk = cqtd->cur_task[index];

				/* find which task JUMP into task */
				if (prev_tsk && prev_tsk->cmd_end &&
				    /* task command */
				    prev_tsk->cmd_end[-1] == task->mva_base &&
				    /* JUMP */
				    prev_tsk->cmd_end[0] == 0x10000001) {
					/* Copy Jump instruction */
					prev_tsk->cmd_end[-1] =
						task->cmd_end[-1];
					prev_tsk->cmd_end[0] =
						task->cmd_end[0];

					if (next_tsk)
						cmdq_core_reorder_task_array
							(cqtd, index);

					/*
					 * Give up fetched command,
					 * invoke CMDQ HW to re-fetch command.
					 */
					cmdq_core_invalidate_hw_fetched_buffer
						(gce_base_va, tid);

					break;
				}
			}
		}
	} while (0);

	if (cqtd->task_count <= 0)
		cmdq_core_disable_hw_thread(cqctx, tid);
	else
		cmdq_core_resume_hw_thread(gce_base_va, tid);

	spin_unlock_irqrestore(&cqctx->exec_lock, flags);

	if (throw_err) {
		const u32 op = (inst_a & 0xff000000) >> 24;

		switch (op) {
		case CMDQ_CODE_WFE:
			dev_err(dev,
				"%s in CMDQ IRQ:0x%02x, INST:(0x%08x, 0x%08x), OP:WAIT EVENT:%s\n",
				module, irq_flag, inst_a, inst_b,
				cmdq_core_get_event_name
					(inst_a & (~0xff000000)));
			break;
		default:
			dev_err(dev,
				"%s in CMDQ IRQ:0x%02x, INST:(0x%08x, 0x%08x), OP:%s\n",
				module, irq_flag, inst_a, inst_b,
				cmdq_core_parse_op(op));
			break;
		}
	}

	return status;
}

/*
 * Re-fetch thread's command buffer
 * Usage:
 *     If SW motifies command buffer content after SW configed command to GCE,
 *     SW should notify GCE to re-fetch command in order to
 *     ensure inconsistent command buffer content between DRAM and GCE's SRAM.
 */
static void cmdq_core_invalidate_hw_fetched_buffer(void __iomem *gce_base_va,
						   int tid)
{
	/*
	 * Setting HW thread PC will invoke that
	 * GCE (CMDQ HW) gives up fetched command buffer,
	 * and fetch command from DRAM to GCE's SRAM again.
	 */
	const u32 pc = cmdq_reg_read1_calc_offset
		(gce_base_va, CMDQ_THR_CURR_ADDR_OFFSET, tid);

	cmdq_reg_writel_calc_offset
		(pc, gce_base_va, CMDQ_THR_CURR_ADDR_OFFSET, tid);
}

static int cmdq_core_wait_task_done(struct cmdq_task *task,
				    long timeout_jiffies)
{
	int wait_q;
	int status;
	int tid;
	const unsigned long timeout =
		msecs_to_jiffies(CMDQ_ACQUIRE_THREAD_TIMEOUT_MS);
	struct cmdq_context *cqctx = task->cqctx;
	struct device *dev = &cqctx->pdev->dev;

	status = 0;
	tid = task->thread;
	if (tid == CMDQ_INVALID_THREAD) {
		/*
		 * wait for acquire thread
		 * (this is done by cmdq_core_consume_waiting_list);
		 */
		wait_q = wait_event_timeout
				(cqctx->thread_dispatch_queue,
				 (task->thread != CMDQ_INVALID_THREAD),
				 timeout);

		if (!wait_q || task->thread == CMDQ_INVALID_THREAD) {
			mutex_lock(&cqctx->task_mutex);

			/*
			 * it's possible that the task was just consumed now.
			 * so check again.
			 */
			if (task->thread == CMDQ_INVALID_THREAD) {
				/*
				 * Task may have released,
				 * or starved to death.
				 */
				dev_err(dev,
					"task(0x%p) timeout with invalid thread\n",
					task);

				/*
				 * remove from waiting list,
				 * so that it won't be consumed in the future
				 */
				list_del_init(&task->list_entry);

				mutex_unlock(&cqctx->task_mutex);
				return -EINVAL;
			}

			/* valid thread, so we keep going */
			mutex_unlock(&cqctx->task_mutex);
		}
	}

	tid = task->thread;
	if ((tid < 0) || (tid >= CMDQ_MAX_THREAD_COUNT)) {
		dev_err(dev, "invalid thread %d in %s\n", tid, __func__);
		return -EINVAL;
	}

	/* start to wait */
	wait_q = cmdq_core_wait_task_done_with_timeout_impl(task, tid);
	if (!wait_q)
		dev_err(dev, "timeout!\n");
	/* wake up and continue */
	status = cmdq_core_handle_wait_task_result_impl(task, tid, wait_q);
	return status;
}

static int cmdq_core_exec_find_task_slot(struct cmdq_task *last,
					 struct cmdq_task *task,
					 int tid, int loop)
{
	int status = 0;
	struct cmdq_thread *cqtd;
	struct cmdq_task *prev_tsk;
	int index;
	int prev;
	int cookie;
	struct cmdq_context *cqctx = task->cqctx;
	void __iomem *gce_base_va = cqctx->cqdev.base_va;
	struct device *dev = &cqctx->pdev->dev;

	cqtd = &cqctx->thread[tid];
	cookie = cqtd->next_cookie;

	/*
	 * Traverse forward to adjust tasks' order
	 * according to their priorities.
	 */
	for (prev = (cookie % CMDQ_MAX_TASK_IN_THREAD); loop > 0; loop--) {
		index = prev;
		if (index < 0)
			index = CMDQ_MAX_TASK_IN_THREAD - 1;

		prev = index - 1;
		if (prev < 0)
			prev = CMDQ_MAX_TASK_IN_THREAD - 1;

		prev_tsk = cqtd->cur_task[prev];

		/* maybe the job is killed, search a new one */
		while ((!prev_tsk) && (loop > 1)) {
			dev_err(dev,
				"prev_tsk is NULL, prev:%d, loop:%d, index:%d\n",
				prev, loop, index);

			prev = prev - 1;
			if (prev < 0)
				prev = CMDQ_MAX_TASK_IN_THREAD - 1;

			prev_tsk = cqtd->cur_task[prev];
			loop--;
		}

		if (!prev_tsk) {
			dev_err(dev,
				"invalid task state for reorder %d %d\n",
				index, loop);
			status = -EFAULT;
			break;
		}

		/* insert this task */
		if (loop <= 1) {
			cqtd->cur_task[index] = task;
			/* Jump: Absolute */
			prev_tsk->cmd_end[0] = 0x10000001;
			/* Jump to here */
			prev_tsk->cmd_end[-1] = task->mva_base;

			/* re-fetch command buffer again. */
			cmdq_core_invalidate_hw_fetched_buffer
				(gce_base_va, tid);

			break;
		}

		if (prev_tsk->priority < task->priority) {
			/* new task has higher priority */

			cqtd->cur_task[index] = prev_tsk;
			prev_tsk->cmd_end[0] = task->cmd_end[0];
			prev_tsk->cmd_end[-1] = task->cmd_end[-1];

			/* Boot priority for the task */
			prev_tsk->priority += CMDQ_MIN_AGE_VALUE;
			prev_tsk->reorder++;

			cqtd->cur_task[prev] = task;
			/* Jump: Absolute */
			task->cmd_end[0] = 0x10000001;
			/* Jump to here */
			task->cmd_end[-1] = prev_tsk->mva_base;

			/* re-fetch command buffer again. */
			cmdq_core_invalidate_hw_fetched_buffer
				(gce_base_va, tid);

			if (last == task)
				last = prev_tsk;
		} else {
			/* previous task has higher priority */

			cqtd->cur_task[index] = task;
			/* Jump: Absolute */
			prev_tsk->cmd_end[0] = 0x10000001;
			/* Jump to here */
			prev_tsk->cmd_end[-1] = task->mva_base;

			/* re-fetch command buffer again. */
			cmdq_core_invalidate_hw_fetched_buffer
				(gce_base_va, tid);

			break;
		}
	}

	return status;
}

static int cmdq_core_exec_task_async_impl(struct cmdq_task *task, int tid)
{
	int status;
	struct cmdq_thread *cqtd;
	struct cmdq_task *last_tsk;
	unsigned long flags;
	int loop;
	int minimum;
	int cookie;
	int thread_prio;
	struct cmdq_context *cqctx = task->cqctx;
	void __iomem *gce_base_va = cqctx->cqdev.base_va;
	struct device *dev = &cqctx->pdev->dev;

	status = 0;
	cqtd = &cqctx->thread[tid];

	spin_lock_irqsave(&cqctx->exec_lock, flags);

	/* update task's thread info */
	task->thread = tid;
	task->irq_flag = 0;
	task->task_state = TASK_STATE_BUSY;

	if (cqtd->task_count <= 0) {
		bool is_prefetch;

		if (cmdq_core_reset_hw_thread(cqctx, tid) < 0) {
			spin_unlock_irqrestore(&cqctx->exec_lock, flags);
			return -EFAULT;
		}

		cmdq_reg_writel_calc_offset
			(0, gce_base_va, CMDQ_THR_INST_CYCLES_OFFSET, tid);

		is_prefetch = cmdq_core_should_enable_prefetch(task->scenario);
		if (is_prefetch) {
			cmdq_reg_writel_calc_offset(0x1,
						    gce_base_va,
						    CMDQ_THR_PREFETCH_OFFSET,
						    tid);
		}

		thread_prio = CMDQ_THR_PRIO_DISPLAY_CONFIG;
		cmdq_reg_writel_calc_offset(task->mva_base,
					    gce_base_va,
					    CMDQ_THR_CURR_ADDR_OFFSET,
					    tid);
		cmdq_reg_writel_calc_offset(task->mva_base + task->command_size,
					    gce_base_va,
					    CMDQ_THR_END_ADDR_OFFSET,
					    tid);
		cmdq_reg_writel_calc_offset(thread_prio & 0x7,
					    gce_base_va,
					    CMDQ_THR_CFG_OFFSET,
					    tid);

		/* enable timeout */
		cmdq_reg_writel_calc_offset(0x013,
					    gce_base_va,
					    CMDQ_THR_IRQ_ENABLE_OFFSET,
					    tid);

		minimum = cmdq_get_cookie_cnt(gce_base_va, tid);
		cmdq_core_insert_task_from_thread_array_by_cookie
			(task, cqtd, (minimum + 1), true);

		/* verify that we don't corrupt EOC + JUMP pattern */
		cmdq_core_verfiy_command_end(task);

		/* enable HW thread */
		cmdq_reg_writel_calc_offset(0x01,
					    gce_base_va,
					    CMDQ_THR_ENABLE_TASK_OFFSET,
					    tid);
	} else {
		long curr_pa, end_pa;

		status = cmdq_core_suspend_hw_thread(cqctx, tid);
		if (status < 0) {
			spin_unlock_irqrestore(&cqctx->exec_lock, flags);
			return status;
		}

		cmdq_reg_writel_calc_offset
			(0, gce_base_va, CMDQ_THR_INST_CYCLES_OFFSET, tid);

		cookie = cqtd->next_cookie;

		/*
		 * Boundary case tested: EOC have been executed,
		 *                       but JUMP is not executed
		 * Thread PC: 0x9edc0dd8, End: 0x9edc0de0,
		 * Curr Cookie: 1, Next Cookie: 2
		 * PC = END - 8, EOC is executed
		 * PC = END - 0, All CMDs are executed
		 */

		curr_pa = cmdq_reg_read1_calc_offset
			(gce_base_va, CMDQ_THR_CURR_ADDR_OFFSET, tid) | 0L;
		end_pa = cmdq_reg_read1_calc_offset
			(gce_base_va, CMDQ_THR_END_ADDR_OFFSET, tid) | 0L;
		if ((curr_pa == end_pa - 8) || (curr_pa == end_pa - 0)) {
			/* set to task directly */
			cmdq_reg_writel_calc_offset
				(task->mva_base,
				 gce_base_va,
				 CMDQ_THR_CURR_ADDR_OFFSET,
				 tid);
			cmdq_reg_writel_calc_offset
				(task->mva_base + task->command_size,
				 gce_base_va,
				 CMDQ_THR_END_ADDR_OFFSET,
				 tid);
			cqtd->cur_task[cookie % CMDQ_MAX_TASK_IN_THREAD] = task;
			cqtd->task_count++;
			cqtd->allow_dispatch = true;
		} else {
			/* Current task that shuld be processed */
			minimum = cmdq_get_cookie_cnt(gce_base_va, tid) + 1;
			if (minimum > CMDQ_MAX_COOKIE_VALUE)
				minimum = 0;

			/* Calculate loop count to adjust the tasks' order */
			if (minimum <= cookie)
				loop = cookie - minimum;
			else
				/* Counter wrapped */
				loop = (CMDQ_MAX_COOKIE_VALUE - minimum + 1) +
				       cookie;

			if (loop < 0) {
				dev_err(dev, "reorder fail:\n");
				dev_err(dev, "  task count=%d\n", loop);
				dev_err(dev, "  thread=%d\n", tid);
				dev_err(dev, "  next cookie=%d\n",
					cqtd->next_cookie);
				dev_err(dev, "  (HW) next cookie=%d\n",
					minimum);
				dev_err(dev, "  task=0x%p\n", task);

				spin_unlock_irqrestore(&cqctx->exec_lock,
						       flags);
				return -EFAULT;
			}

			if (loop > CMDQ_MAX_TASK_IN_THREAD)
				loop = loop % CMDQ_MAX_TASK_IN_THREAD;

			/*
			 * By default, task is the last task,
			 * and insert [cookie % CMDQ_MAX_TASK_IN_THREAD]
			 */
			last_tsk = task;	/* Default last task */

			status = cmdq_core_exec_find_task_slot
					(last_tsk, task, tid, loop);
			if (status < 0) {
				spin_unlock_irqrestore(&cqctx->exec_lock,
						       flags);
				dev_err(dev,
					"invalid task state for reorder.\n");
				return status;
			}

			smp_mb(); /* modify jump before enable thread */

			cmdq_reg_writel_calc_offset
				(task->mva_base + task->command_size,
				 gce_base_va,
				 CMDQ_THR_END_ADDR_OFFSET,
				 tid);
			cqtd->task_count++;
			cqtd->allow_dispatch = true;
		}

		cqtd->next_cookie += 1;
		if (cqtd->next_cookie > CMDQ_MAX_COOKIE_VALUE)
			cqtd->next_cookie = 0;

		/* verify that we don't corrupt EOC + JUMP pattern */
		cmdq_core_verfiy_command_end(task);

		/* resume HW thread */
		cmdq_core_resume_hw_thread(gce_base_va, tid);
	}

	spin_unlock_irqrestore(&cqctx->exec_lock, flags);

	return status;
}

static void cmdq_core_handle_done_with_cookie_impl(struct cmdq_context *cqctx,
						   int tid,
						   int value,
						   const u32 cookie)
{
	struct cmdq_thread *cqtd = &cqctx->thread[tid];
	int count;
	int inner;
	struct device *dev = &cqctx->pdev->dev;

	if (cqtd->wait_cookie <= cookie) {
		count = cookie - cqtd->wait_cookie + 1;
	} else if ((cookie+1) % CMDQ_MAX_COOKIE_VALUE == cqtd->wait_cookie) {
		count = 0;
	} else {
		/* counter wrapped */
		count = (CMDQ_MAX_COOKIE_VALUE - cqtd->wait_cookie + 1) +
			(cookie + 1);
		dev_err(dev,
			"IRQ: counter wrapped: wait cookie:%d, hw cookie:%d, count=%d",
			cqtd->wait_cookie, cookie, count);
	}

	for (inner = (cqtd->wait_cookie % CMDQ_MAX_TASK_IN_THREAD); count > 0;
	     count--, inner++) {
		if (inner >= CMDQ_MAX_TASK_IN_THREAD)
			inner = 0;

		if (cqtd->cur_task[inner]) {
			struct cmdq_task *task = cqtd->cur_task[inner];

			task->irq_flag = value;
			if (task->isr_cb)
				task->isr_cb(task->isr_data);
			cmdq_core_remove_task_from_thread_array_by_cookie
				(cqtd, inner, TASK_STATE_DONE);
		}
	}

	cqtd->wait_cookie = cookie + 1;
	if (cqtd->wait_cookie > CMDQ_MAX_COOKIE_VALUE)
		cqtd->wait_cookie -= (CMDQ_MAX_COOKIE_VALUE + 1);
			/* min cookie value is 0 */

	wake_up(&cqctx->wait_queue[tid]);
}

static void cmdq_core_handle_error(struct cmdq_context *cqctx,
				   int tid,
				   int value)
{
	struct cmdq_thread *cqtd;
	struct cmdq_task *task;
	int cookie;
	int count;
	int inner;
	int status;
	u32 curr_pa, end_pa;
	void __iomem *gce_base_va = cqctx->cqdev.base_va;
	struct device *dev = &cqctx->pdev->dev;

	curr_pa = cmdq_reg_read1_calc_offset
		(gce_base_va, CMDQ_THR_CURR_ADDR_OFFSET, tid);
	end_pa = cmdq_reg_read1_calc_offset
		(gce_base_va, CMDQ_THR_END_ADDR_OFFSET, tid);

	dev_err(dev, "IRQ: error thread=%d, irq_flag=0x%x\n", tid, value);
	dev_err(dev, "IRQ: Thread PC: 0x%08x, End PC:0x%08x\n",
		curr_pa, end_pa);

	cqtd = &cqctx->thread[tid];

	cookie = cmdq_get_cookie_cnt(gce_base_va, tid);

	/*
	 * we assume error happens BEFORE EOC
	 * because it wouldn't be error if this interrupt is issue by EOC.
	 * so we should inc by 1 to locate "current" task
	 */
	cookie += 1;

	/* set the issued task to error state */
	if (cqtd->cur_task[cookie % CMDQ_MAX_TASK_IN_THREAD]) {
		task = cqtd->cur_task[cookie % CMDQ_MAX_TASK_IN_THREAD];
		task->irq_flag = value;
		cmdq_core_remove_task_from_thread_array_by_cookie
			(cqtd, cookie % CMDQ_MAX_TASK_IN_THREAD,
			 TASK_STATE_ERROR);
	} else {
		dev_err(dev,
			"IRQ: can not find task in %s, pc:0x%08x, end_pc:0x%08x\n",
			__func__, curr_pa, end_pa);
		if (cqtd->task_count <= 0) {
			/*
			 * suspend HW thread first,
			 * so that we work in a consistent state
			 * outer function should acquire spinlock:
			 *   cqctx->exec_lock
			 */
			status = cmdq_core_suspend_hw_thread(cqctx, tid);
			if (status < 0)
				dev_err(dev, "IRQ: suspend HW thread failed!");

			cmdq_core_disable_hw_thread(cqctx, tid);
			dev_err(dev,
				"IRQ: there is no task for thread (%d) %s\n",
				tid, __func__);
		}
	}

	/* set the remain tasks to done state */
	if (cqtd->wait_cookie <= cookie) {
		count = cookie - cqtd->wait_cookie + 1;
	} else if ((cookie+1) % CMDQ_MAX_COOKIE_VALUE == cqtd->wait_cookie) {
		count = 0;
	} else {
		/* counter wrapped */
		count = (CMDQ_MAX_COOKIE_VALUE - cqtd->wait_cookie + 1) +
			(cookie + 1);
		dev_err(dev,
			"IRQ: counter wrapped: wait cookie:%d, hw cookie:%d, count=%d",
			cqtd->wait_cookie, cookie, count);
	}

	for (inner = (cqtd->wait_cookie % CMDQ_MAX_TASK_IN_THREAD); count > 0;
	     count--, inner++) {
		if (inner >= CMDQ_MAX_TASK_IN_THREAD)
			inner = 0;

		if (cqtd->cur_task[inner]) {
			task = cqtd->cur_task[inner];
			task->irq_flag = 0;	/* don't know irq flag */
			cmdq_core_remove_task_from_thread_array_by_cookie
				(cqtd, inner, TASK_STATE_DONE);
		}
	}

	cqtd->wait_cookie = cookie + 1;
	if (cqtd->wait_cookie > CMDQ_MAX_COOKIE_VALUE)
		cqtd->wait_cookie -= (CMDQ_MAX_COOKIE_VALUE + 1);
			/* min cookie value is 0 */

	wake_up(&cqctx->wait_queue[tid]);
}

static void cmdq_core_handle_done(struct cmdq_context *cqctx,
				  int tid,
				  int value)
{
	struct cmdq_thread *cqtd;
	int cookie;
	int loop_result = 0;
	void __iomem *gce_base_va = cqctx->cqdev.base_va;

	cqtd = &cqctx->thread[tid];

	if (loop_result < 0) {
		/* The loop CB failed, so stop HW thread now. */
		cmdq_core_disable_hw_thread(cqctx, tid);

		/*
		 * loop CB failed.
		 * the EXECUTION count should not be used as cookie,
		 * since it will increase by each loop iteration.
		 */
		cookie = cqtd->wait_cookie;
	} else {
		/* normal task cookie */
		cookie = cmdq_get_cookie_cnt(gce_base_va, tid);
	}

	cmdq_core_handle_done_with_cookie_impl(cqctx, tid, value, cookie);
}

void cmdq_core_handle_irq(struct cmdq_context *cqctx, int tid)
{
	unsigned long flags = 0L;
	int value;
	int enabled;
	int cookie;
	void __iomem *gce_base_va = cqctx->cqdev.base_va;
	struct device *dev = &cqctx->pdev->dev;

	/*
	 * normal execution, marks tasks done and remove from thread
	 * also, handle "loop CB fail" case
	 */
	spin_lock_irqsave(&cqctx->exec_lock, flags);

	/*
	 * it is possible for another CPU core
	 * to run "release task" right before we acquire the spin lock
	 * and thus reset / disable this HW thread
	 * so we check both the IRQ flag and the enable bit of this thread
	 */
	value = cmdq_reg_read1_calc_offset
		(gce_base_va, CMDQ_THR_IRQ_STATUS_OFFSET, tid);
	if (!(value & 0x13)) {
		dev_err(dev,
			"IRQ: thread %d got interrupt but IRQ flag is 0x%08x in NWd\n",
			tid, value);
		spin_unlock_irqrestore(&cqctx->exec_lock, flags);
		return;
	}

	enabled = cmdq_reg_read1_calc_offset
		(gce_base_va, CMDQ_THR_ENABLE_TASK_OFFSET, tid);
	if (!(enabled & 0x01)) {
		dev_err(dev,
			"IRQ: thread %d got interrupt already disabled 0x%08x\n",
			tid, enabled);
		spin_unlock_irqrestore(&cqctx->exec_lock, flags);
		return;
	}

	/* read HW cookie here for printing message */
	cookie = cmdq_get_cookie_cnt(gce_base_va, tid);

	/*
	 * Move the reset IRQ before read HW cookie
	 * to prevent race condition and save the cost of suspend
	 */
	cmdq_reg_writel_calc_offset
		(~value, gce_base_va, CMDQ_THR_IRQ_STATUS_OFFSET, tid);

	if (value & 0x12)
		cmdq_core_handle_error(cqctx, tid, value);
	else if (value & 0x01)
		cmdq_core_handle_done(cqctx, tid, value);

	spin_unlock_irqrestore(&cqctx->exec_lock, flags);
}

int cmdq_suspend(struct device *dev)
{
	unsigned long flags = 0L;
	struct cmdq_engine *cqe;
	u32 exec_threads;
	int ref_count;
	bool kill_tasks = false;
	struct cmdq_task *task;
	struct list_head *p;
	int i;
	struct cmdq_context *cqctx;
	void __iomem *gce_base_va;

	cqctx = (struct cmdq_context *)dev_get_drvdata(dev);
	cqe = cqctx->engine;
	gce_base_va = cqctx->cqdev.base_va;
	exec_threads = cmdq_reg_readl_offset(gce_base_va,
					     CMDQ_CURR_LOADED_THR_OFFSET);
	ref_count = atomic_read(&cqctx->thread_usage);

	if ((ref_count > 0) || (exec_threads & 0x80000000)) {
		dev_err(dev,
			"[SUSPEND] other running, kill tasks. threads:0x%08x, ref:%d\n",
			exec_threads, ref_count);
		kill_tasks = true;
	}

	/*
	 * We need to ensure the system is ready to suspend,
	 * so kill all running CMDQ tasks
	 * and release HW engines.
	 */
	if (kill_tasks) {
		/* remove all active task from thread */
		dev_err(dev, "[SUSPEND] remove all active tasks\n");
		list_for_each(p, &cqctx->task_active_list) {
			task = list_entry(p, struct cmdq_task, list_entry);
			if (task->thread != CMDQ_INVALID_THREAD) {
				spin_lock_irqsave(&cqctx->exec_lock, flags);
				cmdq_core_force_remove_task_from_thread
					(task, task->thread);
				task->task_state = TASK_STATE_KILLED;
				spin_unlock_irqrestore(&cqctx->exec_lock,
						       flags);

				/*
				 * release all thread and
				 * mark all active tasks as "KILLED"
				 * (so that thread won't release again)
				 */
				dev_err(dev,
					"[SUSPEND] release all threads and HW clocks\n");
				cmdq_core_release_thread(task);
			}
		}

		/* disable all HW thread */
		dev_err(dev, "[SUSPEND] disable all HW threads\n");
		for (i = 0; i < CMDQ_MAX_THREAD_COUNT; ++i)
			cmdq_core_disable_hw_thread(cqctx, i);

		/* reset all cmdq_thread */
		memset(&cqctx->thread[0], 0, sizeof(cqctx->thread));
		cmdq_core_reset_cmdq_thread(cqctx);

		/* reset all cmd_engine */
		memset(&cqctx->engine[0], 0, sizeof(cqctx->engine));
		cmdq_core_reset_cmdq_engine(cqctx);
	}

	spin_lock_irqsave(&cqctx->thread_lock, flags);
	cqctx->suspended = true;
	spin_unlock_irqrestore(&cqctx->thread_lock, flags);

	/* ALWAYS allow suspend */
	return 0;
}

int cmdq_resume(struct device *dev)
{
	return 0;
}

int cmdq_core_resumed_notifier(struct cmdq_context *cqctx)
{
	/*
	 * Note:
	 * delay resume timing until process-unfreeze done in order to
	 * ensure M4U driver had restore M4U port setting
	 */

	unsigned long flags = 0L;
	int ref_count;

	spin_lock_irqsave(&cqctx->thread_lock, flags);
	ref_count = atomic_read(&cqctx->thread_usage);
	cqctx->suspended = false;

	/*
	 * during suspending, there may be queued tasks.
	 * we should process them if any.
	 */
	if (!work_pending(&cqctx->task_consume_wait_queue_item))
		/* we use system global work queue (kernel thread kworker/n) */
		queue_work(cqctx->task_consume_wq,
			   &cqctx->task_consume_wait_queue_item);

	spin_unlock_irqrestore(&cqctx->thread_lock, flags);

	return 0;
}

static int cmdq_core_exec_task_async_with_retry(struct cmdq_task *task, int tid)
{
	int retry;
	int status;
	struct device *dev = &task->cqctx->pdev->dev;

	retry = 0;
	status = -EFAULT;
	do {
		cmdq_core_verfiy_command_end(task);

		status = cmdq_core_exec_task_async_impl(task, tid);

		if (status >= 0)
			break;

		if ((task->task_state == TASK_STATE_KILLED) ||
		    (task->task_state == TASK_STATE_ERROR)) {
			dev_err(dev, "cmdq_core_exec_task_async_impl fail\n");
			status = -EFAULT;
			break;
		}

		++retry;
	} while (retry < CMDQ_MAX_RETRY_COUNT);

	return status;
}

static int cmdq_get_time_in_ms(unsigned long long start, unsigned long long end)
{
	unsigned long long _duration = end - start;

	do_div(_duration, 1000000);
	return (int)_duration;
}

static void cmdq_core_consume_waiting_list(struct work_struct *work)
{
	struct list_head *p, *n = NULL;
	bool thread_acquired;
	unsigned long long consume_time;
	int waiting_time_ms;
	bool need_log;
	struct cmdq_context *cqctx;
	struct device *dev;

	cqctx = container_of(work, struct cmdq_context,
			     task_consume_wait_queue_item);
	dev = &cqctx->pdev->dev;

	/*
	 * when we're suspending,
	 * do not execute any tasks. delay & hold them.
	 */
	if (cqctx->suspended)
		return;

	consume_time = sched_clock();

	mutex_lock(&cqctx->task_mutex);

	thread_acquired = false;

	/* scan and remove (if executed) waiting tasks */
	list_for_each_safe(p, n, &cqctx->task_wait_list) {
		struct cmdq_task *task;
		struct cmdq_thread *cqtd = NULL;
		int tid;
		int status;
		enum cmdq_hw_thread_priority thread_prio;

		task = list_entry(p, struct cmdq_task, list_entry);

		thread_prio = CMDQ_THR_PRIO_DISPLAY_CONFIG;

		waiting_time_ms = cmdq_get_time_in_ms(task->submit,
						      consume_time);
		need_log = waiting_time_ms >= CMDQ_PREALARM_TIMEOUT_MS;
		/* allocate hw thread */
		tid = cmdq_core_acquire_thread(cqctx, task->scenario);
		if (tid != CMDQ_INVALID_THREAD)
			cqtd = &cqctx->thread[tid];

		if (tid == CMDQ_INVALID_THREAD || !cqtd) {
			/* have to wait, remain in wait list */
			dev_warn(dev, "acquire thread fail, need to wait\n");
			if (need_log) /* task wait too long */
				dev_warn(dev, "waiting:%dms, task:0x%p\n",
					 waiting_time_ms, task);
			continue;
		}

		/* some task is ready to run */
		thread_acquired = true;

		/*
		 * start execution
		 * remove from wait list and put into active list
		 */
		list_del_init(&task->list_entry);
		list_add_tail(&task->list_entry,
			      &cqctx->task_active_list);

		/* run task on thread */
		status = cmdq_core_exec_task_async_with_retry(task, tid);
		if (status < 0) {
			dev_err(dev, "%s fail, release task 0x%p\n",
				__func__, task);
			cmdq_core_release_thread(task);
			cmdq_core_release_task_unlocked(task);
			task = NULL;
		}
	}

	if (thread_acquired) {
		/*
		 * notify some task's sw thread to change their waiting state.
		 * (if they have already called
		 *  cmdq_core_wait_result_and_release_task())
		 */
		wake_up_all(&cqctx->thread_dispatch_queue);
	}

	mutex_unlock(&cqctx->task_mutex);
}

static int
cmdq_core_submit_task_async_impl(struct cmdq_command *cmd_desc,
				 struct cmdq_task **task_out)
{
	struct cmdq_task *task;
	struct cmdq_context *cqctx = cmd_desc->cqctx;

	cmdq_core_verfiy_command_desc_end(cmd_desc);

	/*
	 * Allocate task.
	 * This creates a new task and put into tail of waiting list.
	 */
	task = cmdq_core_acquire_task(cmd_desc);

	if (!task)
		return -EFAULT;

	if (task_out)
		*task_out = task;

	/*
	 * Consume the waiting list.
	 * This may or may not execute the task, depending on available threads.
	 */
	cmdq_core_consume_waiting_list(&cqctx->task_consume_wait_queue_item);

	return 0;
}

int cmdq_core_submit_task_async(struct cmdq_command *cmd_desc,
				struct cmdq_task **task_out)
{
	int status;
	struct cmdq_task *task = NULL;

	status = cmdq_core_submit_task_async_impl(cmd_desc, &task);
	if (task_out)
		*task_out = task;

	return status;
}

int cmdq_core_release_task(struct cmdq_task *task)
{
	unsigned long flags;
	int status;
	struct cmdq_context *cqctx = task->cqctx;
	int tid = task->thread;
	struct cmdq_thread *cqtd = &cqctx->thread[tid];
	void __iomem *gce_base_va = cqctx->cqdev.base_va;

	if (tid != CMDQ_INVALID_THREAD && cqtd) {
		/* this task is being executed (or queueed) on a hw thread */

		/* get sw lock first to ensure atomic access hw */
		spin_lock_irqsave(&cqctx->exec_lock, flags);
		smp_mb();	/* make sure atomic access hw */

		status = cmdq_core_force_remove_task_from_thread(task, tid);
		if (cqtd->task_count > 0)
			cmdq_core_resume_hw_thread(gce_base_va, tid);

		spin_unlock_irqrestore(&cqctx->exec_lock, flags);
		wake_up(&cqctx->wait_queue[tid]);
	}

	cmdq_core_release_thread(task);
	cmdq_core_release_task_internal(task);
	return 0;
}

static int cmdq_core_wait_result_and_release_task(struct cmdq_task *task,
						  long timeout_jiffies)
{
	int status;
	int tid;
	struct cmdq_context *cqctx;

	if (!task) {
		pr_err("%s err ptr=0x%p\n", __func__, task);
		return -EFAULT;
	}

	if (task->task_state == TASK_STATE_IDLE) {
		pr_err("%s task=0x%p is IDLE\n", __func__, task);
		return -EFAULT;
	}

	cqctx = task->cqctx;

	/* wait for task finish */
	tid = task->thread;
	status = cmdq_core_wait_task_done(task, timeout_jiffies);

	/* release */
	cmdq_core_release_thread(task);
	cmdq_core_release_task_internal(task);

	return status;
}

int cmdq_core_wait_and_release_task(struct cmdq_task *task,
				    long timeout_jiffies)
{
	return cmdq_core_wait_result_and_release_task(task, timeout_jiffies);
}

static void cmdq_core_auto_release_work(struct work_struct *work_item)
{
	struct cmdq_task *task;

	task = container_of(work_item, struct cmdq_task, auto_release_work);

	if (task) {
		int status;
		cmdq_async_flush_cb finish_cb;
		void *user_data;
		long to; /* timeout jiffies */

		finish_cb = task->flush_cb;
		user_data = task->flush_data;

		to = msecs_to_jiffies(CMDQ_DEFAULT_TIMEOUT_MS);
		status = cmdq_core_wait_result_and_release_task(task, to);
		task = NULL;

		if (finish_cb)
			finish_cb(user_data);
	}
}

int cmdq_core_auto_release_task(struct cmdq_task *task)
{
	struct cmdq_context *cqctx = task->cqctx;

	/*
	 * the work item is embeded in task already
	 * but we need to initialized it
	 */
	INIT_WORK(&task->auto_release_work, cmdq_core_auto_release_work);

	queue_work(cqctx->task_auto_release_wq,
		   &task->auto_release_work);
	return 0;
}

int cmdq_core_submit_task(struct cmdq_command *cmd_desc)
{
	int status;
	struct cmdq_task *task;
	struct device *dev = &cmd_desc->cqctx->pdev->dev;
	long to; /* timeout jiffies */

	status = cmdq_core_submit_task_async(cmd_desc, &task);

	if (status >= 0) {
		to = msecs_to_jiffies(CMDQ_DEFAULT_TIMEOUT_MS);
		status = cmdq_core_wait_result_and_release_task(task, to);
		if (status < 0)
			dev_err(dev, "task(0x%p) wait fail\n", task);
	} else {
		dev_err(dev, "cmdq_core_submit_task_async failed=%d", status);
	}

	return status;
}

void cmdq_core_deinitialize(struct platform_device *pdev)
{
	struct list_head *p;
	int index;
	struct cmdq_context *cqctx =
		(struct cmdq_context *)platform_get_drvdata(pdev);
	struct list_head *lists[] = {
		&cqctx->task_free_list,
		&cqctx->task_active_list,
		&cqctx->task_wait_list
	};

	/*
	 * Directly destroy the auto release WQ
	 * since we're going to release tasks anyway.
	 */
	destroy_workqueue(cqctx->task_auto_release_wq);
	cqctx->task_auto_release_wq = NULL;

	destroy_workqueue(cqctx->task_consume_wq);
	cqctx->task_consume_wq = NULL;

	/* release all tasks in both list */
	for (index = 0; index < (sizeof(lists) / sizeof(lists[0])); ++index) {
		list_for_each(p, lists[index]) {
			struct cmdq_task *task;

			mutex_lock(&cqctx->task_mutex);

			task = list_entry(p, struct cmdq_task, list_entry);

			/* free allocated DMA buffer */
			cmdq_task_free_task_command_buffer(task);
			kmem_cache_free(cqctx->task_cache, task);
			list_del(p);

			mutex_unlock(&cqctx->task_mutex);
		}
	}

	kmem_cache_destroy(cqctx->task_cache);
	cqctx->task_cache = NULL;

	/* release emergency buffer */
	cmdq_core_uninit_emergency_buffer(cqctx);

	/* de-initialize cmdq dev related data */
	cmdq_dev_deinit(cqctx);

	devm_kfree(&pdev->dev, cqctx);
}

void cmdq_core_set_event(void __iomem *gce_base_va,
			 enum cmdq_event event)
{
	cmdq_reg_writel_offset((1 << 16) | event,
			       gce_base_va, CMDQ_SYNC_TOKEN_UPD_OFFSET);
}

static char *cmdq_core_get_clk_name(enum cmdq_clk clk_enum)
{
	switch (clk_enum) {
	case CMDQ_CLK_INFRA_GCE:
		return "gce";
	default:
		return "unknown";
	}
}

int cmdq_core_get_clk_map(struct cmdq_context *cqctx)
{
	int i;
	struct device *dev = &cqctx->pdev->dev;

	for (i = 0; i < CMDQ_CLK_NUM; i++) {
		char *clk_name = cmdq_core_get_clk_name(i);

		cqctx->clk_map[i] = devm_clk_get(dev, clk_name);
		if (IS_ERR(cqctx->clk_map[i])) {
			dev_err(dev, "get clk:%s(id=%d) fail\n", clk_name, i);
			return PTR_ERR(cqctx->clk_map[i]);
		}
	}

	return 0;
}

int cmdq_core_enable_ccf_clk(struct cmdq_context *cqctx,
			     enum cmdq_clk clk_enum)
{
	int ret = 0;
	struct device *dev = &cqctx->pdev->dev;

	if (IS_ERR(cqctx->clk_map[clk_enum])) {
		dev_err(dev, "enable ccf clk:%s(id=%d) fail\n",
			cmdq_core_get_clk_name(clk_enum), clk_enum);
		ret = -1;
	} else {
		ret += clk_prepare(cqctx->clk_map[clk_enum]);
		ret += clk_enable(cqctx->clk_map[clk_enum]);
		if (ret)
			dev_err(dev, "prepare/enable ccf clk:%s(id=%d) fail\n",
				cmdq_core_get_clk_name(clk_enum), clk_enum);
	}

	return ret;
}

int cmdq_core_disable_ccf_clk(struct cmdq_context *cqctx,
			      enum cmdq_clk clk_enum)
{
	int ret = 0;
	struct device *dev = &cqctx->pdev->dev;

	if (IS_ERR(cqctx->clk_map[clk_enum])) {
		dev_err(dev, "disable ccf clock:%s(id=%d) fail\n",
			cmdq_core_get_clk_name(clk_enum), clk_enum);
		ret = -1;
	} else {
		clk_disable(cqctx->clk_map[clk_enum]);
		clk_unprepare(cqctx->clk_map[clk_enum]);
	}

	return ret;
}
