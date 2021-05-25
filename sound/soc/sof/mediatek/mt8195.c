// SPDX-License-Identifier: (GPL-2.0-only OR BSD-3-Clause)
//
// Copyright 2021 Mediatek
//
// Author: YC Hung <yc.hung@mediatek.com>
//
// Hardware interface for audio DSP on mt8195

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
#include "../sof-audio.h"


static struct adsp_chip_info *adsp_info;

static struct snd_soc_acpi_mach mt8195_cherry = {
	.id = "819501",
	.drv_name = "mt8195_mt6359_rt1019_rt5682",
	.sof_tplg_filename = "sof-mt8195-mt6359-rt1019-rt5682.tplg",
};

void *get_adsp_chip_data(void)
{
	return (void *)adsp_info;
}

static int mt8195_run(struct snd_sof_dev *sdev)
{
	u32 adsp_bootup_addr;
	int ret = 0;

	// TODO : parse boot address from DSP rimage
	adsp_bootup_addr = SRAM_PHYS_BASE_FROM_DSP_VIEW;
	hifixdsp_boot_sequence(adsp_bootup_addr);

	// TODO : register watchdog timer handler here

	return ret;
}

/* TODO temp use, we hope a formal api can convert all the address */
static u32 dram_remap_to_dsp(u32 dram_addr)
{
	struct adsp_chip_info *adsp = get_adsp_chip_data();
	uint32_t dsp_dram_addr;

	dsp_dram_addr = dram_addr -adsp->dram_offset;

	return dsp_dram_addr;
}

static u32 dram_remap_to_ap(u32 dram_addr)
{
	struct adsp_chip_info *adsp = get_adsp_chip_data();
	uint32_t dsp_dram_addr;

	dsp_dram_addr = dram_addr + adsp->dram_offset;

	return dsp_dram_addr;
}

static int mt8195_probe(struct snd_sof_dev *sdev)
{
	struct platform_device *pdev =
		container_of(sdev->dev, struct platform_device, dev);
	struct adsp_priv *priv;
	struct adsp_mem share_dram;
	int ret = 0, mailbox_type;

	priv = devm_kzalloc(&pdev->dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	sdev->pdata->hw_pdata = priv;
	priv->dev = sdev->dev;
	priv->sdev = sdev;
	dev_err(sdev->dev, "mt8195_probe\n");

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

	ret = adsp_must_setting_early(&pdev->dev);
	if (ret) {
		dev_err(sdev->dev, "adsp_must_setting_early failed\n");
		return -EINVAL;
	}

	/* Open HIFIxDSP power and clock */
	ret = adsp_clock_power_on(&pdev->dev);
	if (ret) {
		dev_err(sdev->dev, "adsp_clock_power_on fail!\n");
		return -EINVAL;
	}

	ret =  adsp_memory_remap_init(&pdev->dev);
	if (ret) {
		dev_err(sdev->dev, "adsp_memory_remap_init fail!\n");
		return -EINVAL;
	}

	ret = mt8195_ipi_init(sdev);
	if (ret < 0) {
		dev_err(sdev->dev, "error: failed to init adsp ipi:%d\n", ret);
		return ret;
	}

	sdev->bar[SOF_FW_BLK_TYPE_IRAM] = devm_ioremap(sdev->dev,
			priv->adsp->pa_sram, priv->adsp->srammsize);
	if (!sdev->bar[SOF_FW_BLK_TYPE_IRAM]) {
		dev_err(sdev->dev, "failed to ioremap base %pa size 0x%x\n",
			&priv->adsp->pa_sram, priv->adsp->srammsize);
		return -EINVAL;
	}

#ifdef ADSP_USE_DRAM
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

	/* set default mailbox offset for FW ready message */
	sdev->dsp_box.offset = mt8195_get_mailbox_offset(sdev);

	/* TODO temp use */
	priv->adsp2ap_addr = dram_remap_to_ap;
	priv->ap2adsp_addr = dram_remap_to_dsp;
	share_dram.phy_addr = priv->adsp->pa_shared_dram;
	share_dram.va_addr = (unsigned long long)priv->adsp->shared_dram;
	share_dram.vir_addr = (unsigned char *)priv->adsp->shared_dram;
	share_dram.size = SIZE_SHARED_DRAM_UL + SIZE_SHARED_DRAM_DL;

	ret = adsp_genpool_create(&priv->mem_pool, &share_dram);
	if (ret) {
		dev_err(sdev->dev, "adsp_genpool_create fail!\n");
		return -ENOMEM;
	}

	return 0;
}

static int mt8195_remove(struct snd_sof_dev *sdev)
{
	struct platform_device *pdev =
		container_of(sdev->dev, struct platform_device, dev);
	struct adsp_priv *priv = sdev->pdata->hw_pdata;

	dev_info(sdev->dev, "mt8195_remove\n");

	adsp_clock_power_off(&pdev->dev);
	adsp_must_setting_late(&pdev->dev);
	adsp_genpool_destroy(&priv->mem_pool);
	return 0;
}

static int mt8195_dsp_runtime_suspend(struct snd_sof_dev *sdev)
{
	struct platform_device *pdev =
		container_of(sdev->dev, struct platform_device, dev);

	dev_info(sdev->dev, "mt8195_dsp_runtime_suspend\n");

	/*stall and reset dsp*/
	hifixdsp_shutdown();
	adsp_clock_power_off(&pdev->dev);
	adsp_must_setting_late(&pdev->dev);

	return 0;
}

static int mt8195_dsp_suspend(struct snd_sof_dev *sdev, u32 target_state)
{
	return mt8195_dsp_runtime_suspend(sdev);
}

static int mt8195_dsp_resume(struct snd_sof_dev *sdev)
{
	struct platform_device *pdev =
		container_of(sdev->dev, struct platform_device, dev);
	int ret = 0;

	dev_info(sdev->dev, "mt8195_dsp_resume\n");

	ret = adsp_must_setting_early(&pdev->dev);
	if (ret) {
		dev_err(sdev->dev, "adsp_must_setting_early failed\n");
		return -EINVAL;
	}

	ret = adsp_clock_power_on(&pdev->dev);
	if (ret) {
		dev_err(sdev->dev, "adsp_clock_power_on fail!\n");
		return -EINVAL;
	}

	ret = adsp_memory_remap_init(&pdev->dev);
	if (ret) {
		dev_err(sdev->dev, "adsp_memory_remap_init fail ret %d!\n",ret);
		return -EINVAL;
	}

	return ret;
}

/* mt8195 mapping between type and BAR idx */
static int mt8195_get_bar_index(struct snd_sof_dev *sdev, u32 type)
{
#ifndef ADSP_USE_DRAM
	if (type == SOF_FW_BLK_TYPE_SRAM)
		type = SOF_FW_BLK_TYPE_IRAM;
#endif
	return type;
}

static void mt8195_ipc_msg_data(struct snd_sof_dev *sdev,
			      struct snd_pcm_substream *substream,
			      void *p, size_t sz)
{
	sof_mailbox_read(sdev, sdev->dsp_box.offset, p, sz);
}

static int mt8195_ipc_pcm_params(struct snd_sof_dev *sdev,
			       struct snd_pcm_substream *substream,
			       const struct sof_ipc_pcm_params_reply *reply)
{
	return 0;
}

static void mt8195_machine_select(struct snd_sof_dev *sdev)
{
	struct snd_sof_pdata *sof_pdata = sdev->pdata;
	struct snd_soc_acpi_mach *mach;

	mach = &mt8195_cherry;
	if (!mach) {
		dev_warn(sdev->dev, "warning: No matching ASoC machine driver found\n");
		return;
	}

	sof_pdata->tplg_filename = mach->sof_tplg_filename;
	sof_pdata->machine = mach;

	/* get machine node and save it to mach->pdata */
	mach->pdata = of_get_child_by_name(sdev->dev->of_node, "sound");
	if (!mach->pdata)
		dev_warn(sdev->dev, "warning: get child machine node \"sound\" failed\n");
}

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

		ret = sof_ipc_tx_message(sdev->ipc, msg.hdr.cmd, &msg, msg.hdr.size,
				&reply, sizeof(reply));

		pr_err("%s ret %d", __func__, ret);
	}

	return 0;
}

static struct snd_soc_dai_driver mt8195_dai[] = {
{
	.name = "SOF_DL2",
	.playback = {
		.channels_min = 1,
		.channels_max = 2,
	},
},
{
	.name = "SOF_DL3",
	.playback = {
		.channels_min = 1,
		.channels_max = 2,
	},
},
{
	.name = "SOF_UL4",
	.capture = {
		.channels_min = 1,
		.channels_max = 2,
	},
},
{
	.name = "SOF_UL5",
	.capture = {
		.channels_min = 1,
		.channels_max = 2,
	},
},
};

/* mt8195 ops */
struct snd_sof_dsp_ops sof_mt8195_ops = {
	/* probe and remove */
	.probe		= mt8195_probe,
	.remove		= mt8195_remove,
	/* DSP core boot */
	.run		= mt8195_run,

	/* Block IO */
	.block_read	= sof_block_read,
	.block_write	= sof_block_write,

	/* Module IO */
	.read64	= sof_io_read64,

	/* ipc */
	.send_msg	= mt8195_send_msg,
	.fw_ready	= sof_fw_ready,
	.get_mailbox_offset	= mt8195_get_mailbox_offset,
	.get_window_offset	= mt8195_get_window_offset,

	.ipc_msg_data	= mt8195_ipc_msg_data,
	.ipc_pcm_params	= mt8195_ipc_pcm_params,

	/* machine driver */
	.machine_select = mt8195_machine_select,
	.machine_register = sof_machine_register,
	//.machine_unregister = sof_machine_unregister,

	/* module loading */
	.load_module	= snd_sof_parse_module_memcpy,
	.get_bar_index	= mt8195_get_bar_index,
	/* firmware loading */
	.load_firmware	= snd_sof_load_firmware_memcpy,
	.post_fw_run	= ipi_test,

	/* Debug information */
	//.dbg_dump = mt8195_dump,

	/* stream callbacks */

	//.pcm_open	= adsp_pcm_open,
	//.pcm_close	= adsp_pcm_close,
	.pcm_hw_params	= adsp_pcm_hw_params,
	.pcm_hw_free	= adsp_pcm_hw_free,
	//.pcm_trigger	= adsp_pcm_trigger,
	//.pcm_pointer	= adsp_pcm_pointer,

	/* Firmware ops */
	.arch_ops = &sof_xtensa_arch_ops,

	/* DAI drivers */
	.drv = mt8195_dai,
	.num_drv = ARRAY_SIZE(mt8195_dai),

	/* PM */
	.suspend		= mt8195_dsp_suspend,
	.resume			= mt8195_dsp_resume,
	.runtime_suspend	= mt8195_dsp_runtime_suspend,
	.runtime_resume		= mt8195_dsp_resume,

	/* ALSA HW info flags */
	.hw_info =	SNDRV_PCM_INFO_MMAP |
			SNDRV_PCM_INFO_MMAP_VALID |
			SNDRV_PCM_INFO_INTERLEAVED |
			SNDRV_PCM_INFO_PAUSE |
			SNDRV_PCM_INFO_NO_PERIOD_WAKEUP,
};
EXPORT_SYMBOL(sof_mt8195_ops);

MODULE_IMPORT_NS(SND_SOC_SOF_XTENSA);
MODULE_LICENSE("Dual BSD/GPL");
