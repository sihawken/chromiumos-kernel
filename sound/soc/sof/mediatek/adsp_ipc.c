/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Copyright 2021 Mediatek
 *
 * Header file for the DSP IPC implementation
 */
#include <linux/firmware.h>
#include <linux/of_platform.h>
#include <linux/of_address.h>
#include <linux/of_irq.h>
#include <linux/mailbox_controller.h>
#include <linux/mailbox_client.h>

#include <linux/module.h>
#include <sound/sof.h>
#include <sound/sof/xtensa.h>
#include "adsp_ipc.h"
#include "adsp_reg.h"
#include "adsp_helper.h"

/* DSP memories */
#define MBOX_OFFSET	0x23000
#define MBOX_SIZE	0x1000 // memory.h in sof fw

#define ADSP_IPI_MBOX_REQ 0
#define ADSP_IPI_MBOX_RSP 1

#define ADSP_IPI_OP_REQ 0x1
#define ADSP_IPI_OP_RSP 0x2

/* DSP MBOX driver */

static struct mbox_chan *adsp_mbox_xlate(struct mbox_controller *mbox,
					const struct of_phandle_args *sp)
{
	return &mbox->chans[sp->args[0]];
}

static irqreturn_t adsp_ipi_irq_handler(int irq, void *data)
{
	// TODO
	struct mbox_chan *ch = (struct mbox_chan *)data;
	struct adsp_mbox_ch_info *ch_info = ch->con_priv;
	u32 id = ch_info->id;

	u32 op = *(u32 *)DSP_MBOX_OUT_CMD(id);
	
	printk("[%s][%d] Allen TRACE op %x  \n",__FUNCTION__,__LINE__,op);
	// TODO
	//*(u32 *)ADSP_SW_INT_SET |= (1 << 2); /* clear DSP->CPU wakeup int */
	*(u32 *)DSP_MBOX_OUT_CMD_CLR(id) = op; /* clear DSP->CPU int */

	return IRQ_WAKE_THREAD;
}

static irqreturn_t adsp_ipi_handler(int irq, void *data)
{
	// TODO
	struct mbox_chan *ch = (struct mbox_chan *)data;
	struct adsp_mbox_ch_info *ch_info = ch->con_priv;

	mbox_chan_received_data(ch, ch_info);
	return IRQ_HANDLED;
}

static int adsp_mbox_startup(struct mbox_chan *chan)
{
	struct adsp_mbox_ch_info *ch_info = chan->con_priv;
	struct device *dev = chan->mbox->dev;
	struct snd_sof_dev *sdev;
	struct platform_device *pdev;
	int ret;
	int irq;
	char name[6] = {'m', 'b', 'o', 'x', ' ', 0};


	sdev = ch_info->priv->sdev;
	pdev = container_of(sdev->dev, struct platform_device, dev);

	name[4] = '0' + ch_info->id;
	
	printk("[%s][%d] Allen TRACE mbox : %c \n",__FUNCTION__,__LINE__,name[4]);
	irq = platform_get_irq_byname(pdev, name);

	printk("[%s][%d] Allen TRACE irq : %d \n",__FUNCTION__,__LINE__,irq);
	if (irq < 0) {
		dev_err(sdev->dev, "Failed to get ipc irq\n");
		return -ENODEV;
	}

	ret = devm_request_threaded_irq(dev, irq,
					adsp_ipi_irq_handler, adsp_ipi_handler,
					IRQF_TRIGGER_NONE, name,
					chan);
	if (ret < 0) {
		dev_err(dev, "failed to request irq %d\n", irq);
	}

	return ret;
}

static void adsp_mbox_shutdown(struct mbox_chan *chan)
{
	return;
}

static int adsp_mbox_send_data(struct mbox_chan *chan, void *data)
{
	struct adsp_mbox_ch_info *ch_info = chan->con_priv;

	// TODO
	*(u32 *)DSP_MBOX_IN_CMD(ch_info->id) = ch_info->ipi_op_val;

	return 0;
}

static bool adsp_mbox_last_tx_done(struct mbox_chan *chan)
{
	return true;
}

static const struct mbox_chan_ops adsp_mbox_chan_ops = {
	.send_data	= adsp_mbox_send_data,
	.startup	= adsp_mbox_startup,
	.shutdown	= adsp_mbox_shutdown,
	.last_tx_done	= adsp_mbox_last_tx_done,
};

static int adsp_mbox_init(struct snd_sof_dev *sdev)
{
	struct device *dev = sdev->dev;
	struct mt8192_priv *priv = sdev->pdata->hw_pdata;
	struct mbox_controller *mbox;
	int ret;
	int i;

	mbox = devm_kzalloc(dev, sizeof(*mbox), GFP_KERNEL);
	if (!mbox)
		return -ENOMEM;

	priv->adsp_mbox = mbox;
	mbox->dev = dev;
	mbox->ops = &adsp_mbox_chan_ops;
	mbox->txdone_irq = false;
	mbox->txdone_poll = true;
	mbox->of_xlate = adsp_mbox_xlate;
	mbox->num_chans = DSP_MBOX_NUM;
	mbox->chans = devm_kcalloc(mbox->dev, mbox->num_chans,
				sizeof(*mbox->chans), GFP_KERNEL);
	if (!mbox->chans) {
		dev_err(dev, "error: alloc memory for mbox chan\n");
		return -ENOMEM;
	}


	for (i = 0; i < mbox->num_chans; i++) {
		struct adsp_mbox_ch_info *ch_info;

		ch_info = devm_kzalloc(mbox->dev, sizeof(*ch_info), GFP_KERNEL);
		if (!ch_info) {
			dev_err(dev, "error: alloc memory for mbox chan %d data\n", i);
			return -ENOMEM;
		} else {
			ch_info->id = i;
			ch_info->priv = priv;
			mbox->chans[i].con_priv = ch_info;
		}
	}

	ret = mbox_controller_register(mbox);
	if (ret < 0) {
		dev_err(dev, "error: failed to register mailbox:%d\n", ret);
		return ret;
	}

	return ret;
}

/* DSP SOF IPC API */

static void mt8192_ipi_recv(struct mbox_client *c, void *mssg)
{
	struct mtk_adsp_ipi *ipi = container_of(c, struct mtk_adsp_ipi, cl);

	if (ipi->ops && ipi->ops->handle_recv)
		ipi->ops->handle_recv(ipi);
}

static void mt8192_ipi_send(struct snd_sof_dev *sdev, int idx, uint32_t op)
{
	struct mt8192_priv *priv = sdev->pdata->hw_pdata;
	struct adsp_mbox_ch_info *ch_info = priv->ipi[idx].chan->con_priv;

	ch_info->ipi_op_val = op;
	
	printk("[%s][%d] Allen TRACE  op %x \n",__FUNCTION__,__LINE__,op);
	mbox_send_message(priv->ipi[idx].chan, NULL);
}

static void mt8192_ipi_request(struct snd_sof_dev *sdev, int idx, struct mtk_adsp_ipi_ops *ops)
{
	struct mt8192_priv *priv = sdev->pdata->hw_pdata;
	struct mbox_client *cl;

	cl = &priv->ipi[idx].cl;
	cl->dev = sdev->dev;
	cl->tx_block = false;
	cl->knows_txdone = false;
	cl->tx_prepare = NULL;
	cl->rx_callback = mt8192_ipi_recv;

	priv->ipi[idx].chan = mbox_request_channel(cl, idx);
	priv->ipi[idx].ops = ops;
	priv->ipi[idx].private_data = priv;
}

static inline void *mt8192_ipi_get_data(struct mtk_adsp_ipi *ipi)
{
	if (!ipi)
		return NULL;

	return ipi->private_data;
}

static void mt8192_get_reply(struct snd_sof_dev *sdev)
{
	struct snd_sof_ipc_msg *msg = sdev->msg;
	struct sof_ipc_reply reply;
	int ret = 0;

	if (!msg) {
		dev_warn(sdev->dev, "unexpected ipc interrupt\n");
		return;
	}

	/* get reply */
	sof_mailbox_read(sdev, sdev->host_box.offset, &reply, sizeof(reply));

	if (reply.error < 0) {
		memcpy(msg->reply_data, &reply, sizeof(reply));
		ret = reply.error;
	} else {
		/* reply has correct size? */
		if (reply.hdr.size != msg->reply_size) {
			dev_err(sdev->dev, "error: reply expected %zu got %u bytes\n",
				msg->reply_size, reply.hdr.size);
			ret = -EINVAL;
		}

		/* read the message */
		if (msg->reply_size > 0)
			sof_mailbox_read(sdev, sdev->host_box.offset,
					 msg->reply_data, msg->reply_size);
	}

	msg->reply_error = ret;
}

static void mt8192_dsp_handle_reply(struct mtk_adsp_ipi *ipi)
{
	struct mt8192_priv *priv = mt8192_ipi_get_data(ipi);
	unsigned long flags;

	spin_lock_irqsave(&priv->sdev->ipc_lock, flags);
	mt8192_get_reply(priv->sdev);
	snd_sof_ipc_reply(priv->sdev, 0);
	spin_unlock_irqrestore(&priv->sdev->ipc_lock, flags);
}

static void mt8192_dsp_handle_request(struct mtk_adsp_ipi *ipi)
{
	struct mt8192_priv *priv = mt8192_ipi_get_data(ipi);
	u32 p; /* panic code */

	/* Read the message from the debug box. */
	sof_mailbox_read(priv->sdev, priv->sdev->debug_box.offset + 4, &p, sizeof(p));

	/* Check to see if the message is a panic code (0x0dead***) */
	if ((p & SOF_IPC_PANIC_MAGIC_MASK) == SOF_IPC_PANIC_MAGIC)
		snd_sof_dsp_panic(priv->sdev, p);
	else {
		snd_sof_ipc_msgs_rx(priv->sdev);

		/* tell DSP cmd is done */
		mt8192_ipi_send(priv->sdev, ADSP_IPI_MBOX_RSP, ADSP_IPI_OP_RSP);
	}
}

static struct mtk_adsp_ipi_ops mt8192_ipi_dsp_reply = {
	.handle_recv		= mt8192_dsp_handle_reply,
};

static struct mtk_adsp_ipi_ops mt8192_ipi_dsp_request = {
	.handle_recv		= mt8192_dsp_handle_request,
};

int mt8192_send_msg(struct snd_sof_dev *sdev, struct snd_sof_ipc_msg *msg)
{
	
	printk("[%s][%d] Allen TRACE   \n",__FUNCTION__,__LINE__);
	sof_mailbox_write(sdev, sdev->host_box.offset, msg->msg_data,
			  msg->msg_size);
	
	printk("[%s][%d] Allen TRACE   \n",__FUNCTION__,__LINE__);
	mt8192_ipi_send(sdev, ADSP_IPI_MBOX_REQ, ADSP_IPI_OP_REQ);

	return 0;
}

int mt8192_get_mailbox_offset(struct snd_sof_dev *sdev)
{
	return MBOX_OFFSET;
}

int mt8192_get_window_offset(struct snd_sof_dev *sdev, u32 id)
{
	return MBOX_OFFSET;
}

int mt8192_ipi_init(struct snd_sof_dev *sdev)
{
	int ret;
	ret = adsp_mbox_init(sdev);
	if (ret < 0) {
		dev_err(sdev->dev, "error: failed to init adsp ipi device:%d\n", ret);
		return ret;
	}

	mt8192_ipi_request(sdev, 0, &mt8192_ipi_dsp_reply);
	mt8192_ipi_request(sdev, 1, &mt8192_ipi_dsp_request);
	return ret;
}
