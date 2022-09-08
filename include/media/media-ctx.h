#ifndef _MEDIA_CTX_H
#define _MEDIA_CTX_H

#include <linux/media.h>
#include <linux/mutex.h>
#include <linux/wait.h>
#include <linux/workqueue.h>

/**
 * struct media_link_instance - Describes a media link instance
 *
 * @list: list of instance links in a media_ctx
 * @link: pointer to &struct media_link
 * @flags: link flags
 */
struct media_link_instance {
	struct list_head list;
	struct media_link *link;
	u32 flags;
};

/**
 * union media_entity_fh_ptr - Describe a pointer to a media entity fh
 *
 * @ptr: generic pointer
 * @video_fh: pointer to a &struct v4l2_fh. For a video device entity.
 * @subdev_fh: pointer to a &struct subdev_fh. For subdevice entity.
 */
union media_entity_fh_ptr {
	void *ptr;
	struct v4l2_fh *video_fh;
	struct v4l2_subdev_fh *subdev_fh;
};

/**
 * struct media_entity_instance - Describes a media entity instance
 *
 * @list: list of instance entities in a media_ctx
 * @entity: pointer to &struct media_entity
 * @pipe: pointer to &struct media_pipeline this entity belongs to
 * @flags: entity flags
 * @fh_ptr: union of media_entity fh pointers of different entity types
 */
struct media_entity_instance {
	struct list_head list;
	struct media_entity *entity;
	struct media_pipeline *pipe;
	u32 flags;
	union media_entity_fh_ptr fh_ptr;
};

/**
 * struct media_ctx - Describes a media context.
 *
 * @mdev: pointer to &struct media_device
 * @multi_instance_dev: pointer to &struct media_multi_instance_device
 * @instance_entities: list of instance entities
 * @instance_links: list of instance links
 * @queue: job queue
 * @job_flags: flags of the job
 * @finished: waiting queue on the job
 * @priv: pointer to driver private data
 */
struct media_ctx {
	struct media_device *mdev;
	struct media_multi_instance_device *multi_instance_dev;
	struct list_head instance_entities;
	struct list_head instance_links;

	/* For device job queue */
	struct list_head queue;
	unsigned long job_flags;
	wait_queue_head_t finished;

	void *priv;
};

/**
 * struct media_multi_instance_ops - Describes the operations for
 * a multi-instance device.
 *
 * @device_run:	required. Begin the actual job (transaction) inside this
 *		callback.
 *		When the job finishes, media_ctx_job_finish() has to be called.
 * @job_ready:	required. Should return 0 if the driver does not have a job
 *		fully prepared to run yet.
 */
struct media_multi_instance_ops {
	void (*device_run)(void *priv);
	int (*job_ready)(void *priv);
};

/**
 * struct media_multi_instance_device - Describes a multi instance device.
 *
 * @curr_ctx: pointer to the current &struct media_ctx
 * @ops: pointer to &struct media_multi_instance_ops
 * @job_spinlock: the spinlock_t to protect job_queue
 * @job_queue: list of jobs (media_ctx)
 * @job_work: the work_struct for excuting jobs
 */
struct media_multi_instance_device {
	struct media_ctx *curr_ctx;
	const struct media_multi_instance_ops *ops;

	spinlock_t job_spinlock;
	struct list_head job_queue;
	struct work_struct job_work;
};

/**
 * media_multi_instance_device_init - Initialize a multi instance device.
 *
 * @dev: pointer to &struct media_multi_instance_device
 * @ops: pointer to &struct media_multi_instance_ops
 */
int media_multi_instance_device_init(
	struct media_multi_instance_device *dev,
	const struct media_multi_instance_ops *ops);

/**
 * media_ctx_try_schedule - Tries to schedule a job
 *
 * @ctx: pointer to &struct media_ctx
 */
void media_ctx_try_schedule(struct media_ctx *ctx);

/**
 * media_ctx_job_finish - Called by driver when a job is finished
 *
 * @ctx: pointer to &struct media_ctx
 */
void media_ctx_job_finish(struct media_ctx *ctx);

/**
 * media_ctx_job_cancel - Called by driver when a job is cancelled
 *
 * @ctx: pointer to &struct media_ctx
 */
void media_ctx_job_cancel(struct media_ctx *ctx);

/**
 * media_ctx_stop_streaming - Called by driver when its stream stops.
 * It cancels the job and resets the job status.
 *
 * @ctx: pointer to &struct media_ctx
 */
void media_ctx_stop_streaming(struct media_ctx *ctx);

/**
 * media_ctx_find_instance_link - Find the instance link corresponding to the
 * ctx and media_link. Caller must hold media_device->graph_mutex.
 *
 * @ctx: pointer to &struct media_ctx
 * @link: pointer to &struct media_link
 */
struct media_link_instance *media_ctx_find_instance_link(
				struct media_ctx *ctx,
				const struct media_link *link);

/**
 * media_ctx_find_instance_entity - Find the instance link corresponding to the
 * ctx and media_link. Caller must hold media_device->graph_mutex.
 *
 * @ctx: pointer to &struct media_ctx
 * @entity: pointer to struct media_entity
 */
struct media_entity_instance *media_ctx_find_instance_entity(
				struct media_ctx *ctx,
				const struct media_entity *entity);

/**
 * media_ctx_link_enabled - If the link is enabled in the given context.
 *
 * @ctx: pointer to &struct media_ctx
 * @link: pointer to &struct media_link
 */
bool media_ctx_link_enabled(struct media_ctx *ctx,
			    const struct media_link *link);

/**
 * media_ctx_link_enabled - Init a media_ctx for a media_device.
 *
 * @ctx: pointer to &struct media_ctx
 * @mdev: pointer to &struct media_device
 * @multi_instance_dev: pointer to &struct media_multi_instance_device
 */
int media_ctx_init(struct media_ctx *ctx, struct media_device *mdev,
		   struct media_multi_instance_device *multi_instance_dev);

/**
 * media_ctx_free - Free the entity/link instances in the ctx.
 *
 * @ctx: pointer to &struct media_ctx
 */
void media_ctx_free(struct media_ctx *ctx);

/**
 * media_ctx_add_entity_fd - Associate a media entity (subdev, video device) fd
 * with the media context.
 *
 * @ctx: pointer to &struct media_ctx
 * @fd_desc: @pointer to &struct media_entity_fd_desc
 */
int media_ctx_add_entity_fd(struct media_ctx *ctx,
			    struct media_entity_fd_desc *fd_desc);

#endif
