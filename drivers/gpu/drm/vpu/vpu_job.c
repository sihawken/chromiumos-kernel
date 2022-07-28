// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright © 2020-2022 Intel Corporation
 */

#include <drm/drm_file.h>

#include <linux/bitfield.h>
#include <linux/highmem.h>
#include <linux/kthread.h>
#include <linux/pci.h>
#include <linux/module.h>
#include <uapi/drm/vpu_drm.h>

#include "vpu_drv.h"
#include "vpu_hw.h"
#include "vpu_ipc.h"
#include "vpu_job.h"
#include "vpu_jsm_msg.h"
#include "vpu_pm.h"

#define CMD_BUF_IDX	    0
#define JOB_ID_JOB_MASK	    GENMASK(7, 0)
#define JOB_ID_CONTEXT_MASK GENMASK(31, 8)

static unsigned int vpu_tdr_timeout_ms;
module_param_named(tdr_timeout_ms, vpu_tdr_timeout_ms, uint, 0644);
MODULE_PARM_DESC(tdr_timeout_ms, "Timeout for device hang detection, in milliseconds, 0 - default");

static void vpu_cmdq_ring_db(struct vpu_device *vdev, struct vpu_cmdq *cmdq)
{
	vpu_hw_reg_db_set(vdev, cmdq->db_id);
}

static struct vpu_cmdq *vpu_cmdq_alloc(struct vpu_file_priv *file_priv, u16 engine)
{
	struct vpu_device *vdev = file_priv->vdev;
	struct vpu_job_queue_header *jobq_header;
	struct vpu_cmdq *cmdq;

	cmdq = kzalloc(sizeof(*cmdq), GFP_KERNEL);
	if (!cmdq)
		return NULL;

	cmdq->mem = vpu_bo_alloc_internal(vdev, 0, SZ_4K, true);
	if (!cmdq->mem)
		goto cmdq_free;

	cmdq->db_id = file_priv->ctx.id + engine * vpu_get_context_count(vdev);
	cmdq->entry_count = (u32)((cmdq->mem->base.size - sizeof(struct vpu_job_queue_header)) /
				  sizeof(struct vpu_job_queue_entry));

	cmdq->jobq = (struct vpu_job_queue *)cmdq->mem->kvaddr;
	jobq_header = &cmdq->jobq->header;
	jobq_header->engine_idx = engine;
	jobq_header->head = 0;
	jobq_header->tail = 0;

	return cmdq;

cmdq_free:
	kfree(cmdq);
	return NULL;
}

static void vpu_cmdq_free(struct vpu_file_priv *file_priv, struct vpu_cmdq *cmdq)
{
	if (!cmdq)
		return;

	vpu_bo_free_internal(cmdq->mem);
	kfree(cmdq);
}

static struct vpu_cmdq *vpu_cmdq_acquire(struct vpu_file_priv *file_priv, u16 engine)
{
	struct vpu_device *vdev = file_priv->vdev;
	struct vpu_cmdq *cmdq = file_priv->cmdq[engine];
	int ret;

	lockdep_assert_held(&file_priv->lock);

	if (!cmdq) {
		cmdq = vpu_cmdq_alloc(file_priv, engine);
		if (!cmdq)
			return NULL;
		file_priv->cmdq[engine] = cmdq;
	}

	if (cmdq->db_registered)
		return cmdq;

	ret = vpu_jsm_register_db(vdev, file_priv->ctx.id, cmdq->db_id,
				  cmdq->mem->vpu_addr, cmdq->mem->base.size);
	if (ret)
		return NULL;

	cmdq->db_registered = true;

	return cmdq;
}

static void vpu_cmdq_release_locked(struct vpu_file_priv *file_priv, u16 engine)
{
	struct vpu_cmdq *cmdq = file_priv->cmdq[engine];

	lockdep_assert_held(&file_priv->lock);

	if (cmdq) {
		file_priv->cmdq[engine] = NULL;
		if (cmdq->db_registered)
			vpu_jsm_unregister_db(file_priv->vdev, cmdq->db_id);

		vpu_cmdq_free(file_priv, cmdq);
	}
}

void vpu_cmdq_release_all(struct vpu_file_priv *file_priv)
{
	int i;

	mutex_lock(&file_priv->lock);

	for (i = 0; i < VPU_NUM_ENGINES; i++)
		vpu_cmdq_release_locked(file_priv, i);

	mutex_unlock(&file_priv->lock);
}

/*
 * Mark the doorbell as unregistered and reset job queue pointers.
 * This function needs to be called when the VPU hardware is restarted
 * and FW looses job queue state. The next time job queue is used it
 * will be registered again.
 */
static void vpu_cmdq_reset_locked(struct vpu_file_priv *file_priv, u16 engine)
{
	struct vpu_cmdq *cmdq = file_priv->cmdq[engine];

	lockdep_assert_held(&file_priv->lock);

	if (cmdq) {
		cmdq->db_registered = false;
		cmdq->jobq->header.head = 0;
		cmdq->jobq->header.tail = 0;
	}
}

static void vpu_cmdq_reset_all(struct vpu_file_priv *file_priv)
{
	int i;

	mutex_lock(&file_priv->lock);

	for (i = 0; i < VPU_NUM_ENGINES; i++)
		vpu_cmdq_reset_locked(file_priv, i);

	mutex_unlock(&file_priv->lock);
}

void vpu_cmdq_reset_all_contexts(struct vpu_device *vdev)
{
	struct vpu_file_priv *file_priv;
	unsigned long id;

	xa_for_each(&vdev->context_xa, id, file_priv) {
		if (!file_priv)
			continue;

		vpu_cmdq_reset_all(file_priv);
	}
}

static int vpu_cmdq_push_job(struct vpu_cmdq *cmdq, struct vpu_job *job)
{
	struct vpu_device *vdev = job->vdev;
	struct vpu_job_queue_header *header = &cmdq->jobq->header;
	struct vpu_job_queue_entry *entry = &cmdq->jobq->job[header->tail];
	u32 next_entry = (header->tail + 1) % cmdq->entry_count;

	/* Check if there is space left in job queue */
	if (next_entry == header->head) {
		vpu_dbg(JOB, "Job queue full: ctx %d engine %d db %d head %d tail %d\n",
			job->file_priv->ctx.id, job->engine_idx, cmdq->db_id,
			header->head, header->tail);
		return -EBUSY;
	}

	entry->batch_buf_addr = job->cmd_buf_vpu_addr;
	entry->job_id = job->job_id;
	entry->flags = 0;

	mb(); /* Make sure the entry is written before updating the queue head*/
	header->tail = next_entry;
	mb(); /* Make sure tail is update before ringing db */

	return 0;
}

struct vpu_fence {
	struct dma_fence base;
	spinlock_t lock; /* protects base */
	struct vpu_device *vdev;
};

static inline struct vpu_fence *to_vpu_fence(struct dma_fence *fence)
{
	return container_of(fence, struct vpu_fence, base);
}

static const char *vpu_fence_get_driver_name(struct dma_fence *fence)
{
	return DRIVER_NAME;
}

static const char *vpu_fence_get_timeline_name(struct dma_fence *fence)
{
	struct vpu_fence *vpu_fence = to_vpu_fence(fence);

	return dev_name(vpu_fence->vdev->drm.dev);
}

static const struct dma_fence_ops vpu_fence_ops = {
	.get_driver_name = vpu_fence_get_driver_name,
	.get_timeline_name = vpu_fence_get_timeline_name,
};

static struct dma_fence *vpu_fence_create(struct vpu_device *vdev)
{
	struct vpu_fence *fence;

	fence = kzalloc(sizeof(*fence), GFP_KERNEL);
	if (!fence)
		return NULL;

	fence->vdev = vdev;
	spin_lock_init(&fence->lock);
	dma_fence_init(&fence->base, &vpu_fence_ops, &fence->lock, dma_fence_context_alloc(1), 1);

	return &fence->base;
}

static void job_get(struct vpu_job *job, struct vpu_job **link)
{
	struct vpu_device *vdev = job->vdev;

	vpu_dbg(KREF, "Job get: id %u refcount %u\n", job->job_id, kref_read(&job->ref));

	kref_get(&job->ref);
	*link = job;
}

static void job_release(struct kref *ref)
{
	struct vpu_job *job = container_of(ref, struct vpu_job, ref);
	struct vpu_device *vdev = job->vdev;
	u32 i;

	for (i = 0; i < job->bo_count; i++)
		if (job->bos[i])
			drm_gem_object_put(&job->bos[i]->base);

	dma_fence_put(job->done_fence);
	vpu_file_priv_put(&job->file_priv);

	vpu_dbg(KREF, "Job released: id %u\n", job->job_id);
	kfree(job);

	/* Allow the VPU to get suspended, must be called after vpu_file_priv_put() */
	vpu_rpm_put(vdev);
}

static void job_put(struct vpu_job *job)
{
	struct vpu_device *vdev = job->vdev;

	vpu_dbg(KREF, "Job put: id %u refcount %u\n", job->job_id, kref_read(&job->ref));
	kref_put(&job->ref, job_release);
}

static struct vpu_job *
vpu_create_job(struct vpu_file_priv *file_priv, u32 engine_idx, u32 bo_count)
{
	struct vpu_device *vdev = file_priv->vdev;
	struct vpu_job *job;
	size_t buf_size;
	int ret;

	ret = vpu_rpm_get(vdev);
	if (ret < 0)
		return NULL;

	buf_size = sizeof(*job) + bo_count * sizeof(struct vpu_bo *);
	job = kzalloc(buf_size, GFP_KERNEL);
	if (!job)
		goto err_rpm_put;

	kref_init(&job->ref);

	job->vdev = vdev;
	job->engine_idx = engine_idx;
	job->bo_count = bo_count;
	job->done_fence = vpu_fence_create(vdev);
	if (!job->done_fence) {
		vpu_warn_ratelimited(vdev, "Failed to create a fence\n");
		goto err_free_job;
	}

	vpu_file_priv_get(file_priv, &job->file_priv);

	vpu_dbg(JOB, "Job created: ctx %2d engine %d", job->file_priv->ctx.id, job->engine_idx);

	return job;

err_free_job:
	kfree(job);
err_rpm_put:
	vpu_rpm_put(vdev);
	return NULL;
}

static void vpu_job_update_status(struct page *p, struct vpu_job *job, u32 job_status)
{
	void *dst = kmap_local_page(p);
	drm_vpu_job_status_t *status = dst + (job->submit_status_offset % PAGE_SIZE);

	*status = job_status;

	flush_dcache_page(p);
	kunmap_local(dst);
}

static int vpu_job_done(struct vpu_device *vdev, u32 job_id, u32 job_status)
{
	struct vpu_job *job;
	struct page *p;

	job = xa_erase(&vdev->submitted_jobs_xa, job_id);
	if (!job)
		return -ENOENT;

	p = vpu_bo_get_page(job->bos[CMD_BUF_IDX], job->submit_status_offset);
	if (!p) {
		vpu_warn(vdev, "Failed to get cmd bo status page\n");
		goto job_put;
	}
	vpu_job_update_status(p, job, job_status);
	dma_fence_signal(job->done_fence);

job_put:
	vpu_dbg(JOB, "Job complete:  id %3u ctx %2d engine %d status 0x%x\n",
		job->job_id, job->file_priv->ctx.id, job->engine_idx, job_status);

	job_put(job);
	return 0;
}

static void vpu_job_done_message(struct vpu_device *vdev, void *msg)
{
	struct vpu_ipc_msg_payload_job_done *payload;
	struct vpu_jsm_msg *job_ret_msg = msg;
	int ret;

	payload = (struct vpu_ipc_msg_payload_job_done *)&job_ret_msg->payload;

	ret = vpu_job_done(vdev, payload->job_id, payload->job_status);
	if (ret)
		vpu_err(vdev, "Failed to finish job %d: %d\n", payload->job_id, ret);
}

void vpu_jobs_abort_all(struct vpu_device *vdev)
{
	struct vpu_job *job;
	unsigned long id;

	xa_for_each(&vdev->submitted_jobs_xa, id, job)
		vpu_job_done(vdev, id, VPU_JSM_STATUS_ABORTED);
}

static int vpu_direct_job_submission(struct vpu_job *job)
{
	struct vpu_file_priv *file_priv = job->file_priv;
	struct vpu_device *vdev = job->vdev;
	struct xa_limit job_id_range;
	struct vpu_cmdq *cmdq;
	int ret;

	mutex_lock(&file_priv->lock);

	cmdq = vpu_cmdq_acquire(job->file_priv, job->engine_idx);
	if (!cmdq) {
		vpu_warn(vdev, "Failed get job queue, ctx %d engine %d\n",
			 file_priv->ctx.id, job->engine_idx);
		ret = -EINVAL;
		goto err_unlock;
	}

	job_id_range.min = FIELD_PREP(JOB_ID_CONTEXT_MASK, (file_priv->ctx.id - 1));
	job_id_range.max = job_id_range.min | JOB_ID_JOB_MASK;

	job_get(job, &job);
	ret = xa_alloc(&vdev->submitted_jobs_xa, &job->job_id, job, job_id_range, GFP_KERNEL);
	if (ret) {
		vpu_warn_ratelimited(vdev, "Failed to allocate job id: %d\n", ret);
		goto err_job_put;
	}

	ret = vpu_cmdq_push_job(cmdq, job);
	if (ret)
		goto err_xa_erase;

	vpu_dbg(JOB, "Job submitted: id %3u ctx %2d engine %d next %d\n",
		job->job_id, file_priv->ctx.id, job->engine_idx, cmdq->jobq->header.tail);

	if (vpu_test_mode == VPU_TEST_MODE_NULL_HW) {
		vpu_job_done(vdev, job->job_id, VPU_JSM_STATUS_SUCCESS);
		cmdq->jobq->header.head = cmdq->jobq->header.tail;
	} else {
		vpu_cmdq_ring_db(vdev, cmdq);
	}

	mutex_unlock(&file_priv->lock);
	return 0;

err_xa_erase:
	xa_erase(&vdev->submitted_jobs_xa, job->job_id);
err_job_put:
	job_put(job);
err_unlock:
	mutex_unlock(&file_priv->lock);
	return ret;
}

static int
vpu_job_prepare_bos_for_submit(struct drm_file *file, struct vpu_job *job, u32 *buf_handles,
			       u32 buf_count, u32 status_offset, u32 commands_offset)
{
	struct vpu_file_priv *file_priv = file->driver_priv;
	struct vpu_device *vdev = file_priv->vdev;
	struct ww_acquire_ctx acquire_ctx;
	struct vpu_bo *bo;
	int ret;
	u32 i;

	for (i = 0; i < buf_count; i++) {
		struct drm_gem_object *obj = drm_gem_object_lookup(file, buf_handles[i]);

		if (!obj)
			return -ENOENT;

		job->bos[i] = to_vpu_bo(obj);

		ret = vpu_bo_pin(job->bos[i]);
		if (ret)
			return ret;
	}

	bo = job->bos[CMD_BUF_IDX];
	if (!dma_resv_test_signaled(bo->base.resv, true)) {
		vpu_warn(vdev, "Buffer is already in use\n");
		return -EBUSY;
	}

	if (commands_offset >= bo->base.size) {
		vpu_warn(vdev, "Invalid command buffer offset %u\n", commands_offset);
		return -EINVAL;
	}

	job->cmd_buf_vpu_addr = bo->vpu_addr + commands_offset;

	if (status_offset > (bo->base.size - sizeof(drm_vpu_job_status_t))) {
		vpu_warn(vdev, "Invalid status offset %u\n", status_offset);
		return -EINVAL;
	}
	job->submit_status_offset = status_offset;

	ret = drm_gem_lock_reservations((struct drm_gem_object **)job->bos, buf_count,
					&acquire_ctx);
	if (ret) {
		vpu_warn(vdev, "Failed to lock reservations: %d\n", ret);
		return ret;
	}

	for (i = 0; i < buf_count; i++)
		dma_resv_add_excl_fence(job->bos[i]->base.resv, job->done_fence);

	return ret;
}

int vpu_submit_ioctl(struct drm_device *dev, void *data, struct drm_file *file)
{
	int ret = 0;
	struct vpu_file_priv *file_priv = file->driver_priv;
	struct vpu_device *vdev = file_priv->vdev;
	struct drm_vpu_submit *params = data;
	struct vpu_job *job;
	u32 *buf_handles;

	if (params->engine > DRM_VPU_ENGINE_COPY)
		return -EINVAL;

	if (params->buffer_count == 0)
		return -EINVAL;

	if (params->commands_offset == params->status_offset)
		return -EINVAL;

	if (!IS_ALIGNED(params->commands_offset, 8))
		return -EINVAL;

	if (!IS_ALIGNED(params->status_offset, 8))
		return -EINVAL;

	if (!file_priv->ctx.id)
		return -EINVAL;

	buf_handles = kcalloc(params->buffer_count, sizeof(u32), GFP_KERNEL);
	if (!buf_handles)
		return -ENOMEM;

	ret = copy_from_user(buf_handles,
			     (void __user *)params->buffers_ptr,
			     params->buffer_count * sizeof(u32));
	if (ret)
		goto free_handles;

	vpu_dbg(JOB, "Submit ioctl: ctx %u buf_count %u\n",
		file_priv->ctx.id, params->buffer_count);
	job = vpu_create_job(file_priv, params->engine, params->buffer_count);
	if (!job) {
		vpu_err(vdev, "Failed to create job\n");
		ret = -ENOMEM;
		goto free_handles;
	}

	ret = vpu_job_prepare_bos_for_submit(file, job, buf_handles, params->buffer_count,
					     params->status_offset, params->commands_offset);
	if (ret) {
		vpu_err(vdev, "Failed to prepare job, ret %d\n", ret);
		goto job_put;
	}

	ret = vpu_direct_job_submission(job);
	if (ret) {
		dma_fence_signal(job->done_fence);
		vpu_err(vdev, "Failed to submit job to the HW, ret %d\n", ret);
	}

job_put:
	job_put(job);
free_handles:
	kfree(buf_handles);

	return ret;
}

static int vpu_job_done_thread(void *arg)
{
	struct vpu_device *vdev = (struct vpu_device *)arg;
	struct vpu_ipc_consumer cons;
	struct vpu_jsm_msg jsm_msg;
	bool jobs_submitted;
	unsigned int timeout;
	int ret;

	vpu_dbg(JOB, "Started %s\n", __func__);

	vpu_ipc_consumer_add(vdev, &cons, VPU_IPC_CHAN_JOB_RET);

	while (!kthread_should_stop()) {
		timeout = vpu_tdr_timeout_ms ? vpu_tdr_timeout_ms : vdev->timeout.tdr;
		jobs_submitted = !xa_empty(&vdev->submitted_jobs_xa);
		ret = vpu_ipc_receive(vdev, &cons, NULL, &jsm_msg, timeout);
		if (!ret) {
			vpu_job_done_message(vdev, &jsm_msg);
		} else if (ret == -ETIMEDOUT) {
			if (jobs_submitted && !xa_empty(&vdev->submitted_jobs_xa)) {
				vpu_err(vdev, "TDR detected, timeout %d ms", timeout);
				vpu_pm_schedule_recovery(vdev);
			}
		}
	}

	vpu_ipc_consumer_del(vdev, &cons);

	vpu_jobs_abort_all(vdev);

	vpu_dbg(JOB, "Stopped %s\n", __func__);
	return 0;
}

int vpu_job_done_thread_init(struct vpu_device *vdev)
{
	struct task_struct *thread;

	thread = kthread_run(&vpu_job_done_thread, (void *)vdev, "vpu_job_done_thread");
	if (IS_ERR(thread)) {
		vpu_err(vdev, "Failed to start job completion thread\n");
		return -EIO;
	}

	get_task_struct(thread);
	wake_up_process(thread);

	vdev->job_done_thread = thread;

	return 0;
}

void vpu_job_done_thread_fini(struct vpu_device *vdev)
{
	kthread_stop(vdev->job_done_thread);
	put_task_struct(vdev->job_done_thread);
}
