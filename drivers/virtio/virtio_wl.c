/*
 *  Wayland Virtio Driver
 *  Copyright (C) 2016 Zach Reizner
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 */

#include <linux/anon_inodes.h>
#include <linux/cdev.h>
#include <linux/completion.h>
#include <linux/err.h>
#include <linux/file.h>
#include <linux/fs.h>
#include <linux/idr.h>
#include <linux/kfifo.h>
#include <linux/module.h>
#include <linux/poll.h>
#include <linux/scatterlist.h>
#include <linux/spinlock.h>
#include <linux/virtio.h>
#include <linux/virtio_wl.h>
#include <linux/syscalls.h>
#include <linux/uaccess.h>

struct virtwl_vbuffer {
	void (*finish)(struct virtwl_vbuffer *, unsigned int len);

	struct scatterlist out_sg[1];
	unsigned int num_in_sg; /* set to 1 if in_sg is valid */
	struct scatterlist in_sg[1];
};

struct virtwl_alloc {
	struct virtwl_info *vi;
	uint32_t id;
	uint32_t size;
	uint64_t pfn;
};

struct virtwl_ctx {
	struct virtwl_info *vi;
	uint32_t id;

	spinlock_t in_lock;
	struct kfifo in_fifo;
	wait_queue_head_t in_waitq;
};

static struct virtwl_ctx *virtwl_ctx_alloc(void)
{
	int ret;
	struct virtwl_ctx *ctx = kzalloc(sizeof(struct virtwl_ctx), GFP_KERNEL);
	if (!ctx)
		return ERR_PTR(-ENOMEM);

	spin_lock_init(&ctx->in_lock);
	ret = kfifo_alloc(&ctx->in_fifo, VIRTWL_IN_BUFFER_SIZE, GFP_KERNEL);
	if (ret) {
		ret = -ENOMEM;
		goto free_ctx;
	}
	init_waitqueue_head(&ctx->in_waitq);

	return ctx;

free_ctx:
	kfree(ctx);
	return ERR_PTR(ret);
}

static void virtwl_ctx_free(struct virtwl_ctx *ctx)
{
	kfifo_free(&ctx->in_fifo);
	kfree(ctx);
}

struct virtwl_info {
	struct cdev cdev;
	struct virtqueue *vqs[VIRTWL_QUEUE_COUNT];
	struct work_struct in_vq_work;
	struct work_struct out_vq_work;

	spinlock_t out_lock;
	DECLARE_KFIFO(out_fifo, struct virtwl_vbuffer *, 16);
	wait_queue_head_t out_waitq;

	spinlock_t ctxs_lock;
	struct idr ctxs;

	spinlock_t allocs_lock;
	struct idr allocs;
};

static int virtlwl_resp_err(unsigned int type) {
	switch (type) {
		case VIRTIO_WL_RESP_OK:
		case VIRTIO_WL_RESP_ALLOC:
			return 0;
		case VIRTIO_WL_RESP_ERR:
			return -ENODEV; /* Device is no longer reliable */
		case VIRTIO_WL_RESP_OUT_OF_MEMORY:
			return -ENOMEM;
		case VIRTIO_WL_RESP_INVALID_ID:
		case VIRTIO_WL_RESP_INVALID_TYPE:
		default:
			return -EINVAL;
	}
}

struct virtwl_dealloc_vbuffer {
	struct virtwl_vbuffer vbuffer;
	struct virtio_wl_ctrl_dealloc dealloc;
};

static void vbuffer_finish_dealloc(struct virtwl_vbuffer *vbuffer, unsigned int len)
{
	struct virtwl_dealloc_vbuffer *dealloc_vbuffer = container_of(vbuffer, struct virtwl_dealloc_vbuffer, vbuffer);
	unsigned int resp_type = dealloc_vbuffer->dealloc.hdr.type;
	if (resp_type != VIRTIO_WL_RESP_OK)
		printk("zachr virtwl device reported dealloc failure: %u\n", resp_type);

	kfree(dealloc_vbuffer);

	printk("zachr finished dealloc\n");
}

static int do_alloc_free(struct virtwl_alloc *alloc)
{
	struct virtwl_dealloc_vbuffer *dealloc_vbuffer;
	struct virtwl_info *vi = alloc->vi;
	struct virtwl_vbuffer *vbuffer;
	int ret = 0;

	dealloc_vbuffer = kzalloc(sizeof(struct virtwl_dealloc_vbuffer), GFP_KERNEL);
	if (!dealloc_vbuffer)
		return -ENOMEM;

	vbuffer = &dealloc_vbuffer->vbuffer;

	dealloc_vbuffer->dealloc.hdr.type = VIRTIO_WL_CMD_DEALLOC;
	dealloc_vbuffer->dealloc.alloc_id = alloc->id;
	dealloc_vbuffer->vbuffer.finish = vbuffer_finish_dealloc;

	sg_init_one(vbuffer->out_sg, &dealloc_vbuffer->dealloc.hdr, sizeof(struct virtio_wl_ctrl_dealloc));
	sg_init_one(vbuffer->in_sg, &dealloc_vbuffer->dealloc.hdr, sizeof(struct virtio_wl_ctrl_hdr));
	vbuffer->num_in_sg = 1;

	spin_lock(&vi->out_lock);
	while (kfifo_is_full(&vi->out_fifo)) {
		spin_unlock(&vi->out_lock);
		if (wait_event_timeout(vi->out_waitq, !kfifo_is_full(&vi->out_fifo), HZ)) {
			printk("zachr giving up dealloc after timeout\n");
			ret = -ERESTARTSYS;
			goto free_vbuffer;
		}

		spin_lock(&vi->out_lock);
	}

	/* After the following line, we can not undo this command. */
	kfifo_in(&vi->out_fifo, &vbuffer, 1);
	spin_unlock(&vi->out_lock);

	/*
	 * We need to know that out_vq_work isn't running so that we can
	 * schedule work with it.
	 */
	flush_work(&vi->out_vq_work);
	schedule_work(&vi->out_vq_work);

	spin_lock(&vi->allocs_lock);
	idr_remove(&vi->allocs, alloc->id);
	spin_unlock(&vi->allocs_lock);

	kfree(alloc);

	return 0;

free_vbuffer:
	kfree(dealloc_vbuffer);
	return ret;
}

static int virtwl_alloc_mmap(struct file *filp, struct vm_area_struct *vma)
{
	struct virtwl_alloc *alloc = filp->private_data;
	unsigned long vm_size = vma->vm_end - vma->vm_start;
	int ret;

	if (vm_size + (vma->vm_pgoff << PAGE_SHIFT) > alloc->size)
		return -EINVAL;

	ret = io_remap_pfn_range(vma, vma->vm_start, alloc->pfn, vm_size, vma->vm_page_prot);
	if (ret)
		return ret;

	vma->vm_flags |= VM_PFNMAP | VM_IO | VM_DONTEXPAND | VM_DONTDUMP;

	return 0;
}

static int virtwl_alloc_release(struct inode *inodep, struct file *filp)
{
	struct virtwl_alloc *alloc = filp->private_data;
	uint32_t alloc_id = alloc->id;
	int ret = do_alloc_free(alloc);
	if (ret)
		printk("failed to release alloc id %u: %d\n", alloc_id, ret);
	return 0;
}

static struct file_operations virtwl_alloc_fops = {
	.release = virtwl_alloc_release,
	.mmap = virtwl_alloc_mmap,
};

static void vq_in_cb(struct virtqueue *vq)
{
	struct virtwl_info *vi = vq->vdev->priv;
	schedule_work(&vi->in_vq_work);
}

static void vq_out_cb(struct virtqueue *vq)
{
	struct virtwl_info *vi = vq->vdev->priv;
	schedule_work(&vi->out_vq_work);
}

static void vq_handle_recv(struct virtwl_info *vi, struct virtio_wl_ctrl_recv *recv, unsigned int len)
{
	struct virtwl_ctx *ctx;
	u8 *buffer = (u8 *)recv + sizeof(*recv);
	unsigned int buffer_len = len - sizeof(*recv);
	unsigned int in_count;

	spin_lock(&vi->ctxs_lock);
	ctx = idr_find(&vi->ctxs, recv->ctx_id);
	spin_unlock(&vi->ctxs_lock);

	if (!ctx) {
		printk("recv for unknown ctx_id %u\n", recv->ctx_id);
		return;
	}

	in_count = kfifo_in_spinlocked(&ctx->in_fifo, buffer, buffer_len, &ctx->in_lock);
	if (in_count != buffer_len) {
		printk("zachr in kfifo overrun: %u out of %u bytes\n", in_count, buffer_len);
	}

	wake_up_interruptible(&ctx->in_waitq);
}

static void vq_dispatch_hdr(struct virtwl_info *vi, unsigned int len, struct virtio_wl_ctrl_hdr *hdr)
{

	switch (hdr->type) {
	case VIRTIO_WL_CMD_CTX_RECV:
		vq_handle_recv(vi, (struct virtio_wl_ctrl_recv *)hdr, len);
		break;
	default:
		printk("zachr ignoring in ctrl command: %u\n", hdr->type);
		break;
	}
}

static void vq_in_work_handler(struct work_struct *work)
{
	struct virtwl_info *vi = container_of(work, struct virtwl_info, in_vq_work);
	struct virtqueue *vq = vi->vqs[VIRTWL_VQ_IN];
	void *buffer;
	unsigned int len;
	struct scatterlist sg[1];
	int ret;
	bool kick_vq = false;

	while ((buffer = virtqueue_get_buf(vq, &len)) != NULL) {
		struct virtio_wl_ctrl_hdr *hdr = buffer;

		vq_dispatch_hdr(vi, len, hdr);

		sg_init_one(sg, buffer, PAGE_SIZE);
		ret = virtqueue_add_inbuf(vq, sg, 1, buffer, GFP_ATOMIC);
		if (ret) {
			printk("zachr failed to return in buffer to host: %d\n", ret);
		}
		kick_vq = true;
	}

	if (kick_vq)
		virtqueue_kick(vq);
}

static void vq_out_work_handler(struct work_struct *work)
{
	struct virtwl_info *vi = container_of(work, struct virtwl_info, out_vq_work);
	struct virtqueue *vq = vi->vqs[VIRTWL_VQ_OUT];
	unsigned int len;
	struct virtwl_vbuffer *vbuffer;
	bool added_sgs = false;

	while ((vbuffer = virtqueue_get_buf(vq, &len)) != NULL) {
		vbuffer->finish(vbuffer, len);
	}

	while (kfifo_out_spinlocked(&vi->out_fifo, &vbuffer, 1, &vi->out_lock)) {
		struct scatterlist *out_in_sgs[] = { vbuffer->out_sg, vbuffer->in_sg };
		int ret = virtqueue_add_sgs(vq, out_in_sgs, 1, vbuffer->num_in_sg, vbuffer, GFP_ATOMIC);
		added_sgs = true;
		if (ret) {
			printk("zachr error adding out sg: %d\n", ret);
			break;
		}
	}

	if (added_sgs) {
		wake_up_interruptible(&vi->out_waitq);
		virtqueue_kick(vq);
	}
}

static int fill_queue(struct virtqueue *vq)
{
	struct scatterlist sg[1];
	int ret = 0;

	while (vq->num_free > 0) {
		void *buffer = kmalloc(PAGE_SIZE, GFP_ATOMIC);
		if (!buffer)
			return -ENOMEM;
		sg_init_one(sg, buffer, PAGE_SIZE);

		ret = virtqueue_add_inbuf(vq, sg, 1, buffer, GFP_ATOMIC);
		if (ret)
			return ret;
	}

	virtqueue_kick(vq);

	return 0;
}

struct virtwl_open_vbuffer {
	struct virtwl_vbuffer vbuffer;
	struct completion finish_completion;
	struct virtio_wl_ctrl_ctx ctx;
};

static void vbuffer_finish_open(struct virtwl_vbuffer *vbuffer, unsigned int len)
{
	struct virtwl_open_vbuffer *open_vbuffer = container_of(vbuffer, struct virtwl_open_vbuffer, vbuffer);
	complete(&open_vbuffer->finish_completion);
}

static int virtwl_open(struct inode *inodep, struct file *filp)
{
	struct virtwl_info *vi = container_of(inodep->i_cdev, struct virtwl_info, cdev);
	struct virtwl_ctx *ctx;
	struct virtwl_open_vbuffer *open_vbuffer;
	struct virtwl_vbuffer *vbuffer;
	int ret = 0;

	ctx = virtwl_ctx_alloc();
	if (IS_ERR(ctx))
		return PTR_ERR(ctx);
	ctx->vi = vi;
	filp->private_data = ctx;

	idr_preload(GFP_KERNEL);
	spin_lock(&vi->ctxs_lock);
	ret = idr_alloc(&vi->ctxs, ctx, 1, VIRTWL_MAX_ALLOC, GFP_ATOMIC);
	spin_unlock(&vi->ctxs_lock);
	idr_preload_end();

	if (ret <= 0)
		goto free_ctx;

	ctx->id = ret;
	ret = 0;

	open_vbuffer = kzalloc(sizeof(struct virtwl_open_vbuffer), GFP_KERNEL);
	if (!open_vbuffer) {
		ret = -ENOMEM;
		goto free_id;
	}

	vbuffer = &open_vbuffer->vbuffer;

	init_completion(&open_vbuffer->finish_completion);

	open_vbuffer->ctx.hdr.type = VIRTIO_WL_CMD_CTX_NEW;
	open_vbuffer->ctx.ctx_id = ctx->id;
	open_vbuffer->vbuffer.finish = vbuffer_finish_open;

	sg_init_one(vbuffer->out_sg, &open_vbuffer->ctx.hdr, sizeof(struct virtio_wl_ctrl_ctx));
	sg_init_one(vbuffer->in_sg, &open_vbuffer->ctx.hdr, sizeof(struct virtio_wl_ctrl_hdr));
	vbuffer->num_in_sg = 1;

	spin_lock(&vi->out_lock);
	while (kfifo_is_full(&vi->out_fifo)) {
		spin_unlock(&vi->out_lock);
		if (filp->f_flags & O_NONBLOCK) {
			ret = -EAGAIN;
			goto free_vbuffer;
		}
		if (wait_event_interruptible(vi->out_waitq, !kfifo_is_full(&vi->out_fifo))) {
			ret = -ERESTARTSYS;
			goto free_vbuffer;
		}

		spin_lock(&vi->out_lock);
	}

	/* After the following line, we can not undo this command. */
	kfifo_in(&vi->out_fifo, &vbuffer, 1);
	spin_unlock(&vi->out_lock);

	/*
	 * We need to know that out_vq_work isn't running so that we can
	 * schedule work with it.
	 */
	flush_work(&vi->out_vq_work);
	schedule_work(&vi->out_vq_work);

	ret = wait_for_completion_killable(&open_vbuffer->finish_completion);
	if (ret)
		goto free_vbuffer;

	ret = virtlwl_resp_err(open_vbuffer->ctx.hdr.type);
	if (ret)
	goto free_vbuffer;

	kfree(open_vbuffer);
	return 0;

free_vbuffer:
	kfree(open_vbuffer);
free_id:
	spin_lock(&vi->ctxs_lock);
	idr_remove(&vi->ctxs, ctx->id);
	spin_unlock(&vi->ctxs_lock);
free_ctx:
	virtwl_ctx_free(ctx);
	return ret;
}

static ssize_t virtwl_read(struct file *filp, char __user * buffer, size_t len, loff_t *offset)
{
	struct virtwl_ctx *ctx = filp->private_data;
	int ret;
	unsigned int read_count;

	spin_lock(&ctx->in_lock);

	while (kfifo_is_empty(&ctx->in_fifo)) {
		spin_unlock(&ctx->in_lock);
		if (filp->f_flags & O_NONBLOCK)
			return -EAGAIN;
		if (wait_event_interruptible(ctx->in_waitq, !kfifo_is_empty(&ctx->in_fifo)))
			return -ERESTARTSYS;

		spin_lock(&ctx->in_lock);
	}

	ret = kfifo_to_user(&ctx->in_fifo, buffer, len, &read_count);
	spin_unlock(&ctx->in_lock);
	if (ret)
		return ret;

	return read_count;
}

struct virtwl_send_vbuffer {
	struct virtwl_vbuffer vbuffer;
	struct completion finish_completion;
	struct virtio_wl_ctrl_send send;
	u8 buffer[0];
};

static void vbuffer_finish_send(struct virtwl_vbuffer *vbuffer, unsigned int len)
{
	struct virtwl_send_vbuffer *send_vbuffer = container_of(vbuffer, struct virtwl_send_vbuffer, vbuffer);
	complete(&send_vbuffer->finish_completion);
}

static int do_send(struct virtwl_ctx *ctx, const char __user *buffer, size_t len, int *alloc_fds, bool nonblock)
{
	struct virtwl_info *vi = ctx->vi;
	struct fd alloc_files[VIRTWL_SEND_MAX_ALLOCS] = { { 0 } };
	struct virtwl_alloc *allocs[VIRTWL_SEND_MAX_ALLOCS] = { 0 };
	struct virtwl_send_vbuffer *send_vbuffer;
	struct virtwl_vbuffer *vbuffer;
	unsigned long remaining;
	int ret;
	int i;

	if (alloc_fds) {
		for (i = 0; i < VIRTWL_SEND_MAX_ALLOCS; i++) {
			struct fd alloc_file;
			int fd = alloc_fds[i];
			if (fd < 0)
				break;

			alloc_file = fdget(alloc_fds[i]);
			if (!alloc_file.file) {
				ret = -EBADFD;
				goto put_files;
			}
			alloc_files[i] = alloc_file;

			if (alloc_file.file->f_op != &virtwl_alloc_fops) {
				ret = -EINVAL;
				goto put_files;
			}

			allocs[i] = alloc_file.file->private_data;
			if (!allocs[i] || !allocs[i]->id) {
				ret = -EINVAL;
				goto put_files;
			}
		}
	}

	send_vbuffer = kzalloc(sizeof(struct virtwl_send_vbuffer) + len, GFP_KERNEL);
	if (!send_vbuffer) {
		ret = -ENOMEM;
		goto put_files;
	}

	vbuffer = &send_vbuffer->vbuffer;
	init_completion(&send_vbuffer->finish_completion);

	send_vbuffer->send.hdr.type = VIRTIO_WL_CMD_CTX_SEND;
	send_vbuffer->send.ctx_id = ctx->id;
	for (i = 0; i < VIRTWL_SEND_MAX_ALLOCS; i++) {
		struct virtwl_alloc *alloc = allocs[i];
		if (!alloc)
			break;

		send_vbuffer->send.allocs[i] = alloc->id;
		printk("zachr send alloc_id[%d]=%u\n", i, alloc->id);
	}

	remaining = copy_from_user(send_vbuffer->buffer, buffer, len);
	if (remaining) {
		kfree(send_vbuffer);
		goto put_files;
	}

	sg_init_one(vbuffer->out_sg, &send_vbuffer->send, sizeof(struct virtio_wl_ctrl_send) + len);
	sg_init_one(vbuffer->in_sg, &send_vbuffer->send, sizeof(struct virtio_wl_ctrl_hdr));
	vbuffer->num_in_sg = 1;
	vbuffer->finish = vbuffer_finish_send;

	spin_lock(&vi->out_lock);
	while (kfifo_is_full(&vi->out_fifo)) {
		spin_unlock(&vi->out_lock);
		if (nonblock) {
			ret = -EAGAIN;
			goto free_vbuffer;
		}
		if (wait_event_interruptible(vi->out_waitq, !kfifo_is_full(&vi->out_fifo))) {
			ret = -ERESTARTSYS;
			goto free_vbuffer;
		}

		spin_lock(&vi->out_lock);
	}

	kfifo_in(&vi->out_fifo, &vbuffer, 1);
	spin_unlock(&vi->out_lock);

	/*
	 * We need to know that out_vq_work isn't running so that we can
	 * schedule work with it.
	 */
	flush_work(&vi->out_vq_work);
	schedule_work(&vi->out_vq_work);

	ret = wait_for_completion_killable(&send_vbuffer->finish_completion);
	if (ret)
		goto free_vbuffer;

	ret = virtlwl_resp_err(send_vbuffer->send.hdr.type);

free_vbuffer:
	kfree(send_vbuffer);
put_files:
	for (i = 0; i < VIRTWL_SEND_MAX_ALLOCS; i++) {
		if (!alloc_files[i].file)
			continue;
		fdput(alloc_files[i]);
	}
	return ret;
}

static ssize_t virtwl_write(struct file *filp, const char __user *buffer, size_t len, loff_t *offset) {
	struct virtwl_ctx *ctx = filp->private_data;
	int ret;

	ret = do_send(ctx, buffer, len, NULL, filp->f_flags & O_NONBLOCK);

	if (ret)
		return ret;

	return len;
}

static unsigned int virtwl_poll(struct file *filp, poll_table *wait)
{
	struct virtwl_ctx *ctx = filp->private_data;
	struct virtwl_info *vi = ctx->vi;
	unsigned int mask = 0;

	poll_wait(filp, &vi->out_waitq,  wait);
	poll_wait(filp, &ctx->in_waitq, wait);

	spin_lock(&vi->out_lock);
	if (!kfifo_is_full(&vi->out_fifo))
		mask |= POLLOUT | POLLWRNORM;
	spin_unlock(&vi->out_lock);

	spin_lock(&ctx->in_lock);
	if (!kfifo_is_empty(&ctx->in_fifo))
		mask |= POLLIN | POLLRDNORM;
	spin_unlock(&ctx->in_lock);

	return mask;
}

struct virtwl_alloc_vbuffer {
	struct virtwl_vbuffer vbuffer;
	struct completion finish_completion;
	struct virtio_wl_ctrl_alloc alloc;
	struct virtio_wl_ctrl_alloc_resp resp;
};

static void vbuffer_finish_alloc(struct virtwl_vbuffer *vbuffer, unsigned int len)
{
	struct virtwl_alloc_vbuffer *alloc_vbuffer = container_of(vbuffer, struct virtwl_alloc_vbuffer, vbuffer);
	complete(&alloc_vbuffer->finish_completion);
}

static struct virtwl_alloc *do_alloc(struct virtwl_info *vi, uint32_t size,
				     uint32_t flags, bool nonblock)
{
	struct virtwl_alloc_vbuffer *alloc_vbuffer;
	struct virtwl_vbuffer *vbuffer;
	struct virtwl_alloc *alloc;
	int ret = 0;

	alloc_vbuffer = kzalloc(sizeof(struct virtwl_alloc_vbuffer), GFP_KERNEL);
	if (!alloc_vbuffer)
		return ERR_PTR(-ENOMEM);

	alloc = kzalloc(sizeof(struct virtwl_alloc), GFP_KERNEL);
	if (!alloc) {
		ret = -ENOMEM;
		goto free_vbuffer;
	}

	idr_preload(GFP_KERNEL);
	spin_lock(&vi->allocs_lock);
	ret = idr_alloc(&vi->allocs, alloc, 1, VIRTWL_MAX_ALLOC, GFP_ATOMIC);
	spin_unlock(&vi->allocs_lock);
	idr_preload_end();
	if (ret <= 0)
		goto free_alloc;

	alloc->vi = vi;
	alloc->id = ret;
	ret = 0;

	vbuffer = &alloc_vbuffer->vbuffer;

	init_completion(&alloc_vbuffer->finish_completion);

	alloc_vbuffer->alloc.hdr.type = VIRTIO_WL_CMD_ALLOC;
	alloc_vbuffer->alloc.alloc_id = alloc->id;
	alloc_vbuffer->alloc.size = size;
	alloc_vbuffer->alloc.flags = flags;
	vbuffer->finish = vbuffer_finish_alloc;

	sg_init_one(vbuffer->out_sg, &alloc_vbuffer->alloc, sizeof(struct virtio_wl_ctrl_alloc));
	sg_init_one(vbuffer->in_sg, &alloc_vbuffer->resp, sizeof(struct virtio_wl_ctrl_alloc_resp));
	vbuffer->num_in_sg = 1;

	spin_lock(&vi->out_lock);
	while (kfifo_is_full(&vi->out_fifo)) {
		spin_unlock(&vi->out_lock);
		if (nonblock) {
			ret = -EAGAIN;
			goto free_alloc;
		}
		if (wait_event_interruptible(vi->out_waitq, !kfifo_is_full(&vi->out_fifo))) {
			ret = -ERESTARTSYS;
			goto free_alloc;
		}

		spin_lock(&vi->out_lock);
	}

	/* After the following line, we can not undo this command. */
	kfifo_in(&vi->out_fifo, &vbuffer, 1);
	spin_unlock(&vi->out_lock);

	/*
	 * We need to know that out_vq_work isn't running so that we can
	 * schedule work with it.
	 */
	flush_work(&vi->out_vq_work);
	schedule_work(&vi->out_vq_work);

	ret = wait_for_completion_killable(&alloc_vbuffer->finish_completion);
	if (ret)
		goto free_alloc;

	ret = virtlwl_resp_err(alloc_vbuffer->resp.hdr.type);

	if (ret)
		goto free_alloc;


	alloc->size = alloc_vbuffer->resp.size;
	alloc->pfn = alloc_vbuffer->resp.pfn;

	kfree(alloc_vbuffer);
	return alloc;

free_alloc:
	spin_lock(&vi->allocs_lock);
	idr_remove(&vi->allocs, alloc->id);
	spin_unlock(&vi->allocs_lock);
	kfree(alloc);
free_vbuffer:
	kfree(alloc_vbuffer);
	return ERR_PTR(ret);
}

static long virtwl_ioctl_alloc(struct file *filp, struct virtwl_ctx *ctx, unsigned long arg)
{
	struct virtwl_alloc *alloc;
	struct virtwl_ioctl_alloc ioctl_alloc;
	int ret;

	ret = copy_from_user(&ioctl_alloc, (void __user *)arg, sizeof(struct virtwl_ioctl_alloc));
	if (ret)
		return -EFAULT;

	ioctl_alloc.size = PAGE_ALIGN(ioctl_alloc.size);

	printk("VIRTWL_IOCTL_ALLOC size=%u flags=%x\n", ioctl_alloc.size, ioctl_alloc.flags);

	alloc = do_alloc(ctx->vi, ioctl_alloc.size, ioctl_alloc.flags, filp->f_flags & O_NONBLOCK);
	if (IS_ERR(alloc))
		return PTR_ERR(alloc);

	ret = anon_inode_getfd("[virtwl_alloc]", &virtwl_alloc_fops, alloc, O_CLOEXEC | O_RDWR);
	if (ret < 0) {
		do_alloc_free(alloc);
		return ret;
	}

	printk("zachr ioctl alloc id=%u\n", alloc->id);

	ioctl_alloc.fd = ret;
	ret = copy_to_user((void __user *)arg, &ioctl_alloc, sizeof(struct virtwl_ioctl_alloc));
	if (ret) {
		/* The release operation will handle freeing this alloc */
		sys_close(ioctl_alloc.fd);
		return -EFAULT;
	}

	return 0;
}

static long virtwl_ioctl_send(struct file *filp, struct virtwl_ctx *ctx, unsigned long arg)
{
	struct virtwl_ioctl_send ioctl_send;
	void __user *user_data = (void __user *)arg + sizeof(struct virtwl_ioctl_send);
	int ret;
	int i;

	ret = copy_from_user(&ioctl_send, (void __user *)arg, sizeof(struct virtwl_ioctl_send));
	if (ret)
		return -EFAULT;

	ret = !access_ok(VERIFY_READ, user_data, ioctl_send.len);
	if (ret)
		return -EFAULT;

	printk("VIRTWL_IOCTL_SEND len=%u fd[]=" , ioctl_send.len);
	for (i = 0; i < VIRTWL_SEND_MAX_ALLOCS; i++) {
		printk("%d%c", ioctl_send.fds[i], i + 1 == VIRTWL_SEND_MAX_ALLOCS ? '\n' : ',');
	}

	return do_send(ctx, user_data, ioctl_send.len, ioctl_send.fds, filp->f_flags & O_NONBLOCK);
}

static long virtwl_ioctl(struct file *filp, unsigned int cmd, unsigned long arg)
{
	struct virtwl_ctx *ctx = filp->private_data;
	int err = 0;

	if (_IOC_TYPE(cmd) != VIRTWL_IOCTL_BASE)
		return -ENOTTY;
	if (_IOC_NR(cmd) > VIRTWL_IOCTL_MAXNR)
		return -ENOTTY;

	if (_IOC_DIR(cmd) & _IOC_READ)
		err = !access_ok(VERIFY_WRITE, (void __user *)arg, _IOC_SIZE(cmd));
	else if (_IOC_DIR(cmd) & _IOC_WRITE)
		err = !access_ok(VERIFY_READ, (void __user *)arg, _IOC_SIZE(cmd));
	if (err) {
		printk("zachr no access cmd=%x read=%u size=%u arg=%lx\n", cmd, _IOC_DIR(cmd) & _IOC_READ, _IOC_SIZE(cmd), arg);
		return -EFAULT;
	}

	switch (cmd) {
	case VIRTWL_IOCTL_ALLOC:
		return virtwl_ioctl_alloc(filp, ctx, arg);
	case VIRTWL_IOCTL_SEND:
		return virtwl_ioctl_send(filp, ctx, arg);
	default:
		return -ENOTTY;
	}
}

static int virtwl_release(struct inode *inodep, struct file *filp)
{
	return 0;
}

static struct file_operations virtwl_fops =
{
   .open = virtwl_open,
   .read = virtwl_read,
   .write = virtwl_write,
   .poll = virtwl_poll,
   .unlocked_ioctl = virtwl_ioctl,
   .release = virtwl_release,
};

static int probe_common(struct virtio_device *vdev)
{
	int ret;
	dev_t dev_num;
	struct virtwl_info *vi = NULL;
	struct class *class = NULL;
	vq_callback_t *vq_callbacks[] = { vq_in_cb, vq_out_cb };
	const char *vq_names[] = { "in", "out" };

	vi = kzalloc(sizeof(struct virtwl_info), GFP_KERNEL);
	if (!vi)
		return -ENOMEM;

	vdev->priv = vi;

	spin_lock_init(&vi->ctxs_lock);
	idr_init(&vi->ctxs);

	spin_lock_init(&vi->allocs_lock);
	idr_init(&vi->allocs);

	spin_lock_init(&vi->out_lock);
	INIT_KFIFO(vi->out_fifo);
	init_waitqueue_head(&vi->out_waitq);

	ret = alloc_chrdev_region(&dev_num, 0, 1, "wl");
	if (ret)
		return -ENOMEM;

	class = class_create(THIS_MODULE, "wl");
	device_create(class, NULL, dev_num, vi, "wl%d", 0);
	cdev_init(&vi->cdev, &virtwl_fops);
	cdev_add(&vi->cdev, dev_num, 1);

	virtio_device_ready(vdev);

	ret = vdev->config->find_vqs(vdev, VIRTWL_QUEUE_COUNT, vi->vqs,
					      vq_callbacks,
					      vq_names);
	if (ret)
		goto err_free;

	INIT_WORK(&vi->in_vq_work, vq_in_work_handler);
	INIT_WORK(&vi->out_vq_work, vq_out_work_handler);

	fill_queue(vi->vqs[VIRTWL_VQ_IN]);

	return 0;

err_free:
	printk("zachr wayland init error\n");

	kfree(vi);
	return ret;
}

static void remove_common(struct virtio_device *vdev)
{
	struct virtwl_info *vi = vdev->priv;

	kfree(vi);
}

static int virtwl_probe(struct virtio_device *vdev)
{
	return probe_common(vdev);
}

static void virtwl_remove(struct virtio_device *vdev)
{
	remove_common(vdev);
}

static void virtwl_scan(struct virtio_device *vdev)
{
	printk("zachr scanned wayland\n");
}


static struct virtio_device_id id_table[] = {
	{ VIRTIO_ID_WL, VIRTIO_DEV_ANY_ID },
	{ 0 },
};

static struct virtio_driver virtio_wl_driver = {
	.driver.name =	KBUILD_MODNAME,
	.driver.owner =	THIS_MODULE,
	.id_table =	id_table,
	.probe =	virtwl_probe,
	.remove =	virtwl_remove,
	.scan =		virtwl_scan,
};

module_virtio_driver(virtio_wl_driver);
MODULE_DEVICE_TABLE(virtio, id_table);
MODULE_DESCRIPTION("Virtio wayland driver");
MODULE_LICENSE("GPL");
