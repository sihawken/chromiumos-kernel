// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/jiffies.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>

#include "apu_mbox.h"

#define APU_MBOX_INBOX			(0x0)
#define APU_MBOX_OUTBOX			(0x20)
#define APU_MBOX_DUMMY			(0x40)
#define APU_MBOX_INBOX_IRQ		(0xc0)
#define APU_MBOX_OUTBOX_IRQ		(0xc4)
#define APU_MBOX_INBOX_IRQ_MASK		(0xd0)
#define APU_MBOX_OUTBOX_IRQ_MASK	(0xd8)


static struct apu_mailbox {
	void *mbox_base;
	struct mutex inbox_lock;
	struct mutex isr_lock;
	apu_mailbox_handler handler;
	void *priv;
} *apu_mbox = NULL;


static irqreturn_t apu_mailbox_irq_handler(int irq, void *priv)
{
	struct apu_mailbox_hdr hdr;
	unsigned int i, val;

	for (i = 0; i < APU_MBOX_HDR_SLOTS; i++) {
		val = ioread32(apu_mbox->mbox_base + APU_MBOX_OUTBOX +
				i * APU_MBOX_SLOT_SIZE);
		((unsigned int *)&hdr)[i] = val;
	}

	mutex_lock(&apu_mbox->isr_lock);

	if (apu_mbox->handler)
		apu_mbox->handler(&hdr, apu_mbox->priv);

	mutex_unlock(&apu_mbox->isr_lock);

	/* ack mailbox IRQ */
	iowrite32(ioread32(apu_mbox->mbox_base + APU_MBOX_OUTBOX_IRQ),
		  apu_mbox->mbox_base + APU_MBOX_OUTBOX_IRQ);

	return IRQ_HANDLED;
}

int apu_mailbox_register_handler(apu_mailbox_handler handler, void *priv)
{
	if (!handler) {
		pr_err("%s: invalid handler.\n", __func__);
		return -EINVAL;
	}

	mutex_lock(&apu_mbox->isr_lock);

	if (apu_mbox->handler) {
		pr_err("%s: handler already registered\n", __func__);
		mutex_unlock(&apu_mbox->isr_lock);
		return -EBUSY;
	}

	apu_mbox->handler = handler;
	apu_mbox->priv = priv;

	mutex_unlock(&apu_mbox->isr_lock);

	return 0;
}
EXPORT_SYMBOL(apu_mailbox_register_handler);

void apu_mailbox_unregister_handler(void)
{
	mutex_lock(&apu_mbox->isr_lock);

	apu_mbox->handler = NULL;
	apu_mbox->priv = NULL;

	mutex_unlock(&apu_mbox->isr_lock);
}
EXPORT_SYMBOL(apu_mailbox_unregister_handler);

void apu_mailbox_write_reserved(unsigned int slot, unsigned int val)
{
	iowrite32(val, ((unsigned int *)apu_mbox->mbox_base) + slot);
}
EXPORT_SYMBOL(apu_mailbox_write_reserved);

int apu_mailbox_wait_inbox(void)
{
	unsigned long timeout;
	unsigned char irq, mask;

	timeout = jiffies + msecs_to_jiffies(1000);
	do {
		if (time_after(jiffies, timeout)) {
			pr_err("%s: timeout.\n");
			return -ETIMEDOUT;
		}

		irq = ioread32(apu_mbox->mbox_base + APU_MBOX_INBOX_IRQ);
		mask = ioread32(apu_mbox->mbox_base + APU_MBOX_INBOX_IRQ_MASK);

	} while (irq & ~mask);

	return 0;
}
EXPORT_SYMBOL(apu_mailbox_wait_inbox);

void apu_mailbox_write_inbox(struct apu_mailbox_hdr *hdr)
{
	unsigned int i, val;

	mutex_lock(&apu_mbox->inbox_lock);

	/* workaround to co-exist with common ipi driver, remote it later */
	iowrite32(~(1 << (APU_MBOX_HDR_SLOTS - 1)),
		  apu_mbox->mbox_base + APU_MBOX_INBOX_IRQ_MASK);
	pr_err("%s: INBOX_IRQ_MASK=%x\n", __func__,
	       ioread32(apu_mbox->mbox_base + APU_MBOX_INBOX_IRQ_MASK));

	for (i = 0; i < APU_MBOX_HDR_SLOTS; i++) {
		val = ((unsigned int *)hdr)[i];
		iowrite32(val, apu_mbox->mbox_base + i * APU_MBOX_SLOT_SIZE);
		pr_err("[apu_mailbox] addr=%x, val=%x\n",
			apu_mbox->mbox_base + i * APU_MBOX_SLOT_SIZE, val);
	}

	mutex_unlock(&apu_mbox->inbox_lock);
}
EXPORT_SYMBOL(apu_mailbox_write_inbox);

void apu_mailbox_write_inbox_dummy(unsigned int id)
{
	struct apu_mailbox_hdr hdr;

	hdr.id = id;
	hdr.len = 0;
	apu_mailbox_write_inbox(&hdr);
}
EXPORT_SYMBOL(apu_mailbox_write_inbox_dummy);

static int apu_mailbox_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct resource *res;
	int ret;

	apu_mbox = devm_kzalloc(dev, sizeof(struct apu_mailbox), GFP_KERNEL);
	if (!apu_mbox)
		return -ENOMEM;

	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "mbox_reg");
	if (!res) {
		dev_err(dev, "%s: failed to probe mbox register\n", __func__);
		return -EINVAL;
	}

	apu_mbox->mbox_base = devm_ioremap_nocache(dev, res->start,
						   res->end - res->start + 1);
	if (!apu_mbox->mbox_base) {
		dev_err(dev, "%s: failed to map mailbox registers\n",
			__func__);
		return -ENODEV;
	}

	mutex_init(&apu_mbox->inbox_lock);
	mutex_init(&apu_mbox->isr_lock);

	/* setup inbox IRQ mask according to header size */
	iowrite32(~(1 << (APU_MBOX_HDR_SLOTS - 1)),
		  apu_mbox->mbox_base + APU_MBOX_INBOX_IRQ_MASK);
	pr_err("%s: INBOX_IRQ_MASK=%x\n", __func__,
	       ioread32(apu_mbox->mbox_base + APU_MBOX_INBOX_IRQ_MASK));

	ret = devm_request_threaded_irq(dev,
			platform_get_irq_byname(pdev, "mbox0_irq"),
			NULL, apu_mailbox_irq_handler, IRQF_ONESHOT,
			pdev->name, NULL);
	if (ret) {
		dev_err(dev, "%s: failed to request IRQ, ret=%d\n",
			__func__, ret);
		goto mask_inbox_irq;
	}

	apu_mbox->handler = NULL;
	apu_mbox->priv = NULL;

	return 0;

mask_inbox_irq:
	iowrite32(0xff, apu_mbox->mbox_base + APU_MBOX_INBOX_IRQ_MASK);

	return ret;
}

static int apu_mailbox_remove(struct platform_device *pdev)
{
	/* mask inbox IRQ */
	iowrite32(0xff, apu_mbox->mbox_base + APU_MBOX_INBOX_IRQ_MASK);

	return 0;
}

static const struct of_device_id apu_mailbox_of_match[] = {
	{ .compatible	= "mediatek,apu_mailbox", },
	{ },
};

static struct platform_driver apu_mailbox_driver = {
	.probe	= apu_mailbox_probe,
	.remove	= apu_mailbox_remove,
	.driver	= {
		.name		= "apu_mailbox",
		.of_match_table	= of_match_ptr(apu_mailbox_of_match),
	},
};

module_platform_driver(apu_mailbox_driver);

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("APU mailbox low-level driver");

