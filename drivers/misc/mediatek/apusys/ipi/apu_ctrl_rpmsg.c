// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/completion.h>
#include <linux/device.h>
#include <linux/kernel.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/rpmsg.h>

#include "apu_ctrl_rpmsg.h"
#include "apusys_core.h"

/* FIXME: this should be defined in mtk_apu module */
#define APU_IPI_BUFFER_SIZE	(256)

struct apu_ctrl_rpmsg {
	struct rpmsg_device *rpdev;
	struct rpmsg_endpoint *ept;
};

struct ctrl_msg_channel {
	ctrl_msg_handler handler;
	void *priv;

	void *recv_buf;
	unsigned int recv_buf_size;

	struct mutex lock;
	struct completion comp;
};

struct apu_ctrl_dev {
	struct device *dev;
	void *priv;

	struct mutex send_lock;
	struct ctrl_msg_channel ch[APU_CTRL_MSG_NUM];
};

struct apu_ctrl_msg {
	unsigned int ch_id;
	unsigned int len;
	unsigned char data[APU_CTRL_MSG_MAX_SIZE];
};

static struct apu_ctrl_dev *ctldev;
static bool initialized;


#define APU_CTRL_RPMSG_TEST
#ifdef APU_CTRL_RPMSG_TEST

#include <linux/ioctl.h>

struct ctrl_message {
	unsigned int ch_id;
	unsigned int send_data_len;
	char send_data_buf[256];
	unsigned int recv_data_len;
	char recv_data_buf[256];
};

#define MAGIC_NO	'R'
#define APU_CTRL_SEND_MESSAGE	_IOWR(MAGIC_NO, 0, struct ctrl_message)
#define APU_CTRL_RECV_MESSAGE	_IOWR(MAGIC_NO, 1, struct ctrl_message)
#define APU_CTRL_SEND_ONLY	_IOWR(MAGIC_NO, 2, struct ctrl_message)

static char test0_recv_buf[256];
static char test1_recv_buf[256];

static struct miscdevice misc;

static long apu_ctrl_ioctl(struct file *filp, unsigned int cmd,
				unsigned long arg)
{
	struct ctrl_message msg;
	char *recv_buf;
	int ret;

	switch (cmd) {
	case APU_CTRL_SEND_MESSAGE:
		copy_from_user(&msg, (void *)arg, sizeof(msg));
		ret = apu_ctrl_send_msg(msg.ch_id, msg.send_data_buf,
					msg.send_data_len, 2000);
		if (ret) {
			pr_err("%s: failed to send ctrl msg, ret=%d\n",
			       __func__, ret);
			break;
		}

		if (msg.ch_id == APU_CTRL_MSG_TEST0)
			recv_buf = test0_recv_buf;
		else
			recv_buf = test1_recv_buf;

		msg.recv_data_len = 248;
		memcpy(msg.recv_data_buf, recv_buf, 248);
		copy_to_user((void *)arg, &msg, sizeof(msg));

		break;

	case APU_CTRL_RECV_MESSAGE:
		copy_from_user(&msg, (void *)arg, sizeof(msg));

		ret = apu_ctrl_recv_msg(msg.ch_id);
		if (ret) {
			pr_err("%s: failed to recv msg, ret=%d\n",
			       __func__, ret);
			break;
		}

		if (msg.ch_id == APU_CTRL_MSG_TEST0)
			recv_buf = test0_recv_buf;
		else
			recv_buf = test1_recv_buf;

		msg.recv_data_len = 248;
		memcpy(msg.recv_data_buf, recv_buf, 248);
		copy_to_user((void *)arg, &msg, sizeof(msg));

		break;

	case APU_CTRL_SEND_ONLY:
		copy_from_user(&msg, (void *)arg, sizeof(msg));
		ret = apu_ctrl_send_msg(msg.ch_id, msg.send_data_buf,
					msg.send_data_len, 0);
		if (ret) {
			pr_err("%s: failed to send only, ret=%d\n",
			       __func__, ret);
			break;
		}

		break;

	default:
		pr_err("%s: invalid cmd=%d\n", __func__, cmd);
		return -EINVAL;
	}

	return ret;
}

static int apu_ctrl_open(struct inode *inode, struct file *filp)
{
	return 0;
}

static int apu_ctrl_release(struct inode *inode, struct file *filp)
{
	return 0;
}

static const struct file_operations apu_ctrl_fops = {
	.unlocked_ioctl	= apu_ctrl_ioctl,
	.open		= apu_ctrl_open,
	.release	= apu_ctrl_release,
};

static void apu_ctrl_msg_handler(u32 ch_id, void *priv, void *data, u32 len)
{
	pr_err("%s: ch_id=%d, data_len=%d, data=%s\n",
	       __func__, ch_id, len, data);
}

void register_miscdevice(void)
{
	apu_ctrl_register_channel(APU_CTRL_MSG_TEST0, apu_ctrl_msg_handler,
				  NULL, test0_recv_buf, 256);
	apu_ctrl_register_channel(APU_CTRL_MSG_TEST1, apu_ctrl_msg_handler,
				  NULL, test1_recv_buf, 256);

	misc.minor = MISC_DYNAMIC_MINOR;
	misc.fops = &apu_ctrl_fops;
	misc.name = "apu_ctrl_rpmsg";
	misc.parent = ctldev->dev;

	misc_register(&misc);
}

void unregister_miscdevice(void)
{
	apu_ctrl_unregister_channel(APU_CTRL_MSG_TEST0);
	apu_ctrl_unregister_channel(APU_CTRL_MSG_TEST1);

	misc_deregister(&misc);
}

#else /* APU_CTRL_RPMSG_TEST */

void register_miscdevice(void) { }
void unregister_miscdevice(void) { }

#endif /* APU_CTRL_RPMSG_TEST */

int apu_ctrl_send_msg(u32 ch_id, void *data, unsigned int len,
		      unsigned int timeout)
{
	struct rpmsg_endpoint *ept =
			((struct apu_ctrl_rpmsg *)ctldev->priv)->ept;
	struct ctrl_msg_channel *ch = &ctldev->ch[ch_id];
	struct apu_ctrl_msg msg;
	int ret;

	if (!initialized || !ctldev) {
		pr_err("%s: apu_ctrl_rpmsg dirver is not initialized\n",
		       __func__);
		return -EINVAL;
	}

	if (ch_id >= APU_CTRL_MSG_NUM) {
		pr_err("%s: invalid ctrl msg channel id=%d\n", __func__, ch_id);
		return -EINVAL;
	}

	if (len > APU_CTRL_MSG_MAX_SIZE) {
		pr_err("%s: message too long, len=%d\n", __func__, len);
		return -EINVAL;
	}

	msg.ch_id = ch_id;
	msg.len = len;
	memcpy(msg.data, data, len);

	mutex_lock(&ctldev->send_lock);

	ret = rpmsg_send(ept, (void *)&msg, len + APU_CTRL_MSG_HDR_SIZE);
	if (ret) {
		pr_err("%s: failed to send msg. ch_id=%d, len=%d\n", __func__,
		       ch_id, len);
	}

	if (timeout > 0) {
		ret = wait_for_completion_interruptible_timeout(&ch->comp,
				msecs_to_jiffies(timeout));

		if (ret < 0) {
			pr_err("%s: waiting for ack interrupted, ret=%d\n",
			       __func__, ret);
			goto unlock;
		}

		if (ret == 0) {
			pr_err("%s: waiting for ack timeout.\n", __func__);
			ret = -ETIMEDOUT;
			goto unlock;
		}

		ret = 0;
	}

unlock:
	mutex_unlock(&ctldev->send_lock);

	return ret;
}
EXPORT_SYMBOL(apu_ctrl_send_msg);

int apu_ctrl_recv_msg(u32 ch_id)
{
	struct ctrl_msg_channel *ch = &ctldev->ch[ch_id];
	int ret;

	if (!initialized || !ctldev) {
		pr_err("%s: apu_ctrl_rpmsg dirver is not initialized\n",
		       __func__);
		return -EINVAL;
	}

	if (ch_id >= APU_CTRL_MSG_NUM) {
		pr_err("%s: invalid virtual channel id=%d\n", __func__, ch_id);
		return -EINVAL;
	}

	ret = wait_for_completion_interruptible(&ch->comp);

	if (ret < 0) {
		pr_err("%s: waiting for ack interrupted, ret=%d\n",
		       __func__, ret);
		return ret;
	}

	return 0;
}
EXPORT_SYMBOL(apu_ctrl_recv_msg);

static int apu_ctrl_rpmsg_callback(struct rpmsg_device *rpdev, void *data,
				   int len, void *priv, u32 src)
{
	struct apu_ctrl_msg *msg = data;
	unsigned int ch_id = msg->ch_id;
	unsigned int msg_len = msg->len;
	struct ctrl_msg_channel *ch = &ctldev->ch[ch_id];

	if (!initialized || !ctldev) {
		pr_err("%s: apu_ctrl_rpmsg dirver is not initialized\n",
		       __func__);
		return -ENODEV;
	}

	if (ch_id >= APU_CTRL_MSG_NUM) {
		pr_err("%s: invalid apu ctrl channel id=%d\n", __func__, ch_id);
		return -EINVAL;
	}

	pr_err("%s: ch_id=%d, len=%d, buf=%p, handler=%p, size=%d\n",
		__func__, ch_id, msg_len, ch->recv_buf, ch->handler,
	       ch->recv_buf_size);

	mutex_lock(&ch->lock);

	if (!ch->recv_buf || !ch->recv_buf_size)
		goto ack_comp;

	if (msg_len > ch->recv_buf_size) {
		pr_warn("%s: receive over-sized message, ch_id=%d, size=%d\n",
			__func__, ch_id, msg_len);
		msg_len = ch->recv_buf_size;
	}

	memcpy(ch->recv_buf, msg->data, msg_len);

	if (ch->handler)
		ch->handler(ch_id, ch->priv, ch->recv_buf, msg_len);

ack_comp:
	complete(&ch->comp);

	mutex_unlock(&ch->lock);

	return 0;
}

int apu_ctrl_register_channel(u32 ch_id, ctrl_msg_handler handler, void *priv,
			      void *recv_buf, unsigned int recv_buf_size)
{
	struct ctrl_msg_channel *ch = &ctldev->ch[ch_id];

	if (!initialized || !ctldev) {
		pr_err("%s: apu_ctrl_rpmsg dirver is not initialized\n",
		       __func__);
		return -ENODEV;
	}

	if (ch_id >= APU_CTRL_MSG_NUM) {
		pr_err("%s: invalid ctrl msg ch id=%d\n", __func__, ch_id);
		return -EINVAL;
	}

	mutex_lock(&ch->lock);
	if (ch->handler) {
		pr_err("%s: ch_id=%d already registered\n", __func__, ch_id);
		mutex_unlock(&ch->lock);
		return -EBUSY;
	}

	pr_err("%s: id=%d, handler=%p, priv=%p, recv_buf=%p, size=%d\n",
	       __func__, ch_id, handler, priv, recv_buf, recv_buf_size);

	ch->handler = handler;
	ch->priv = priv;
	ch->recv_buf = recv_buf;
	ch->recv_buf_size = recv_buf_size;

	mutex_unlock(&ch->lock);

	return 0;
}
EXPORT_SYMBOL(apu_ctrl_register_channel);

void apu_ctrl_unregister_channel(u32 ch_id)
{
	struct ctrl_msg_channel *ch = &ctldev->ch[ch_id];

	if (!initialized || !ctldev || ch_id >= APU_CTRL_MSG_NUM)
		return;

	mutex_lock(&ch->lock);
	ch->handler = NULL;
	ch->priv = NULL;
	ch->recv_buf = NULL;
	ch->recv_buf_size = 0;
	mutex_unlock(&ch->lock);
}
EXPORT_SYMBOL(apu_ctrl_unregister_channel);

static struct rpmsg_endpoint *
apu_ctrl_create_ept(struct rpmsg_device *rpdev)
{
	struct rpmsg_channel_info chinfo = {};

	strscpy(chinfo.name, rpdev->id.name, RPMSG_NAME_SIZE);
	chinfo.src = rpdev->src;
	chinfo.dst = RPMSG_ADDR_ANY;

	return rpmsg_create_ept(rpdev, apu_ctrl_rpmsg_callback, NULL, chinfo);
}

static int apu_ctrl_rpmsg_probe(struct rpmsg_device *rpdev)
{
	struct device *dev = &rpdev->dev;
	struct apu_ctrl_rpmsg *ctrl_rpmsg;
	struct apu_ctrl_dev *ctrl_dev;
	int i, ret;

	ctrl_rpmsg = devm_kzalloc(dev, sizeof(*ctrl_rpmsg), GFP_KERNEL);
	if (!ctrl_rpmsg)
		return -ENOMEM;

	ctrl_dev = devm_kzalloc(dev, sizeof(*ctrl_dev), GFP_KERNEL);
	if (!ctrl_dev)
		return -ENOMEM;

	ctrl_dev->dev = dev;
	ctrl_dev->priv = ctrl_rpmsg;
	dev_set_drvdata(dev, ctrl_dev);

	ctrl_rpmsg->rpdev = rpdev;
	ctrl_rpmsg->ept = apu_ctrl_create_ept(rpdev);

	mutex_init(&ctrl_dev->send_lock);
	for (i = 0; i < APU_CTRL_MSG_NUM; i++) {
		mutex_init(&ctrl_dev->ch[i].lock);
		init_completion(&ctrl_dev->ch[i].comp);
	}

	ctldev = ctrl_dev;
	initialized = true;

	register_miscdevice();

	ret = apusys_post_init();
	if (ret) {
		pr_err("%s: apusys_post_init fail, ret=%d\n", __func__, ret);
		goto err_out;
	}

	return 0;

err_out:
	unregister_miscdevice();
	return ret;
}

static void apu_ctrl_rpmsg_remove(struct rpmsg_device *rpdev)
{
	struct apu_ctrl_dev *ctrl_dev = dev_get_drvdata(&rpdev->dev);
	struct apu_ctrl_rpmsg *ctrl_rpmsg = ctrl_dev->priv;

	apusys_post_exit();

	unregister_miscdevice();
	pr_err("%s: %d\n", __func__, __LINE__);

	ctldev = NULL;
	initialized = false;
	pr_err("%s: %d\n", __func__, __LINE__);

	rpmsg_destroy_ept(ctrl_rpmsg->ept);
	pr_err("%s: %d\n", __func__, __LINE__);
}

static const struct of_device_id apu_ctrl_rpmsg_of_match[] = {
	{ .compatible = "mediatek,apu-ctrl-rpmsg", },
	{ },
};
MODULE_DEVICE_TABLE(of, apu_ctrl_rpmsg_of_match);

static struct rpmsg_driver apu_ctrl_rpmsg_driver = {
	.drv	= {
		.name	= "apu-ctrl-rpmsg",
		.of_match_table = apu_ctrl_rpmsg_of_match,
	},
	.probe	= apu_ctrl_rpmsg_probe,
	.remove	= apu_ctrl_rpmsg_remove,
};

static int apu_ctrl_rpmsg_init(void)
{
	int ret;

	ret = register_rpmsg_driver(&apu_ctrl_rpmsg_driver);
	if (ret)
		pr_err("%s: failed to register apu_ctrl_rpmsg driver\n",
		       __func__);

	return ret;
}
module_init(apu_ctrl_rpmsg_init);

static void __exit apu_ctrl_rpmsg_exit(void)
{
	unregister_rpmsg_driver(&apu_ctrl_rpmsg_driver);
}
module_exit(apu_ctrl_rpmsg_exit);

MODULE_LICENSE("GPL");
