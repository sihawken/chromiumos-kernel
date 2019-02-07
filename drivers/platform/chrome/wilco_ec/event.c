// SPDX-License-Identifier: GPL-2.0
/*
 * Event handling for Wilco Embedded Controller
 *
 * Copyright 2019 Google LLC
 *
 * The Wilco Embedded Controller can return extended events that
 * are not handled by standard ACPI objects. These events can
 * contain information about changes in EC controlled features,
 * such as the charger or battery getting plugged/unplugged.
 *
 * These events are triggered with an ACPI Notify(0x90) and the
 * event data buffer is read through an ACPI method provided by
 * the BIOS which reads the event buffer from EC RAM.
 *
 * These events are put into a queue which can be read by a userspace daemon
 * via a char device that implements read() and poll(). The char device
 * will appear at /dev/wilco_event
 *
 * To test, run the simple python script from
 * https://gist.github.com/8a55050e353b7027ca3009074eec4200
 * to poll() and read() the node. You can generate events
 * in many ways, the easiest are to press fn+Esc or to
 * plug/unplug the battery (with the AC in).
 */

#include <linux/acpi.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/fs.h>
#include <linux/idr.h>
#include <linux/io.h>
#include <linux/list.h>
#include <linux/module.h>
#include <linux/poll.h>
#include <linux/wait.h>

/* ACPI Notify event code indicating event data is available */
#define EC_ACPI_NOTIFY_EVENT		0x90
/* ACPI Method to execute to retrieve event data buffer from the EC */
#define EC_ACPI_GET_EVENT		"QSET"
/* Maximum number of words in event data returned by the EC */
#define EC_ACPI_MAX_EVENT_DATA		6
#define EC_ACPI_MAX_EVENT_SIZE \
	(sizeof(struct ec_event) + (EC_ACPI_MAX_EVENT_DATA) * sizeof(u16))

/* Node will appear in /dev/WILCO_DEV_NAME */
#define WILCO_DEV_NAME		"wilco_event"
#define WILCO_CLASS_NAME	"wilco"
#define DRV_NAME		WILCO_DEV_NAME
static struct class wilco_class = {
	.owner	= THIS_MODULE,
	.name	= WILCO_CLASS_NAME,
};

/* Keep track of all the device numbers used */
#define WILCO_MAX_DEV 128
static int wilco_major;
static DEFINE_IDA(wilco_ida);

/* Declare wait queue for poll()ing the event node */
static DECLARE_WAIT_QUEUE_HEAD(event_wait);

/**
 * struct wilco_dev_data - Minor num, cdev, and event queue of a Wilco ACPI dev.
 * @minor: Unique minor number of this device.
 * @cdev: Char dev that userspace reads() and polls() from.
 * @list: Queue of EC events to be provided to userspace.
 * @count: Number of events in the queue.
 * @lock: Mutex to guard the queue.
 */
struct wilco_dev_data {
	int minor;
	struct cdev cdev;
	struct list_head list;
	size_t count;
	struct mutex lock;
};
/* In read() and poll() we need to get back to the dev data from a file* */
#define filp_to_event_device_data(filp) \
	container_of(filp->f_inode->i_cdev, struct wilco_dev_data, cdev)

/**
 * struct ec_event - Extended event returned by the EC.
 * @size: Number of words in structure after the size word.
 * @type: Extended event type from &enum ec_event_type.
 * @event: Event data words.  Max count is %EC_ACPI_MAX_EVENT_DATA.
 */
struct ec_event {
	u16 size;
	u16 type;
	u16 event[0];
} __packed;

/**
 * struct ec_event_entry - Event queue entry.
 * @list: List node.
 * @size: Number of bytes in event structure.
 * @event: Extended event returned by the EC.  This should be the last
 *         element because &struct ec_event includes a zero length array.
 */
struct ec_event_entry {
	struct list_head list;
	size_t size;
	struct ec_event event;
};

/**
 * enqueue_events() - Place EC events in queue to be read by userspace.
 * @adev: Device the events came from.
 * @buf: Buffer of event data.
 * @length: Length of event data buffer.
 *
 * buf contains a number of ec_event's, packed one after the other.
 * Each ec_event is of variable length. Start with the first event, copy it
 * into a containing ev_event_entry, store that entry in a list, and move on
 * to the next ec_event in buf.
 *
 * Return: Number of events in queue or negative error code on failure.
 */
static int enqueue_events(struct acpi_device *adev, u8 *buf, u32 length)
{
	struct wilco_dev_data *dev_data = adev->driver_data;
	struct ec_event *event;
	struct ec_event_entry *entry;
	size_t event_size, num_words, word_size;
	u32 offset = 0;
	int ret = 0;

	while (offset < length) {
		event = (struct ec_event *)(buf + offset);
		if (!event)
			return -EINVAL;

		/* Number of 16bit event data words is size - 1 */
		num_words = event->size - 1;
		word_size = num_words * sizeof(u16);
		event_size = sizeof(*event) + word_size;
		if (num_words > EC_ACPI_MAX_EVENT_DATA) {
			dev_err(&adev->dev, "Too many event words: %d > %d\n",
				num_words, EC_ACPI_MAX_EVENT_DATA);
			return -EOVERFLOW;
		};

		/* Ensure event does not overflow the available buffer */
		if ((offset + event_size) > length) {
			dev_err(&adev->dev, "Event exceeds buffer: %d > %d\n",
				offset + event_size, length);
			return -EOVERFLOW;
		}

		/* Point to the next event in the buffer */
		offset += event_size;

		/* Create event entry for the queue */
		entry = kzalloc(sizeof(struct ec_event_entry) + word_size,
				GFP_KERNEL);
		if (!entry)
			return -ENOMEM;
		entry->size = event_size;
		memcpy(&entry->event, event, entry->size);

		/* Add this event to the queue */
		mutex_lock(&dev_data->lock);
		list_add_tail(&entry->list, &dev_data->list);
		dev_data->count++;
		ret = dev_data->count;
		mutex_unlock(&dev_data->lock);
	}

	return ret;
}

/**
 * wilco_event_device_notify() - Callback when EC generates an event.
 * @adev: The device that the event is coming from.
 * @value: Value passed to Notify() in ACPI.
 *
 * This function will read the events from the device and enqueue them.
 */
static void wilco_event_device_notify(struct acpi_device *adev, u32 value)
{
	struct acpi_buffer event_buffer = { ACPI_ALLOCATE_BUFFER, NULL };
	union acpi_object *obj;
	acpi_status status;
	int count;

	/* Currently only handle event notifications */
	if (value != EC_ACPI_NOTIFY_EVENT) {
		dev_err(&adev->dev, "Invalid event: 0x%08x\n", value);
		return;
	}

	/* Execute ACPI method to get event data buffer */
	status = acpi_evaluate_object(adev->handle, EC_ACPI_GET_EVENT,
				      NULL, &event_buffer);
	if (ACPI_FAILURE(status)) {
		dev_err(&adev->dev, "Error executing ACPI method %s()\n",
			EC_ACPI_GET_EVENT);
		return;
	}

	obj = (union acpi_object *)event_buffer.pointer;
	if (!obj) {
		dev_err(&adev->dev, "Nothing returned from %s()\n",
			EC_ACPI_GET_EVENT);
		return;
	}
	if (obj->type != ACPI_TYPE_BUFFER) {
		dev_err(&adev->dev, "Invalid object returned from %s()\n",
			EC_ACPI_GET_EVENT);
		kfree(obj);
		return;
	}
	if (obj->buffer.length < sizeof(struct ec_event)) {
		dev_err(&adev->dev, "Invalid buffer length %d from %s()\n",
			obj->buffer.length, EC_ACPI_GET_EVENT);
		kfree(obj);
		return;
	}

	/* Handle events and notify awaiting poll() requests */
	count = enqueue_events(adev, obj->buffer.pointer, obj->buffer.length);
	if (count > 0)
		wake_up_interruptible(&event_wait);

	kfree(obj);
}

static __poll_t event_poll(struct file *filp, poll_table *wait)
{
	struct wilco_dev_data *dev_data = filp_to_event_device_data(filp);
	__poll_t mask = 0;

	poll_wait(filp, &event_wait, wait);
	mutex_lock(&dev_data->lock);
	if (dev_data->count)
		mask |= EPOLLIN | EPOLLRDNORM;
	mutex_unlock(&dev_data->lock);
	return mask;
}

/**
 * event_read() - Callback for passing event data to userspace via read().
 * @filp: The file we are reading from.
 * @buf: Pointer to userspace buffer to fill with one event.
 * @count: Number of bytes requested. Must be at least EC_ACPI_MAX_EVENT_SIZE.
 * @pos: File position pointer, will get updated here.
 *
 * Fills the passed buffer with the data from the first event in the queue,
 * removes that event from the queue, and updates the file position.
 *
 * Return: Number of bytes placed in buffer, negative error code on failure.
 */
static ssize_t event_read(struct file *filp, char __user *buf, size_t count,
			  loff_t *pos)
{
	struct wilco_dev_data *dev_data = filp_to_event_device_data(filp);
	struct ec_event_entry *entry;
	ssize_t n_bytes_written = 0;

	/* We only will give them the entire event at once */
	if (count < EC_ACPI_MAX_EVENT_SIZE)
		return -EINVAL;

	mutex_lock(&dev_data->lock);
	entry = list_first_entry_or_null(&dev_data->list,
					 struct ec_event_entry, list);
	if (entry) {
		n_bytes_written = entry->size;
		if (copy_to_user((void __user *)buf, &entry->event,
				 n_bytes_written))
			return -EFAULT;

		/* remove event from list */
		list_del(&entry->list);
		kfree(entry);
		dev_data->count--;
	}
	mutex_unlock(&dev_data->lock);

	*pos += n_bytes_written;

	return n_bytes_written;
}

static const struct file_operations event_fops = {
	.poll  = event_poll,
	.read = event_read,
	.llseek = noop_llseek,
};

/**
 * wilco_event_device_add() - Callback when creating a new device.
 * @adev: ACPI device that we will be receiving events from.
 *
 * This allocates some device data, initializes the event queue, finds a free
 * minor number for the device, and creates a new device and char dev node.
 *
 * Return: 0 on success, negative error code on failure.
 */
static int wilco_event_device_add(struct acpi_device *adev)
{
	struct wilco_dev_data *dev_data;
	struct device *dev;
	dev_t dev_num;
	int ret;

	dev_data = devm_kzalloc(&adev->dev, sizeof(*dev_data), GFP_KERNEL);
	if (!dev_data)
		return -ENOMEM;

	/* Initialize event queue */
	INIT_LIST_HEAD(&dev_data->list);
	mutex_init(&dev_data->lock);

	/* Get the next available device number */
	ret = ida_alloc_max(&wilco_ida, WILCO_MAX_DEV-1, GFP_KERNEL);
	if (ret < 0) {
		dev_err(&adev->dev, "Failed to find minor number: %d", ret);
		return ret;
	}
	dev_data->minor = ret;
	dev_num = MKDEV(wilco_major, dev_data->minor);

	/* Node will be at /dev/WILCO_DEV_NAME */
	dev = device_create(&wilco_class, NULL, dev_num, NULL, WILCO_DEV_NAME);
	if (IS_ERR(dev)) {
		ret = PTR_ERR(dev);
		dev_err(&adev->dev, "Failed creating wilco ec device: %d", ret);
		goto free_minor;
	}
	/* If this fails we still need to call cdev_del() */
	cdev_init(&dev_data->cdev, &event_fops);
	/* Add 1 character device with the right device number */
	ret = cdev_add(&dev_data->cdev, dev_num, 1);
	if (ret) {
		dev_err(&adev->dev, "Failed making char device node: %d", ret);
		goto destroy_dev_and_cdev;
	}
	/* Store the device data so it can be used in the callbacks */
	adev->driver_data = dev_data;

	return 0;

free_minor:
	ida_simple_remove(&wilco_ida, dev_data->minor);
destroy_dev_and_cdev:
	cdev_del(&dev_data->cdev);
	device_destroy(&wilco_class, dev_num);
	return ret;
}

static int wilco_event_device_remove(struct acpi_device *adev)
{
	struct wilco_dev_data *dev_data = adev->driver_data;

	ida_simple_remove(&wilco_ida, dev_data->minor);
	cdev_del(&dev_data->cdev);
	device_destroy(&wilco_class, MKDEV(wilco_major, dev_data->minor));

	return 0;
}

static const struct acpi_device_id wilco_event_acpi_ids[] = {
	{ "GOOG000D", 0 },
	{ }
};
MODULE_DEVICE_TABLE(acpi, wilco_event_acpi_ids);

static struct acpi_driver wilco_event_driver = {
	.name = DRV_NAME,
	.class = DRV_NAME,
	.ids = wilco_event_acpi_ids,
	.ops = {
		.add = wilco_event_device_add,
		.notify = wilco_event_device_notify,
		.remove = wilco_event_device_remove,
	},
	.owner = THIS_MODULE,
};

static int __init wilco_event_init(void)
{
	dev_t dev_num = 0;
	int ret;

	ret = class_register(&wilco_class);
	if (ret) {
		pr_warn(DRV_NAME ": Failed registering class: %d", ret);
		return ret;
	}

	/* Request the kernel for device numbers, starting with minor=0 */
	ret = alloc_chrdev_region(&dev_num, 0, WILCO_MAX_DEV, WILCO_DEV_NAME);
	if (ret) {
		pr_warn(DRV_NAME ": Failed allocating dev numbers: %d", ret);
		goto destroy_class;
	}
	wilco_major = MAJOR(dev_num);

	ret = acpi_bus_register_driver(&wilco_event_driver);
	if (ret < 0) {
		pr_warn(DRV_NAME ": Failed registering driver: %d\n", ret);
		goto unregister_region;
	}

	return 0;

unregister_region:
	unregister_chrdev_region(MKDEV(wilco_major, 0), WILCO_MAX_DEV);
destroy_class:
	class_unregister(&wilco_class);
	ida_destroy(&wilco_ida);
	return ret;
}

static void __exit wilco_event_exit(void)
{
	acpi_bus_unregister_driver(&wilco_event_driver);
	unregister_chrdev_region(MKDEV(wilco_major, 0), WILCO_MAX_DEV);
	class_unregister(&wilco_class);
	ida_destroy(&wilco_ida);
}

module_init(wilco_event_init);
module_exit(wilco_event_exit);

MODULE_AUTHOR("Nick Crews <ncrews@chromium.org>");
MODULE_DESCRIPTION("Wilco EC ACPI event driver");
MODULE_LICENSE("GPL v2");
MODULE_ALIAS("platform:" DRV_NAME);
