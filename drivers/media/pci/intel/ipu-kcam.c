// SPDX-License-Identifier: GPL-2.0
/*
 * IPU PSYS KCAM
 *
 * Copyright (C) 2022 Google LLC
 */

#include <linux/cam/cam-device.h>
#include <linux/cam/cam-entity.h>
#include <linux/dma-buf.h>
#include <linux/rhashtable.h>
#include <linux/anon_inodes.h>
#include <linux/poll.h>
#include <linux/xarray.h>
#include <linux/debugfs.h>

#include <uapi/linux/cam.h>
#include <uapi/linux/ipu-psys.h>

#include "ipu.h"
#include "ipu-bus.h"
#include "ipu-psys.h"

DEFINE_XARRAY(psys_filehandles);


static struct ipu_bus_device *to_bus_device(struct cam_obj_entity *entity)
{
	return cam_entity_driver_data(entity);
}

static struct ipu_psys_fh *kcam_psys_open(struct ipu_psys *psys)
{
	struct ipu_psys_fh *fh;
	int rval;

	fh = kzalloc(sizeof(*fh), GFP_KERNEL);
	if (!fh)
		return ERR_PTR(-ENOMEM);

	fh->psys = psys;

	mutex_init(&fh->mutex);
	INIT_LIST_HEAD(&fh->bufmap);
	init_waitqueue_head(&fh->wait);

	rval = ipu_psys_fh_init(fh);
	if (rval)
		goto fh_init_failed;

	mutex_lock(&psys->mutex);
	list_add_tail(&fh->list, &psys->fhs);
	mutex_unlock(&psys->mutex);

	return fh;

fh_init_failed:
	mutex_destroy(&fh->mutex);
	kfree(fh);

	return ERR_PTR(rval);
}

static void kcam_psys_release(struct ipu_psys *psys, struct ipu_psys_fh *fh)
{
	struct ipu_psys_kbuffer *kbuf, *kbuf0;
	struct dma_buf_attachment *db_attach;

	mutex_lock(&fh->mutex);
	/* clean up buffers */
	if (!list_empty(&fh->bufmap)) {
		list_for_each_entry_safe(kbuf, kbuf0, &fh->bufmap, list) {
			list_del(&kbuf->list);
			db_attach = kbuf->db_attach;

			/* Unmap and release buffers */
			if (kbuf->dbuf && db_attach) {

				ipu_psys_kbuf_unmap(kbuf);
			} else {
				if (db_attach)
					ipu_psys_put_userpages(db_attach->priv);
				kfree(kbuf);
			}
		}
	}
	mutex_unlock(&fh->mutex);

	mutex_lock(&psys->mutex);
	list_del(&fh->list);

	mutex_unlock(&psys->mutex);
	ipu_psys_fh_deinit(fh);

	mutex_lock(&psys->mutex);
	if (list_empty(&psys->fhs))
		psys->power_gating = 0;
	mutex_unlock(&psys->mutex);
	mutex_destroy(&fh->mutex);
	kfree(fh);
}

static int kcam_event_show(struct seq_file *s, void *data) {
	struct ipu_psys_fh *fh = s->private;
	struct ipu_psys_kcmd *kcmd;
	struct cam_obj_event *event;
	unsigned long flags;
	bool is_empty;

	if (!fh) {
		seq_printf(s, "no fh");
		return 0;
	}

	event = fh->kcam_event;

	if (!event) {
		seq_printf(s, "no event");
		return 0;
	}

	write_lock_irqsave(&event->notify_lock, flags);
	is_empty = list_empty(&event->notify_active_chain);
	write_unlock_irqrestore(&event->notify_lock, flags);
	seq_printf(s, "event chain: %s\n", is_empty ? "EMPTY" : "EXISTS");

	kcmd = ipu_get_completed_kcmd(fh);
	seq_printf(s, "completed kcmd: %s\n", !kcmd ? "NONE" : "EXISTS");

	return 0;
}

DEFINE_SHOW_ATTRIBUTE(kcam_event);

static void kcam_psys_debugfs_register(struct ipu_psys *psys,
				       struct ipu_psys_fh *fh)
{
	struct dentry *ddir, *dfile;

	if (!fh->kcam_event)
		return;

	ddir = debugfs_lookup("psys", psys->adev->isp->ipu_dir);
	dfile = debugfs_create_file(fh->kcam_event->name, 0444, ddir,
				    fh, &kcam_event_fops);
}

static void kcam_psys_debugfs_unregister(struct ipu_psys *psys,
					 struct ipu_psys_fh *fh)
{
	struct dentry *ddir, *dfile;

	if (!fh || !fh->kcam_event)
		return;

	ddir = debugfs_lookup("psys", psys->adev->isp->ipu_dir);
	dfile = debugfs_lookup(fh->kcam_event->name, ddir);
	if (dfile)
		debugfs_remove(dfile);
}

static int kcam_entity_open(struct cam_obj_entity *entity,
			    struct cam_open_instruction *inst,
			    int pipeline_id)
{
	struct ipu_bus_device *adev = to_bus_device(entity);
	struct ipu_device *isp = adev->isp;
	struct ipu_psys *psys = ipu_bus_get_drvdata(adev);
	void __user *up = (void __user *)inst->ptr;
	int entity_id = cam_entity_id(entity);
	struct ipu_psys_file_open kopen;
	int err;
	struct ipu_psys_fh *fh;

	if (isp->flr_done)
		return -EIO;

	if (inst->reg != IPU_IOC_KCAM_OPEN)
		return -EINVAL;

	err = copy_from_user(&kopen, up, sizeof(kopen));
	if (err) {
		dev_info(&adev->dev, "copy_from_user failed\n");
		return -EFAULT;
	}

	fh = kcam_psys_open(psys);
	if (IS_ERR(fh)) {
		dev_info(&adev->dev, "kcam_psys_open failed\n");
		return PTR_ERR(fh);
	}

	fh->flags = kopen.flags;
	fh->kcam_event = cam_event_register(psys->kcam,
					    entity_id,
					    "event-%d",
					    kopen.context_id);
	if (!fh->kcam_event) {
		dev_err(&psys->adev->dev, "Failed register_event");
		err = -ENOMEM;
		goto register_event_failed;
	}

	err = xa_err(xa_store(&psys_filehandles, pipeline_id, fh, GFP_KERNEL));
	if (err)
		goto xa_store_failed;

	kcam_psys_debugfs_register(psys, fh);

	return 0;

xa_store_failed:
	cam_event_unregister(fh->kcam_event);

register_event_failed:
	kcam_psys_release(psys, fh);

	return err;
}

static int kcam_entity_release(struct cam_obj_entity *entity,
			       struct cam_release_instruction *inst,
			       int pipeline_id)
{
	struct ipu_bus_device *adev = to_bus_device(entity);
	struct ipu_psys *psys = ipu_bus_get_drvdata(adev);
	struct ipu_psys_fh *fh = xa_erase(&psys_filehandles, pipeline_id);

	if (!fh)
		return -EINVAL;

	if (inst->reg != IPU_IOC_KCAM_RELEASE)
		return -EINVAL;

	kcam_psys_debugfs_unregister(psys, fh);

	cam_event_unregister(fh->kcam_event);

	kcam_psys_release(psys, fh);

	return 0;
}

static int kcam_entity_read(struct cam_obj_entity *entity,
			    struct cam_read_instruction *inst,
			    int pipeline_id)
{
	struct ipu_bus_device *adev = to_bus_device(entity);
	union {
		struct ipu_psys_capability caps;
	} karg;
	struct ipu_psys_fh *fh = xa_load(&psys_filehandles, pipeline_id);
	void __user *up = (void __user *)inst->ptr;
	unsigned int cmd = inst->reg;
	int err = 0;

	if (!fh)
		return -EINVAL;

	if (_IOC_SIZE(cmd) > sizeof(karg))
		return -ENOTTY;

	switch (cmd) {
	case IPU_IOC_QUERYCAP:
		karg.caps = fh->psys->caps;
		break;
	default:
		dev_err(&adev->dev, "unsupported reg for read %x\n", cmd);
		err = -ENOTTY;
	}

	if (err)
		return err;

	if (copy_to_user(up, &karg, _IOC_SIZE(cmd)))
		return -EFAULT;

	return 0;
}

static int kcam_entity_write(struct cam_obj_entity *entity,
			     struct cam_write_instruction *inst,
			     int pipeline_id)
{
	struct ipu_bus_device *adev = to_bus_device(entity);
	union {
		struct ipu_psys_buffer buf;
		struct ipu_psys_command cmd;
		struct ipu_psys_event ev;
		struct ipu_psys_manifest m;
	} karg;
	struct ipu_psys_fh *fh = xa_load(&psys_filehandles, pipeline_id);
	void __user *up = (void __user *)inst->ptr;
	unsigned int cmd = inst->reg;
	bool copy = (cmd != IPU_IOC_MAPBUF && cmd != IPU_IOC_UNMAPBUF);
	int err = 0;

	if (!fh)
		return -EINVAL;

	if (copy) {
		if (_IOC_SIZE(cmd) > sizeof(karg))
			return -ENOTTY;

		if (_IOC_DIR(cmd) & _IOC_WRITE) {
			err = copy_from_user(&karg, up, _IOC_SIZE(cmd));
			if (err)
				return -EFAULT;
		}
	}

	//dev_info(&adev->dev, "kcam_entity_write (fh=%lx)\n", (u64)fh);

	switch (cmd) {
	case IPU_IOC_MAPBUF:
		// dev_info(&adev->dev, "mapbuf\n");
		err = ipu_psys_mapbuf(inst->ptr, fh);
		break;
	case IPU_IOC_UNMAPBUF:
		// dev_info(&adev->dev, "unmapbuf\n");
		err = ipu_psys_unmapbuf(inst->ptr, fh);
		break;
	case IPU_IOC_GETBUF:
		// dev_info(&adev->dev, "getbuf\n");
		err = ipu_psys_getbuf(&karg.buf, fh);
		break;
	case IPU_IOC_PUTBUF:
		// dev_info(&adev->dev, "putbuf\n");
		err = ipu_psys_putbuf(&karg.buf, fh);
		break;
	case IPU_IOC_QCMD:
		// dev_info(&adev->dev, "qcmd\n");
		err = ipu_psys_kcmd_new(&karg.cmd, fh);
		break;
	case IPU_IOC_DQEVENT:
		// dev_info(&adev->dev, "dqevent\n");
		err = ipu_ioctl_dqevent(&karg.ev, fh, fh->flags);
		break;
	case IPU_IOC_GET_MANIFEST:
		// dev_info(&adev->dev, "getmanifest\n");
		err = ipu_get_manifest(&karg.m, fh);
		karg.m.error = err;
		break;
	default:
		dev_err(&adev->dev, "unsupported reg for write\n");
		err = -ENOTTY;
	}

	if (copy && _IOC_DIR(cmd) & _IOC_READ)
		if (copy_to_user(up, &karg, _IOC_SIZE(cmd)))
			return -EFAULT;

	if (err) {
		return err;
	}

	return 0;
}

static struct cam_entity_ops kcam_entity_ops = {
	.open		= kcam_entity_open,
	.release	= kcam_entity_release,
	.read		= kcam_entity_read,
	.write		= kcam_entity_write,
};

int ipu_kcam_init(struct ipu_bus_device *adev)
{
	struct cam_device *kcam;
	struct cam_obj_entity *kcam_psys;
	struct ipu_psys *psys;
	int ret;

	dev_info(&adev->dev, "adding kcam entity");
	kcam = cam_device_get();
	if (!kcam) {
		dev_err(&adev->dev, "%s: kcam device initialization failed\n",
			__func__);
		return -ENOMEM;
	}

	kcam_psys = cam_entity_register(kcam,
				        CAM_OBJ_ID_ROOT,
				        adev,
				        &kcam_entity_ops,
				        "PSYS");
	if (!kcam_psys) {
		ret = -ENOMEM;
		goto out_kcam_put;
	}

	psys = ipu_bus_get_drvdata(adev);
	psys->kcam = kcam;
	psys->kcam_entity = kcam_psys;

	cam_device_put(kcam);
	//dev_info(&adev->dev, "success");

	return 0;

out_kcam_put:
	cam_device_put(kcam);
	dev_info(&adev->dev, "failure");
	return ret;
}

void ipu_kcam_exit(struct ipu_bus_device *adev)
{
	struct ipu_psys *psys;

	psys = ipu_bus_get_drvdata(adev);
	cam_entity_unregister(psys->kcam_entity);
}
