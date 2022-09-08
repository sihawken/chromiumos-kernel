#include <linux/file.h>
#include <linux/media.h>
#include <media/media-ctx.h>
#include <media/media-device.h>
#include <media/v4l2-fh.h>
#include <media/v4l2-subdev.h>

/* Instance is already queued on the job_queue */
#define TRANS_QUEUED		(1 << 0)
/* Instance is currently running in hardware */
#define TRANS_RUNNING		(1 << 1)
/* Instance is currently aborting */
#define TRANS_ABORT		(1 << 2)

static int __media_ctx_add_instance_entity(struct media_ctx *ctx,
					   struct media_entity *entity)
{
	struct media_entity_instance *instance;

	if (!(entity->flags & MEDIA_ENT_FL_MULTI_INSTANCE))
		return 0;

	instance = kzalloc(sizeof(*instance), GFP_KERNEL);
	if (!instance)
		return -ENOMEM;

	instance->entity = entity;
	instance->flags = entity->flags;

	list_add(&instance->list, &ctx->instance_entities);

	return 0;
}

static int __media_ctx_add_instance_link(struct media_ctx *ctx,
					 struct media_link *link)
{
	struct media_link_instance *instance;

	if (!(link->flags & MEDIA_LNK_FL_MULTI_INSTANCE))
		return 0;

	if (link->is_backlink)
		return 0;

	instance = kzalloc(sizeof(*instance), GFP_KERNEL);
	if (!instance)
		return -ENOMEM;

	instance->link = link;
	instance->flags = link->flags;

	list_add(&instance->list, &ctx->instance_links);

	return 0;
}

struct media_entity_instance *media_ctx_find_instance_entity(
				struct media_ctx *ctx,
				const struct media_entity *entity)
{
	struct media_entity_instance *instance = NULL;

	if (!(entity->flags & MEDIA_ENT_FL_MULTI_INSTANCE))
		return NULL;

	list_for_each_entry(instance, &ctx->instance_entities, list) {
		if (instance->entity == entity)
			break;
	}

	return instance;
}
EXPORT_SYMBOL_GPL(media_ctx_find_instance_entity);

struct media_link_instance *media_ctx_find_instance_link(
				struct media_ctx *ctx,
				const struct media_link *link)
{
	struct media_link_instance *instance = NULL;

	if (WARN_ON(!ctx || !(link->flags & MEDIA_LNK_FL_MULTI_INSTANCE)))
		return NULL;

	list_for_each_entry(instance, &ctx->instance_links, list) {
		if (instance->link == link)
			break;
	}

	return instance;
}
EXPORT_SYMBOL_GPL(media_ctx_find_instance_link);

bool media_ctx_link_enabled(struct media_ctx *ctx,
			    const struct media_link *link)
{
	struct media_link_instance *instance;

	if (!(link->flags & MEDIA_LNK_FL_MULTI_INSTANCE))
		return link->flags & MEDIA_LNK_FL_ENABLED;

	instance = media_ctx_find_instance_link(ctx, link);
	if (WARN_ON(!instance))
		return false;
	return instance->flags & MEDIA_LNK_FL_ENABLED;
}
EXPORT_SYMBOL_GPL(media_ctx_link_enabled);

static void media_ctx_try_queue(struct media_ctx *ctx)
{
	struct media_multi_instance_device *dev = ctx->multi_instance_dev;
	unsigned long flags;

	spin_lock_irqsave(&dev->job_spinlock, flags);

	if (ctx->job_flags & (TRANS_ABORT | TRANS_QUEUED))
		goto job_unlock;

	if (!dev->ops->job_ready(ctx->priv))
		goto job_unlock;

	list_add_tail(&ctx->queue, &dev->job_queue);
	ctx->job_flags |= TRANS_QUEUED;

job_unlock:
	spin_unlock_irqrestore(&dev->job_spinlock, flags);
}

static void media_ctx_try_run(struct media_multi_instance_device *dev)
{
	unsigned long flags;

	spin_lock_irqsave(&dev->job_spinlock, flags);

	if (dev->curr_ctx)
		goto job_unlock;

	if (list_empty(&dev->job_queue))
		goto job_unlock;

	dev->curr_ctx = list_first_entry(&dev->job_queue,
					 struct media_ctx, queue);
	dev->curr_ctx->job_flags |= TRANS_RUNNING;
	spin_unlock_irqrestore(&dev->job_spinlock, flags);

	dev->ops->device_run(dev->curr_ctx->priv);
	return;

job_unlock:
	spin_unlock_irqrestore(&dev->job_spinlock, flags);
}

void media_ctx_try_schedule(struct media_ctx *ctx)
{
	media_ctx_try_queue(ctx);
	media_ctx_try_run(ctx->multi_instance_dev);
}
EXPORT_SYMBOL_GPL(media_ctx_try_schedule);

void media_ctx_job_cancel(struct media_ctx *ctx)
{
	struct media_multi_instance_device *dev = ctx->multi_instance_dev;
	unsigned long flags;

	spin_lock_irqsave(&dev->job_spinlock, flags);
	ctx->job_flags |= TRANS_ABORT;
	if (ctx->job_flags & TRANS_RUNNING) {
		spin_unlock_irqrestore(&dev->job_spinlock, flags);
		wait_event(ctx->finished, !(ctx->job_flags & TRANS_RUNNING));
	} else if (ctx->job_flags & TRANS_QUEUED) {
		list_del(&ctx->queue);
		ctx->job_flags &= ~(TRANS_QUEUED | TRANS_RUNNING);
		spin_unlock_irqrestore(&dev->job_spinlock, flags);
	} else {
		spin_unlock_irqrestore(&dev->job_spinlock, flags);
	}
}

void media_ctx_stop_streaming(struct media_ctx *ctx)
{
	struct media_multi_instance_device *dev = ctx->multi_instance_dev;
	unsigned long flags;

	media_ctx_job_cancel(ctx);

	spin_lock_irqsave(&dev->job_spinlock, flags);
	/* We should not be scheduled anymore, since we're dropping a queue. */
	if (ctx->job_flags & TRANS_QUEUED)
		list_del(&ctx->queue);
	ctx->job_flags = 0;

	if (dev->curr_ctx == ctx) {
		dev->curr_ctx = NULL;
		wake_up(&ctx->finished);
	}
	spin_unlock_irqrestore(&dev->job_spinlock, flags);
}
EXPORT_SYMBOL_GPL(media_ctx_stop_streaming);

static void media_ctx_run_work(struct work_struct *work)
{
	struct media_multi_instance_device *dev =
		container_of(work, struct media_multi_instance_device,
			     job_work);

	media_ctx_try_run(dev);
}

void media_ctx_job_finish(struct media_ctx *ctx)
{
	struct media_multi_instance_device *dev = ctx->multi_instance_dev;
	unsigned long flags;

	spin_lock_irqsave(&dev->job_spinlock, flags);
	if (!dev->curr_ctx || dev->curr_ctx != ctx) {
		spin_unlock_irqrestore(&dev->job_spinlock, flags);
		return;
	}

	list_del(&dev->curr_ctx->queue);
	dev->curr_ctx->job_flags &= ~(TRANS_QUEUED | TRANS_RUNNING);
	wake_up(&dev->curr_ctx->finished);
	dev->curr_ctx = NULL;

	spin_unlock_irqrestore(&dev->job_spinlock, flags);

	media_ctx_try_queue(ctx);
	schedule_work(&dev->job_work);
}
EXPORT_SYMBOL_GPL(media_ctx_job_finish);

int media_multi_instance_device_init(struct media_multi_instance_device *dev,
				     const struct media_multi_instance_ops *ops)
{
	if (!ops || WARN_ON(!ops->device_run || !ops->job_ready))
		return -EINVAL;

	dev->curr_ctx = NULL;
	dev->ops = ops;
	INIT_LIST_HEAD(&dev->job_queue);
	spin_lock_init(&dev->job_spinlock);
	INIT_WORK(&dev->job_work, media_ctx_run_work);

	return 0;
}
EXPORT_SYMBOL_GPL(media_multi_instance_device_init);

int media_ctx_init(struct media_ctx *ctx, struct media_device *mdev,
		   struct media_multi_instance_device *multi_instance_dev)
{
	struct media_entity *entity;
	struct media_link *link;
	int ret = 0;

	ctx->mdev = mdev;
	ctx->multi_instance_dev = multi_instance_dev;

	INIT_LIST_HEAD(&ctx->instance_links);
	INIT_LIST_HEAD(&ctx->instance_entities);
	init_waitqueue_head(&ctx->finished);

	mutex_lock(&ctx->mdev->graph_mutex);
	media_device_for_each_entity(entity, ctx->mdev) {
		ret = __media_ctx_add_instance_entity(ctx, entity);
		if (ret)
			return -EINVAL;
	}
	media_device_for_each_link(link, ctx->mdev) {
		ret = __media_ctx_add_instance_link(ctx, link);
		if (ret)
			return -EINVAL;
	}
	mutex_unlock(&ctx->mdev->graph_mutex);

	return ret;
}
EXPORT_SYMBOL_GPL(media_ctx_init);

void media_ctx_free(struct media_ctx *ctx)
{
	struct media_link_instance *link, *templ;
	struct media_entity_instance *entity, *tempe;

	media_ctx_job_cancel(ctx);

	mutex_lock(&ctx->mdev->graph_mutex);
	list_for_each_entry_safe(entity, tempe, &ctx->instance_entities, list) {
		list_del(&entity->list);
		kfree(entity);
	}
	list_for_each_entry_safe(link, templ, &ctx->instance_links, list) {
		list_del(&link->list);
		kfree(link);
	}
	mutex_unlock(&ctx->mdev->graph_mutex);
}
EXPORT_SYMBOL_GPL(media_ctx_free);

static int media_ctx_add_v4l2_fh(struct file *file, struct media_ctx *ctx)
{
	struct v4l2_fh *fh = file->private_data;
	struct media_entity *entity;

	if  (!fh || !fh->vdev || !ctx)
		return -EINVAL;

	entity = &fh->vdev->entity;
	if (entity->obj_type != MEDIA_ENTITY_TYPE_VIDEO_DEVICE)
		return -EINVAL;

	fh->media_ctx = ctx;
	if (entity->flags & MEDIA_ENT_FL_MULTI_INSTANCE) {
		struct media_entity_instance *instance =
			media_ctx_find_instance_entity(ctx, entity);

		if (!instance)
			return -EINVAL;

		instance->fh_ptr.video_fh = fh;
	}

	return 0;
}

static int media_ctx_add_subdev_fh(struct file *file, struct media_ctx *ctx)
{
	struct v4l2_subdev_fh *fh = to_v4l2_subdev_fh(file->private_data);
	struct media_entity *entity;

	if  (!fh || !fh->subdev || !ctx)
		return -EINVAL;

	entity = &fh->subdev->entity;
	if (entity->obj_type != MEDIA_ENTITY_TYPE_V4L2_SUBDEV)
		return -EINVAL;

	fh->vfh.media_ctx = ctx;
	if (entity->flags | MEDIA_ENT_FL_MULTI_INSTANCE) {
		struct media_entity_instance *instance =
			media_ctx_find_instance_entity(ctx, entity);
		if (!instance)
			return -EINVAL;

		instance->fh_ptr.subdev_fh = fh;
	}

	return 0;
}

int media_ctx_add_entity_fd(struct media_ctx *ctx,
			    struct media_entity_fd_desc *fd_desc)
{
	struct fd f;

	f = fdget(fd_desc->fd);
	if (!f.file)
		return -EINVAL;

	switch (fd_desc->type) {
	case MEDIA_ENTITY_TYPE_VIDEO_DEVICE:
		return media_ctx_add_v4l2_fh(f.file, ctx);
	case MEDIA_ENTITY_TYPE_V4L2_SUBDEV:
		return media_ctx_add_subdev_fh(f.file, ctx);
	default:
		return -EINVAL;
	}
}
EXPORT_SYMBOL_GPL(media_ctx_add_entity_fd);
