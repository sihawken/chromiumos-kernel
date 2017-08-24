#include <linux/acpi.h>
#include <linux/compat.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/err.h>
#include <linux/errno.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/ioctl.h>
#include <linux/interrupt.h>
#include <linux/irqreturn.h>
#include <linux/list.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/slab.h>
#include <linux/wait.h>

#include <linux/spi/spi.h>
#include <media/videobuf2-vmalloc.h>
#include <media/v4l2-device.h>
#include <media/v4l2-ioctl.h>

#include "spi-st-touch.h"

#define DUMMY_BYTE		1
#define SPI_BUFFER_SIZE		(16384 + DUMMY_BYTE)

#define FIFO_DEPTH		32

#define TSC_RAM_SIZE		0x04000
#define TSC_FLASH_SIZE		0x20000
#define TSC_CX_SIZE		0x01000

#define HEAT_MAP_ADDR		0x5020
#define RAW_HEAT_MAP_ADDR	0x6000

#define FLASH_ADDR_SWITCH_CMD	0x00010000
#define FLASH_ADDR_CODE		0x00000000
#define FLASH_ADDR_CONFIG	0x0001E800

#define RAW_FRAME		0x00
#define RAW_FORCE		0x1A
#define RAW_SENSE		0x1C

#define MEMORY_CHUNK		(2 * 1024)

#define LATEST_FW_ID		0x0879
#define LATEST_CONFIG_ID	0x0b14


/** represents a st_touch device */
struct __attribute__((packed)) st_touch_data {
	struct spi_device	*spi;
	struct mutex		device_lock;
	u8			*tx_buffer;
	u8			*rx_buffer;
	struct st_touch_frame touch_frame;
	int new_frame_pending;
	wait_queue_head_t wait_queue;

	/** V4L2 Heatmap */
	u8			*encode_dv;
	unsigned int		report_dv_len;
	struct v4l2_device	v4l2_dev;
	struct video_device	v4l2_vdev;
	struct vb2_queue	v4l2_queue;
	struct mutex		v4l2_mutex;
	struct mutex		v4l2_data_mutex;
};

/**
 * Issue a SPI transaction.
 *
 * Transmits <tx_len> bytes from <tx_buf>, throwing away the corresponding
 * received data, then transmits <rx_len> dummy bytes, saving the received data
 * in <rx_buf>.
 */
static int spi_transaction(struct st_touch_data *st_touch_dev,
			   const void *tx_buf, size_t tx_len,
			   void *rx_buf, size_t rx_len)
{
	DECLARE_COMPLETION_ONSTACK(done);
	struct spi_transfer	t_tx = {
		.tx_buf = tx_buf,
		.len = tx_len,
		.speed_hz = 6000000,  // 6 MHz
	};
	struct spi_transfer	t_rx = {
		.rx_buf = rx_buf,
		.len = rx_len,
		.speed_hz = 6000000,  // 6 MHz
	};
	struct spi_message m;
	struct spi_device *spi;
	int status;

	spi_message_init(&m);
	spi_message_add_tail(&t_tx, &m);
	if (rx_len > 0) {
		spi_message_add_tail(&t_rx, &m);
	}

	mutex_lock(&st_touch_dev->device_lock);
	spi = st_touch_dev->spi;
	mutex_unlock(&st_touch_dev->device_lock);

	if (spi == NULL)
		return -ESHUTDOWN;
	status = spi_sync(spi, &m);
	return status;
}

#if 1
/**
 * Send a command to device, and read response back
 */
static int st_touch_command_response(
		struct st_touch_data *st_touch_dev,
		uint8_t cmd, uint16_t addr, void *rx_buf, int len)
{
	uint8_t tx_buf[3] = { cmd, addr >> 8, addr & 0xFF };

	return spi_transaction(
			st_touch_dev, tx_buf, 3, rx_buf, len);
}
#endif

#if 1
static int st_touch_start_scan(struct st_touch_data *st_touch_dev)
{
	uint8_t tx_buf[2] = {0x93, 0x00};
	return spi_transaction(st_touch_dev, tx_buf, 2, NULL, 0);
}
#endif

#if 0
static int st_touch_stop_scan(struct st_touch_data *st_touch_dev)
{
	uint8_t tx_buf[2] = {0x92, 0x00};
	return spi_transaction(st_touch_dev, tx_buf, 2, NULL, 0);
}
#endif

static int st_touch_send_ack(struct st_touch_data *st_touch_dev)
{
	uint8_t tx_buf[2] = {0xAC, 0x00};
	return spi_transaction(st_touch_dev, tx_buf, 2, NULL, 0);
}

#if 1
static int st_touch_read_frame(struct st_touch_data *st_touch_dev)
{
	printk("STIMIM: read_frame\n");
	return st_touch_command_response(
			st_touch_dev, 0xD0, HEAT_MAP_ADDR,
			&st_touch_dev->touch_frame,
			sizeof(struct st_touch_frame));
}
#endif

/** v4l2 functions */

static int st_touch_v4l2_vidioc_querycap(struct file *file, void *priv,
					 struct v4l2_capability *cap)
{
	struct st_touch_data *st_touch_dev = video_drvdata(file);

	strlcpy(cap->driver, "st-touch-v4l2", sizeof(cap->driver));
	strlcpy(cap->card, "ST Touchpad V4L2", sizeof(cap->card));
	snprintf(cap->bus_info, sizeof(cap->bus_info), "spi:%s",
		 dev_name(&st_touch_dev->spi->dev));
	cap->device_caps = V4L2_CAP_VIDEO_CAPTURE | V4L2_CAP_READWRITE |
		V4L2_CAP_STREAMING;
	cap->capabilities = cap->device_caps | V4L2_CAP_DEVICE_CAPS;
	return 0;
}

static int st_touch_v4l2_vidioc_enum_fmt(struct file *file, void *priv,
					 struct v4l2_fmtdesc *f)
{
	if (f->index != 0)
		return -EINVAL;
	f->pixelformat = V4L2_PIX_FMT_GREY;
	return 0;
}

static int st_touch_v4l2_vidioc_fmt(struct file *file, void *priv,
				    struct v4l2_format *f)
{
	// struct st_touch_data *st_touch_dev = video_drvdata(file);
	struct v4l2_pix_format format;

	format.pixelformat	= V4L2_PIX_FMT_Y16;
	format.width		= ST_TOUCH_ROWS;
	format.height		= ST_TOUCH_COLS;
	format.field		= V4L2_FIELD_NONE;
	format.colorspace	= V4L2_COLORSPACE_SRGB;
	format.bytesperline	= ST_TOUCH_ROWS * sizeof(u16);
	format.sizeimage	= ST_TOUCH_COLS * ST_TOUCH_ROWS * sizeof(u16);
	f->fmt.pix		= format;

	return 0;
}

static int st_touch_v4l2_vidioc_enum_input(struct file *file, void *priv,
					   struct v4l2_input *i)
{
	if (i->index != 0)
		return -EINVAL;

	i->type = V4L2_INPUT_TYPE_CAMERA;
	strlcpy(i->name, "ST Touchpad", sizeof(i->name));
	return 0;
}

static int st_touch_v4l2_vidioc_s_input(struct file *file, void *priv,
					unsigned int i)
{
	return (i == 0) ? 0 : -EINVAL;
}

static int st_touch_v4l2_vidioc_g_input(struct file *file, void *priv,
					unsigned int *i)
{
	*i = 0;
	return 0;
}

static int st_touch_v4l2_queue_setup(struct vb2_queue *q, const void *parg,
				     unsigned int *num_buffers,
				     unsigned int *num_planes,
				     unsigned int sizes[],
				     void* alloc_ctxs[])
{
	// struct st_touch_data *st_touch_dev = q->drv_priv;
	size_t size = ST_TOUCH_ROWS * ST_TOUCH_COLS * sizeof(u16);

	printk("STIMIM: queue_setup!, num_buffers=%d\n", *num_buffers);
	printk("STIMIM: queue_setup!, num_planes=%d\n", *num_planes);
	if (*num_planes) {
		printk("STIMIM: sizes[0] = %d\n", sizes[0]);
		return sizes[0] < size ? -EINVAL : 0;
	}
	*num_planes = 1;
	sizes[0] = size;
	return 0;
}

static void st_touch_v4l2_buffer_queue(struct vb2_buffer *vb)
{
	struct st_touch_data *st_touch_dev = vb2_get_drv_priv(vb->vb2_queue);
	u16 *ptr;
	// u64 start_time;
	int status;

	printk("STIMIM: buffer_queue\n");
	if (st_touch_dev == NULL) {
		vb2_buffer_done(vb, VB2_BUF_STATE_ERROR);
		return;
	}

	ptr = vb2_plane_vaddr(vb, 0);
	if (!ptr) {
		vb2_buffer_done(vb, VB2_BUF_STATE_ERROR);
		return;
	}

	memset(ptr, 0, ST_TOUCH_ROWS * ST_TOUCH_COLS * sizeof(u16));

	wait_event_interruptible(st_touch_dev->wait_queue,
				 st_touch_dev->new_frame_pending);

	status = st_touch_read_frame(st_touch_dev);
	printk("read_frame: %d\n", status);

	if (status) {
		dev_err(&st_touch_dev->spi->dev,
			"Failed to initialize spi device: %d\n",
			status);
	} else {
		/**
		 * image(r, c) = r * ST_TOUCH_COLS + c
		 */
		uint8_t *frame = st_touch_dev->touch_frame.frame;
		int index, r, c;
		mutex_lock(&st_touch_dev->v4l2_data_mutex);
		// write to the buffer
		for (c = 0; c < ST_TOUCH_COLS; ++ c) {
			for (r = 0; r < ST_TOUCH_ROWS; ++ r) {
				index = r * ST_TOUCH_COLS + c;
				ptr[index] = (frame[2 * index + 1] << 8) | (frame[2 * index]);
			}
		}
		mutex_unlock(&st_touch_dev->v4l2_data_mutex);
	}

	st_touch_dev->new_frame_pending = 0;
	status = st_touch_send_ack(st_touch_dev);

	vb2_set_plane_payload(vb, 0,
		ST_TOUCH_ROWS * ST_TOUCH_COLS * sizeof(u16));
	vb2_buffer_done(vb, VB2_BUF_STATE_DONE);
}

static void st_touch_remove_v4l2_device(void *data)
{
	struct st_touch_data *st_touch_dev = data;

	video_unregister_device(&st_touch_dev->v4l2_vdev);
	vb2_queue_release(&st_touch_dev->v4l2_queue);
	v4l2_device_unregister(&st_touch_dev->v4l2_dev);
}

static const struct vb2_ops st_touch_v4l2_queue_ops = {
	.queue_setup	= st_touch_v4l2_queue_setup,
	.buf_queue	= st_touch_v4l2_buffer_queue,
	.wait_prepare	= vb2_ops_wait_prepare,
	.wait_finish	= vb2_ops_wait_finish,
};

struct vb2_queue st_touch_v4l2_queue = {
	.type			= V4L2_BUF_TYPE_VIDEO_CAPTURE,
	.io_modes		= VB2_MMAP | VB2_READ,
	.buf_struct_size	= sizeof(struct vb2_buffer),
	.ops			= &st_touch_v4l2_queue_ops,
	.mem_ops		= &vb2_vmalloc_memops,
	.timestamp_flags	= V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC,
	.min_buffers_needed	= 1,
};

static const struct v4l2_file_operations st_touch_v4l2_video_fops = {
	.owner			= THIS_MODULE,
	.open			= v4l2_fh_open,
	.release		= vb2_fop_release,
	.unlocked_ioctl		= video_ioctl2,
	.read			= vb2_fop_read,
	.mmap			= vb2_fop_mmap,
	.poll			= vb2_fop_poll,
};

static const struct v4l2_ioctl_ops st_touch_v4l2_video_ioctl_ops = {
	.vidioc_querycap		= st_touch_v4l2_vidioc_querycap,
	.vidioc_enum_fmt_vid_cap	= st_touch_v4l2_vidioc_enum_fmt,
	.vidioc_try_fmt_vid_cap		= st_touch_v4l2_vidioc_fmt,
	.vidioc_s_fmt_vid_cap		= st_touch_v4l2_vidioc_fmt,
	.vidioc_g_fmt_vid_cap		= st_touch_v4l2_vidioc_fmt,
	.vidioc_enum_input		= st_touch_v4l2_vidioc_enum_input,
	.vidioc_g_input			= st_touch_v4l2_vidioc_g_input,
	.vidioc_s_input			= st_touch_v4l2_vidioc_s_input,
	.vidioc_reqbufs			= vb2_ioctl_reqbufs,
	.vidioc_create_bufs		= vb2_ioctl_create_bufs,
	.vidioc_querybuf		= vb2_ioctl_querybuf,
	.vidioc_qbuf			= vb2_ioctl_qbuf,
	.vidioc_dqbuf			= vb2_ioctl_dqbuf,
	.vidioc_expbuf			= vb2_ioctl_expbuf,
	.vidioc_streamon		= vb2_ioctl_streamon,
	.vidioc_streamoff		= vb2_ioctl_streamoff,
};

static const struct video_device st_touch_v4l2_video_device = {
	.name		= "ST Touchpad V4L2 Video Device",
	.fops		= &st_touch_v4l2_video_fops,
	.ioctl_ops	= &st_touch_v4l2_video_ioctl_ops,
	.release	= video_device_release_empty,
};

#ifdef CONFIG_OF
/** TODO(stimim): what should we write here? */
static const struct of_device_id st_touch_dt_ids[] = {
	{ .compatible = "fpc,fpc1020" },
	{},
};
MODULE_DEVICE_TABLE(of, st_touch_dt_ids);
#endif

#ifdef CONFIG_ACPI
/**
 * Declare ST touch device IDs
 */
static const struct acpi_device_id st_touch_acpi_ids[] = {
	// { "PRP0001", 0 },
	{},
};
MODULE_DEVICE_TABLE(acpi, st_touch_acpi_ids);

static void st_touch_probe_acpi(struct spi_device *spi)
{
	const struct acpi_device_id *id;

	if (!has_acpi_companion(&spi->dev))
		return;

	id = acpi_match_device(st_touch_acpi_ids, &spi->dev);
	WARN_ON(!id);
}
#endif

/* sysfs functions */
static ssize_t st_touch_sysfs_read_version(struct device *dev,
					   struct device_attribute *attr,
					   char *buf)
{
	// struct st_touch_data *data = dev_get_drvdata(dev);

	return sprintf(buf, "123456");
}

DEVICE_ATTR(version, S_IRUGO, st_touch_sysfs_read_version, NULL);

static struct attribute *st_touch_sysfs_entries[] = {
	&dev_attr_version.attr,
	NULL,
};

static const struct attribute_group st_touch_sysfs_group = {
	.attrs = st_touch_sysfs_entries,
};

static void remove_sysfs_group(void *data)
{
	struct st_touch_data	*st_touch_dev = data;
	sysfs_remove_group(&st_touch_dev->spi->dev.kobj, &st_touch_sysfs_group);
}

static int st_touch_init_device(struct st_touch_data *st_touch_dev)
{
	int status;
	uint8_t hwid[8];

	init_waitqueue_head(&st_touch_dev->wait_queue);

	for (status = 0; status < 7; ++ status) {
		hwid[status] = 0;
	}
	status = st_touch_command_response(st_touch_dev, 0xB4, 0x0007, hwid, 7);
	printk("STIMIM: ");
	for (status = 0; status < 7; ++ status) {
		printk("%02x", hwid[status]);
	}
	printk("\n");

#if 1
	status = st_touch_start_scan(st_touch_dev);
	if (status) {
		return status;
	}
#endif

	status = st_touch_send_ack(st_touch_dev);
	if (status) {
		return status;
	}
	return 0;
}

static irqreturn_t st_touch_handle_sensor_interrupt(int irq, void *data)
{
	struct st_touch_data	*st_touch_dev = data;

	mutex_lock(&st_touch_dev->device_lock);
	if (st_touch_dev->spi == NULL) {
		/* we are going to unregister this device, ignore everything */
		mutex_unlock(&st_touch_dev->device_lock);
		return IRQ_HANDLED;
	}
	mutex_unlock(&st_touch_dev->device_lock);

	st_touch_dev->new_frame_pending = 1;
	wake_up_interruptible(&st_touch_dev->wait_queue);

	return IRQ_HANDLED;
}

static int st_touch_probe(struct spi_device *spi)
{
	struct st_touch_data	*st_touch_dev;
	int			status = 0;
	unsigned long irqflags;

	printk("STIMIM: st_touch_probe: %p\n", spi);

#ifdef CONFIG_ACPI
	st_touch_probe_acpi(spi);
#endif

	/* Allocate driver data */
	st_touch_dev = devm_kzalloc(&spi->dev, sizeof(*st_touch_dev),
				    GFP_KERNEL);
	if (!st_touch_dev)
		return -ENOMEM;

	printk("STIMIM: allocate st_touch_dev: %p\n", st_touch_dev);

	/* Initialize the driver data */
	st_touch_dev->spi = spi;
	spi_set_drvdata(spi, st_touch_dev);

	mutex_init(&st_touch_dev->device_lock);
	mutex_init(&st_touch_dev->v4l2_mutex);
	mutex_init(&st_touch_dev->v4l2_data_mutex);

	status = sysfs_create_group(&spi->dev.kobj, &st_touch_sysfs_group);
	if (status) {
		dev_err(&spi->dev, "failed to create sysfs attributes: %d\n",
			status);
		return status;
	}

	status = devm_add_action(&spi->dev, remove_sysfs_group, st_touch_dev);
	if (status) {
		remove_sysfs_group(st_touch_dev);
		dev_err(&spi->dev, "Failed to add sysfs cleanup action: %d\n",
			status);
		return status;
	}

	/** TODO(stimim) initialize everything */

	/*
	 * Systems using device tree should set up interrupt via DTS,
	 * the rest will use the default falling edge interrupts.
	 */
	irqflags = IRQF_TRIGGER_LOW | IRQF_ONESHOT;
	printk("STIMIM: spi->irq = %d\n", spi->irq);
	/*
	 * After this function is called, interrupt handler might be called
	 * immediatly.  Make sure everything is ready before calling this
	 * function.
	 */
	status = devm_request_threaded_irq(&spi->dev, spi->irq, NULL,
					   st_touch_handle_sensor_interrupt,
					   irqflags,
					   "st_touch", st_touch_dev);
	if (status < 0) {
		dev_err(&spi->dev, "cannot register irq=%d\n", spi->irq);
	}

	/* for V4L2 Heatmap */
	strlcpy(st_touch_dev->v4l2_dev.name, "ST Touchpad V4L2 Device",
		sizeof(st_touch_dev->v4l2_dev.name));
	status = v4l2_device_register(&spi->dev, &st_touch_dev->v4l2_dev);
	if (status) {
		dev_err(&spi->dev, "failed to register v4l2 device: %d\n",
			status);
		return status;
	}

	st_touch_dev->v4l2_queue = st_touch_v4l2_queue;
	st_touch_dev->v4l2_queue.drv_priv = st_touch_dev;
	st_touch_dev->v4l2_queue.lock = &st_touch_dev->v4l2_mutex;
	status = vb2_queue_init(&st_touch_dev->v4l2_queue);
	if (status) {
		v4l2_device_unregister(&st_touch_dev->v4l2_dev);
		dev_err(&spi->dev, "failed to init video buffer: %d\n",
			status);
		return status;
	}

	st_touch_dev->v4l2_vdev = st_touch_v4l2_video_device;
	strlcpy(st_touch_dev->v4l2_vdev.name, "ST Touchpad V4l2 Video Device",
		sizeof(st_touch_dev->v4l2_vdev.name));
	st_touch_dev->v4l2_vdev.v4l2_dev	= &st_touch_dev->v4l2_dev;
	st_touch_dev->v4l2_vdev.lock		= &st_touch_dev->v4l2_mutex;
	st_touch_dev->v4l2_vdev.queue		= &st_touch_dev->v4l2_queue;
	video_set_drvdata(&st_touch_dev->v4l2_vdev, st_touch_dev);

	status = video_register_device(&st_touch_dev->v4l2_vdev,
				       VFL_TYPE_GRABBER, -1);
	if (status) {
		v4l2_device_unregister(&st_touch_dev->v4l2_dev);
		dev_err(&spi->dev, "failed to register video device: %d\n",
			status);
		return status;
	}

	status = devm_add_action(&spi->dev, st_touch_remove_v4l2_device,
				 st_touch_dev);
	if (status) {
		st_touch_remove_v4l2_device(st_touch_dev);
		dev_err(&spi->dev,
			"Failed to add v4l2 device cleanup action: %d\n",
			status);
		return status;
	}

	status = st_touch_init_device(st_touch_dev);
	if (status) {
		dev_err(&spi->dev, "Failed to initialize spi device: %d\n",
			status);
		return status;
	}

	return status;
}

static int st_touch_remove(struct spi_device *spi)
{
	struct st_touch_data	*st_touch_dev = spi_get_drvdata(spi);

	/** TODO(stimim): make sure the device is not using now */

	/** wait for all tasks to finish */
	mutex_lock(&st_touch_dev->device_lock);
	/** prevent future tasks be started */
	st_touch_dev->spi = NULL;
	mutex_unlock(&st_touch_dev->device_lock);

	/* TODO(stimim): prevent new opens, and free the device when last user
	 * closed the files.
	 **/
#if 0
	mutex_lock(&device_list_lock);
	list_del(&spidev->device_entry);
	device_destroy(spidev_class, spidev->devt);
	clear_bit(MINOR(spidev->devt), minors);
	if (spidev->users == 0)
		kfree(spidev);
	mutex_unlock(&device_list_lock);
#endif
	kfree(st_touch_dev);
	return 0;
}

static void st_touch_shutdown(struct spi_device *spi)
{
	/** TODO(sitmim): do something?  */
}

static struct spi_driver st_touch_spi_driver = {
	.driver = {
		.name =			"st_touch",
		.of_match_table = 	of_match_ptr(st_touch_dt_ids),
		.acpi_match_table = 	ACPI_PTR(st_touch_acpi_ids),
	},
	.probe =	st_touch_probe,
	.remove =	st_touch_remove,
	.shutdown = 	st_touch_shutdown,
};

static int __init st_touch_init(void)
{
	int status;
	printk("STIMIM st_touch_init");
	status = spi_register_driver(&st_touch_spi_driver);
	if (status < 0) {
		printk("SITMIM failed to register spi driver");
		return status;
	}
	return status;
}
module_init(st_touch_init);

static void __exit st_touch_exit(void)
{
	spi_unregister_driver(&st_touch_spi_driver);
}
module_exit(st_touch_exit);

MODULE_AUTHOR("Wei-Han Chen, <stimim@google.com>");
MODULE_DESCRIPTION("Convert ST touch to a V4L device.");
MODULE_LICENSE("GPL");
MODULE_ALIAS("spi:st_touch");
