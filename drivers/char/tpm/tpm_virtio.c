// SPDX-License-Identifier: GPL-2.0
/*
 * Device driver for TPM over virtio.
 *
 * This driver employs a single virtio queue to handle both send and recv. TPM
 * commands are sent over virtio to the hypervisor during a TPM send operation
 * and responses are received over the same queue during a recv operation.
 *
 * The driver owns a single buffer that is the only buffer we ever place on the
 * virtio queue. Commands are copied from the caller's command buffer into the
 * driver's buffer before handing off to virtio, and responses are received
 * into the driver's buffer then copied into the caller's response buffer. This
 * allows us to be resilient to timeouts. When a send or recv operation times
 * out, the caller is free to destroy their buffer; we don't want the hypervisor
 * continuing to perform reads or writes against that destroyed buffer.
 *
 * This driver does not support concurrent send and recv operations. Mutual
 * exclusion is upheld by the tpm_mutex lock held in tpm-interface.c around the
 * calls to chip->ops->send and chip->ops->recv.
 *
 * Copyright 2019 Google Inc.
 */

#include <linux/virtio_config.h>

#include "tpm.h"

/*
 * Timeout duration when waiting on the hypervisor to complete its end of the
 * TPM operation. This timeout is relatively high because certain TPM operations
 * can take dozens of seconds.
 */
#define TPM_VIRTIO_TIMEOUT (60 * HZ)

struct vtpm_device {
	/*
	 * Data structure for integration with the common code of the TPM driver
	 * in tpm-chip.c.
	 */
	struct tpm_chip *chip;

	/*
	 * Virtio queue for sending TPM commands out of the VM and receiving TPM
	 * responses back from the hypervisor.
	 */
	struct virtqueue *vq;

	/*
	 * Completion that is notified when a virtio operation has been
	 * fulfilled by the hypervisor and thus ownership of the virtqueue
	 * buffer has been relinquished by the hypervisor back to the driver.
	 *
	 * May only be reinited and completed by the current owner of the
	 * virtqueue buffer: reinited by driver while driver holds ownership of
	 * the virtqueue buffer and completed by virtio callback while
	 * hypervisor holds ownership of the virtqueue buffer (and is giving it
	 * up). Thus there is never a race condition between complete and
	 * reinit.
	 *
	 * May only be awaited and reinited by driver, never virtio callback.
	 * The driver functions never execute concurrently so there is never a
	 * race condition between await and reinit.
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

static int vtpm_op_send(struct tpm_chip *chip, u8 *caller_buf, size_t count)
{
	int ret;
	struct scatterlist sg;
	struct vtpm_device *dev = dev_get_drvdata(&chip->dev);
	u8 *virtqueue_buf = dev->virtqueue_buffer;

	dev_dbg(&chip->dev, "vtpm_op_send %zu bytes\n", count);

	if (count > TPM_BUFSIZE) {
		dev_err(&chip->dev, "command buffer is unacceptably long\n");
		return -EINVAL;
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
	ret = wait_for_completion_killable_timeout(
		&dev->driver_has_buffer, TPM_VIRTIO_TIMEOUT);
	if (ret == 0) {
		dev_warn(&chip->dev, "timed out waiting to begin send\n");
		return -ETIMEDOUT;
	}
	if (ret == -ERESTARTSYS) {
		dev_warn(&chip->dev, "interrupted waiting to begin send\n");
		return ret;
	}
	if (ret < 0) {
		dev_warn(&chip->dev, "failed while waiting to begin send\n");
		return ret;
	}

	/*
	 * Reset completion; driver now owns the virtqueue buffer. Driver will
	 * fill it with the command to send, then place it on the virtio queue
	 * to give ownership to the hypervisor.
	 */
	reinit_completion(&dev->driver_has_buffer);

	memcpy(virtqueue_buf, caller_buf, count);

	/*
	 * Register virtqueue buffer as outgoing virtio data. Outgoing data is
	 * written by virtual machine and read by hypervisor. This step moves
	 * ownership of the virtqueue buffer from driver to hypervisor.
	 */
	sg_init_one(&sg, virtqueue_buf, count);
	ret = virtqueue_add_outbuf(dev->vq, &sg, 1, virtqueue_buf, GFP_KERNEL);
	if (ret) {
		dev_err(&chip->dev, "failed virtqueue_add_outbuf\n");

		/* Failed to send ownership, so driver still owns buffer. */
		complete_all(&dev->driver_has_buffer);

		return ret;
	}

	/* Kick the other end of the virtqueue after having added a buffer. */
	virtqueue_kick(dev->vq);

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

static int vtpm_op_recv(struct tpm_chip *chip, u8 *caller_buf, size_t count)
{
	int ret;
	struct scatterlist sg;
	struct vtpm_device *dev = dev_get_drvdata(&chip->dev);
	u8 *virtqueue_buf = dev->virtqueue_buffer;

	dev_dbg(&chip->dev, "vtpm_op_recv\n");

	/* Limit to maximum legal TPM response size. */
	count = min(count, (size_t) TPM_BUFSIZE);

	/*
	 * Wait until the virtqueue buffer is owned by the driver.
	 *
	 * This may block if the hypervisor is still reading from the buffer
	 * that was recently sent.
	 */
	ret = wait_for_completion_killable_timeout(
		&dev->driver_has_buffer, TPM_VIRTIO_TIMEOUT);
	if (ret == 0) {
		dev_warn(&chip->dev, "timed out waiting to begin recv\n");
		return -ETIMEDOUT;
	}
	if (ret == -ERESTARTSYS) {
		dev_warn(&chip->dev, "interrupted waiting to begin recv\n");
		return ret;
	}
	if (ret < 0) {
		dev_warn(&chip->dev, "failed while waiting to begin recv\n");
		return ret;
	}

	/*
	 * Reset completion; driver now owns the virtqueue buffer. Immediately
	 * send ownership back to the hypervisor as an input buffer.
	 */
	reinit_completion(&dev->driver_has_buffer);

	/*
	 * Register virtqueue buffer for incoming virtio data. Incoming data is
	 * written by the hypervisor and read by the virtual machine. This step
	 * moves ownership of the virtqueue buffer from driver to hypervisor.
	 */
	sg_init_one(&sg, virtqueue_buf, count);
	ret = virtqueue_add_inbuf(dev->vq, &sg, 1, virtqueue_buf, GFP_KERNEL);
	if (ret) {
		dev_err(&chip->dev, "failed virtqueue_add_inbuf\n");

		/* Failed to send ownership, so driver still owns buffer. */
		complete_all(&dev->driver_has_buffer);

		return ret;
	}

	/* Kick the other end of the virtqueue after having added a buffer. */
	virtqueue_kick(dev->vq);

	/*
	 * Wait for the virtqueue buffer to come back filled by the hypervisor.
	 *
	 * This blocks while the TPM operation is begin performed.
	 */
	ret = wait_for_completion_killable_timeout(
		&dev->driver_has_buffer, TPM_VIRTIO_TIMEOUT);
	if (ret == 0) {
		dev_warn(&chip->dev, "timed out waiting for TPM response\n");
		return -ETIMEDOUT;
	}
	if (ret == -ERESTARTSYS) {
		dev_warn(&chip->dev, "interrupted waiting for TPM response\n");
		return ret;
	}
	if (ret < 0) {
		dev_warn(&chip->dev, "failed while waiting for TPM response\n");
		return ret;
	}

	dev_dbg(&chip->dev, "received %u bytes\n", dev->bytes_readable);

	BUG_ON(dev->bytes_readable > count);

	/* Copy response over to the caller. */
	memcpy(caller_buf, virtqueue_buf, dev->bytes_readable);

	return dev->bytes_readable;
}

static void vtpm_op_cancel(struct tpm_chip *chip)
{
	dev_dbg(&chip->dev, "vtpm_op_cancel\n");

	dev_warn(&chip->dev, "vtpm_op_cancel not supported\n");
}

static u8 vtpm_op_status(struct tpm_chip *chip)
{
	dev_dbg(&chip->dev, "vtpm_op_status\n");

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
	struct vtpm_device *dev = vq->vdev->priv;

	buf = virtqueue_get_buf(vq, &dev->bytes_readable);
	if (!buf) {
		/*
		 * We can get spurious callbacks, e.g. shared IRQs + virtio_pci.
		 */
		return;
	}

	/* There is only one buffer we ever give to the hypervisor. */
	BUG_ON(buf != dev->virtqueue_buffer);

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
	/* No cleanup needed for dev->vq. */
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
