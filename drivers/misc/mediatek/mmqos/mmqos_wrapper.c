// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (C) 2025 MediaTek Inc.
 */

#include <linux/clk.h>
#include <linux/device.h>
#include <linux/err.h>
#include <linux/module.h>
#include <linux/of_device.h>
#include <linux/platform_device.h>

#include "mmqos_wrapper.h"

#define COMP_BW_UPDATE(bw_value)        ((bw_value) * 7 / 10)
#define UT_MAX_REQUEST                  (6)

static DEFINE_MUTEX(bw_mutex);

static u32 max_bw_bound;

struct wrapper_data {
	const u32 max_ostd;
	const u32 icc_dst_id;
};

static struct wrapper_data wrapper_data_mt8196 = {
	.max_ostd = 40,
	.icc_dst_id = SLAVE_COMMON(0),
};

static struct wrapper_data *mmqos_wrapper;
static struct device *dev;
static struct list_head ut_req_list;

static BLOCKING_NOTIFIER_HEAD(hrt_bw_throttle_notifier);

s32 mm_qos_add_request(struct list_head *owner_list, struct mm_qos_request *req,
		       u32 smi_master_id, u32 dst_id)
{
	if (!req) {
		dev_err(dev, "mm_add: Invalid req pointer\n");
		return -EINVAL;
	}

	if (req->init) {
		dev_err(dev, "mm_add(0x%08x) req is init\n", req->master_id);
		return -EINVAL;
	}

	dst_id = dst_id ? dst_id : mmqos_wrapper->icc_dst_id;
	pr_info("[mmqos]add_request dst=%#x, master_id:%#x\n", dst_id, smi_master_id);

	req->master_id = smi_master_id;
	req->bw_value = 0;
	req->hrt_value = 0;

	INIT_LIST_HEAD(&req->owner_node);
	list_add_tail(&req->owner_node, owner_list);

	req->icc_path = mtk_icc_get(dev, smi_master_id, dst_id);
	if (IS_ERR_OR_NULL(req->icc_path)) {
		dev_err(dev, "get icc path fail: src=%#x dst=%#x\n", smi_master_id, dst_id);
		return -EINVAL;
	}
	req->init = true;

	return 0;
}

s32 mm_qos_set_request(struct mm_qos_request *req,
		       u32 bw_value,
		       u32 hrt_value,
		       u32 comp_type)
{
	if (!req)
		return -EINVAL;

	if (!req->init || comp_type >= BW_COMP_END) {
		dev_err(dev, "mm_set(0x%08x) invalid req\n", req->master_id);
		return -EINVAL;
	}

	if (bw_value != MTK_MMQOS_MAX_BW && hrt_value != MTK_MMQOS_MAX_BW &&
	    (bw_value > max_bw_bound || hrt_value > max_bw_bound)) {
		dev_err(dev, "mm_set(0x%08x) invalid bw=%d hrt=%d bw_bound=%d\n",
			  req->master_id, bw_value, hrt_value, max_bw_bound);

		return -EINVAL;
	}

	if (req->hrt_value == hrt_value && req->bw_value == bw_value &&
	    req->comp_type == comp_type) {
		dev_err(dev, "mm_set no change\n");
		return 0;
	}

	mutex_lock(&bw_mutex);
	req->need_update = true;
	req->hrt_value = hrt_value;
	req->bw_value = bw_value;
	req->comp_type = comp_type;
	mutex_unlock(&bw_mutex);

	return 0;
}

s32 mm_qos_set_bw_request(struct mm_qos_request *req, u32 bw_value, s32 comp_type)
{
	return mm_qos_set_request(req, bw_value, req->hrt_value, comp_type);
}

s32 mm_qos_set_hrt_request(struct mm_qos_request *req, u32 hrt_value)
{
	return mm_qos_set_request(req, req->bw_value, hrt_value, 0);
}

static inline u32 get_comp_value(u32 bw_value, u32 comp_type)
{
	if (comp_type == BW_COMP_DEFAULT)
		return COMP_BW_UPDATE(bw_value);

	return bw_value;
}

void mm_qos_update_all_request(struct list_head *owner_list)
{
	struct mm_qos_request *req = NULL;
	u64 comp_bw;

	if (!owner_list || list_empty(owner_list)) {
		dev_err(dev, "%s: owner_list is invalid\n", __func__);
		return;
	}

	mutex_lock(&bw_mutex);
	list_for_each_entry(req, owner_list, owner_node) {
		if (!req->need_update)
			continue;

		comp_bw = get_comp_value(req->bw_value, req->comp_type);
		dev_err(dev, "%s: set data_bw=%llu peak_bw=%d\n",
			  __func__, comp_bw, req->hrt_value);

		mtk_icc_set_bw(req->icc_path,
			       (req->bw_value == MTK_MMQOS_MAX_BW)
			       ? MTK_MMQOS_MAX_BW : MBps_to_icc(comp_bw),
			       (req->hrt_value == MTK_MMQOS_MAX_BW)
			       ? MTK_MMQOS_MAX_BW : MBps_to_icc(req->hrt_value));

		req->need_update = false;
	}
	mutex_unlock(&bw_mutex);
}

void mm_qos_remove_all_request(struct list_head *owner_list)
{
	struct mm_qos_request *temp, *req = NULL;

	mutex_lock(&bw_mutex);
	list_for_each_entry_safe(req, temp, owner_list, owner_node) {
		dev_err(dev, "mm_del(0x%08x)\n", req->master_id);
		list_del(&req->owner_node);
		req->init = false;
	}
	mutex_unlock(&bw_mutex);
}

void mm_qos_update_all_request_zero(struct list_head *owner_list)
{
	struct mm_qos_request *req = NULL;

	mutex_lock(&bw_mutex);
	list_for_each_entry(req, owner_list, owner_node) {
		mm_qos_set_request(req, 0, 0, 0);
	}
	mutex_unlock(&bw_mutex);

	mm_qos_update_all_request(owner_list);
}

static const struct of_device_id of_mmqos_wrapper_match_tbl[] = {
	{
		.compatible = "mediatek,mt8196-mmqos-wrapper",
		.data = &wrapper_data_mt8196,
	},
	{}
};

static int mmqos_wrapper_probe(struct platform_device *pdev)
{
	dev = &pdev->dev;

	mmqos_wrapper =
		(struct wrapper_data *)of_device_get_match_data(&pdev->dev);
	if (IS_ERR_OR_NULL(mmqos_wrapper))
		return -EINVAL;

	/* 256:Write BW, 2: HRT */
	max_bw_bound = mmqos_wrapper->max_ostd * 256 * 2;

	INIT_LIST_HEAD(&ut_req_list);

	return 0;
}

static struct platform_driver mmqos_wrapper_drv = {
	.probe = mmqos_wrapper_probe,
	.driver = {
		.name = "mtk-mmqos-wrapper",
		.owner = THIS_MODULE,
		.of_match_table = of_mmqos_wrapper_match_tbl,
	},
};

module_platform_driver(mmqos_wrapper_drv);

static s32 qos_ut_case;
struct mm_qos_request ut_req[UT_MAX_REQUEST] = {};

enum {
	TEST_REQUEST_ZERO = -2,
	TEST_REMOVE_REQUEST = -1,
	TEST_REQUEST_SRT = 0,
	TEST_REQUEST_SRT_HRT = 1,
	TEST_SRT_REQUEST = 2,
	TEST_HRT_REQUEST = 3,
	TEST_REQUEST_SRT_RATIO = 4,
	TEST_REQUEST_SRT_HRT_RATIO = 5,
};

static int mmqos_ut_set(const char *val, const struct kernel_param *kp)
{
	u32 req_id = 0, master = 0, dst_id = 0;
	int result = 0, value = 0;

	result = sscanf(val, "%d %d %i %d %i", &qos_ut_case,
			&req_id, &master, &value, &dst_id);
	if (result != 4 && result != 5) {
		dev_err(dev, "invalid input: %s, result(%d)\n", val, result);
		return -EINVAL;
	}

	if (req_id >= UT_MAX_REQUEST) {
		dev_err(dev, "invalid req_id: %u\n", req_id);
		return -EINVAL;
	}

	dev_err(dev, "ut with (case_id,req_id,master,value,dst_id)=(%d,%u,0x%x,%d, 0x%x)\n",
		  qos_ut_case, req_id, master, value, dst_id);

	if (qos_ut_case >= 0)
		mm_qos_add_request(&ut_req_list, &ut_req[req_id], master, dst_id);

	switch (qos_ut_case) {
	case TEST_REQUEST_SRT:
		mm_qos_set_request(&ut_req[req_id], value, 0, BW_COMP_NONE);
		mm_qos_update_all_request(&ut_req_list);
		break;
	case TEST_REQUEST_SRT_HRT:
		mm_qos_set_request(&ut_req[req_id], value, value, BW_COMP_NONE);
		mm_qos_update_all_request(&ut_req_list);
		break;
	case TEST_SRT_REQUEST:
		mm_qos_set_bw_request(&ut_req[req_id], value, BW_COMP_NONE);
		mm_qos_update_all_request(&ut_req_list);
		break;
	case TEST_HRT_REQUEST:
		mm_qos_set_hrt_request(&ut_req[req_id], value);
		mm_qos_update_all_request(&ut_req_list);
		break;
	case TEST_REQUEST_SRT_RATIO:
		mm_qos_set_request(&ut_req[req_id], value, 0, BW_COMP_DEFAULT);
		mm_qos_update_all_request(&ut_req_list);
		break;
	case TEST_REQUEST_SRT_HRT_RATIO:
		mm_qos_set_request(&ut_req[req_id], value,
				   value, BW_COMP_DEFAULT);
		mm_qos_update_all_request(&ut_req_list);
		break;
	case TEST_REMOVE_REQUEST:
		mm_qos_remove_all_request(&ut_req_list);
		break;
	case TEST_REQUEST_ZERO:
		mm_qos_update_all_request_zero(&ut_req_list);
		break;
	default:
		dev_err(dev, "invalid case_id: %d\n", qos_ut_case);
		break;
	}

	return 0;
}

static const struct kernel_param_ops qos_ut_case_ops = {
	.set = mmqos_ut_set,
	.get = param_get_int,
};

module_param_cb(qos_ut_case, &qos_ut_case_ops, &qos_ut_case, 0644);
MODULE_PARM_DESC(qos_ut_case, "force MMQoS UT test case");
MODULE_DESCRIPTION("MTK MMQoS wrapper driver");
MODULE_AUTHOR("Echo.Zhang<echo.zhang@mediatek.com>");
MODULE_LICENSE("GPL");
