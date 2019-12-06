// SPDX-License-Identifier: GPL-2.0-only
/*
 *  Dummy Virtio GPU Driver
 *  Copyright (C) 2020 Google, Inc.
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
 */

#include <linux/module.h>
#include <linux/virtio.h>
#include <linux/virtio_ids.h>
#include <linux/virtio_config.h>
#include <linux/virtio_ring.h>
#include <linux/virtio_gpu.h>

#include "virtgpu_drv.h"

static int virtgpu_dummy_width = 1024;
static int virtgpu_dummy_height = 768;

MODULE_LICENSE("GPL and additional rights");
MODULE_PARM_DESC(width, "Dummy VGA width");
module_param_named(width, virtgpu_dummy_width, int, 0400);
MODULE_PARM_DESC(height, "Dummy VGA height");
module_param_named(height, virtgpu_dummy_height, int, 0400);

static int dummy_uevent(struct device *dev, struct kobj_uevent_env *env)
{
	return add_uevent_var(env, "PCI_SLOT_NAME=0000:00:00.0");
}

#define dummy_config_attr(field)				   \
static ssize_t								   \
field##_show(struct device *dev, struct device_attribute *attr, char *buf) \
{									    \
	return sprintf(buf, "0x0000\n");                                \
}									\
static DEVICE_ATTR_RO(field)

dummy_config_attr(vendor);
dummy_config_attr(device);
dummy_config_attr(subsystem_vendor);
dummy_config_attr(subsystem_device);

static struct attribute *dummy_dev_attrs[] = {
	&dev_attr_vendor.attr,
	&dev_attr_device.attr,
	&dev_attr_subsystem_vendor.attr,
	&dev_attr_subsystem_device.attr,
	NULL,
};

static const struct attribute_group dummy_dev_group = {
	.attrs = dummy_dev_attrs,
};

static struct bus_type dummy_bus = {
	.name = "",
	.uevent	= dummy_uevent,
};

static struct dummy_gpu {
	struct device *root;
	struct virtio_device vdev;
	unsigned char status;
} dummy;

static u64 dummy_get_features(struct virtio_device *vdev)
{
	return 1ULL << VIRTIO_F_VERSION_1;
}

static int dummy_finalize_features(struct virtio_device *vdev)
{
	return 0;
}

static void dummy_get(struct virtio_device *vdev, unsigned int offset,
		      void *buf, unsigned int len)
{
	static struct virtio_gpu_config config = {
		.num_scanouts = 1,
	};
	if (WARN_ON(offset + len > sizeof(config)))
		return;
	memcpy(buf, (char *)&config + offset, len);
}

static u8 dummy_get_status(struct virtio_device *vdev)
{
	struct dummy_gpu *gpu = container_of(vdev, struct dummy_gpu, vdev);

	return gpu->status;
}

static void dummy_set_status(struct virtio_device *vdev, u8 status)
{
	struct dummy_gpu *gpu = container_of(vdev, struct dummy_gpu, vdev);

	if (WARN_ON(!status))
		return;
	gpu->status = status;
}

void process_cmd(struct vring_desc *desc, int idx)
{
	// FIXME, use chain to get resp buffer addr
	char *buf = __va(desc[idx].addr);
	struct virtio_gpu_vbuffer *vbuf =
	    (struct virtio_gpu_vbuffer *)(buf - sizeof(*vbuf));
	struct virtio_gpu_ctrl_hdr *cmd_p = (struct virtio_gpu_ctrl_hdr *)buf;
	struct virtio_gpu_resp_display_info *resp;

	if (WARN_ON(vbuf->buf != buf))
		return;
	resp = (struct virtio_gpu_resp_display_info *)vbuf->resp_buf;
	if (WARN_ON(vbuf->resp_size < sizeof(resp->hdr)))
		return;
	if (cmd_p->flags | cpu_to_le32(VIRTIO_GPU_FLAG_FENCE)) {
		resp->hdr.flags |= cpu_to_le32(VIRTIO_GPU_FLAG_FENCE);
		resp->hdr.fence_id = cmd_p->fence_id;
	}
	if (cmd_p->type != cpu_to_le32(VIRTIO_GPU_CMD_GET_DISPLAY_INFO))
		return;
	if (WARN_ON(vbuf->resp_size != sizeof(*resp)))
		return;
	resp->pmodes[0].r.width = virtgpu_dummy_width;
	resp->pmodes[0].r.height = virtgpu_dummy_height;
	resp->pmodes[0].enabled = 1;
}

static bool dummy_notify(struct virtqueue *vq)
{
	struct vring *r = (struct vring *)(vq + 1);
	int used, avail;
	// FIXME, handle multiple avail and also fix for big endian.
	used = r->used->idx & (r->num - 1);
	avail = (r->avail->idx - 1) & (r->num - 1);
	r->used->ring[used].id = r->avail->ring[avail];
	r->used->idx++;
	if (!strcmp(vq->name, "control"))
		process_cmd(r->desc, r->avail->ring[avail]);
	vq->callback(vq);
	return true;
}

static int dummy_find_vqs(struct virtio_device *vdev, unsigned int nvqs,
			  struct virtqueue *vqs[],
			  vq_callback_t *callbacks[],
			  const char *const names[],
			  const bool *ctx, struct irq_affinity *desc)
{
	int i, j;

	for (i = 0; i < nvqs; ++i) {
		vqs[i] = vring_create_virtqueue(i, 256, SMP_CACHE_BYTES, vdev,
						true, false, false,
						dummy_notify, callbacks[i],
						names[i]);
		if (!vqs[i])
			goto err;
	}
	return 0;
err:
	for (j = 0; j < i; ++j) {
		vring_del_virtqueue(vqs[j]);
		vqs[j] = NULL;
	}
	return -ENOMEM;
}

static void dummy_reset(struct virtio_device *vdev)
{
}

static const struct virtio_config_ops dummy_vq_ops = {
	.get_features = dummy_get_features,
	.finalize_features = dummy_finalize_features,
	.get = dummy_get,
	.get_status = dummy_get_status,
	.set_status = dummy_set_status,
	.reset = dummy_reset,
	.find_vqs = dummy_find_vqs,
};

static int __init virtio_gpu_dummy_init(void)
{
	int ret;
	struct device *root = root_device_register("dummy");

	if (PTR_ERR_OR_ZERO(root))
		return PTR_ERR(root);
        /* Make libdrm happy to work around some checks for sysfs files. */
        ret = device_add_group(root, &dummy_dev_group);
        if (ret) {
		pr_err("Failed to add attrs");
		root_device_unregister(root);
		return ret;
        }
	root->bus = &dummy_bus;
	dummy.vdev.dev.parent = root;
	dummy.vdev.id.device = VIRTIO_ID_GPU;
	dummy.vdev.config = &dummy_vq_ops;
	ret = register_virtio_device(&dummy.vdev);
	if (ret) {
		pr_err("Failed to register virtio device %d", ret);
		device_remove_group(root, &dummy_dev_group);
		root_device_unregister(root);
		return ret;
	}
	dummy.root = root;
	return 0;
}

static void virtio_gpu_dummy_exit(void)
{
	if (!dummy.root)
		return;
	unregister_virtio_device(&dummy.vdev);
	device_remove_group(dummy.root, &dummy_dev_group);
	root_device_unregister(dummy.root);
}

module_init(virtio_gpu_dummy_init);
module_exit(virtio_gpu_dummy_exit);
