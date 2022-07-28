// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright © 2020-2022 Intel Corporation
 */

#include <linux/genalloc.h>
#include <linux/highmem.h>
#include <linux/kthread.h>
#include <linux/wait.h>

#include "vpu_drv.h"
#include "vpu_gem.h"
#include "vpu_hw.h"
#include "vpu_ipc.h"
#include "vpu_jsm_msg.h"
#include "vpu_pm.h"

#define IPC_MAX_RX_MSG	128
#define IS_KTHREAD()	(get_current()->flags & PF_KTHREAD)

struct vpu_ipc_tx_buf {
	struct vpu_ipc_hdr ipc;
	struct vpu_jsm_msg jsm;
} __packed;

struct vpu_ipc_rx_msg {
	struct list_head link;
	struct vpu_ipc_hdr *ipc_hdr;
	struct vpu_jsm_msg *jsm_msg;
};

static void vpu_ipc_msg_dump(struct vpu_device *vdev, char *c,
			     struct vpu_ipc_hdr *ipc_hdr, u32 vpu_addr)
{
	vpu_dbg(IPC,
		"%s: vpu:0x%x (data_addr:0x%08x, data_size:0x%x, channel:0x%x, src_node:0x%x, dst_node:0x%x, status:0x%x)",
		c, vpu_addr, ipc_hdr->data_addr, ipc_hdr->data_size,
		ipc_hdr->channel, ipc_hdr->src_node, ipc_hdr->dst_node,
		ipc_hdr->status);
}

static void vpu_jsm_msg_dump(struct vpu_device *vdev, char *c,
			     struct vpu_jsm_msg *jsm_msg, u32 vpu_addr)
{
	u32 *payload = (u32 *)&jsm_msg->payload;

	vpu_dbg(JSM,
		"%s: vpu:0x%08x (type:%s, status:0x%x, id: 0x%x, result: 0x%x, payload:0x%x 0x%x 0x%x 0x%x 0x%x)\n",
		c, vpu_addr, vpu_jsm_msg_type_to_str(jsm_msg->type),
		jsm_msg->status, jsm_msg->request_id, jsm_msg->result,
		payload[0], payload[1], payload[2], payload[3], payload[4]);
}

static void
vpu_ipc_rx_mark_free(struct vpu_device *vdev, struct vpu_ipc_hdr *ipc_hdr,
		     struct vpu_jsm_msg *jsm_msg)
{
	ipc_hdr->status = VPU_IPC_HDR_FREE;
	if (jsm_msg)
		jsm_msg->status = VPU_JSM_MSG_FREE;
	wmb(); /* Flush msg status to VPU */
}

static void vpu_ipc_mem_fini(struct vpu_device *vdev)
{
	struct vpu_ipc_info *ipc = vdev->ipc;

	vpu_bo_free_internal(ipc->mem_rx);
	vpu_bo_free_internal(ipc->mem_tx);
}

static int
vpu_ipc_tx_prepare(struct vpu_device *vdev, struct vpu_ipc_consumer *cons,
		   struct vpu_jsm_msg *req)
{
	struct vpu_ipc_info *ipc = vdev->ipc;
	struct vpu_ipc_tx_buf *tx_buf;
	u32 tx_buf_vpu_addr;
	u32 jsm_vpu_addr;

	tx_buf_vpu_addr = gen_pool_alloc(ipc->mm_tx, sizeof(*tx_buf));
	if (!tx_buf_vpu_addr) {
		vpu_err(vdev, "Failed to reserve IPC buffer, size %ld\n",
			sizeof(*tx_buf));
		return -ENOMEM;
	}

	tx_buf = vpu_to_cpu_addr(ipc->mem_tx, tx_buf_vpu_addr);
	if (WARN_ON(!tx_buf)) {
		gen_pool_free(ipc->mm_tx, tx_buf_vpu_addr, sizeof(*tx_buf));
		return -EIO;
	}

	jsm_vpu_addr = tx_buf_vpu_addr + offsetof(struct vpu_ipc_tx_buf, jsm);

	if (tx_buf->ipc.status != VPU_IPC_HDR_FREE)
		vpu_warn(vdev, "IPC message vpu:0x%x not released by firmware\n",
			 tx_buf_vpu_addr);

	if (tx_buf->jsm.status != VPU_JSM_MSG_FREE)
		vpu_warn(vdev, "JSM message vpu:0x%x not released by firmware\n",
			 jsm_vpu_addr);

	memset(tx_buf, 0, sizeof(*tx_buf));
	tx_buf->ipc.data_addr = jsm_vpu_addr;
	/* TODO: Set data_size to actual JSM message size, not union of all messages */
	tx_buf->ipc.data_size = sizeof(*req);
	tx_buf->ipc.channel = cons->channel;
	tx_buf->ipc.src_node = 0;
	tx_buf->ipc.dst_node = 1;
	tx_buf->ipc.status = VPU_IPC_HDR_ALLOCATED;
	tx_buf->jsm.type = req->type;
	tx_buf->jsm.status = VPU_JSM_MSG_ALLOCATED;
	tx_buf->jsm.payload = req->payload;

	req->request_id = atomic_inc_return(&ipc->request_id);
	tx_buf->jsm.request_id = req->request_id;
	cons->request_id = req->request_id;
	wmb(); /* Flush IPC, JSM msgs */

	cons->tx_vpu_addr = tx_buf_vpu_addr;

	vpu_jsm_msg_dump(vdev, "TX", &tx_buf->jsm, jsm_vpu_addr);
	vpu_ipc_msg_dump(vdev, "TX", &tx_buf->ipc, tx_buf_vpu_addr);

	return 0;
}

static void vpu_ipc_tx_release(struct vpu_device *vdev, u32 vpu_addr)
{
	struct vpu_ipc_info *ipc = vdev->ipc;

	if (vpu_addr)
		gen_pool_free(ipc->mm_tx, vpu_addr, sizeof(struct vpu_ipc_tx_buf));
}

static void vpu_ipc_tx(struct vpu_device *vdev, u32 vpu_addr)
{
	vpu_hw_reg_ipc_tx_set(vdev, vpu_addr);
}

void vpu_ipc_consumer_add(struct vpu_device *vdev,
			  struct vpu_ipc_consumer *cons, u32 channel)
{
	struct vpu_ipc_info *ipc = vdev->ipc;

	init_waitqueue_head(&cons->rx_msg_wq);
	INIT_LIST_HEAD(&cons->link);
	cons->channel = channel;
	cons->tx_vpu_addr = 0;
	cons->request_id = 0;

	INIT_LIST_HEAD(&cons->rx_msg_list);

	spin_lock_irq(&ipc->cons_list_lock);
	list_add_tail(&cons->link, &ipc->cons_list);
	spin_unlock_irq(&ipc->cons_list_lock);
}

void vpu_ipc_consumer_del(struct vpu_device *vdev, struct vpu_ipc_consumer *cons)
{
	struct vpu_ipc_info *ipc = vdev->ipc;
	struct vpu_ipc_rx_msg *rx_msg, *r;

	spin_lock_irq(&ipc->cons_list_lock);

	list_del(&cons->link);
	list_for_each_entry_safe(rx_msg, r, &cons->rx_msg_list, link) {
		list_del(&rx_msg->link);
		vpu_ipc_rx_mark_free(vdev, rx_msg->ipc_hdr, rx_msg->jsm_msg);
		atomic_dec(&ipc->rx_msg_count);
		kfree(rx_msg);
	}

	spin_unlock_irq(&ipc->cons_list_lock);

	vpu_ipc_tx_release(vdev, cons->tx_vpu_addr);
}

static int vpu_ipc_send(struct vpu_device *vdev, struct vpu_ipc_consumer *cons,
			struct vpu_jsm_msg *req)
{
	struct vpu_ipc_info *ipc = vdev->ipc;
	int ret;

	if (mutex_lock_interruptible(&ipc->lock))
		return -EINTR;

	if (!ipc->on) {
		ret = -EAGAIN;
		goto unlock;
	}

	ret = vpu_ipc_tx_prepare(vdev, cons, req);
	if (ret)
		goto unlock;

	vpu_ipc_tx(vdev, cons->tx_vpu_addr);

unlock:
	mutex_unlock(&ipc->lock);
	return ret;
}

int vpu_ipc_receive(struct vpu_device *vdev, struct vpu_ipc_consumer *cons,
		    struct vpu_ipc_hdr *ipc_buf,
		    struct vpu_jsm_msg *ipc_payload, unsigned long timeout_ms)
{
	struct vpu_ipc_info *ipc = vdev->ipc;
	struct vpu_ipc_rx_msg *rx_msg;
	int wait_ret, ret = 0;

	wait_ret = wait_event_interruptible_timeout(cons->rx_msg_wq,
						    (IS_KTHREAD() && kthread_should_stop()) ||
						    !list_empty(&cons->rx_msg_list),
						    msecs_to_jiffies(timeout_ms));

	if (IS_KTHREAD() && kthread_should_stop())
		return -EINTR;

	if (wait_ret == 0)
		return -ETIMEDOUT;

	if (wait_ret < 0)
		return -ERESTARTSYS;

	spin_lock_irq(&ipc->rx_msg_list_lock);
	rx_msg = list_first_entry_or_null(&cons->rx_msg_list,
					  struct vpu_ipc_rx_msg, link);
	if (!rx_msg) {
		spin_unlock_irq(&ipc->rx_msg_list_lock);
		return -EAGAIN;
	}
	list_del(&rx_msg->link);
	spin_unlock_irq(&ipc->rx_msg_list_lock);

	if (ipc_buf)
		memcpy(ipc_buf, rx_msg->ipc_hdr, sizeof(*ipc_buf));
	if (rx_msg->jsm_msg) {
		u32 size = min_t(int, rx_msg->ipc_hdr->data_size, sizeof(*ipc_payload));

		if (rx_msg->jsm_msg->result != VPU_JSM_STATUS_SUCCESS) {
			vpu_dbg(IPC, "IPC resp result error: %d\n", rx_msg->jsm_msg->result);
			ret = -EBADMSG;
		}

		if (ipc_payload)
			memcpy(ipc_payload, rx_msg->jsm_msg, size);
	}

	vpu_ipc_rx_mark_free(vdev, rx_msg->ipc_hdr, rx_msg->jsm_msg);
	atomic_dec(&ipc->rx_msg_count);
	kfree(rx_msg);

	return ret;
}

int vpu_ipc_send_receive(struct vpu_device *vdev, struct vpu_jsm_msg *req,
			 enum vpu_ipc_msg_type expected_resp_type,
			 struct vpu_jsm_msg *resp, u32 channel,
			 unsigned long timeout_ms)
{
	struct vpu_ipc_consumer cons;
	int ret;

	vpu_ipc_consumer_add(vdev, &cons, channel);

	ret = vpu_rpm_get(vdev);
	if (ret < 0)
		return ret;

	ret = vpu_ipc_send(vdev, &cons, req);
	if (ret) {
		vpu_warn(vdev, "IPC send failed: %d\n", ret);
		goto consumer_del;
	}

	ret = vpu_ipc_receive(vdev, &cons, NULL, resp, timeout_ms);
	if (ret) {
		vpu_warn(vdev, "IPC receive failed: %d\n", ret);
		goto consumer_del;
	}

	if (resp->type != expected_resp_type) {
		vpu_warn(vdev, "Invalid JSM response type: %d\n", resp->type);
		ret = -EBADE;
	}

consumer_del:
	vpu_rpm_put(vdev);
	vpu_ipc_consumer_del(vdev, &cons);

	return ret;
}

static bool
vpu_ipc_match_consumer(struct vpu_device *vdev, struct vpu_ipc_consumer *cons,
		       struct vpu_ipc_hdr *ipc_hdr, struct vpu_jsm_msg *jsm_msg)
{
	if (cons->channel != ipc_hdr->channel)
		return false;

	if (!jsm_msg || jsm_msg->request_id == cons->request_id)
		return true;

	return false;
}

static bool
vpu_ipc_dispatch(struct vpu_device *vdev, struct vpu_ipc_consumer *cons,
		 struct vpu_ipc_hdr *ipc_hdr, struct vpu_jsm_msg *jsm_msg)
{
	struct vpu_ipc_info *ipc = vdev->ipc;
	struct vpu_ipc_rx_msg *rx_msg;
	unsigned long f;

	if (!vpu_ipc_match_consumer(vdev, cons, ipc_hdr, jsm_msg))
		return false;

	if (atomic_read(&ipc->rx_msg_count) > IPC_MAX_RX_MSG) {
		vpu_warn(vdev, "IPC RX message dropped, msg count %d\n",
			 IPC_MAX_RX_MSG);
		vpu_ipc_rx_mark_free(vdev, ipc_hdr, jsm_msg);
		return true;
	}

	rx_msg = kzalloc(sizeof(*rx_msg), GFP_ATOMIC);
	if (!rx_msg) {
		vpu_ipc_rx_mark_free(vdev, ipc_hdr, jsm_msg);
		return true;
	}

	atomic_inc(&ipc->rx_msg_count);

	rx_msg->ipc_hdr = ipc_hdr;
	rx_msg->jsm_msg = jsm_msg;

	spin_lock_irqsave(&ipc->rx_msg_list_lock, f);
	list_add_tail(&rx_msg->link, &cons->rx_msg_list);
	spin_unlock_irqrestore(&ipc->rx_msg_list_lock, f);

	wake_up_all(&cons->rx_msg_wq);

	return true;
}

irqreturn_t vpu_ipc_irq_handler(struct vpu_device *vdev)
{
	struct vpu_ipc_info *ipc = vdev->ipc;
	struct vpu_ipc_consumer *cons;
	struct vpu_ipc_hdr *ipc_hdr;
	struct vpu_jsm_msg *jsm_msg;
	unsigned long f;

	/* Driver needs to purge all messages from IPC FIFO to clear IPC interrupt.
	 * Without purge IPC FIFO to 0 next IPC interrupts won't be generated.
	 */
	while (vpu_hw_reg_ipc_rx_count_get(vdev)) {
		u32 vpu_addr = vpu_hw_reg_ipc_rx_addr_get(vdev);
		bool dispatched = false;

		ipc_hdr = vpu_to_cpu_addr(ipc->mem_rx, vpu_addr);
		if (!ipc_hdr) {
			vpu_warn(vdev, "IPC message 0x%x out of range\n", vpu_addr);
			continue;
		}
		vpu_ipc_msg_dump(vdev, "RX", ipc_hdr, vpu_addr);

		jsm_msg = NULL;
		if (ipc_hdr->channel != VPU_IPC_CHAN_BOOT_MSG) {
			jsm_msg = vpu_to_cpu_addr(ipc->mem_rx, ipc_hdr->data_addr);

			if (!jsm_msg) {
				vpu_warn(vdev, "JSM message 0x%x out of range\n",
					 ipc_hdr->data_addr);
				vpu_ipc_rx_mark_free(vdev, ipc_hdr, NULL);
				continue;
			}

			vpu_jsm_msg_dump(vdev, "RX", jsm_msg, ipc_hdr->data_addr);
		}

		spin_lock_irqsave(&ipc->cons_list_lock, f);
		list_for_each_entry(cons, &ipc->cons_list, link) {
			if (vpu_ipc_dispatch(vdev, cons, ipc_hdr, jsm_msg)) {
				dispatched = true;
				break;
			}
		}
		spin_unlock_irqrestore(&ipc->cons_list_lock, f);

		if (!dispatched) {
			vpu_dbg(IPC, "IPC RX message 0x%x dropped (no consumer)\n",
				vpu_addr);
			vpu_ipc_rx_mark_free(vdev, ipc_hdr, jsm_msg);
		}
	}

	return IRQ_HANDLED;
}

int vpu_ipc_init(struct vpu_device *vdev)
{
	struct vpu_ipc_info *ipc = vdev->ipc;
	struct vpu_bo *mem_tx, *mem_rx;
	int ret = -ENOMEM;

	mem_tx = vpu_bo_alloc_internal(vdev, 0, SZ_16K, true);
	if (!mem_tx)
		return ret;

	mem_rx = vpu_bo_alloc_internal(vdev, 0, SZ_16K, true);
	if (!mem_rx)
		goto err_free_tx;

	ipc->mm_tx = devm_gen_pool_create(vdev->drm.dev, __ffs(VPU_IPC_ALIGNMENT),
					  -1, "TX_IPC_JSM");
	if (IS_ERR(ipc->mm_tx)) {
		ret = PTR_ERR(ipc->mm_tx);
		vpu_err(vdev, "Failed to create gen pool, %pe\n", ipc->mm_tx);
		goto err_free_rx;
	}

	ret = gen_pool_add(ipc->mm_tx, mem_tx->vpu_addr, mem_tx->base.size, -1);
	if (ret) {
		vpu_err(vdev, "gen_pool_add failed, ret %d\n", ret);
		goto err_free_rx;
	}

	ipc->mem_rx = mem_rx;
	ipc->mem_tx = mem_tx;

	memset(ipc->mem_tx->kvaddr, 0, ipc->mem_tx->base.size);
	memset(ipc->mem_rx->kvaddr, 0, ipc->mem_rx->base.size);

	spin_lock_init(&ipc->rx_msg_list_lock);
	spin_lock_init(&ipc->cons_list_lock);
	INIT_LIST_HEAD(&ipc->cons_list);

	mutex_init(&ipc->lock);

	return 0;

err_free_rx:
	vpu_bo_free_internal(mem_rx);
err_free_tx:
	vpu_bo_free_internal(mem_tx);
	return ret;
}

void vpu_ipc_fini(struct vpu_device *vdev)
{
	vpu_ipc_mem_fini(vdev);
}

void vpu_ipc_enable(struct vpu_device *vdev)
{
	struct vpu_ipc_info *ipc = vdev->ipc;

	mutex_lock(&ipc->lock);
	ipc->on = true;
	mutex_unlock(&ipc->lock);
}

void vpu_ipc_disable(struct vpu_device *vdev)
{
	struct vpu_ipc_info *ipc = vdev->ipc;
	struct vpu_ipc_consumer *cons, *c;
	unsigned long f;

	mutex_lock(&ipc->lock);
	ipc->on = false;
	mutex_unlock(&ipc->lock);

	spin_lock_irqsave(&ipc->cons_list_lock, f);
	list_for_each_entry_safe(cons, c, &ipc->cons_list, link)
		wake_up_all(&cons->rx_msg_wq);

	spin_unlock_irqrestore(&ipc->cons_list_lock, f);
}
