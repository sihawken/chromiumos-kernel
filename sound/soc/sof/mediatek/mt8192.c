// SPDX-License-Identifier: (GPL-2.0-only OR BSD-3-Clause)
//
// Copyright 2021 Mediatek
//
// Author: YC Hung <yc.hung@mediatek.com>
//
// Hardware interface for audio DSP on mt8192

#include <linux/firmware.h>
#include <linux/of_platform.h>
#include <linux/of_address.h>
#include <linux/of_irq.h>
#include <linux/pm_domain.h>
#include <linux/delay.h>

#include <linux/module.h>
#include <sound/sof.h>
#include <sound/sof/xtensa.h>
#include "adsp_ipc.h"
#include "adsp_reg.h"
#include "adsp_helper.h"
#include "adsp_clk.h"

#include "../ops.h"


static struct adsp_chip_info *adsp_info;

void *get_adsp_chip_data(void)
{
	return (void *)adsp_info;
}

static int mt8192_run(struct snd_sof_dev *sdev)
{
	u32 adsp_bootup_addr;
	int ret = 0;

	/* Run HIFIxDSP , sleep 20ms after power on */
	// TODO : parse boot address from DSP rimage
	//adsp_bootup_addr = DRAM_PHYS_BASE_FROM_DSP_VIEW;
	adsp_bootup_addr = SRAM_PHYS_BASE_FROM_DSP_VIEW;
	pr_info("[ADSP][HIFI3] adsp bootup addr : 0x%08X\n", adsp_bootup_addr);
	msleep(20);

	pr_info("[ADSP][HIFI3] hifixdsp_boot_sequence \n");
	hifixdsp_boot_sequence(adsp_bootup_addr);

	// TODO : register watchdog timer handler here

	return ret;
}

static int mt8192_probe(struct snd_sof_dev *sdev)
{
	struct platform_device *pdev =
		container_of(sdev->dev, struct platform_device, dev);
	struct mt8192_priv *priv;
	int ret = 0, i = 0;

	priv = devm_kzalloc(&pdev->dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	sdev->pdata->hw_pdata = priv;
	priv->dev = sdev->dev;
	priv->sdev = sdev;
	dev_err(sdev->dev, "mt8192_probe\n");

	/* power up device associated power domains */
	/*MTK_TODO*/
	priv->pd_dev = devm_kmalloc_array(&pdev->dev, priv->num_domains,
					  sizeof(*priv->pd_dev), GFP_KERNEL);

	if (!priv->pd_dev)
		return -ENOMEM;

	priv->adsp = devm_kzalloc(&pdev->dev, sizeof(struct adsp_chip_info),
				GFP_KERNEL);
	

	if (!priv->adsp)
		return -ENOMEM;

	adsp_info = priv->adsp;

	ret = platform_parse_resource(pdev, adsp_info);
	if (ret) {
		dev_err(sdev->dev, "platform_parse_resource failed\n");
		return ret;
	}

	ret = platform_parse_clock(&pdev->dev);
	if (ret) {
		dev_err(sdev->dev, "platform_parse_clock failed\n");
		return -EINVAL;
	}

	/* Open HIFIxDSP power and clock */
	ret = adsp_clock_power_on(&pdev->dev);

	if (ret) {
		dev_err(sdev->dev, "adsp_clock_power_on fail!\n");
		return -EINVAL;
	}

	ret = mt8192_ipi_init(sdev);

	if (ret < 0) {
		dev_err(sdev->dev, "error: failed to init adsp ipi:%d\n", ret);
		return ret;
	}

	sdev->bar[SOF_FW_BLK_TYPE_IRAM] = devm_ioremap(sdev->dev,
			priv->adsp->pa_sram, priv->adsp->srammsize);

	if (!sdev->bar[SOF_FW_BLK_TYPE_IRAM]) {
		dev_err(sdev->dev, "failed to ioremap base %pa size 0x%x \n",
			&priv->adsp->pa_sram, priv->adsp->dramsize);
		return -EINVAL;
	}

	sdev->mmio_bar = SOF_FW_BLK_TYPE_IRAM;
	sdev->mailbox_bar = SOF_FW_BLK_TYPE_IRAM;


	/* map MBOX base */
	for (i = 0; i < DSP_MBOX_NUM; i++) {
		priv->adsp->va_mboxreg[i] = devm_ioremap(sdev->dev,
			priv->adsp->pa_mboxreg[i], priv->adsp->mboxsize[i]);
		pr_info("[ADSP] MBOX[%d] pa :%pa, va : %px, size=0x%x \n",
			i, &priv->adsp->pa_mboxreg[i], priv->adsp->va_mboxreg[i], (u32)priv->adsp->mboxsize[i]);
	}

	/* set default mailbox offset for FW ready message */
	sdev->dsp_box.offset = mt8192_get_mailbox_offset(sdev);

	return 0;
}

static int mt8192_remove(struct snd_sof_dev *sdev)
{
	struct platform_device *pdev =
		container_of(sdev->dev, struct platform_device, dev);

	dev_info(sdev->dev, "mt8192_remove\n");
#if 0
	struct mt8192_priv *priv = sdev->pdata->hw_pdata;
	int i;

	for (i = 0; i < priv->num_domains; i++) {
		device_link_del(priv->link[i]);
		dev_pm_domain_detach(priv->pd_dev[i], false);
	}
#endif
	adsp_clock_power_off(&pdev->dev);

	return 0;
}

/* mt8192 mapping between type and BAR idx */
static int mt8192_get_bar_index(struct snd_sof_dev *sdev, u32 type)
{
	if (type == SOF_FW_BLK_TYPE_SRAM)
		type = SOF_FW_BLK_TYPE_IRAM;

	return type;
}

static void mt8192_ipc_msg_data(struct snd_sof_dev *sdev,
			      struct snd_pcm_substream *substream,
			      void *p, size_t sz)
{
	sof_mailbox_read(sdev, sdev->dsp_box.offset, p, sz);
}

static int mt8192_ipc_pcm_params(struct snd_sof_dev *sdev,
			       struct snd_pcm_substream *substream,
			       const struct sof_ipc_pcm_params_reply *reply)
{
	return 0;
}


int ipi_test(struct snd_sof_dev *sdev)
{

	//int i;
	//u32 val;
	/*
	struct sof_ipi_test_msg msg;
	struct sof_ipc_reply reply;
	int ret;
	
	
	for (i = 0; i < 5; i++) {
		msg.hdr.size = sizeof(msg);
		msg.hdr.cmd = SOF_IPC_GLB_TEST_MSG | SOF_IPC_TEST_IPC_FLOOD;
		msg.count = i;

		ret = sof_ipc_tx_message(sdev->ipc, msg.hdr.cmd, &msg, msg.hdr.size,
				&reply, sizeof(reply));

		pr_err("%s ret %d", __func__, ret);
	}
	*/
	// void __iomem *va_reg;
	// printk("[%s][%d] Allen TRACE   \n",__FUNCTION__,__LINE__);
	// va_reg= devm_ioremap(sdev->dev, 0x10800054,0x1000);


	// for (i = 0; i < 5; i++) {
	// 	val = readl(va_reg);
	// 	printk("Ori HIFIxDSP ADSP_IRQ_POL_FIX 0x10800054 : 0x%08X \n", val);
	// 	writel(0xFFFFFFFF, va_reg);
	// 	val = readl(va_reg);
	// 	printk("aft HIFIxDSP ADSP_IRQ_POL_FIX  0x10800054 : 0x%08X \n",val);
	// }

	 printk("[%s][%d] Allen TRACE DONOTHING  \n",__FUNCTION__,__LINE__);
	return 0;
}


static struct snd_soc_dai_driver mt8192_dai[] = {
{
	.name = "esai0",
	.playback = {
		.channels_min = 1,
		.channels_max = 8,
	},
	.capture = {
		.channels_min = 1,
		.channels_max = 8,
	},
},
{
	.name = "sai1",
	.playback = {
		.channels_min = 1,
		.channels_max = 32,
	},
	.capture = {
		.channels_min = 1,
		.channels_max = 32,
	},
},
};

/* mt8192 ops */
struct snd_sof_dsp_ops sof_mt8192_ops = {
	/* probe and remove */
	.probe		= mt8192_probe,
	.remove		= mt8192_remove,
	/* DSP core boot */
	.run		= mt8192_run,

	/* Block IO */
	.block_read	= sof_block_read,
	.block_write	= sof_block_write,

	/* Module IO */
	.read64	= sof_io_read64,

	/* ipc */
	.send_msg	= mt8192_send_msg,
	.fw_ready	= sof_fw_ready,
	.get_mailbox_offset	= mt8192_get_mailbox_offset,
	.get_window_offset	= mt8192_get_window_offset,

	.ipc_msg_data	= mt8192_ipc_msg_data,
	.ipc_pcm_params	= mt8192_ipc_pcm_params,

	/* module loading */
	.load_module	= snd_sof_parse_module_memcpy,
	.get_bar_index	= mt8192_get_bar_index,

	/* firmware loading */
	.load_firmware	= snd_sof_load_firmware_memcpy,
	.post_fw_run	= ipi_test,

	/* Debug information */
	//.dbg_dump = mt8192_dump,

	/* Firmware ops */
	.arch_ops = &sof_xtensa_arch_ops,

	/* DAI drivers */
	.drv = mt8192_dai,
	.num_drv = ARRAY_SIZE(mt8192_dai),

	/* ALSA HW info flags */
	.hw_info =	SNDRV_PCM_INFO_MMAP |
			SNDRV_PCM_INFO_MMAP_VALID |
			SNDRV_PCM_INFO_INTERLEAVED |
			SNDRV_PCM_INFO_PAUSE |
			SNDRV_PCM_INFO_NO_PERIOD_WAKEUP,
};
EXPORT_SYMBOL(sof_mt8192_ops);

MODULE_IMPORT_NS(SND_SOC_SOF_XTENSA);
MODULE_LICENSE("Dual BSD/GPL");
