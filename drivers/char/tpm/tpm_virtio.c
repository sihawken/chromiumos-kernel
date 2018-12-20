// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright 2019 Google Inc.
 *
 * Author: David Tolnay <dtolnay@gmail.com>
 *
 * ---
 *
 * Device driver for TPM over virtio.
 *
 * This driver employs a single virtio queue to handle both send and recv. TPM
 * commands are sent over virtio to the hypervisor during a TPM send operation
 * and responses are received over the same queue during a recv operation.
 *
 * The driver contains a single buffer that is the only buffer we ever place on
 * the virtio queue. Commands are copied from the caller's command buffer into
 * the driver's buffer before handing off to virtio, and responses are received
 * into the driver's buffer then copied into the caller's response buffer. This
 * allows us to be resilient to timeouts. When a send or recv operation times
 * out, the caller is free to destroy their buffer; we don't want the hypervisor
 * continuing to perform reads or writes against that destroyed buffer.
 *
 * This driver does not support concurrent send and recv operations. Mutual
 * exclusion is upheld by the tpm_mutex lock held in tpm-interface.c around the
 * calls to chip->ops->send and chip->ops->recv.
 *
 * The intended hypervisor-side implementation is as follows.
 *
 *     while true:
 *         await next virtio buffer.
 *         if buffer is guest-to-host:
 *             either:
 *                 copy out of the buffer.
 *                 place buffer on virtio used queue.
 *                 kick off asynchronous TPM work against the copy of buffer.
 *             or:
 *                 synchronously perform TPM work against the buffer.
 *                 place buffer on virtio used queue.
 *         else buffer must be host-to-guest:
 *             if TPM work is asynchronous, wait for it.
 *             write TPM response into the buffer.
 *             place buffer on virtio used queue.
 */

#include <linux/virtio_config.h>

#include "tpm.h"

/*
 * Timeout duration when waiting on the hypervisor to complete its end of the
 * TPM operation. This timeout is relatively high because certain TPM operations
 * can take dozens of seconds.
 */
#define TPM_VIRTIO_TIMEOUT (120 * HZ)

enum vtpm_state {
	/* Driver and hypervisor seem to be working as intended. */
	VTPM_STATE_OK,

	/*
	 * During the most recent TPM operation, a virtqueue_kick failed or a
	 * wait timed out.
	 *
	 * The next send or recv operation will attempt a kick upon seeing this
	 * status. That should clear up the queue in the case that the
	 * hypervisor became temporarily nonresponsive, such as by resource
	 * exhaustion on the host. The extra kick enables recovery from kicks
	 * going unnoticed by the hypervisor as well as recovery from virtio
	 * callbacks going unnoticed by the guest kernel.
	 */
	VTPM_STATE_NEEDS_KICK,

	/*
	 * Driver detected hypervisor bug which we will not attempt to recover.
	 *
	 * This is for blatant violations of our TPM-over-virtio protocol by the
	 * hypervisor. After entering this state, all subsequent send and recv
	 * operations will return -EPROTO without engaging with the hypervisor.
	 *
	 * The driver module may be reloaded to clear the state but it's
	 * unlikely to help because the hypervisor is buggy. Check the driver
	 * log for a crit-level message.
	 */
	VTPM_STATE_IRRECOVERABLE,
};

struct vtpm_device {
	/*
	 * Data structure for integration with the common code of the TPM driver
	 * in tpm-chip.c.
	 */
	struct tpm_chip *chip;

	/*
	 * Virtio queue for sending TPM commands out of the VM and receiving TPM
	 * responses back from the hypervisor.
	 *
	 * Must hold vq_lock when operating on vq because send/recv may run in
	 * parallel with the virtio callback.
	 */
	struct virtqueue *vq;

	/*
	 * Possible device states are defined by the VTPM_STATE_* values above.
	 *
	 * Must hold vq_lock when reading or writing this state because send/recv
	 * may run in parallel with the virtio callback.
	 */
	enum vtpm_state vq_state;

	/*
	 * Lock that guards those operations on vq that are documented as
	 * "Caller must ensure we don't call this with other virtqueue
	 * operations at the same time." Operations on vq, as well as reads and
	 * writes of vq_state, may only be performed while holding this lock.
	 *
	 * Under ordinary operation this lock is never contended, since only the
	 * current owner of the virtqueue buffer touches the vq and the state.
	 * Absent of failures, the virtqueue buffer has a clear single owner at
	 * a time.
	 *
	 * The lock is required in order to soundly support retries and
	 * recovery, which expose the possibility of racy behavior between the
	 * virtio callback and send/recv.
	 *
	 * This lock should be held for only brief nonblocking operations like a
	 * virtqueue_kick or virtqueue_get_buf. It is not the intention that
	 * code would wait any significant amount of time for this lock to
	 * become available. Nontrivial waits in this driver are coordinated
	 * through the driver_has_buffer completion object instead.
	 *
	 * Implemented as a spinlock rather than a mutex because it needs to be
	 * called from our virtio callback which is not allowed to sleep.
	 */
	spinlock_t vq_lock;

	/*
	 * Completion that is notified when a virtio operation has been
	 * fulfilled by the hypervisor and thus ownership of the virtqueue
	 * buffer has been relinquished by the hypervisor back to the driver.
	 *
	 * May only be awaited and reinited by driver, never virtio callback.
	 * The driver functions never execute in parallel so there is never a
	 * race condition between await and reinit.
	 *
	 * May only be reinited and completed by the current owner of the
	 * virtqueue buffer: reinited by driver while driver holds ownership of
	 * the virtqueue buffer and completed by virtio callback while
	 * hypervisor holds ownership of the virtqueue buffer (and is giving it
	 * up). Thus there is never a race condition between complete and
	 * reinit.
	 */
	struct completion driver_has_buffer;

	/* Length available to read from the virtqueue buffer. */
	unsigned int bytes_readable;

	/*
	 * Buffer in which all virtio transfers take place. Buffer size is the
	 * maximum legal TPM command or response message size.
	 */
	u8 virtqueue_buffer[TPM_BUFSIZE];
};

/*
 * Perform kick if the driver state indicates that a kick is needed.
 *
 * The vq_lock must not be held by the caller.
 *
 * Returns zero for success, otherwise negative error.
 */
static int vtpm_kick_if_needed(struct vtpm_device *dev)
{
	bool did_kick;
	struct tpm_chip *chip = dev->chip;

	/*
	 * Hold lock to atomically check vq_state and perform kick.
	 */
	spin_lock(&dev->vq_lock);

	switch (dev->vq_state) {
	case VTPM_STATE_OK:
		break;

	case VTPM_STATE_NEEDS_KICK:
		did_kick = virtqueue_kick(dev->vq);
		if (!did_kick) {
			spin_unlock(&dev->vq_lock);
			return -EBUSY;
		}
		dev->vq_state = VTPM_STATE_OK;
		break;

	case VTPM_STATE_IRRECOVERABLE:
		spin_unlock(&dev->vq_lock);
		dev_err(&chip->dev,
				"device is irrecoverable from hypervisor bug"
				"\n");
		return -EPROTO;
	}

	/* Done with vq_state and kick. */
	spin_unlock(&dev->vq_lock);

	return 0;
}

/*
 * Wait for the dev->driver_has_buffer completion.
 *
 * The vq_lock must not be held by the caller. The why-string should begin with
 * "waiting to..." or "waiting for..." with no trailing newline. It will appear
 * in log output.
 *
 * Returns zero for success, otherwise negative error.
 */
static int vtpm_wait_for_buffer(struct vtpm_device *dev, const char *why)
{
	int ret;
	struct tpm_chip *chip = dev->chip;

	ret = wait_for_completion_killable_timeout(
			&dev->driver_has_buffer, TPM_VIRTIO_TIMEOUT);
	if (ret > 0) {
		/*
		 * Positive ret is jiffies remaining until timeout when the
		 * completion occurred, which means successful completion.
		 */
		return 0;
	}

	spin_lock(&dev->vq_lock);
	if (dev->vq_state != VTPM_STATE_IRRECOVERABLE) {
		dev->vq_state = VTPM_STATE_NEEDS_KICK;
	}
	spin_unlock(&dev->vq_lock);

	if (ret == -ERESTARTSYS) {
		dev_dbg(&chip->dev, "interrupted %s\n", why);
	} else if (ret == 0) {
		dev_warn(&chip->dev, "timed out %s\n", why);
		ret = -ETIMEDOUT;
	} else {
		dev_warn(&chip->dev, "failed while %s: error %d\n", why, -ret);
	}

	return ret;
}

static int vtpm_op_send(struct tpm_chip *chip, u8 *caller_buf, size_t len)
{
	int ret;
	bool did_kick;
	struct scatterlist sg;
	struct vtpm_device *dev = dev_get_drvdata(&chip->dev);
	u8 *virtqueue_buf = dev->virtqueue_buffer;

	dev_dbg(&chip->dev, "vtpm_op_send %zu bytes\n", len);

	if (len > TPM_BUFSIZE) {
		dev_err(&chip->dev,
				"command is too long: %zu > %zu\n",
				len, (size_t) TPM_BUFSIZE);
		return -EINVAL;
	}

	/* Recover from temporarily nonresponsive hypervisor. */
	ret = vtpm_kick_if_needed(dev);
	if (ret) {
		return ret;
	}

	/*
	 * Wait until hypervisor relinquishes ownership of the virtqueue buffer.
	 *
	 * This may block if the previous recv operation timed out in the guest
	 * kernel but is still being processed by the hypervisor. Also may block
	 * if send operations are performed back-to-back, such as if something
	 * in the caller failed in between a send and recv.
	 *
	 * During normal operation absent of any errors or timeouts, this does
	 * not block.
	 */
	ret = vtpm_wait_for_buffer(dev, "waiting to begin send");
	if (ret) {
		return ret;
	}

	/* Driver owns virtqueue buffer and may now write into it. */
	memcpy(virtqueue_buf, caller_buf, len);

	/*
	 * Hold lock to place virtqueue buffer on queue.
	 *
	 * The following vq operations may race with a spurious call of our
	 * virtio callback, which is the only reason a lock is needed here.
	 */
	spin_lock(&dev->vq_lock);

	/*
	 * Register virtqueue buffer as outgoing virtio data. Outgoing data is
	 * written by the virtual machine and read by the hypervisor. This step
	 * moves ownership of the virtqueue buffer from driver to hypervisor.
	 */
	sg_init_one(&sg, virtqueue_buf, len);
	ret = virtqueue_add_outbuf(dev->vq, &sg, 1, virtqueue_buf, GFP_KERNEL);
	if (ret) {
		spin_unlock(&dev->vq_lock);
		dev_err(&chip->dev, "failed virtqueue_add_outbuf\n");
		return ret;
	}

	/*
	 * As soon as buffer went on the out queue, driver no longer owns it.
	 * Ownership comes back to the driver only via the virtio callback.
	 */
	reinit_completion(&dev->driver_has_buffer);

	/* Kick the other end of the virtqueue after having added a buffer. */
	did_kick = virtqueue_kick(dev->vq);
	if (!did_kick) {
		dev->vq_state = VTPM_STATE_NEEDS_KICK;
	}

	/* Done placing buffer on queue and updating state. */
	spin_unlock(&dev->vq_lock);

	/*
	 * Hypervisor is now processing the TPM command asynchronously. It will
	 * read the command from the virtqueue buffer. When done reading from
	 * the buffer, it will send back the buffer over virtio and the driver's
	 * virtio callback will complete the driver_has_buffer completion to
	 * indicate that the driver once again owns the virtqueue buffer.
	 *
	 * It is important to have copied data out of the caller's buffer into
	 * the driver's virtqueue buffer because the caller is free to destroy
	 * their buffer when this call returns. We can't avoid copying by
	 * waiting here for the hypervisor to finish reading, because if that
	 * wait times out, we return and the caller may destroy their buffer
	 * while the hypervisor is continuing to read from it.
	 */
	return 0;
}

static int vtpm_op_recv(struct tpm_chip *chip, u8 *caller_buf, size_t len)
{
	int ret;
	bool did_kick;
	struct scatterlist sg;
	struct vtpm_device *dev = dev_get_drvdata(&chip->dev);
	u8 *virtqueue_buf = dev->virtqueue_buffer;

	dev_dbg(&chip->dev, "vtpm_op_recv\n");

	/* Recover from temporarily nonresponsive hypervisor. */
	ret = vtpm_kick_if_needed(dev);
	if (ret) {
		return ret;
	}

	/*
	 * Wait until the virtqueue buffer is owned by the driver.
	 *
	 * This will usually block while the hypervisor reads from the buffer
	 * that was recently sent.
	 */
	ret = vtpm_wait_for_buffer(dev, "waiting to begin recv");
	if (ret) {
		return ret;
	}

	/* Limit response buffer to maximum legal TPM response size. */
	len = min(len, (size_t) TPM_BUFSIZE);

	/*
	 * Hold lock to place virtqueue buffer on queue.
	 *
	 * The following vq operations may race with a spurious call of our
	 * virtio callback, which is the only reason a lock is needed here.
	 */
	spin_lock(&dev->vq_lock);

	/*
	 * Register virtqueue buffer for incoming virtio data. Incoming data is
	 * written by the hypervisor and read by the virtual machine. This step
	 * moves ownership of the virtqueue buffer from driver to hypervisor.
	 */
	sg_init_one(&sg, virtqueue_buf, len);
	ret = virtqueue_add_inbuf(dev->vq, &sg, 1, virtqueue_buf, GFP_KERNEL);
	if (ret) {
		spin_unlock(&dev->vq_lock);
		dev_err(&chip->dev, "failed virtqueue_add_inbuf\n");
		return ret;
	}

	/* Reset completion; driver now owns the virtqueue buffer. */
	reinit_completion(&dev->driver_has_buffer);

	/* Kick the other end of the virtqueue after having added a buffer. */
	did_kick = virtqueue_kick(dev->vq);
	if (!did_kick) {
		dev->vq_state = VTPM_STATE_NEEDS_KICK;
		spin_unlock(&dev->vq_lock);
		return -EBUSY;
	}

	/* Done placing buffer on queue. */
	spin_unlock(&dev->vq_lock);

	/*
	 * Wait for the virtqueue buffer to come back filled by the hypervisor.
	 *
	 * This blocks while the TPM operation is begin performed.
	 */
	ret = vtpm_wait_for_buffer(dev, "waiting for TPM response");
	if (ret) {
		return ret;
	}

	dev_dbg(&chip->dev, "received %u bytes\n", dev->bytes_readable);

	if (dev->bytes_readable > len) {
		dev_crit(&chip->dev,
				"hypervisor bug: TPM response is bigger than buffer:"
				" %u > %zu\n",
				dev->bytes_readable, len);
		spin_lock(&dev->vq_lock);
		dev->vq_state = VTPM_STATE_IRRECOVERABLE;
		spin_unlock(&dev->vq_lock);
		return -EPROTO;
	}

	/* Copy response over to the caller. */
	memcpy(caller_buf, virtqueue_buf, dev->bytes_readable);

	return dev->bytes_readable;
}

static void vtpm_op_cancel(struct tpm_chip *chip)
{
	/*
	 * Cancel is not called in this driver's use of tpm-interface.c. It may
	 * be triggered through tpm-sysfs but that can be implemented as needed.
	 * Be aware that tpm-sysfs performs cancellation without holding the
	 * tpm_mutex that protects our send and recv operations, so a future
	 * implementation will need to consider thread safety of concurrent
	 * send/recv and cancel.
	 */
	dev_notice(&chip->dev, "cancellation is not implemented\n");
}

static u8 vtpm_op_status(struct tpm_chip *chip)
{
	/*
	 * Status is for TPM drivers that want tpm-interface.c to poll for
	 * completion before calling recv. Usually this is when the hardware
	 * needs to be polled i.e. there is no other way for recv to block on
	 * the TPM command completion.
	 *
	 * Polling goes until `(status & complete_mask) == complete_val`. This
	 * driver defines both complete_mask and complete_val as 0 and blocks on
	 * our own completion object in recv instead.
	 */
	return 0;
}

static const struct tpm_class_ops vtpm_ops = {
	.flags = TPM_OPS_AUTO_STARTUP,
	.send = vtpm_op_send,
	.recv = vtpm_op_recv,
	.cancel = vtpm_op_cancel,
	.status = vtpm_op_status,
	.req_complete_mask = 0,
	.req_complete_val = 0,
};

static void vtpm_virtio_complete(struct virtqueue *vq)
{
	void *buf;
	struct virtio_device *vdev = vq->vdev;
	struct vtpm_device *dev = vdev->priv;

	/* Hold lock to read vq and update vq_state. */
	spin_lock(&dev->vq_lock);

	buf = virtqueue_get_buf(vq, &dev->bytes_readable);
	if (!buf) {
		/*
		 * We can get spurious callbacks, e.g. shared IRQs + virtio_pci.
		 */
		spin_unlock(&dev->vq_lock);
		return;
	}

	/* There is only one buffer we ever give to the hypervisor. */
	if (buf != dev->virtqueue_buffer) {
		dev->vq_state = VTPM_STATE_IRRECOVERABLE;
		spin_unlock(&dev->vq_lock);
		dev_crit(&vdev->dev,
				"hypervisor bug: unrecognized buffer on used queue"
				"\n");
		return;
	}

	spin_unlock(&dev->vq_lock);

	complete_all(&dev->driver_has_buffer);
}

static int vtpm_probe(struct virtio_device *vdev)
{
	int err;
	struct vtpm_device *dev;
	struct virtqueue *vq;
	struct tpm_chip *chip;

	dev_dbg(&vdev->dev, "vtpm_probe\n");

	dev = kzalloc(sizeof(struct vtpm_device), GFP_KERNEL);
	if (!dev) {
		err = -ENOMEM;
		dev_err(&vdev->dev, "failed kzalloc\n");
		goto err_dev_alloc;
	}
	vdev->priv = dev;

	vq = virtio_find_single_vq(vdev, vtpm_virtio_complete, "vtpm");
	if (IS_ERR(vq)) {
		err = PTR_ERR(vq);
		dev_err(&vdev->dev, "failed virtio_find_single_vq\n");
		goto err_virtio_find;
	}
	dev->vq = vq;

	spin_lock_init(&dev->vq_lock);
	dev->vq_state = VTPM_STATE_OK;

	chip = tpm_chip_alloc(&vdev->dev, &vtpm_ops);
	if (IS_ERR(chip)) {
		err = PTR_ERR(chip);
		dev_err(&vdev->dev, "failed tpm_chip_alloc\n");
		goto err_chip_alloc;
	}
	dev_set_drvdata(&chip->dev, dev);
	chip->flags |= TPM_CHIP_FLAG_TPM2;
	dev->chip = chip;

	init_completion(&dev->driver_has_buffer);
	complete_all(&dev->driver_has_buffer);

	/*
	 * Required in order to enable vq use in probe function for auto
	 * startup.
	 */
	virtio_device_ready(vdev);

	err = tpm_chip_register(dev->chip);
	if (err) {
		dev_err(&vdev->dev, "failed tpm_chip_register\n");
		goto err_chip_register;
	}

	return 0;

err_chip_register:
	put_device(&dev->chip->dev);
err_chip_alloc:
	vdev->config->del_vqs(vdev);
err_virtio_find:
	kfree(dev);
err_dev_alloc:
	return err;
}

static void vtpm_remove(struct virtio_device *vdev)
{
	struct vtpm_device *dev = vdev->priv;

	/* Undo tpm_chip_register. */
	tpm_chip_unregister(dev->chip);

	/* Undo tpm_chip_alloc. */
	put_device(&dev->chip->dev);

	vdev->config->reset(vdev);
	vdev->config->del_vqs(vdev);

	kfree(dev);
}

#define VIRTIO_ID_TPM 31

static struct virtio_device_id id_table[] = {
	{
		.device = VIRTIO_ID_TPM,
		.vendor = VIRTIO_DEV_ANY_ID,
	},
	{},
};

static struct virtio_driver vtpm_driver = {
	.driver.name = KBUILD_MODNAME,
	.driver.owner = THIS_MODULE,
	.id_table = id_table,
	.probe = vtpm_probe,
	.remove = vtpm_remove,
};

module_virtio_driver(vtpm_driver);

MODULE_AUTHOR("David Tolnay (dtolnay@gmail.com)");
MODULE_DESCRIPTION("Virtio vTPM Driver");
MODULE_VERSION("1.0");
MODULE_LICENSE("GPL");
