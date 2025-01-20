// SPDX-License-Identifier: (GPL-2.0 OR MIT)
/*
 * Copyright (c) 2025 MediaTek Inc.
 * Author: Yunfei Dong <yunfei.dong@mediatek.com>
 */

#include "mtk-vmm-subsys.h"

#define MTK_VMM_ID_VDEC_VCORE	0

#define DELAY_US      1
#define POLL_TIMEOUT  10000

#define MTK_VMM_REGULAR(match, _name)              \
[MTK_VMM_ID_##_name] = {                           \
	.desc = {                                  \
		.name = match,                     \
		.of_match = of_match_ptr(match),   \
		.ops = &mtk_vmm_regulator_ops,     \
		.type = REGULATOR_VOLTAGE,         \
		.id = MTK_VMM_ID_##_name,          \
		.owner = THIS_MODULE,              \
	},	\
}

/*
 * struct mtk_vmm_regulator - mtk vmm regulators' information
 *
 * @desc: standard fields of regulator description.
 */
struct mtk_vmm_regulator {
	struct regulator_desc	desc;
};

/*
 * struct mtk_vmm_regulator_init_data - mtk vmm regulators' init data
 *
 * @size: num of regulators
 * @regulator_info: regulator info.
 */
struct mtk_vmm_regulator_init_data {
	u32 size;
	struct mtk_vmm_regulator *regulator_info;
};

static void mtk_vmm_subsys_debug_dump(struct mtk_vmm_user_drv *user_drv, int line)
{
	u32 value0, value1, value2, value3, value4, value5, value6, value7;

	regmap_read(user_drv->hwccf_regmap, HW_CCF_XPU0_BACKUP2_SET, &value0);
	regmap_read(user_drv->hwccf_regmap, HW_CCF_XPU0_BACKUP2_CLR, &value1);
	regmap_read(user_drv->hwccf_regmap, HW_CCF_BACKUP2_ENABLE, &value2);
	regmap_read(user_drv->hwccf_regmap, HW_CCF_BACKUP2_STATUS, &value3);
	regmap_read(user_drv->hwccf_regmap, HW_CCF_BACKUP2_STATUS_DBG, &value4);
	regmap_read(user_drv->hwccf_regmap, HW_CCF_BACKUP2_DONE, &value5);
	regmap_read(user_drv->hwccf_regmap, HW_CCF_BACKUP2_SET_STATUS, &value6);
	regmap_read(user_drv->hwccf_regmap, HW_CCF_BACKUP2_CLR_STATUS, &value7);

	mtk_vmm_dbg(user_drv->dev, "%d: (0x%x, 0x%x), (0x%x) (0x%x 0x%x) (0x%x), (0x%x 0x%x)\n",
		    line, value0, value1, value2, value3, value4, value5, value6, value7);
}

static void mtk_vmm_hwccf_ctrl(struct mtk_vmm_user_drv *user_drv, bool enable,
			       unsigned int vote_bit)
{
	u32 ctrl_reg = enable ? HW_CCF_XPU0_BACKUP2_SET : HW_CCF_XPU0_BACKUP2_CLR;
	u32 hwccf_ctrl_status =	enable ? HW_CCF_BACKUP2_SET_STATUS : HW_CCF_BACKUP2_CLR_STATUS;
	u32 hwccf_done = HW_CCF_BACKUP2_DONE;
	unsigned int bit_val = BIT(vote_bit);
	int tmp = 0, ret;

	if (IS_ERR_OR_NULL(user_drv->hwccf_regmap)) {
		mtk_vmm_err(user_drv->dev, "hwccf_reg_base is null, need to map first.");
		return;
	}

	mutex_lock(&user_drv->main_drv->ctrl_mutex);

	/* polling hwccf write data done */
	ret = regmap_read_poll_timeout(user_drv->hwccf_regmap, hwccf_done, tmp,
				       ((tmp & bit_val) == bit_val), DELAY_US, POLL_TIMEOUT);
	if (ret < 0)
		mtk_vmm_subsys_debug_dump(user_drv, __LINE__);

	/* set and clr data */
	ret = regmap_write(user_drv->hwccf_regmap, ctrl_reg, bit_val);
	if (ret)
		mtk_vmm_subsys_debug_dump(user_drv, __LINE__);

	/* polling hwccf write data done */
	ret = regmap_read_poll_timeout(user_drv->hwccf_regmap, hwccf_done, tmp,
				       ((tmp & bit_val) == bit_val), DELAY_US, POLL_TIMEOUT);
	if (ret < 0)
		mtk_vmm_subsys_debug_dump(user_drv, __LINE__);

	/* wait for current done */
	ret = regmap_read_poll_timeout(user_drv->hwccf_regmap, hwccf_ctrl_status, tmp,
				       !(tmp & bit_val), DELAY_US, POLL_TIMEOUT);
	if (ret < 0)
		mtk_vmm_subsys_debug_dump(user_drv, __LINE__);

	mutex_unlock(&user_drv->main_drv->ctrl_mutex);
}

static int mtk_vmm_vdec_is_enabled(struct regulator_dev *rdev)
{
	struct mtk_vmm_user_drv *user_drv = rdev_get_drvdata(rdev);

	return atomic_read(&user_drv->buck_on);
}

static int mtk_vmm_vdec_enable(struct regulator_dev *rdev)
{
	struct mtk_vmm_user_drv *user_drv = rdev_get_drvdata(rdev);

	mtk_vmm_dbg(user_drv->dev, "begin to enable vmm driver %d %d",
		    user_drv->main_drv->vcp_is_active, atomic_read(&user_drv->buck_on));

	if (atomic_read(&user_drv->buck_on))
		return 0;

	if (!user_drv->main_drv->vcp_is_active) {
		mutex_lock(&user_drv->main_drv->ctrl_mutex);
		user_drv->need_update = true;
		mutex_unlock(&user_drv->main_drv->ctrl_mutex);

		atomic_set(&user_drv->buck_on, 1);
		return 0;
	}

	mtk_vmm_hwccf_ctrl(user_drv, true, HW_CCF_AP_VOTER_BIT);
	atomic_set(&user_drv->buck_on, 1);

	return 0;
}

static int mtk_vmm_vdec_disable(struct regulator_dev *rdev)
{
	struct mtk_vmm_user_drv *user_drv = rdev_get_drvdata(rdev);
	int ret = 0;

	mtk_vmm_dbg(user_drv->dev, "begin to disable vmm driver %d %d",
		    user_drv->main_drv->vcp_is_active, atomic_read(&user_drv->buck_on));

	if (!atomic_read(&user_drv->buck_on))
		return 0;

	mtk_vmm_hwccf_ctrl(user_drv, false, HW_CCF_AP_VOTER_BIT);
	atomic_set(&user_drv->buck_on, 0);

	return ret;
}

#if IS_ENABLED(CONFIG_MTK_VCP_RPROC)
static int vmm_vcp_notifier(struct notifier_block *nb, unsigned long vcp_event, void *unused)
{
	struct mtk_vmm_user_drv *user_drv = container_of(nb, struct mtk_vmm_user_drv, vcp_nb);

	switch (vcp_event) {
	case VCP_EVENT_SUSPEND:
	case VCP_EVENT_STOP:
		mtk_vmm_dbg(user_drv->dev, "vcp suspend - %ld", vcp_event);
		break;
	case VCP_EVENT_READY:
	case VCP_EVENT_RESUME:
		if (user_drv->need_update) {
			mtk_vmm_hwccf_ctrl(user_drv, true, HW_CCF_AP_VOTER_BIT);
			mtk_vmm_hwccf_ctrl(user_drv, false, HW_CCF_AP_VOTER_BIT);

			user_drv->need_update = false;
		}

		user_drv->main_drv->vcp_is_active = true;
		mtk_vmm_dbg(user_drv->dev, "vcp is resume -  %d %d", user_drv->need_update,
			    atomic_read(&user_drv->buck_on));
		break;
	}

	return NOTIFY_DONE;
}

static int mtk_vmm_vcp_init_thread(void *arg)
{
	struct mtk_vmm_user_drv *user_drv = arg;
	int retry = 0, retry_cnt = 10000;
	struct device *main_dev = &user_drv->main_drv->plat_dev->dev;
	struct mtk_vcp_device  *vcp_device;
	phandle vcp_phandle;
	struct rproc *rproc;

	while (request_module("mtk-vcp")) {
		if (++retry > retry_cnt) {
			mtk_vmm_err(user_drv->dev, "failed to load mtk-vcp module");
			return -ENODEV;
		}
		ssleep(1);
	}

	if (of_property_read_u32(main_dev->of_node, "mediatek,vcp", &vcp_phandle)) {
		mtk_vmm_err(user_drv->dev, "can't get vcp handle.\n");
		return -ENODEV;
	}

	rproc = rproc_get_by_phandle(vcp_phandle);
	if (!rproc) {
		mtk_vmm_err(user_drv->dev, "can't get vcp rproc.\n");
		return -ENODEV;
	}

	user_drv->main_drv->vcp_device = rproc->priv;
	if (!user_drv->main_drv->vcp_device) {
		mtk_vmm_err(user_drv->dev, "get vcp device failed\n");
		return PTR_ERR(user_drv->main_drv->vcp_device);
	}

	vcp_device = user_drv->main_drv->vcp_device;

	user_drv->vcp_nb.notifier_call = vmm_vcp_notifier;
	user_drv->vcp_nb.priority = 1;
	vcp_device->data->vcp_register_notify(VMM_FEATURE_ID, &user_drv->vcp_nb);

	retry = 0;
	retry_cnt = 10000;
	while (!vcp_device->data->vcp_is_ready(MMDVFS_MMUP_FEATURE_ID) ||
	       !vcp_device->data->vcp_is_ready(MMDVFS_VCP_FEATURE_ID)) {
		if (++retry > retry_cnt) {
			mtk_vmm_err(user_drv->dev, "vcp and mmup is not ready yet");
			return -ETIMEDOUT;
		}
		ssleep(1);
	}

	mtk_vmm_dbg(user_drv->dev, "vcp init thread done.\n");
	return 0;
}
#endif

static const struct regulator_ops mtk_vmm_regulator_ops = {
	.enable = mtk_vmm_vdec_enable,
	.disable = mtk_vmm_vdec_disable,
	.is_enabled = mtk_vmm_vdec_is_enabled,
};

static struct mtk_vmm_regulator mt8196_vmm_regulators[] = {
	MTK_VMM_REGULAR("vdec-vcore", VDEC_VCORE),
};

static const struct mtk_vmm_regulator_init_data mt8196_regulator_data = {
	.size = ARRAY_SIZE(mt8196_vmm_regulators),
	.regulator_info = &mt8196_vmm_regulators[0],
};

static const struct of_device_id mtk_vmm_regulator_match[] = {
	{
		.compatible = "mediatek,mt8196-vmm",
		.data = &mt8196_regulator_data,
	},
	{},
};
MODULE_DEVICE_TABLE(of, mtk_vmm_regulator_match);

static int mtk_vmm_subsys_probe(struct platform_device *pdev)
{
	const struct of_device_id *match;
	struct regulator_config config = { };
	struct regulator_dev *rdev;
	const struct mtk_vmm_regulator_init_data *regulator_init_data;
	struct mtk_vmm_regulator *mtk_regulators;
	struct device *dev = &pdev->dev;
	struct mtk_vmm_user_drv *subsys_drv;
	struct mtk_vmm_main_drv *main_drv;
	int i;

	if (!dev->parent) {
		dev_err(dev, "no parent for vmm hardware devices.\n");
		return -ENODEV;
	}

	match = of_match_node(mtk_vmm_regulator_match, dev->parent->of_node);
	if (!match) {
		dev_err(dev, "invalid compatible string\n");
		return -ENODEV;
	}

	main_drv = dev_get_drvdata(dev->parent);
	if (!main_drv) {
		dev_err(dev, "failed to get parent driver data");
		return -EINVAL;
	}

	subsys_drv = devm_kzalloc(dev, sizeof(*subsys_drv), GFP_KERNEL);
	if (!subsys_drv)
		return -ENOMEM;

	subsys_drv->dev = dev;
	subsys_drv->hwccf_regmap = main_drv->hwccf_regmap;
	subsys_drv->main_drv = main_drv;

	main_drv->subsys_drv = subsys_drv;

	regulator_init_data = match->data;
	mtk_regulators = regulator_init_data->regulator_info;
	for (i = 0; i < regulator_init_data->size; i++) {
		config.dev = dev->parent;
		config.driver_data = subsys_drv;
		rdev = devm_regulator_register(dev, &(mtk_regulators + i)->desc, &config);
		if (IS_ERR(rdev)) {
			dev_err(dev, "failed to register %s\n", (mtk_regulators + i)->desc.name);
			return PTR_ERR(rdev);
		}
	}

#if IS_ENABLED(CONFIG_MTK_VCP_RPROC)
	subsys_drv->kthr_vcp = kthread_run(mtk_vmm_vcp_init_thread, subsys_drv, "vmm-vcp");
	if (IS_ERR(subsys_drv->kthr_vcp))
		dev_err(dev, "create kthread failed");
#endif

	mtk_vmm_dbg(dev, "subsys prob done.");
	return 0;
}

static struct platform_driver mtk_vmm_subsys_regulator_drv = {
	.probe = mtk_vmm_subsys_probe,
	.driver = {
		.name = "mtk-vmm-subsys-regulator",
		.probe_type = PROBE_PREFER_ASYNCHRONOUS,
	},
};
module_platform_driver(mtk_vmm_subsys_regulator_drv);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Mediatek vmm subsys driver");
