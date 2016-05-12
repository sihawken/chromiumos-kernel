/*
 * Copyright (c) 2016 The Linux Foundation. All rights reserved.
 *
 * Permission to use, copy, modify, and/or distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

#include <linux/dma-mapping.h>
#include <linux/types.h>
#include <linux/module.h>
#include <linux/mm.h>
#include <linux/delay.h>
#include <sound/soc.h>

#include "ipq4019-mbox.h"

/* When the mailbox operation is started, the mailbox would get one descriptor
 * for the current data transfer and prefetch one more descriptor. When less
 * than 3 descriptors are configured, then it is possible that before the CPU
 * handles the interrupt, the mailbox could check the pre fetched descriptor
 * and stop the DMA transfer.
 * To handle this, the design is use multiple descriptors, but they would
 * point to the same buffer address. This way  more number of descriptors
 * would satisfy the mbox requirement, and reusing the buffer address would
 * satisfy the upper layer's buffer requirement
 *
 * The value of 5 of repetition times was derived from trial and error testing
 * for minimum number of repetitions that would result in MBOX operations
 * without stopping.
 */
#define MBOX_MIN_DESC_NUM       3
#define MBOX_DESC_REPEAT_NUM    5

enum {
	CHN_DISABLED = 0x00,
	CHN_ENABLED = 0x01, /* from dtsi */
	CHN_STARTED = 0x02, /* dma inited */
	CHN_STATUS_DISABLE = 0xFF,
};

struct ipq4019_mbox_rt_priv *mbox_rtime[ADSS_MBOX_NR_CHANNELS];

u32 ipq4019_mbox_get_elapsed_size(u32 channel_id)
{
	struct ipq4019_mbox_desc *desc;
	unsigned int i, size_played = 0;
	u32 chan;
	u32 dir;

	chan = ipq4019_convert_id_to_channel(channel_id);
	dir = ipq4019_convert_id_to_dir(channel_id);

	desc = mbox_rtime[chan]->dir_priv[dir].dma_virt_head;

	for (i = 0; i < mbox_rtime[chan]->dir_priv[dir].ndescs; i++) {
		if (desc->OWN == 0) {
			desc->OWN = 1;
			desc->ei = 1;
			size_played += desc->size;
		}
		desc += 1;
	}

	return size_played;
}
EXPORT_SYMBOL(ipq4019_mbox_get_elapsed_size);

u32 ipq4019_mbox_get_played_offset(u32 channel_id)
{
	struct ipq4019_mbox_desc *desc, *prev, *last_played;
	struct ipq4019_mbox_rt_dir_priv *mbox_cb;
	unsigned int ndescs, i;
	u32 chan;
	u32 dir;
	u32 desc_own;
	u32 played_size;

	chan = ipq4019_convert_id_to_channel(channel_id);
	dir = ipq4019_convert_id_to_dir(channel_id);

	if (!mbox_rtime[chan])
		return 0;

	mbox_cb = &mbox_rtime[chan]->dir_priv[dir];

	ndescs = mbox_cb->ndescs;
	played_size = 0;
	last_played = NULL;

	/* Point to the last desc */
	prev = &mbox_cb->dma_virt_head[ndescs - 1];
	desc_own = prev->OWN;

	/* Point to the first desc */
	desc = &mbox_cb->dma_virt_head[0];

	for (i = 0; i < ndescs; i++) {
		if (prev->OWN == 0) {
			if (i == (ndescs - 1)) {
				if (desc_own == 1)
					last_played = desc;
			} else if (desc->OWN == 1) {
				last_played = desc;
			}
			prev->OWN = 1;
			prev->ei = 1;
		}
		prev = desc;
		desc += 1;
	}

	if (last_played) {
		desc = &mbox_cb->dma_virt_head[0];
		played_size = last_played->BufPtr - desc->BufPtr;
	} else {
		pr_debug("last played buf not found chan:%u dir:%u\n",
				chan, dir);
		mbox_cb->last_played_is_null++;
	}

	return played_size;
}
EXPORT_SYMBOL(ipq4019_mbox_get_played_offset);

static int ipq4019_mbox_interrupt_ack(int channel_id, unsigned int mask)
{
	void __iomem *mbox_reg;
	unsigned int val;
	u32 chan;

	chan = ipq4019_convert_id_to_channel(channel_id);

	if (!mbox_rtime[chan])
		return -EINVAL;

	mbox_reg = mbox_rtime[chan]->mbox_reg_base;

	val = readl(mbox_reg + ADSS_MBOXn_MBOX_INT_STATUS_REG);
	val &= ~mask;
	writel(val, mbox_reg + ADSS_MBOXn_MBOX_INT_STATUS_REG);

	return 0;
}

int ipq4019_mbox_fifo_reset(int channel_id)
{
	void __iomem *mbox_reg;
	u32 chan, dir;

	chan = ipq4019_convert_id_to_channel(channel_id);
	dir = ipq4019_convert_id_to_dir(channel_id);

	if (!mbox_rtime[chan])
		return -EINVAL;

	mbox_reg = mbox_rtime[chan]->mbox_reg_base;

	switch (dir) {
	case PLAYBACK:
		writel(MBOX_FIFO_RESET_TX_INIT,
			 mbox_reg + ADSS_MBOXn_MBOX_FIFO_RESET_REG);
		break;
	case CAPTURE:
		writel(MBOX_FIFO_RESET_RX_INIT,
			 mbox_reg + ADSS_MBOXn_MBOX_FIFO_RESET_REG);
		break;
	}

	return 0;
}
EXPORT_SYMBOL(ipq4019_mbox_fifo_reset);

int ipq4019_mbox_dma_start(int channel_id)
{
	void __iomem *mbox_reg;
	u32 chan, dir;

	chan = ipq4019_convert_id_to_channel(channel_id);
	dir = ipq4019_convert_id_to_dir(channel_id);

	if (!mbox_rtime[chan])
		return -EINVAL;

	mbox_reg = mbox_rtime[chan]->mbox_reg_base;

	switch (dir) {
	case PLAYBACK:
		writel(ADSS_MBOXn_DMA_RX_CONTROL_START,
			mbox_reg + ADSS_MBOXn_MBOXn_DMA_RX_CONTROL_REG);
		break;

	case CAPTURE:
		writel(ADSS_MBOXn_DMA_TX_CONTROL_START,
			mbox_reg + ADSS_MBOXn_MBOXn_DMA_TX_CONTROL_REG);
		break;
	}

	return 0;
}
EXPORT_SYMBOL(ipq4019_mbox_dma_start);

int ipq4019_mbox_dma_resume(int channel_id)
{
	void __iomem *mbox_reg;
	u32 chan, dir;

	chan = ipq4019_convert_id_to_channel(channel_id);
	dir = ipq4019_convert_id_to_dir(channel_id);

	if (!mbox_rtime[chan])
		return -EINVAL;

	mbox_reg = mbox_rtime[chan]->mbox_reg_base;

	switch (dir) {
	case PLAYBACK:
		writel(ADSS_MBOXn_DMA_RX_CONTROL_RESUME,
			mbox_reg + ADSS_MBOXn_MBOXn_DMA_RX_CONTROL_REG);
		break;

	case CAPTURE:
		writel(ADSS_MBOXn_DMA_TX_CONTROL_RESUME,
			mbox_reg + ADSS_MBOXn_MBOXn_DMA_TX_CONTROL_REG);
		break;
	}

	return 0;
}
EXPORT_SYMBOL(ipq4019_mbox_dma_resume);

int ipq4019_mbox_dma_stop(int channel_id)
{
	void __iomem *mbox_reg;
	u32 chan, dir;

	chan = ipq4019_convert_id_to_channel(channel_id);
	dir = ipq4019_convert_id_to_dir(channel_id);

	if (!mbox_rtime[chan])
		return -EINVAL;

	mbox_reg = mbox_rtime[chan]->mbox_reg_base;

	switch (dir) {
	case PLAYBACK:
		writel(ADSS_MBOXn_DMA_RX_CONTROL_STOP,
			mbox_reg + ADSS_MBOXn_MBOXn_DMA_RX_CONTROL_REG);
		break;

	case CAPTURE:
		writel(ADSS_MBOXn_DMA_TX_CONTROL_STOP,
			mbox_reg + ADSS_MBOXn_MBOXn_DMA_TX_CONTROL_REG);
		break;
	}

	/*
	 * Delay for the dynamically calculated max time based on
	 * sample size, channel, sample rate + margin to ensure that the
	 * DMA engine will be truly idle.
	 */

	mdelay(10);

	return 0;

}
EXPORT_SYMBOL(ipq4019_mbox_dma_stop);

static bool ipq4019_is_other_chn_active(u32 chan, u32 dir)
{
	if (dir == PLAYBACK)
		return (test_bit(CHN_STARTED,
			&mbox_rtime[chan]->dir_priv[CAPTURE].status));
	else
		return (test_bit(CHN_STARTED,
			&mbox_rtime[chan]->dir_priv[PLAYBACK].status));
}

int ipq4019_mbox_dma_reset_swap(int channel_id)
{
	unsigned int val;
	void __iomem *mbox_reg;
	u32 chan;

	chan = ipq4019_convert_id_to_channel(channel_id);

	if (!mbox_rtime[chan])
		return -EINVAL;

	mbox_reg = mbox_rtime[chan]->mbox_reg_base;

	val = readl(mbox_reg + ADSS_MBOXn_MBOX_DMA_POLICY_REG);
	val &= ~(MBOX_DMA_POLICY_RXD_END_SWAP | MBOX_DMA_POLICY_RXD_16BIT_SWAP);

	writel(val, mbox_reg + ADSS_MBOXn_MBOX_DMA_POLICY_REG);

	return 0;
}
EXPORT_SYMBOL(ipq4019_mbox_dma_reset_swap);

int ipq4019_mbox_dma_swap(int channel_id, snd_pcm_format_t format)
{
	unsigned int val;
	void __iomem *mbox_reg;
	u32 chan;

	chan = ipq4019_convert_id_to_channel(channel_id);

	if (!mbox_rtime[chan])
		return -EINVAL;

	mbox_reg = mbox_rtime[chan]->mbox_reg_base;

	val = readl(mbox_reg + ADSS_MBOXn_MBOX_DMA_POLICY_REG);
	switch (format) {
	case SNDRV_PCM_FORMAT_S16_LE:
	case SNDRV_PCM_FORMAT_S16_BE:
		val |= MBOX_DMA_POLICY_RXD_16BIT_SWAP;
		break;
	case SNDRV_PCM_FORMAT_S24_3LE:
	case SNDRV_PCM_FORMAT_S24_3BE:
		val |= MBOX_DMA_POLICY_RXD_END_SWAP;
		break;
	default:
		/* Nothing to do */
		break;
	}
	writel(val, mbox_reg + ADSS_MBOXn_MBOX_DMA_POLICY_REG);

	return 0;
}
EXPORT_SYMBOL(ipq4019_mbox_dma_swap);

static void ipq4019_mbox_intr_en(int channel_id, unsigned int mask)
{
	void __iomem *mbox_reg;
	unsigned int val;
	u32 chan;

	chan = ipq4019_convert_id_to_channel(channel_id);
	mbox_reg = mbox_rtime[chan]->mbox_reg_base;
	val = readl(mbox_reg + ADSS_MBOXn_MBOX_INT_ENABLE_REG);
	val |= mask;
	writel(val, mbox_reg + ADSS_MBOXn_MBOX_INT_ENABLE_REG);
}

static void ipq4019_mbox_intr_disable(int channel_id, unsigned int mask)
{
	void __iomem *mbox_reg;
	unsigned int val;
	u32 chan;

	chan = ipq4019_convert_id_to_channel(channel_id);
	mbox_reg = mbox_rtime[chan]->mbox_reg_base;
	val = readl(mbox_reg + ADSS_MBOXn_MBOX_INT_ENABLE_REG);
	val &= ~mask;
	writel(val, mbox_reg + ADSS_MBOXn_MBOX_INT_ENABLE_REG);
}

int ipq4019_mbox_dma_prepare(int channel_id)
{
	struct ipq4019_mbox_desc *desc;
	unsigned int val;
	void __iomem *mbox_reg;
	dma_addr_t phys_addr;
	u32 chan, dir;

	chan = ipq4019_convert_id_to_channel(channel_id);
	dir = ipq4019_convert_id_to_dir(channel_id);

	if (!mbox_rtime[chan])
		return -EINVAL;

	mbox_reg = mbox_rtime[chan]->mbox_reg_base;

	/* do not reset DMA registers if the other direction is active */
	if (!ipq4019_is_other_chn_active(chan, dir)) {

		val = readl(mbox_reg + ADSS_MBOXn_MBOX_DMA_POLICY_REG);
		val |= MBOX_DMA_POLICY_SW_RESET;
		writel(val, mbox_reg + ADSS_MBOXn_MBOX_DMA_POLICY_REG);

		mdelay(10);

		val &= ~MBOX_DMA_POLICY_SW_RESET;
		writel(val, mbox_reg + ADSS_MBOXn_MBOX_DMA_POLICY_REG);
	}

	desc = mbox_rtime[chan]->dir_priv[dir].dma_virt_head;
	phys_addr = mbox_rtime[chan]->dir_priv[dir].dma_phys_head;
	val = readl(mbox_reg + ADSS_MBOXn_MBOX_DMA_POLICY_REG);

	if (dir == PLAYBACK) {
		/* Request the DMA channel to the controller */

		val |= MBOX_DMA_POLICY_RX_INT_TYPE;
		writel(val, mbox_reg + ADSS_MBOXn_MBOX_DMA_POLICY_REG);

		/* The direction is indicated from the DMA engine perspective
		 * i.e. we'll be using the RX registers for Playback and
		 * the TX registers for capture */
		val = readl(mbox_reg + ADSS_MBOXn_MBOX_DMA_POLICY_REG);
		val |= ADSS_MBOX_DMA_POLICY_SRAM_AC(phys_addr);
		writel(val, mbox_reg + ADSS_MBOXn_MBOX_DMA_POLICY_REG);

		writel(phys_addr & 0xfffffff,
			mbox_reg + ADSS_MBOXn_MBOXn_DMA_RX_DESCRIPTOR_BASE_REG);

		ipq4019_mbox_intr_en(channel_id,
			MBOX_INT_ENABLE_RX_DMA_COMPLETE);
	} else {

		val |= MBOX_DMA_POLICY_TX_INT_TYPE |
			ADSS_MBOX_DMA_POLICY_TX_FIFO_THRESHOLD(6);

		writel(val, mbox_reg + ADSS_MBOXn_MBOX_DMA_POLICY_REG);

		val = readl(mbox_reg + ADSS_MBOXn_MBOX_DMA_POLICY_REG);
		val |= ADSS_MBOX_DMA_POLICY_SRAM_AC(phys_addr);
		writel(val, mbox_reg + ADSS_MBOXn_MBOX_DMA_POLICY_REG);

		writel(phys_addr & 0xfffffff,
			mbox_reg + ADSS_MBOXn_MBOXn_DMA_TX_DESCRIPTOR_BASE_REG);

		ipq4019_mbox_intr_en(channel_id,
			MBOX_INT_ENABLE_TX_DMA_COMPLETE);
	}

	return 0;
}
EXPORT_SYMBOL(ipq4019_mbox_dma_prepare);

int ipq4019_mbox_form_ring(int channel_id, dma_addr_t baseaddr,
				int period_bytes, int bufsize)
{
	struct ipq4019_mbox_desc *desc, *_desc_p;
	dma_addr_t desc_p, baseaddr_const;
	unsigned int i, ndescs;
	u32 chan, dir;

	chan = ipq4019_convert_id_to_channel(channel_id);
	dir = ipq4019_convert_id_to_dir(channel_id);

	if (!mbox_rtime[chan])
		return -EINVAL;

	ndescs = DIV_ROUND_UP(bufsize, period_bytes);

	if (ndescs < MBOX_MIN_DESC_NUM)
		ndescs *= MBOX_DESC_REPEAT_NUM;

	desc = dma_alloc_coherent(mbox_rtime[chan]->dir_priv[dir].dev,
				(ndescs * sizeof(struct ipq4019_mbox_desc)),
				&desc_p, GFP_KERNEL);
	if (!desc) {
		pr_err("Mem alloc failed for MBOX DMA desc\n");
		return -EINVAL;
	}

	memset(desc, 0, ndescs * sizeof(struct ipq4019_mbox_desc));
	mbox_rtime[chan]->dir_priv[dir].ndescs = ndescs;
	mbox_rtime[chan]->dir_priv[dir].dma_virt_head = desc;
	mbox_rtime[chan]->dir_priv[dir].dma_phys_head = desc_p;
	_desc_p = (struct ipq4019_mbox_desc *)desc_p;

	baseaddr_const = baseaddr;

	for (i = 0; i < ndescs; i++) {

		desc->OWN = 1;
		desc->ei = 1;
		desc->rsvd1 = desc->rsvd2 = desc->rsvd3 = desc->EOM = 0;
		desc->BufPtr = (baseaddr & 0xfffffff);
		desc->NextPtr =
			(dma_addr_t)(&_desc_p[(i + 1) % ndescs]) & 0xfffffff;
		desc->size = period_bytes;
		desc->length = desc->size;
		baseaddr += period_bytes;
		if (baseaddr >= (baseaddr_const + bufsize)) {
			if (bufsize % period_bytes)
				desc->size = bufsize % period_bytes;
			else
				desc->size = period_bytes;

			baseaddr = baseaddr_const;
		}
		desc += 1;
	}

	return 0;
}
EXPORT_SYMBOL(ipq4019_mbox_form_ring);

int ipq4019_mbox_dma_release(int channel_id)
{
	u32 chan, dir;

	chan = ipq4019_convert_id_to_channel(channel_id);
	dir = ipq4019_convert_id_to_dir(channel_id);

	if (test_bit(CHN_STARTED, &mbox_rtime[chan]->dir_priv[dir].status)) {
		ipq4019_mbox_intr_disable(channel_id,
				(MBOX_INT_ENABLE_TX_DMA_COMPLETE |
					MBOX_INT_ENABLE_RX_DMA_COMPLETE));
		if (mbox_rtime[chan]->dir_priv[dir].dma_virt_head) {
			dma_free_coherent(mbox_rtime[chan]->dir_priv[dir].dev,
				(mbox_rtime[chan]->dir_priv[dir].ndescs *
					sizeof(struct ipq4019_mbox_desc)),
				mbox_rtime[chan]->dir_priv[dir].dma_virt_head,
				mbox_rtime[chan]->dir_priv[dir].dma_phys_head);

			mbox_rtime[chan]->dir_priv[dir].dma_virt_head = NULL;
		}
		clear_bit(CHN_STARTED,
				&mbox_rtime[chan]->dir_priv[dir].status);
		return 0;
	}

	return -ENXIO;
}
EXPORT_SYMBOL(ipq4019_mbox_dma_release);

static irqreturn_t ipq4019_mbox_dma_irq(int irq, void *dev_id)
{
	u32 ret = IRQ_NONE;
	unsigned int status;
	struct ipq4019_mbox_rt_priv *curr_rtime = dev_id;

	status = readl(curr_rtime->mbox_reg_base +
			ADSS_MBOXn_MBOX_INT_STATUS_REG);

	if (status & MBOX_INT_STATUS_RX_DMA_COMPLETE) {
		ipq4019_mbox_interrupt_ack(
			curr_rtime->dir_priv[PLAYBACK].channel_id,
			MBOX_INT_STATUS_RX_DMA_COMPLETE);

		if (curr_rtime->dir_priv[PLAYBACK].callback)
			curr_rtime->dir_priv[PLAYBACK].callback(irq,
				curr_rtime->dir_priv[PLAYBACK].dai_priv);
		ret = IRQ_HANDLED;
	}

	if (status & MBOX_INT_STATUS_TX_DMA_COMPLETE) {
		ipq4019_mbox_interrupt_ack(
			curr_rtime->dir_priv[CAPTURE].channel_id,
			MBOX_INT_STATUS_TX_DMA_COMPLETE);

		if (curr_rtime->dir_priv[CAPTURE].callback)
			curr_rtime->dir_priv[CAPTURE].callback(irq,
				curr_rtime->dir_priv[CAPTURE].dai_priv);
		ret = IRQ_HANDLED;
	}

	if (status & (MBOX_INT_STATUS_RX_UNDERFLOW |
			MBOX_INT_STATUS_RX_FIFO_UNDERFLOW)) {
		curr_rtime->dir_priv[PLAYBACK].err_stats++;
		ret = IRQ_HANDLED;
	}

	if (status & (MBOX_INT_STATUS_TX_OVERFLOW |
			MBOX_INT_STATUS_TX_FIFO_OVERFLOW)) {
		curr_rtime->dir_priv[CAPTURE].err_stats++;
		ret = IRQ_HANDLED;
	}

	return ret;
}

int ipq4019_mbox_dma_init(struct device *dev, int channel_id,
			irq_handler_t callback, void *private_data)
{
	u32 chan;
	u32 dir;
	struct ipq4019_mbox_rt_dir_priv *mbox_cb;

	chan = ipq4019_convert_id_to_channel(channel_id);
	dir = ipq4019_convert_id_to_dir(channel_id);

	if (chan  >= ADSS_MBOX_NR_CHANNELS)
		return -EINVAL;

	if (!mbox_rtime[chan])
		return -EINVAL;

	mbox_cb = &mbox_rtime[chan]->dir_priv[dir];

	if (!(mbox_cb->status & CHN_ENABLED))
		return -EINVAL;

	if (test_and_set_bit(CHN_STARTED, &mbox_cb->status))
		return -EBUSY;

	mbox_cb->dai_priv = private_data;
	mbox_cb->callback = callback;
	mbox_cb->dev = dev;

	return 0;
}
EXPORT_SYMBOL(ipq4019_mbox_dma_init);

static int ipq4019_mbox_probe(struct platform_device *pdev)
{
	struct device_node *np;
	int irq;
	u32 tx_channel;
	u32 rx_channel;
	u32 id;
	void __iomem *reg_base;
	struct resource *res;
	int rc;

	np = pdev->dev.of_node;

	if (of_property_read_u32(np, "dma-index", &id)) {
		dev_err(&pdev->dev,
			"unable to read (dma-index) from device node %s\n",
			np->name);
		return -EINVAL;
	}

	if (id >= ADSS_MBOX_NR_CHANNELS)
		return -EINVAL;

	if (of_property_read_u32(np, "tx-channel", &tx_channel))
		tx_channel = CHN_STATUS_DISABLE;

	if (of_property_read_u32(np, "rx-channel", &rx_channel))
		rx_channel = CHN_STATUS_DISABLE;

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (!res) {
		dev_err(&pdev->dev, "%s: %d: Error getting mbox resource\n",
						__func__, __LINE__);
		return -EINVAL;
	}

	/*
	 * Read interrupt and store
	 */
	irq = platform_get_irq(pdev, 0);
	if (irq < 0) {
		dev_err(&pdev->dev, "%s: MBOX %d IRQ %d is not provided\n",
						__func__, id, irq);
		return irq;
	}

	reg_base = devm_ioremap_resource(&pdev->dev, res);
	if (IS_ERR(reg_base))
		return PTR_ERR(reg_base);

	mbox_rtime[id] = devm_kzalloc(&pdev->dev,
			sizeof(struct ipq4019_mbox_rt_priv), GFP_KERNEL);
	if (!mbox_rtime[id])
		return -ENOMEM;

	rc = devm_request_irq(&pdev->dev, irq, ipq4019_mbox_dma_irq, 0,
				"ipq4019-mbox", mbox_rtime[id]);
	if (rc) {
		dev_err(&pdev->dev, "request_irq() failed with ret: %d\n", rc);
		return rc;
	}

	mbox_rtime[id]->mbox_reg_base = reg_base;
	mbox_rtime[id]->dir_priv[PLAYBACK].channel_id = tx_channel;
	mbox_rtime[id]->dir_priv[CAPTURE].channel_id = rx_channel;
	mbox_rtime[id]->dir_priv[PLAYBACK].status =
		(tx_channel == CHN_STATUS_DISABLE) ? CHN_DISABLED : CHN_ENABLED;
	mbox_rtime[id]->dir_priv[CAPTURE].status =
		(rx_channel == CHN_STATUS_DISABLE) ? CHN_DISABLED : CHN_ENABLED;
	mbox_rtime[id]->irq_no = irq;

	return 0;
}

static const struct of_device_id ipq4019_mbox_table[] = {
	{ .compatible = "qca,ipq4019-mbox" },
	{},
};

static struct platform_driver ipq4019_mbox_driver = {
	.probe = ipq4019_mbox_probe,
	.driver = {
		.name = "ipq4019-mbox",
		.of_match_table = ipq4019_mbox_table,
	},
};

module_platform_driver(ipq4019_mbox_driver);

MODULE_ALIAS("platform:ipq4019-mbox");
MODULE_LICENSE("Dual BSD/GPL");
MODULE_DESCRIPTION("IPQ4019 MBOX DRIVER");
