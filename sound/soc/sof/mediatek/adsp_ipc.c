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

int trace_boot_event;

/* DSP MBOX driver */
static struct mbox_chan *adsp_mbox_xlate(struct mbox_controller *mbox,
					const struct of_phandle_args *sp)
{
	return &mbox->chans[sp->args[0]];
}

static irqreturn_t adsp_ipi_irq_handler(int irq, void *data)
{
	struct mbox_chan *ch = (struct mbox_chan *)data;
	struct adsp_mbox_ch_info *ch_info = ch->con_priv;
	u32 id = ch_info->id;
	u32 op = *(u32 *)DSP_MBOX_OUT_CMD(id);

	if(2 == id)
		trace_boot_event = *(u32 *)DSP_MBOX_OUT_MSG0(2);
	*(u32 *)DSP_RG_INT2CIRQ |= (1 << 2); /* clear DSP->CPU wakeup int */
	*(u32 *)DSP_MBOX_OUT_CMD_CLR(id) = op; /* clear DSP->CPU int */

	return IRQ_WAKE_THREAD;
}

static irqreturn_t adsp_ipi_handler(int irq, void *data)
{
	struct mbox_chan *ch = (struct mbox_chan *)data;
	struct adsp_mbox_ch_info *ch_info = ch->con_priv;
	if(2 == ch_info->id)
		printk("ipc: firmware initiated, msg:0x%x \n", trace_boot_event);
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

	irq = platform_get_irq_byname(pdev, name);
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

int adsp_mbox_init(struct snd_sof_dev *sdev)
{
	struct device *dev = sdev->dev;
	struct adsp_priv *priv = sdev->pdata->hw_pdata;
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

static void adsp_ipi_recv(struct mbox_client *c, void *mssg)
{
	struct mtk_adsp_ipi *ipi = container_of(c, struct mtk_adsp_ipi, cl);

	if (ipi->ops && ipi->ops->handle_recv)
		ipi->ops->handle_recv(ipi);
}

void adsp_ipi_send(struct snd_sof_dev *sdev, int idx, uint32_t op)
{
	struct adsp_priv *priv = sdev->pdata->hw_pdata;
	struct adsp_mbox_ch_info *ch_info = priv->ipi[idx].chan->con_priv;

	ch_info->ipi_op_val = op;
	mbox_send_message(priv->ipi[idx].chan, NULL);
}

void adsp_ipi_request(struct snd_sof_dev *sdev, int idx, struct mtk_adsp_ipi_ops *ops)
{
	struct adsp_priv *priv = sdev->pdata->hw_pdata;
	struct mbox_client *cl;

	cl = &priv->ipi[idx].cl;
	cl->dev = sdev->dev;
	cl->tx_block = false;
	cl->knows_txdone = false;
	cl->tx_prepare = NULL;
	cl->rx_callback = adsp_ipi_recv;

	priv->ipi[idx].chan = mbox_request_channel(cl, idx);
	priv->ipi[idx].ops = ops;
	priv->ipi[idx].private_data = priv;
}

void *adsp_ipi_get_data(struct mtk_adsp_ipi *ipi)
{
	if (!ipi)
		return NULL;

	return ipi->private_data;
}

