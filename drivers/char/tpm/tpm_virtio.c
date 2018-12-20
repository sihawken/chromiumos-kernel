/*
 * Device driver for TPM over Virtio as implemented by crosvm.
 */

#include <linux/err.h>
#include <linux/scatterlist.h>
#include <linux/virtio.h>
#include <linux/module.h>
#include <linux/types.h>
#include <linux/spinlock.h>
#include <linux/uaccess.h>
#include <linux/wait.h>
#include <linux/miscdevice.h>
#include <linux/file.h>
#include <linux/anon_inodes.h>
#include <linux/poll.h>
#include <linux/compat.h>
#include <linux/virtio_ids.h>
#include <linux/virtio_config.h>

#include "tpm.h"

struct virttpm_dev {
	struct tpm_chip *chip;

	struct virtqueue *vq;

	u32 flags;                   /* public API flags */

	wait_queue_head_t wq;

	struct mutex buf_lock;       /* protect buffer and flags */

	long state;                  /* internal state */
#define STATE_REGISTERED_FLAG	 BIT(0)

	size_t req_len;              /* length of queued TPM request */
	size_t resp_len;             /* length of queued TPM response */
	u8 buffer[TPM_BUFSIZE];      /* request/response buffer */

	struct work_struct work;     /* task that retrieves TPM timeouts */
};

static int virttpm_op_recv(struct tpm_chip *chip, u8 *buf, size_t count)
{
	struct virttpm_dev *dev = dev_get_drvdata(&chip->dev);

	pr_err("================ VIRTIO TPM virttpm_op_recv\n");

	return -ENOSYS;
}

static int virttpm_op_send(struct tpm_chip *chip, u8 *buf, size_t count)
{
	struct virttpm_dev *dev = dev_get_drvdata(&chip->dev);

	pr_err("================ VIRTIO TPM virttpm_op_send\n");

	return -ENOSYS;
}

static void virttpm_op_cancel(struct tpm_chip *chip)
{
	pr_err("================ VIRTIO TPM virttpm_op_cancel\n");

	/* not supported */
}

static u8 virttpm_op_status(struct tpm_chip *chip)
{
	pr_err("================ VIRTIO TPM virttpm_op_status\n");

	return 0;
}

static const struct tpm_class_ops virttpm_tpm_ops = {
	.recv = virttpm_op_recv,
	.send = virttpm_op_send,
	.cancel = virttpm_op_cancel,
	.status = virttpm_op_status,
	.req_complete_mask = 0,
	.req_complete_val = 0,
};

static void virttpm_recv_done(struct virtqueue *vq)
{
}

static int virttpm_probe(struct virtio_device *vdev)
{
	int err;
	struct virttpm_dev *dev;
	struct virtqueue *vq;
	struct tpm_chip *chip;

	pr_err("================ VIRTIO TPM virttpm_probe\n");

	dev = kzalloc(sizeof(struct virttpm_dev), GFP_KERNEL);
	if (!dev) {
		err = -ENOMEM;
		pr_err("failed kzalloc\n");
		goto err_dev_alloc;
	}
	vdev->priv = dev;

	init_waitqueue_head(&dev->wq);

	vq = virtio_find_single_vq(vdev, virttpm_recv_done, "input");
	if (IS_ERR(vq)) {
		err = PTR_ERR(vq);
		pr_err("failed virtio_find_single_vq\n");
		goto err_virtio_find;
	}
	dev->vq = vq;

	chip = tpm_chip_alloc(NULL, &virttpm_tpm_ops);
	if (IS_ERR(chip)) {
		err = PTR_ERR(chip);
		pr_err("failed tpm_chip_alloc\n");
		goto err_chip_alloc;
	}
	dev_set_drvdata(&chip->dev, dev);
	chip->flags |= TPM_CHIP_FLAG_TPM2;
	dev->chip = chip;

	err = tpm_chip_register(dev->chip);
	if (err) {
		pr_err("failed tpm_chip_register\n");
		goto err_chip_register;
	}
	dev->state |= STATE_REGISTERED_FLAG;

	return 0;

err_chip_register:
	put_device(&dev->chip->dev);
err_chip_alloc:
	/* no cleanup needed for dev->vq */
err_virtio_find:
	kfree(dev);
err_dev_alloc:
	return err;
}

static void virttpm_remove(struct virtio_device *vdev)
{
	struct virttpm_dev *dev = vdev->priv;

	/* no more TPM responses -- wake up anyone waiting for them */
	wake_up_interruptible(&dev->wq);

	/* undo tpm_chip_register */
	if (dev->state & STATE_REGISTERED_FLAG) {
		tpm_chip_unregister(dev->chip);
	}

	/* undo tpm_chip_alloc */
	put_device(&dev->chip->dev);

	vdev->config->reset(vdev);
	vdev->config->del_vqs(vdev);

	kfree(dev);
}

#define VIRTIO_CROSVM_VENDOR_ID 0x1af4

static struct virtio_device_id id_table[] = {
	{
		.device = VIRTIO_ID_CRYPTO,
		.vendor = VIRTIO_CROSVM_VENDOR_ID,
	},
	{},
};

static struct virtio_driver virttpm_driver = {
	.driver.name = KBUILD_MODNAME,
	.driver.owner = THIS_MODULE,
	.id_table = id_table,
	.probe = virttpm_probe,
	.remove = virttpm_remove,
};

module_virtio_driver(virttpm_driver);

MODULE_AUTHOR("David Tolnay (dtolnay@gmail.com)");
MODULE_DESCRIPTION("Virtio vTPM Driver");
MODULE_VERSION("1.0");
MODULE_LICENSE("GPL");
