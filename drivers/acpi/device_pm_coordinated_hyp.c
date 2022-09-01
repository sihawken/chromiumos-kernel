// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2022 - Semihalf
 * Author: Grzegorz Jaszczyk <jaz@semihalf.com>
 */

#include <linux/acpi.h>
#include <linux/i2c.h>
#include <linux/manatee.h>
#include <linux/platform_device.h>
#include <linux/pm_domain.h>
#include <linux/slab.h>
#include <linux/spi/spi.h>
#include <linux/types.h>
#include <linux/vhost_pipe.h>
#include <linux/virtio_pipe.h>

#include <uapi/linux/virtio_pipe.h>

typedef int (*pm_callback_t)(struct device *);

static int acpi_pm_coord_register_dev(struct vhost_pipe_info *info)
{
	/*
	 * By default we allow coordinated PM on all devices which pm_domain is
	 * manatee_hyp_acpi_pm_domain or for which there is no driver on the
	 * host - no extra step is needed to register device.
	 */
	return 0;
}

static int acpi_pm_coord_resp(struct vhost_pipe_req *req, int errno, int vhost_err)
{
	VPIPE_STATUS_LOAD(req, (uint8_t)vhost_err);

	return errno;
}

static int acpi_pm_coord_handle_req_ops(struct device *dev, struct vhost_pipe_req *req)
{
	struct virtio_pipe_pm_op *req_pm = (struct virtio_pipe_pm_op *)req->vq_req;
	pm_callback_t callback = NULL;
	const struct dev_pm_ops *ops;
	bool can_wakeup, may_wakeup;
	int ret = 0;

	if (req_pm->hdr.req_len < (sizeof(*req_pm) - VPIPE_HDR_SZ -
	    sizeof(struct virtio_pipe_resp_status)))
		return -EINVAL;

	can_wakeup = !!(req_pm->flags & VIRTIO_PIPE_PM_FLAG_CAN_WAKEUP);
	may_wakeup = !!(req_pm->flags & VIRTIO_PIPE_PM_FLAG_MAY_WAKEUP);

	device_lock(dev);

	ops = &acpi_general_pm_domain.ops;

	if (can_wakeup) {
		if (!device_can_wakeup(dev))
			device_set_wakeup_capable(dev, true);
		if (may_wakeup && !device_may_wakeup(dev))
			device_wakeup_enable(dev);
		else if (!may_wakeup && device_may_wakeup(dev))
			device_wakeup_disable(dev);
	} else {
		if (device_may_wakeup(dev))
			device_wakeup_disable(dev);
		if (device_can_wakeup(dev))
			device_set_wakeup_capable(dev, false);
	}

	switch (req_pm->op) {
#ifdef CONFIG_SUSPEND
	case VIRTIO_PIPE_PM_OP_PREPARE:
		callback = ops->prepare;
		break;
	case VIRTIO_PIPE_PM_OP_SUSPEND:
		callback = ops->suspend;
		break;
	case VIRTIO_PIPE_PM_OP_SUSPEND_LATE:
		callback = ops->suspend_late;
		break;
	case VIRTIO_PIPE_PM_OP_SUSPEND_NOIRQ:
		callback = ops->suspend_noirq;
		break;
	case VIRTIO_PIPE_PM_OP_RESUME:
		callback = ops->resume;
		break;
	case VIRTIO_PIPE_PM_OP_RESUME_EARLY:
		callback = ops->resume_early;
		break;
	case VIRTIO_PIPE_PM_OP_RESUME_NOIRQ:
		callback = ops->resume_noirq;
		break;
#endif
	case VIRTIO_PIPE_PM_OP_RPM_SUSPEND:
		callback = ops->runtime_suspend;
		break;
	case VIRTIO_PIPE_PM_OP_RPM_RESUME:
		callback = ops->runtime_resume;
		break;
	case VIRTIO_PIPE_PM_OP_RPM_IDLE:
		/* Not implemented: in symmetry with acpi_general_pm_domain */
		break;
	default:
		/* Special case */
		if (VIRTIO_PIPE_PM_OP_COMPLETE && ops->complete) {
			ops->complete(dev);
			ret = 0;
			goto unlock;
		} else {
			ret = -EINVAL;
			dev_err(dev, "%s: unknown id %u\n", __func__, req_pm->op);
		}
	}

	if (callback)
		ret = callback(dev);

unlock:
	device_unlock(dev);

	return ret;
}

static inline int acpi_pm_domain_dummy_func(struct device *dev) { return 0; }
static inline void acpi_pm_domain_dummy_void_func(struct device *dev) {}
static struct dev_pm_domain manatee_hyp_acpi_pm_domain = {
	.ops = {
		.prepare = acpi_pm_domain_dummy_func,
		.complete = acpi_pm_domain_dummy_void_func,
		.suspend = acpi_pm_domain_dummy_func,
		.suspend_late = acpi_pm_domain_dummy_func,
		.resume = acpi_pm_domain_dummy_func,
		.resume_early = acpi_pm_domain_dummy_func,
		.suspend_noirq = acpi_pm_domain_dummy_func,
		.resume_noirq = acpi_pm_domain_dummy_func,
		.runtime_suspend = acpi_pm_domain_dummy_func,
		.runtime_resume = acpi_pm_domain_dummy_func,
		.runtime_idle = acpi_pm_domain_dummy_func,
	},
};

static int acpi_pm_coord_handle_req(struct vhost_pipe_req *req)
{
	struct virtio_vpipe_req_hdr *hdr = VPIPE_HDR(req->vq_req);
	struct acpi_device *adev;
	struct virtio_pipe_pm_coord_hdr *hdr_pm;
	struct device *dev = NULL;
	int ret = 0;

	if (hdr->req_len < sizeof(*hdr_pm))
		return acpi_pm_coord_resp(req, -EINVAL, VIRTIO_PIPE_S_INVAL);

	if (hdr->backend_type != VIRTIO_PIPE_ACPI_PM_COORDINATED) {
		pr_err("Unsupported backend type\n");
		return acpi_pm_coord_resp(req, -EINVAL, VIRTIO_PIPE_S_UNSUPP);
	}

#ifdef CONFIG_I2C
	dev = bus_find_device_by_name(&i2c_bus_type, NULL, hdr->dev_name);
#endif
#ifdef CONFIG_SPI_MASTER
	if (!dev)
		dev = bus_find_device_by_name(&spi_bus_type, NULL, hdr->dev_name);
#endif
	if (!dev)
		dev = bus_find_device_by_name(&platform_bus_type, NULL, hdr->dev_name);
	if (!dev) {
		pr_debug("%s: failed to find dev for %s, skipping\n", __func__,
			 hdr->dev_name);
		return acpi_pm_coord_resp(req, 0, VIRTIO_PIPE_S_NODEV);
	}

	/*
	 * Coordinated PM is only allowed for devices, which pm domain on host
	 * is hooked to new manatee_hyp_acpi_pm_domain or there is no driver at
	 * all (so the dev_pm_domain_attach->acpi_dev_pm_attach is not called
	 * and therefore device is not attached to any PM domain). In both cases
	 * it means that the PM operations for such device are skipped during
	 * regural host PM.
	 */
	if (dev->driver && dev->pm_domain != &manatee_hyp_acpi_pm_domain) {
		pr_debug("%s: coordinated PM not allowed for %s\n", __func__,
			 hdr->dev_name);
		return acpi_pm_coord_resp(req, 0, VIRTIO_PIPE_S_NODEV);
	}

	hdr_pm = (struct virtio_pipe_pm_coord_hdr *)(hdr + 1);

	adev = ACPI_COMPANION(dev);
	pr_debug("%s: device %s(%s) driver_name %s pm_domain %p\n", __func__,
		 dev_name(dev), hdr->dev_name, dev->driver ? dev->driver->name :
		 "none", dev->pm_domain);

	switch (hdr_pm->req_type) {
	case VIRTIO_PIPE_PM_COORDINATED_OPS:
		ret = acpi_pm_coord_handle_req_ops(dev, req);
		break;
	default:
		ret = -EINVAL;
		dev_err(dev, "Unknown request type %u for backend %u\n",
			hdr_pm->req_type, hdr->backend_type);
	}

	return acpi_pm_coord_resp(req, ret, ret ? VIRTIO_PIPE_S_IOERR : 0);
}

static void acpi_pm_coord_pm_detach(struct device *dev, bool power_off)
{
	dev_pm_domain_set(dev, NULL);
}

int acpi_pm_coord_probe_hyp(struct device *dev)
{
	if (!manatee_hyp_domain())
		return -ENXIO;

	dev_pm_domain_set(dev, &manatee_hyp_acpi_pm_domain);
	dev->pm_domain->detach = acpi_pm_coord_pm_detach;

	return 0;
}

static const struct vhost_pipe_device_ops pm_coord_ops = {
	.register_dev	= acpi_pm_coord_register_dev,
	.handle_req	= acpi_pm_coord_handle_req,
};

static int __init acpi_pm_coord_init(void)
{
	vhost_pipe_register_backend(VIRTIO_PIPE_ACPI_PM_COORDINATED, &pm_coord_ops);

	return 0;
}

subsys_initcall(acpi_pm_coord_init);
