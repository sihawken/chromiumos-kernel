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
#include "adsp_trace.h"

#include "../ops.h"
#include "../sof-audio.h"

#define demo_ipc_test 1

static const struct snd_sof_debugfs_map mt8192_dsp_debugfs[] = {
	{"SRAM", SOF_FW_BLK_TYPE_IRAM, 0, 0x40000, SOF_DEBUGFS_ACCESS_ALWAYS},
	{"DRAM", SOF_FW_BLK_TYPE_SRAM,  0, 0x1000000, SOF_DEBUGFS_ACCESS_ALWAYS},
};

static struct adsp_chip_info *adsp_info;

static struct snd_soc_acpi_mach mt8192_asurada = {
	.id = "819201",
	.drv_name = "mt8192-sof-sound",
	.sof_tplg_filename = "sof-mt8192-nocodec.tplg",
};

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
	int ret = 0, i = 0, mailbox_type = 0;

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
			priv->adsp->pa_sram0, priv->adsp->sram0size);

	if (!sdev->bar[SOF_FW_BLK_TYPE_IRAM]) {
		dev_err(sdev->dev, "failed to ioremap base %pa size 0x%x \n",
			&priv->adsp->pa_sram0, priv->adsp->sram0size);
		return -EINVAL;
	}
	pr_info("[ADSP] mem_zone[%d] va: 0x%px pa: %pa size: 0x%x \n",(int)SOF_FW_BLK_TYPE_IRAM,
	    sdev->bar[SOF_FW_BLK_TYPE_IRAM],
		&priv->adsp->pa_sram0, priv->adsp->sram0size);

	sdev->bar[SOF_FW_BLK_TYPE_DRAM] = devm_ioremap(sdev->dev,
			priv->adsp->pa_sram1, priv->adsp->sram1size);

	if (!sdev->bar[SOF_FW_BLK_TYPE_DRAM]) {
		dev_err(sdev->dev, "failed to ioremap base %pa size 0x%x \n",
			&priv->adsp->pa_sram1, priv->adsp->sram1size);
		return -EINVAL;
	}
	pr_info("[ADSP] mem_zone[%d] va: 0x%px pa: %pa size: 0x%x \n",(int)SOF_FW_BLK_TYPE_DRAM,
	    sdev->bar[SOF_FW_BLK_TYPE_DRAM],
		&priv->adsp->pa_sram1, priv->adsp->sram1size);

#ifdef ADSP_USE_DRAM
	/* system RAM */
	sdev->bar[SOF_FW_BLK_TYPE_SRAM] = devm_ioremap_wc(sdev->dev,
		priv->adsp->pa_dram, priv->adsp->dramsize);
	if (!sdev->bar[SOF_FW_BLK_TYPE_SRAM]) {
		dev_err(sdev->dev, "failed to ioremap base %pa size 0x%x\n",
			&priv->adsp->pa_dram, priv->adsp->dramsize);
		return -EINVAL;
	}

	adsp_info->va_dram = sdev->bar[SOF_FW_BLK_TYPE_SRAM] ;
	mailbox_type = SOF_FW_BLK_TYPE_SRAM;
#else
	mailbox_type = SOF_FW_BLK_TYPE_IRAM;
#endif

	ret =  adsp_shared_base_ioremap(pdev, adsp_info);
	if (ret) {
		dev_err(sdev->dev, "adsp_shared_base_ioremap fail!\n");
		return -EINVAL;
	}

	sdev->mmio_bar = mailbox_type;
	sdev->mailbox_bar = mailbox_type;

	pr_info("[ADSP] mem_zone[%d] va: 0x%px pa: %pa size: 0x%x \n",(int)SOF_FW_BLK_TYPE_SRAM,
	    sdev->bar[SOF_FW_BLK_TYPE_SRAM],
		&priv->adsp->pa_dram, priv->adsp->dramsize);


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
#ifndef ADSP_USE_DRAM
	if (type == SOF_FW_BLK_TYPE_SRAM)
		type = SOF_FW_BLK_TYPE_IRAM;
#endif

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

static void mt8192_machine_select(struct snd_sof_dev *sdev)
{
	struct snd_sof_pdata *sof_pdata = sdev->pdata;
	//const struct sof_dev_desc *desc = sof_pdata->desc;
	struct snd_soc_acpi_mach *mach;

	mach = &mt8192_asurada;
	if (!mach) {
		dev_warn(sdev->dev, "warning: No matching ASoC machine driver found\n");
		return;
	}

	sof_pdata->tplg_filename = mach->sof_tplg_filename;
	sof_pdata->machine = mach;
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

#if defined(demo_ipc_test)

int ipi_test(struct snd_sof_dev *sdev)
{
       struct sof_ipi_test_msg msg;
       struct sof_ipc_reply reply;
       int ret;
       int i;

       for (i = 0; i < 5; i++) {
               msg.hdr.size = sizeof(msg);
               msg.hdr.cmd = SOF_IPC_GLB_TEST_MSG | SOF_IPC_TEST_IPC_FLOOD;
               msg.count = i;
               msleep(2000);
               ret = sof_ipc_tx_message(sdev->ipc, msg.hdr.cmd, &msg, msg.hdr.size,
                               &reply, sizeof(reply));

               pr_err("%s ret %d", __func__, ret);
       }

       return 0;
}
#endif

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

	/* machine driver */
	.machine_select = mt8192_machine_select,
	.machine_register = sof_machine_register,

	/* module loading */
	.load_module	= snd_sof_parse_module_memcpy,
	.get_bar_index	= mt8192_get_bar_index,

	/* firmware loading */
	.load_firmware	= snd_sof_load_firmware_memcpy,

#if defined(demo_ipc_test)
	.post_fw_run	= ipi_test,
#endif

	/* Debug information */
	//.dbg_dump = mt8192_dump,

	/* debug */
	.debug_map	= mt8192_dsp_debugfs,
	.debug_map_count	= ARRAY_SIZE(mt8192_dsp_debugfs),
	//.dbg_dump	= mt8192_dsp_dump,
	//.ipc_dump	= mt8192_ipc_dump,

	/* trace callback */
	.trace_init = mt8192_dsp_trace_init,
	.trace_release = mt8192_dsp_trace_release,
	.trace_trigger = mt8192_dsp_trace_trigger,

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
