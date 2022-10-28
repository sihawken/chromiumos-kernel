// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

#include <linux/clk.h>
#include <linux/dma-mapping.h>
#include <linux/io.h>
#include <linux/mailbox_controller.h>
#include <linux/sched/clock.h>
#include <linux/timer.h>
#include <linux/of_platform.h>

#include <linux/soc/mediatek/cmdq-sec.h>
#include <linux/mailbox/cmdq-sec-mailbox.h>
#include <linux/mailbox/cmdq-sec-tl-api.h>
#include <linux/mailbox/cmdq-sec-tee.h>

#define CMDQ_SEC_DRV_NAME	"cmdq_sec_mbox"

#define CMDQ_THR_BASE		(0x100)
#define CMDQ_THR_SIZE		(0x80)
#define CMDQ_THR_EXEC_CNT_PA	(0x28)

/*
 * CMDQ secure context struct
 * note it is not global data, each process has its own CMDQ sec context
 */
struct cmdq_sec_context {
	struct list_head		listEntry;

	/* basic info */
	uint32_t			tgid; /* tgid of process context */
	uint32_t			referCount; /* reference count for open cmdq device node */

	/* iwc state */
	enum CMDQ_IWC_STATE_ENUM	state;

	/* iwc information */
	void				*iwc_msg; /* message buffer */

	struct cmdq_sec_tee_context	tee; /* trustzone parameters */
};

struct cmdq_sec_task {
	struct list_head	list_entry;
	dma_addr_t		pa_base;
	struct cmdq_sec_thread	*thread;
	struct cmdq_pkt		*pkt;
	u64			exec_time;
	struct work_struct	exec_work;

	bool			resetExecCnt;
	u32			waitCookie;

	u64			engineFlag;
	s32			scenario;
	u64			trigger;
};

struct cmdq_sec_thread {
	/* following part sync with struct cmdq_thread */
	struct mbox_chan	*chan;
	void __iomem		*base;
	phys_addr_t		gce_pa;
	struct list_head	task_list;
	struct timer_list	timeout;
	u32			timeout_ms;
	struct work_struct	timeout_work;
	u32			priority;
	u32			idx;
	bool			occupied;
	bool			dirty;

	/* following part only secure ctrl */
	u32			wait_cookie;
	u32			next_cookie;
	u32			task_cnt;
	struct workqueue_struct	*task_exec_wq;
};

/**
 * shared memory between normal and secure world
 */
struct cmdq_sec_shared_mem {
	void		*va;
	dma_addr_t	pa;
	u32		size;
};

struct cmdq_sec {
	/* mbox / base / base_pa must sync with struct cmdq */
	struct mbox_controller		mbox;
	void __iomem			*base;
	phys_addr_t			base_pa;
	u32				hwid;
	struct cmdq_base		*clt_base;
	struct cmdq_client		*clt;
	struct cmdq_pkt			*clt_pkt;
	struct work_struct		irq_notify_work;
	bool				notify_run;
	u64				sec_invoke;
	u64				sec_done;

	struct mutex			exec_lock;
	struct cmdq_sec_thread		thread[CMDQ_THR_MAX_COUNT];
	u32				gce_clk_num;
	struct clk_bulk_data		clocks[CMDQ_GCE_CORE_NUM_MAX];
	bool				suspended;
	struct workqueue_struct		*notify_wq;
	struct workqueue_struct		*timeout_wq;

	atomic_t			path_res;
	struct cmdq_sec_shared_mem	*shared_mem;
	struct cmdq_sec_context		*context;
	struct iwcCmdqCancelTask_t	cancel;
	u8				shift_pa;
};

static atomic_t cmdq_path_res = ATOMIC_INIT(0);
static u32 cmdq_hwid = 0;

static s32 cmdq_sec_task_submit(struct cmdq_sec *cmdq, struct cmdq_sec_task *task,
				const u32 iwc_cmd, const u32 thrd_idx, void *data);

/* operator API */
static inline void cmdq_sec_setup_tee_context_base(struct cmdq_sec_context *context)
{
	cmdq_sec_setup_tee_context(&context->tee);
}

static inline s32 cmdq_sec_init_context_base(struct cmdq_sec_context *context)
{
	s32 status;

	status = cmdq_sec_init_context(&context->tee);
	if (status < 0)
		return status;

	return status;
}

u8 cmdq_sec_get_shift_pa(struct mbox_chan *chan)
{
	struct cmdq_sec *cmdq = container_of(chan->mbox, struct cmdq_sec, mbox);

	return cmdq->shift_pa;
}
EXPORT_SYMBOL(cmdq_sec_get_shift_pa);

s32 cmdq_sec_insert_backup_cookie(struct cmdq_pkt *pkt)
{
	struct cmdq_client *cl = (struct cmdq_client *)pkt->cl;
	struct cmdq_sec_thread *thread = ((struct mbox_chan *)(cl->chan))->con_priv;
	struct cmdq_sec *cmdq = container_of(thread->chan->mbox, struct cmdq_sec, mbox);
	struct cmdq_operand left, right;
	dma_addr_t addr;

	if (!thread->occupied || !cmdq->shared_mem)
		return -EFAULT;

	pr_debug("%s %d: pkt:%p thread:%u gce:%#lx",
		__func__, __LINE__, pkt, thread->idx, (unsigned long)cmdq->base_pa);

	addr = (u32)(thread->gce_pa + CMDQ_THR_BASE +
		CMDQ_THR_SIZE * thread->idx + CMDQ_THR_EXEC_CNT_PA);

	cmdq_pkt_assign(pkt, CMDQ_THR_SPR_IDX1, CMDQ_GET_ADDR_HIGH(addr));
	cmdq_pkt_read_s(pkt, CMDQ_THR_SPR_IDX1, CMDQ_GET_ADDR_LOW(addr), CMDQ_THR_SPR_IDX1);

	left.reg = true;
	left.idx = CMDQ_THR_SPR_IDX1;
	right.reg = false;
	right.value = 1;
	cmdq_pkt_logic_command(pkt, CMDQ_LOGIC_ADD, CMDQ_THR_SPR_IDX1, &left, &right);

	addr = cmdq->shared_mem->pa + CMDQ_SEC_SHARED_THR_CNT_OFFSET +
		thread->idx * sizeof(u32);

	cmdq_pkt_assign(pkt, CMDQ_THR_SPR_IDX2, CMDQ_GET_ADDR_HIGH(addr));
	cmdq_pkt_write_s(pkt, CMDQ_THR_SPR_IDX2, CMDQ_GET_ADDR_LOW(addr), CMDQ_THR_SPR_IDX1);
	cmdq_pkt_set_event(pkt, CMDQ_TOKEN_SECURE_THR_EOF);

	return 0;
}
EXPORT_SYMBOL(cmdq_sec_insert_backup_cookie);

static u32 cmdq_sec_get_cookie(struct cmdq_sec *cmdq, u32 idx)
{
	return *(u32 *)(cmdq->shared_mem->va +
		CMDQ_SEC_SHARED_THR_CNT_OFFSET + idx * sizeof(u32));
}

static void cmdq_sec_task_done(struct cmdq_sec_task *task, int sta)
{
	struct cmdq_cb_data data;

	data.sta = sta;
	data.pkt = task->pkt;

	pr_debug("%s task:%p pkt:%p err:%d",
		__func__, task, task->pkt, sta);

	mbox_chan_received_data(task->thread->chan, &data);

	list_del_init(&task->list_entry);
	kfree(task);
}

static bool cmdq_sec_irq_handler(struct cmdq_sec_thread *thread, const u32 cookie, const s32 err)
{
	struct cmdq_sec_task *task, *temp, *cur_task = NULL;
	struct cmdq_sec *cmdq = container_of(thread->chan->mbox, struct cmdq_sec, mbox);
	unsigned long flags;
	s32 done;

	spin_lock_irqsave(&thread->chan->lock, flags);
	if (thread->wait_cookie <= cookie)
		done = cookie - thread->wait_cookie + 1;
	else if (thread->wait_cookie == (cookie + 1) % CMDQ_MAX_COOKIE_VALUE)
		done = 0;
	else
		done = CMDQ_MAX_COOKIE_VALUE - thread->wait_cookie + 1 +
			cookie + 1;

	list_for_each_entry_safe(task, temp, &thread->task_list, list_entry) {
		if (!done)
			break;

		cmdq_sec_task_done(task, err);

		if (thread->task_cnt)
			thread->task_cnt -= 1;

		done--;
	}

	cur_task = list_first_entry_or_null(&thread->task_list,
		struct cmdq_sec_task, list_entry);

	if (err && cur_task) {
		spin_unlock_irqrestore(&thread->chan->lock, flags);

		/* for error task, cancel, callback and done */
		memset(&cmdq->cancel, 0, sizeof(cmdq->cancel));
		cmdq_sec_task_submit(cmdq, cur_task, CMD_CMDQ_TL_CANCEL_TASK,
				     thread->idx, &cmdq->cancel);

		cmdq_sec_task_done(task, err);

		spin_lock_irqsave(&thread->chan->lock, flags);

		task = list_first_entry_or_null(&thread->task_list,
			struct cmdq_sec_task, list_entry);
		if (cur_task == task)
			cmdq_sec_task_done(cur_task, err);
		else
			pr_err("task list changed");

		/* error case stop all task for secure,
		 * since secure tdrv always remove all when cancel
		 */
		while (!list_empty(&thread->task_list)) {
			cur_task = list_first_entry(&thread->task_list,
				struct cmdq_sec_task, list_entry);

			cmdq_sec_task_done(cur_task, -ECONNABORTED);
		}
	} else if (err) {
		pr_debug("error but all task done, check notify callback");
	}

	if (list_empty(&thread->task_list)) {
		thread->wait_cookie = 0;
		thread->next_cookie = 0;
		thread->task_cnt = 0;
		__raw_writel(0, cmdq->shared_mem->va +
			     CMDQ_SEC_SHARED_THR_CNT_OFFSET +
			     thread->idx * sizeof(s32));
		spin_unlock_irqrestore(&thread->chan->lock, flags);
		del_timer(&thread->timeout);
		return true;
	}

	thread->wait_cookie = cookie % CMDQ_MAX_COOKIE_VALUE + 1;

 	mod_timer(&thread->timeout, jiffies + msecs_to_jiffies(thread->timeout_ms));
	spin_unlock_irqrestore(&thread->chan->lock, flags);

	return false;
}

static void cmdq_sec_irq_notify_work(struct work_struct *work_item)
{
	struct cmdq_sec *cmdq = container_of(work_item, struct cmdq_sec, irq_notify_work);
	s32 i;

	mutex_lock(&cmdq->exec_lock);

	for (i = 0; i < CMDQ_MAX_SECURE_THREAD_COUNT; i++) {
		struct cmdq_sec_thread *thread = &cmdq->thread[CMDQ_MIN_SECURE_THREAD_ID + i];
		u32 cookie = cmdq_sec_get_cookie(cmdq, thread->idx);

		if (cookie < thread->wait_cookie || !thread->task_cnt)
			continue;

		cmdq_sec_irq_handler(thread, cookie, 0);
	}

	mutex_unlock(&cmdq->exec_lock);
}

static void cmdq_sec_irq_notify_callback(struct mbox_client *cl, void *mssg)
{
	struct cmdq_cb_data *data = (struct cmdq_cb_data *)mssg;
	struct cmdq_pkt *pkt = data->pkt;
	struct cmdq_sec *cmdq = (struct cmdq_sec *)pkt->cb_data;

	if (!work_pending(&cmdq->irq_notify_work))
		queue_work(cmdq->notify_wq, &cmdq->irq_notify_work);
	else
		pr_debug("last notify callback working");
}

static s32 cmdq_sec_irq_notify_start(struct cmdq_sec *cmdq)
{
	s32 err;

	if (cmdq->notify_run)
		return 0;

	if (!cmdq->clt_pkt) {
		cmdq->clt = cmdq_mbox_create(cmdq->mbox.dev, 0);
		if (!cmdq->clt || IS_ERR(cmdq->clt)) {
			pr_err("clt mbox_create failed clt:%p index:%d",
				cmdq->clt, CMDQ_SEC_IRQ_THREAD);
			return -EINVAL;
		}
		cmdq->clt->client.rx_callback = cmdq_sec_irq_notify_callback;

		cmdq->clt_pkt = cmdq_pkt_create(cmdq->clt, CMDQ_BUF_ALLOC_SIZE);
		if (!cmdq->clt_pkt || IS_ERR(cmdq->clt_pkt)) {
			pr_err("clt_pkt cmdq_pkt_create failed pkt:%p index:%d",
				cmdq->clt_pkt, CMDQ_SEC_IRQ_THREAD);
			return -EINVAL;
		}

		INIT_WORK(&cmdq->irq_notify_work, cmdq_sec_irq_notify_work);
	}

	cmdq_pkt_wfe(cmdq->clt_pkt, CMDQ_TOKEN_SECURE_THR_EOF, true);
	cmdq_pkt_finalize_loop(cmdq->clt_pkt);
	cmdq_clear_event(cmdq->clt->chan, CMDQ_TOKEN_SECURE_THR_EOF);

	cmdq->clt_pkt->cb_data = (void *)cmdq;

	dma_sync_single_for_device(cmdq->mbox.dev,
				   cmdq->clt_pkt->pa_base,
				   cmdq->clt_pkt->cmd_buf_size,
				   DMA_TO_DEVICE);

	err = mbox_send_message(cmdq->clt->chan, cmdq->clt_pkt);
	mbox_client_txdone(cmdq->clt->chan, 0);
	if (err < 0) {
		pr_err("cmdq_sec_irq_notify_start failed:%d", err);
		cmdq_mbox_stop(cmdq->clt->chan);
	} else {
		cmdq->notify_run = true;
		pr_info("%s gce:%#lx", __func__, (unsigned long)cmdq->base_pa);
	}

	return err;
}

static s32 cmdq_sec_session_init(struct cmdq_sec_context *context)
{
	s32 err = 0;

	if (context->state >= IWC_SES_OPENED) {
		pr_debug("session opened:%u", context->state);
		return err;
	}

	switch (context->state) {
	case IWC_INIT:
		err = cmdq_sec_init_context_base(context);
		if (err)
			break;
		context->state = IWC_CONTEXT_INITED;
	fallthrough;
	case IWC_CONTEXT_INITED:
		if (context->iwc_msg) {
			pr_err("iwcMessage not NULL:%p", context->iwc_msg);
			err = -EINVAL;
			break;
		}

		err = cmdq_sec_allocate_wsm(&context->tee,
			&context->iwc_msg, sizeof(struct iwcCmdqMessage_t));
		if (err)
			break;

		context->state = IWC_WSM_ALLOCATED;
	fallthrough;
	case IWC_WSM_ALLOCATED:
		err = cmdq_sec_open_session(&context->tee, context->iwc_msg);
		if (err)
			break;

		context->state = IWC_SES_OPENED;
	fallthrough;
	default:
		break;
	}
	return err;
}

static s32 cmdq_sec_fill_iwc_msg(struct cmdq_sec_context *context,
				 struct cmdq_sec_task *task, u32 thrd_idx)
{
	struct iwcCmdqMessage_t *iwc_msg = NULL;
	struct cmdq_sec_data *data = (struct cmdq_sec_data *)task->pkt->sec_data;
	u32 size = 0, offset = 0, *instr;

	iwc_msg = (struct iwcCmdqMessage_t *)context->iwc_msg;

	if (CMDQ_TZ_CMD_BLOCK_SIZE < task->pkt->cmd_buf_size + 4 * CMDQ_INST_SIZE) {
		pr_err("task:%p size:%zu > %u",
			task, task->pkt->cmd_buf_size, CMDQ_TZ_CMD_BLOCK_SIZE);
		return -EFAULT;
	}

	if (thrd_idx == CMDQ_INVALID_THREAD) {
		iwc_msg->command.commandSize = 0;
		iwc_msg->command.metadata.addrListLength = 0;
		return 0;
	}

	iwc_msg->command.thread = thrd_idx;
	iwc_msg->command.scenario = task->scenario;
	iwc_msg->command.engineFlag = task->engineFlag;
	size = task->pkt->cmd_buf_size;
	memcpy(iwc_msg->command.pVABase + offset, task->pkt->va_base, size);
	iwc_msg->command.commandSize += size;
	offset += size / 4;

	if (iwc_msg->command.commandSize == 0) {
		pr_err("%s %d: commandSize is 0\n", __func__, __LINE__);
		return 0;
	}

	instr = &iwc_msg->command.pVABase[iwc_msg->command.commandSize / 4 - 4];
	if (instr[0] == 0x1 && instr[1] == 0x40000000)
		instr[0] = 0;
	else
		pr_err("%s %d: find EOC failed: %#x %#x",
			__func__, __LINE__, instr[1], instr[0]);

	iwc_msg->command.waitCookie = task->waitCookie;
	iwc_msg->command.resetExecCnt = task->resetExecCnt;

	if (data->addrMetadataCount) {
		struct iwcCmdqAddrMetadata_t *addr;

		iwc_msg->command.metadata.addrListLength = data->addrMetadataCount;
		memcpy(iwc_msg->command.metadata.addrList,
			(u32 *)(unsigned long)data->addrMetadatas,
			data->addrMetadataCount * sizeof(*addr));

		addr = iwc_msg->command.metadata.addrList;
	}

	iwc_msg->command.metadata.enginesNeedDAPC = data->enginesNeedDAPC;
	iwc_msg->command.metadata.enginesNeedPortSecurity =
		data->enginesNeedPortSecurity;
	iwc_msg->command.hNormalTask = (unsigned long)task->pkt;

	return 0;
}

static s32 cmdq_sec_session_send(struct cmdq_sec_context *context,
				 struct cmdq_sec_task *task, const u32 iwc_cmd,
				 const u32 thrd_idx, struct cmdq_sec *cmdq)
{
	s32 err = 0;
	u64 cost;
	struct iwcCmdqMessage_t *iwc_msg = NULL;

	iwc_msg = (struct iwcCmdqMessage_t *)context->iwc_msg;

	memset(iwc_msg, 0, sizeof(*iwc_msg));
	iwc_msg->cmd = iwc_cmd;
	iwc_msg->cmdq_id = cmdq->hwid;
	iwc_msg->command.thread = thrd_idx;

	switch (iwc_cmd) {
	case CMD_CMDQ_TL_SUBMIT_TASK:
		err = cmdq_sec_fill_iwc_msg(context, task, thrd_idx);
		if (err)
			return err;
		break;
	case CMD_CMDQ_TL_CANCEL_TASK:
		iwc_msg->cancelTask.waitCookie = task->waitCookie;
		iwc_msg->cancelTask.thread = thrd_idx;
		break;
	case CMD_CMDQ_TL_PATH_RES_ALLOCATE:
		if (!cmdq->shared_mem || !cmdq->shared_mem->va) {
			pr_err("%s %d: shared_mem is NULL", __func__, __LINE__);
			return -EFAULT;
		}
		iwc_msg->pathResource.size = cmdq->shared_mem->size;
		iwc_msg->pathResource.shareMemoyPA = cmdq->shared_mem->pa;
		iwc_msg->pathResource.useNormalIRQ = 1;
		break;
	default:
		break;
	}

	cmdq->sec_invoke = sched_clock();
	pr_debug("%s execute cmdq:%p task:%lx command:%u thread:%u cookie:%d",
		__func__, cmdq, (unsigned long)task, iwc_cmd, thrd_idx,
		task ? task->waitCookie : -1);

	/* send message */
	err = cmdq_sec_execute_session(&context->tee, iwc_cmd, CMDQ_TIMEOUT_DEFAULT);

	cmdq->sec_done = sched_clock();
	cost = div_u64(cmdq->sec_done - cmdq->sec_invoke, 1000000);
	if (cost >= CMDQ_TIMEOUT_DEFAULT)
		pr_err("%s execute timeout cmdq:%p task:%lx cost:%lluus",
			__func__, cmdq, (unsigned long)task, cost);
	else
		pr_debug("%s execute done cmdq:%p task:%lx cost:%lluus",
			__func__, cmdq, (unsigned long)task, cost);

	if (err == 0)
		context->state = IWC_SES_ON_TRANSACTED;

	return err;
}

static s32 cmdq_sec_session_reply(const u32 iwc_cmd, struct iwcCmdqMessage_t *iwc_msg,
				  void *data, struct cmdq_sec_task *task)
{
	struct iwcCmdqCancelTask_t *cancel = data;
	struct cmdq_sec_data *sec_data = task->pkt->sec_data;

	if (iwc_cmd == CMD_CMDQ_TL_SUBMIT_TASK) {
		if (iwc_msg->rsp < 0) {
			/* submit fail case copy status */
			memcpy(&sec_data->sec_status, &iwc_msg->secStatus,
				sizeof(sec_data->sec_status));
			sec_data->response = iwc_msg->rsp;
		}
	} else if (iwc_cmd == CMD_CMDQ_TL_CANCEL_TASK && cancel) {
		/* cancel case only copy cancel result */
		memcpy(cancel, &iwc_msg->cancelTask, sizeof(*cancel));
	}

	return iwc_msg->rsp;
}

static s32 cmdq_sec_task_submit(struct cmdq_sec *cmdq, struct cmdq_sec_task *task,
				const u32 iwc_cmd, const u32 thrd_idx, void *data)
{
	struct cmdq_sec_context *context;
	s32 err;

	do {
		if (!cmdq->context) {
			context = kzalloc(sizeof(*cmdq->context), GFP_ATOMIC);
			if (!context) {
				err = -CMDQ_ERR_NULL_SEC_CTX_HANDLE;
				break;
			}
			cmdq->context = context;
			cmdq->context->state = IWC_INIT;
			cmdq->context->tgid = current->tgid;
		}

		if (cmdq->context->state == IWC_INIT)
			cmdq_sec_setup_tee_context_base(cmdq->context);

		err = cmdq_sec_session_init(cmdq->context);
		if (err) {
			err = -CMDQ_ERR_SEC_CTX_SETUP;
			break;
		}

		err = cmdq_sec_irq_notify_start(cmdq);
		if (err < 0) {
			pr_err("%s %d: start irq notify fail", __func__, __LINE__);
			break;
		}

		err = cmdq_sec_session_send(cmdq->context, task, iwc_cmd, thrd_idx, cmdq);
		if (err)
			pr_err("%s %d: cmdq_sec_session_send fail: %d\n", __func__, __LINE__, err);
		else
			err = cmdq_sec_session_reply(iwc_cmd, cmdq->context->iwc_msg, data, task);
	} while (0);

	if (err)
		pr_err("%s %d: sec invoke err:%d task:%p thread:%u gce:%#lx",
			__func__, __LINE__, err, task, thrd_idx, (unsigned long)cmdq->base_pa);

	return err;
}

static int cmdq_sec_suspend(struct device *dev)
{
	struct cmdq_sec *cmdq = dev_get_drvdata(dev);

	cmdq->suspended = true;
	clk_bulk_disable_unprepare(cmdq->gce_clk_num, cmdq->clocks);
	return 0;
}

static int cmdq_sec_resume(struct device *dev)
{
	struct cmdq_sec *cmdq = dev_get_drvdata(dev);

	WARN_ON(clk_bulk_prepare_enable(cmdq->gce_clk_num, cmdq->clocks));
	cmdq->suspended = false;
	return 0;
}

static const struct dev_pm_ops cmdq_sec_pm_ops = {
	.suspend = cmdq_sec_suspend,
	.resume = cmdq_sec_resume,
};

static const struct of_device_id cmdq_sec_of_ids[] = {
	{.compatible = "mediatek,mt8188-gce-sec",},
	{.compatible = "mediatek,mt8195-gce-sec",},
	{}
};

static void cmdq_sec_task_exec_work(struct work_struct *work_item)
{
	struct cmdq_sec_task *task = container_of(work_item, struct cmdq_sec_task, exec_work);
	struct cmdq_sec *cmdq = container_of(task->thread->chan->mbox, struct cmdq_sec, mbox);
	struct cmdq_sec_data *data;
	unsigned long flags;
	s32 err;

	pr_debug("%s gce:%#lx task:%p pkt:%p thread:%u",
		__func__, (unsigned long)cmdq->base_pa, task, task->pkt, task->thread->idx);

	if (!task->pkt->sec_data) {
		pr_err("pkt:%p without sec_data", task->pkt);
		return;
	}
	data = (struct cmdq_sec_data *)task->pkt->sec_data;

	mutex_lock(&cmdq->exec_lock);

	spin_lock_irqsave(&task->thread->chan->lock, flags);
	if (!task->thread->task_cnt) {
		mod_timer(&task->thread->timeout, jiffies +
			msecs_to_jiffies(task->thread->timeout_ms));
		task->thread->wait_cookie = 1;
		task->thread->next_cookie = 1;
		task->thread->task_cnt = 0;
		__raw_writel(0, cmdq->shared_mem->va +
			     CMDQ_SEC_SHARED_THR_CNT_OFFSET +
			     task->thread->idx * sizeof(s32));
	}

	task->resetExecCnt = task->thread->task_cnt ? false : true;
	task->waitCookie = task->thread->next_cookie;
	task->thread->next_cookie = (task->thread->next_cookie + 1) % CMDQ_MAX_COOKIE_VALUE;
	list_add_tail(&task->list_entry, &task->thread->task_list);
	task->thread->task_cnt += 1;
	spin_unlock_irqrestore(&task->thread->chan->lock, flags);
	task->trigger = sched_clock();

	if (!atomic_cmpxchg(&cmdq_path_res, 0, 1)) {
		err = cmdq_sec_task_submit(cmdq, NULL, CMD_CMDQ_TL_PATH_RES_ALLOCATE,
					   CMDQ_INVALID_THREAD, NULL);
		if (err) {
			atomic_set(&cmdq_path_res, 0);
			goto task_err_callback;
		}
	}

	if (task->thread->task_cnt > CMDQ_MAX_TASK_IN_SECURE_THREAD) {
		pr_err("task_cnt:%u cannot more than %u task:%p thrd-idx:%u",
			task->thread->task_cnt, CMDQ_MAX_TASK_IN_SECURE_THREAD,
			task, task->thread->idx);
		err = -EMSGSIZE;
		goto task_err_callback;
	}

	err = cmdq_sec_task_submit(cmdq, task, CMD_CMDQ_TL_SUBMIT_TASK, task->thread->idx, NULL);
	if (err)
		pr_err("task submit CMD_CMDQ_TL_SUBMIT_TASK failed:%d gce:%#lx task:%p thread:%u",
			err, (unsigned long)cmdq->base_pa, task, task->thread->idx);

task_err_callback:
	if (err) {
		struct cmdq_cb_data cb_data;

		cb_data.pkt = task->pkt;
		cmdq_sec_task_done(task, 0);

		spin_lock_irqsave(&task->thread->chan->lock, flags);
		if (!task->thread->task_cnt)
			pr_err("thread:%u task_cnt:%u cannot below zero",
				task->thread->idx, task->thread->task_cnt);
		else
			task->thread->task_cnt -= 1;

		task->thread->next_cookie = (task->thread->next_cookie - 1 +
			CMDQ_MAX_COOKIE_VALUE) % CMDQ_MAX_COOKIE_VALUE;
		list_del(&task->list_entry);
		pr_debug("gce:%#lx err:%d task:%p pkt:%p thread:%u task_cnt:%u wait_cookie:%u next_cookie:%u",
			(unsigned long)cmdq->base_pa, err, task, task->pkt,
			task->thread->idx, task->thread->task_cnt,
			task->thread->wait_cookie, task->thread->next_cookie);
		spin_unlock_irqrestore(&task->thread->chan->lock, flags);
		kfree(task);
	}
	mutex_unlock(&cmdq->exec_lock);
}

static int cmdq_sec_mbox_send_data(struct mbox_chan *chan, void *data)
{
	struct cmdq_pkt *pkt = (struct cmdq_pkt *)data;
	struct cmdq_sec_data *sec_data = (struct cmdq_sec_data *)pkt->sec_data;
	struct cmdq_sec_thread *thread = (struct cmdq_sec_thread *)chan->con_priv;
	struct cmdq_sec_task *task;

	if (!sec_data)
		return -EINVAL;

	task = kzalloc(sizeof(*task), GFP_ATOMIC);
	if (!task)
		return -ENOMEM;

	task->pkt = pkt;
	task->thread = thread;
	task->scenario = sec_data->scenario;
	task->engineFlag = sec_data->enginesNeedDAPC | sec_data->enginesNeedPortSecurity;

	INIT_WORK(&task->exec_work, cmdq_sec_task_exec_work);
	queue_work(thread->task_exec_wq, &task->exec_work);
	return 0;
}

static void cmdq_sec_thread_timeout(struct timer_list *t)
{
	struct cmdq_thread *thread = from_timer(thread, t, timeout);
	struct cmdq_sec *cmdq = container_of(thread->chan->mbox, struct cmdq_sec, mbox);

	if (!work_pending(&thread->timeout_work))
		queue_work(cmdq->timeout_wq, &thread->timeout_work);
}

static void cmdq_sec_task_timeout_work(struct work_struct *work_item)
{
	struct cmdq_sec_thread *thread = container_of(work_item, struct cmdq_sec_thread,
						      timeout_work);
	struct cmdq_sec *cmdq = container_of(thread->chan->mbox, struct cmdq_sec, mbox);
	struct cmdq_sec_task *task;
	unsigned long flags;
	u64 duration;
	u32 cookie;

	mutex_lock(&cmdq->exec_lock);

	spin_lock_irqsave(&thread->chan->lock, flags);
	if (list_empty(&thread->task_list)) {
		pr_err("thread:%u task_list is empty", thread->idx);
		spin_unlock_irqrestore(&thread->chan->lock, flags);
		goto done;
	}

	task = list_first_entry(&thread->task_list, struct cmdq_sec_task, list_entry);
	duration = div_u64(sched_clock() - task->trigger, 1000000);
	if (duration < thread->timeout_ms) {
		mod_timer(&thread->timeout, jiffies +
			  msecs_to_jiffies(thread->timeout_ms - duration));
		spin_unlock_irqrestore(&thread->chan->lock, flags);
		goto done;
	}

	cookie = cmdq_sec_get_cookie(cmdq, thread->idx);
	spin_unlock_irqrestore(&thread->chan->lock, flags);

	pr_err("%s duration:%llu cookie:%u thread:%u",
		__func__, duration, cookie, thread->idx);
	cmdq_sec_irq_handler(thread, cookie, -ETIMEDOUT);

done:
	mutex_unlock(&cmdq->exec_lock);
}

static int cmdq_sec_mbox_startup(struct mbox_chan *chan)
{
	struct cmdq_sec_thread *thread = (struct cmdq_sec_thread *)chan->con_priv;
	char name[20];

	timer_setup(&thread->timeout, cmdq_sec_thread_timeout, 0);

	INIT_WORK(&thread->timeout_work, cmdq_sec_task_timeout_work);
	snprintf(name, sizeof(name), "task_exec_wq_%u", thread->idx);
	thread->task_exec_wq = create_singlethread_workqueue(name);
	thread->occupied = true;
	return 0;
}

static void cmdq_sec_mbox_shutdown(struct mbox_chan *chan)
{
	struct cmdq_sec_thread *thread = (struct cmdq_sec_thread *)chan->con_priv;

	thread->occupied = false;
}
static int cmdq_sec_mbox_flush(struct mbox_chan *chan, unsigned long timeout)
{
	struct cmdq_thread *thread = (struct cmdq_thread *)chan->con_priv;
	struct cmdq_sec *cmdq = container_of(thread->chan->mbox, struct cmdq_sec, mbox);
	s32 i;

	mutex_lock(&cmdq->exec_lock);

	if (list_empty(&thread->task_busy_list))
		goto out;

	for (i = 0; i < CMDQ_MAX_SECURE_THREAD_COUNT; i++) {
		struct cmdq_sec_thread *thread = &cmdq->thread[CMDQ_MIN_SECURE_THREAD_ID + i];
		u32 cookie = cmdq_sec_get_cookie(cmdq, thread->idx);

		if (cookie < thread->wait_cookie || !thread->task_cnt)
			continue;

		cmdq_sec_irq_handler(thread, cookie, -ECONNABORTED);
	}

out:
	mutex_unlock(&cmdq->exec_lock);
	return 0;
}

static bool cmdq_sec_mbox_last_tx_done(struct mbox_chan *chan)
{
	return true;
}

static const struct mbox_chan_ops cmdq_sec_mbox_chan_ops = {
	.send_data = cmdq_sec_mbox_send_data,
	.startup = cmdq_sec_mbox_startup,
	.shutdown = cmdq_sec_mbox_shutdown,
	.flush = cmdq_sec_mbox_flush,
	.last_tx_done = cmdq_sec_mbox_last_tx_done,
};

static struct mbox_chan *cmdq_sec_mbox_of_xlate(
	struct mbox_controller *mbox, const struct of_phandle_args *sp)
{
	struct cmdq_sec_thread *thread;
	s32 idx = sp->args[0];

	if (mbox->num_chans <= idx) {
		pr_err("invalid thrd-idx:%u", idx);
		return ERR_PTR(-EINVAL);
	}

	thread = (struct cmdq_sec_thread *)mbox->chans[idx].con_priv;
	thread->chan = &mbox->chans[idx];
	thread->timeout_ms = 0xffffffff;
	thread->priority = sp->args[1];

	return &mbox->chans[idx];
}

static int cmdq_sec_probe(struct platform_device *pdev)
{
	struct cmdq_sec *cmdq;
	struct resource *res;
	struct cmdq_sec_context *context;
	s32 i, err;
	int alias_id = 0;
	struct device_node *phandle = (&pdev->dev)->of_node;
	struct device_node *node;
	static const char * const clk_name = "gce";
	static const char * const clk_names[] = { "gce0", "gce1" };

	cmdq = devm_kzalloc(&pdev->dev, sizeof(*cmdq), GFP_KERNEL);
	if (!cmdq)
		return -ENOMEM;

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (!res)
		return -EINVAL;

	cmdq->shift_pa = 3;
	cmdq->base_pa = res->start;
	cmdq->base = devm_ioremap(&pdev->dev, res->start, resource_size(res));
	if (IS_ERR(cmdq->base))
		return PTR_ERR(cmdq->base);

	cmdq->gce_clk_num = ARRAY_SIZE(clk_names);
	for_each_child_of_node(phandle->parent, node) {
		alias_id = of_alias_get_id(node, clk_name);
		if (alias_id >= 0 && alias_id < cmdq->gce_clk_num) {
			cmdq->clocks[alias_id].id = clk_names[alias_id];
			cmdq->clocks[alias_id].clk = of_clk_get(node, 0);
			if (IS_ERR(cmdq->clocks[alias_id].clk)) {
				return dev_err_probe(&pdev->dev,
						     PTR_ERR(cmdq->clocks[alias_id].clk),
						     "failed to get gce clk: %d\n",
						     alias_id);
			}
		}
	}

	cmdq->mbox.chans = devm_kcalloc(&pdev->dev, CMDQ_THR_MAX_COUNT,
					sizeof(*cmdq->mbox.chans), GFP_KERNEL);
	if (!cmdq->mbox.chans)
		return -ENOMEM;

	cmdq->mbox.dev = &pdev->dev;
	cmdq->mbox.ops = &cmdq_sec_mbox_chan_ops;
	cmdq->mbox.num_chans = CMDQ_THR_MAX_COUNT;
	cmdq->mbox.txdone_irq = false;
	cmdq->mbox.txdone_poll = false;
	cmdq->mbox.of_xlate = cmdq_sec_mbox_of_xlate;

	mutex_init(&cmdq->exec_lock);
	for (i = 0; i < ARRAY_SIZE(cmdq->thread); i++) {
		cmdq->thread[i].base = cmdq->base + CMDQ_THR_BASE + CMDQ_THR_SIZE * i;
		cmdq->thread[i].gce_pa = cmdq->base_pa;
		INIT_LIST_HEAD(&cmdq->thread[i].task_list);
		cmdq->thread[i].idx = i;
		cmdq->thread[i].occupied = false;
		cmdq->mbox.chans[i].con_priv = &cmdq->thread[i];
	}

	cmdq->notify_wq = create_singlethread_workqueue("cmdq_sec_notify_wq");
	cmdq->timeout_wq = create_singlethread_workqueue("cmdq_sec_timeout_wq");
	err = devm_mbox_controller_register(&pdev->dev, &cmdq->mbox);
	if (err)
		return err;

	if (!cmdq->context) {
		context = kzalloc(sizeof(*cmdq->context), GFP_ATOMIC);
		if (!context)
			return -CMDQ_ERR_NULL_SEC_CTX_HANDLE;

		cmdq->context = context;
		cmdq->context->state = IWC_INIT;
		cmdq->context->tgid = current->tgid;
		cmdq_sec_setup_tee_context_base(cmdq->context);

		err = cmdq_sec_session_init(cmdq->context);
		if (err)
			return -CMDQ_ERR_SEC_CTX_SETUP;
	}

	cmdq->shared_mem = devm_kzalloc(&pdev->dev, sizeof(*cmdq->shared_mem), GFP_KERNEL);
	if (!cmdq->shared_mem)
		return -ENOMEM;

	cmdq->shared_mem->va = dma_alloc_coherent(&pdev->dev, PAGE_SIZE,
						  &cmdq->shared_mem->pa, GFP_KERNEL);
	cmdq->shared_mem->size = PAGE_SIZE;

	cmdq->hwid = cmdq_hwid++;

	platform_set_drvdata(pdev, cmdq);
	WARN_ON(clk_bulk_prepare_enable(cmdq->gce_clk_num, cmdq->clocks));

	return 0;
}

static int cmdq_sec_remove(struct platform_device *pdev)
{
	struct cmdq_sec *cmdq = platform_get_drvdata(pdev);

	if (cmdq->context)
		cmdq_sec_free_wsm(&cmdq->context->tee, &cmdq->context->iwc_msg);

	mbox_controller_unregister(&cmdq->mbox);

	clk_bulk_disable_unprepare(cmdq->gce_clk_num, cmdq->clocks);
	return 0;
}

static struct platform_driver cmdq_sec_drv = {
	.probe = cmdq_sec_probe,
	.remove = cmdq_sec_remove,
	.driver = {
		.name = CMDQ_SEC_DRV_NAME,
		.pm = &cmdq_sec_pm_ops,
		.of_match_table = cmdq_sec_of_ids,
	},
};

static int __init cmdq_sec_init(void)
{
	s32 err;

	err = platform_driver_register(&cmdq_sec_drv);
	if (err)
		pr_err("platform_driver_register failed:%d", err);
	return err;
}

arch_initcall(cmdq_sec_init);
