/*
 * Copyright (c) 2010-2013, The Linux Foundation. All rights reserved.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 and
 * only version 2 as published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/debugfs.h>
#include <linux/kernel.h>
#include <linux/errno.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/usb.h>
#include <linux/usb/ch11.h>

#define FIX_VID 0x17ef // lenovo mouse
#define FIX_PID 0x6016

#define FIX_VID2 0x0781 // sandisk usb disk
#define FIX_PID2 0x5530

#define FIX_VID3 0x046d // logi mouse from office
#define FIX_PID3 0xc077

#define TEST_SE0_NAK_PID			0x0101
#define TEST_J_PID				0x0102
#define TEST_K_PID				0x0103
#define TEST_PACKET_PID				0x0104
#define TEST_HS_HOST_PORT_SUSPEND_RESUME	0x0106
#define TEST_SINGLE_STEP_GET_DEV_DESC		0x0107
#define TEST_SINGLE_STEP_SET_FEATURE		0x0108

static struct dentry *debugfs_entry = NULL;
static char seq_buffer[200] = "4";

static int test_SE0_NAK(struct usb_device *hub_udev, u8 portnum) {
	pr_info("%s\n", __func__);
	return usb_control_msg(hub_udev, usb_sndctrlpipe(hub_udev, 0),
				USB_REQ_SET_FEATURE, USB_RT_PORT,
				USB_PORT_FEAT_TEST,
				(TEST_SE0_NAK << 8) | portnum,
				NULL, 0, 1000);
}

static int test_J(struct usb_device *hub_udev, u8 portnum) {
	pr_info("%s\n", __func__);
	return usb_control_msg(hub_udev, usb_sndctrlpipe(hub_udev, 0),
				USB_REQ_SET_FEATURE, USB_RT_PORT,
				USB_PORT_FEAT_TEST,
				(TEST_J << 8) | portnum,
				NULL, 0, 1000);
}

static int test_K(struct usb_device *hub_udev, u8 portnum) {
	pr_info("%s\n", __func__);
	return usb_control_msg(hub_udev, usb_sndctrlpipe(hub_udev, 0),
				USB_REQ_SET_FEATURE, USB_RT_PORT,
				USB_PORT_FEAT_TEST,
				(TEST_K << 8) | portnum,
				NULL, 0, 1000);
}

static int test_PACKET(struct usb_device *hub_udev, u8 portnum) {
	pr_info("%s\n", __func__);
	return usb_control_msg(hub_udev, usb_sndctrlpipe(hub_udev, 0),
				USB_REQ_SET_FEATURE, USB_RT_PORT,
				USB_PORT_FEAT_TEST,
				(TEST_PACKET << 8) | portnum,
				NULL, 0, 1000);
}

static int test_HS_HOST_PORT_SUSPEND_RESUME(struct usb_device *hub_udev, u8 portnum) {
	/* Test: wait for 15secs -> suspend -> 15secs delay -> resume */
	int ret = -EINVAL;
	pr_info("%s\n", __func__);
	msleep(15 * 1000);
	ret = usb_control_msg(hub_udev, usb_sndctrlpipe(hub_udev, 0),
				USB_REQ_SET_FEATURE, USB_RT_PORT,
				USB_PORT_FEAT_SUSPEND, portnum,
				NULL, 0, 1000);
	if (ret < 0)
		return ret;

	msleep(15 * 1000);
	ret = usb_control_msg(hub_udev, usb_sndctrlpipe(hub_udev, 0),
				USB_REQ_CLEAR_FEATURE, USB_RT_PORT,
				USB_PORT_FEAT_SUSPEND, portnum,
				NULL, 0, 1000);
        return ret;
}

static int test_SINGLE_STEP_GET_DEV_DESC(struct usb_device *dev, struct usb_device *hub_udev, u8 portnum) {
	/* Test: wait for 15secs -> GetDescriptor request */
	int ret = -EINVAL;
	struct usb_device_descriptor *buf;
	pr_info("%s\n", __func__);
	msleep(15 * 1000);
	buf = kmalloc(USB_DT_DEVICE_SIZE, GFP_KERNEL);
	if (!buf)
		return -ENOMEM;

	ret = usb_control_msg(dev, usb_rcvctrlpipe(dev, 0),
				USB_REQ_GET_DESCRIPTOR, USB_DIR_IN,
				USB_DT_DEVICE << 8, 0,
				buf, USB_DT_DEVICE_SIZE,
				USB_CTRL_GET_TIMEOUT);
	kfree(buf);

        return ret;
}

static int test_SINGLE_STEP_SET_FEATURE(struct usb_interface *intf, struct usb_device *dev, struct usb_device *hub_udev, u8 portnum) {
	/*
	 * GetDescriptor SETUP request -> 15secs delay -> IN & STATUS
	 *
	 * Note, this test is only supported on root hubs since the
	 * SetPortFeature handling can only be done inside the HCD's
	 * hub_control callback function.
	 */
	pr_info("%s\n", __func__);
	if (hub_udev != dev->bus->root_hub) {
		dev_err(&intf->dev, "SINGLE_STEP_SET_FEATURE test only supported on root hub\n");
		return -EINVAL;
	}

	return usb_control_msg(hub_udev, usb_sndctrlpipe(hub_udev, 0),
				USB_REQ_SET_FEATURE, USB_RT_PORT,
				USB_PORT_FEAT_TEST,
				(6 << 8) | portnum,
				NULL, 0, 60 * 1000);
}

static int test_COMBINATION(struct usb_interface *intf, struct usb_device *dev, struct usb_device *hub_udev, u8 portnum)
{
	int ret = -EINVAL;
	char *start = seq_buffer;
	pr_info("going to parse '''%s'''\n", seq_buffer);
	while(*start != '\0')
	{
		int count = 0;
		int test;
		int repeat = 1;
		int match = 0;
		//end = '\0'; // leverage sscanf
		match = sscanf(start, "%d*%d", &test, &repeat);
		//end = ' '; // restore
		if(match > 0)
		{
			while(count != repeat)
			{
				switch(test) {
					case 1:
						ret = test_SE0_NAK(hub_udev, portnum);
						break;
					case 2:
						ret = test_J(hub_udev, portnum);
						break;
					case 3:
						ret = test_K(hub_udev, portnum);
						break;
					case 4:
						ret = test_PACKET(hub_udev, portnum);
						break;
					case 6:
						ret = test_HS_HOST_PORT_SUSPEND_RESUME(hub_udev, portnum);
						break;
					case 7:
						ret = test_SINGLE_STEP_GET_DEV_DESC(dev, hub_udev, portnum);
						break;
					case 8:
						ret = test_SINGLE_STEP_SET_FEATURE(intf, dev, hub_udev, portnum);
						break;
				}
				if(ret<0)
				{
					pr_warn("%s error %d due to failure\n", __func__, ret);
				}
				++count;
			}
		}
		else
		{
			pr_warn("%s invalid string detected. going to stop", __func__);
			return -EINVAL;
		}

		start = strchr(start, ' ');
		if(start == NULL)
			break;
		else
			++start;

	}
	return ret;
}

static int ehset_probe(struct usb_interface *intf,
		       const struct usb_device_id *id)
{
	int ret = -EINVAL;
	struct usb_device *dev = interface_to_usbdev(intf);
	struct usb_device *hub_udev = dev->parent;
	u8 portnum = dev->portnum;
	u16 test_pid = le16_to_cpu(dev->descriptor.idProduct);

	switch (test_pid) {
	case TEST_SE0_NAK_PID:
		ret = test_SE0_NAK(hub_udev, portnum);
		break;
	case TEST_J_PID:
		ret = test_J(hub_udev, portnum);
		break;
	case TEST_K_PID:
		ret = test_K(hub_udev, portnum);
		break;
	case TEST_PACKET_PID:
		ret = test_PACKET(hub_udev, portnum);
		break;
	case TEST_HS_HOST_PORT_SUSPEND_RESUME:
		ret = test_HS_HOST_PORT_SUSPEND_RESUME(hub_udev, portnum);
		break;
	case TEST_SINGLE_STEP_GET_DEV_DESC:
		ret = test_SINGLE_STEP_GET_DEV_DESC(dev, hub_udev, portnum);
		break;
	case TEST_SINGLE_STEP_SET_FEATURE:
		ret = test_SINGLE_STEP_SET_FEATURE(intf, dev, hub_udev, portnum);
		break;
	case FIX_PID:
	case FIX_PID2:
	case FIX_PID3:
		ret = test_COMBINATION(intf, dev, hub_udev, portnum);
		break;
	default:
		dev_err(&intf->dev, "%s: unsupported PID: 0x%x\n",
			__func__, test_pid);
	}

	return (ret < 0) ? ret : 0;
}

static void ehset_disconnect(struct usb_interface *intf)
{
}

static const struct usb_device_id ehset_id_table[] = {
	{ USB_DEVICE(0x1a0a, TEST_SE0_NAK_PID) },
	{ USB_DEVICE(0x1a0a, TEST_J_PID) },
	{ USB_DEVICE(0x1a0a, TEST_K_PID) },
	{ USB_DEVICE(0x1a0a, TEST_PACKET_PID) },
	{ USB_DEVICE(0x1a0a, TEST_HS_HOST_PORT_SUSPEND_RESUME) },
	{ USB_DEVICE(0x1a0a, TEST_SINGLE_STEP_GET_DEV_DESC) },
	{ USB_DEVICE(0x1a0a, TEST_SINGLE_STEP_SET_FEATURE) },
	{ USB_DEVICE(FIX_VID, FIX_PID) },
	{ USB_DEVICE(FIX_VID2, FIX_PID2) },
	{ USB_DEVICE(FIX_VID3, FIX_PID3) },
	{ }			/* Terminating entry */
};
MODULE_DEVICE_TABLE(usb, ehset_id_table);

static struct usb_driver ehset_driver = {
	.name =		"usb_ehset_test",
	.probe =	ehset_probe,
	.disconnect =	ehset_disconnect,
	.id_table =	ehset_id_table,
};

static ssize_t ehset_seq_read(struct file *file,
	char __user *user_buf, size_t count, loff_t *ppos)
{
	return simple_read_from_buffer(user_buf, count, ppos, seq_buffer, strlen(seq_buffer));
}

static ssize_t ehset_seq_write(struct file *file,
		const char __user *user_buf, size_t count, loff_t *ppos)
{
	if (count >= sizeof(seq_buffer))
		return -EFAULT;

	if (copy_from_user(seq_buffer, user_buf, count))
		return -EFAULT;
	seq_buffer[count] = 0;	/* end of string */

	return count;
}

static const struct file_operations ehset_seq_fops = {
	.open		= simple_open,
	.read		= ehset_seq_read,
        .write          = ehset_seq_write,
	.llseek		= seq_lseek,
};

static int __init ehset_init(void) {
	pr_info("%s called\n", __func__);
	debugfs_entry = debugfs_create_file("ehset_seq", S_IRUSR, NULL, NULL, &ehset_seq_fops);
	if(!debugfs_entry)
		pr_err("%s failled to create debugfs for ehset driver\n", __func__);

	return usb_register(&ehset_driver);
}

static void __exit ehset_exit(void) {
	pr_info("%s called\n", __func__);
	if(debugfs_entry)
		debugfs_remove(debugfs_entry);
	usb_deregister(&ehset_driver);
}

//module_usb_driver(ehset_driver); // use traditional way to register driver in
//order to introduce debugfs
module_init(ehset_init);
module_exit(ehset_exit);


MODULE_DESCRIPTION("USB Driver for EHSET Test Fixture");
MODULE_LICENSE("GPL v2");
