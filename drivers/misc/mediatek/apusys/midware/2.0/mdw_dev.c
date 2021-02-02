// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/types.h>
#include <linux/vmalloc.h>
#include <linux/list.h>
#include <linux/spinlock.h>
#include <linux/delay.h>
#include <linux/atomic.h>

#include "apusys_drv.h"
#include "apu_ctrl_rpmsg.h"
#include "mdw_mem.h"
#include "mdw_cmn.h"
#include "mdw_dev.h"
#include "mdw_msg.h"
#include "mdw_export.h"

struct mdw_dev_mgr {
	struct mdw_dev *md_arr[APUSYS_DEVICE_MAX];
	struct list_head md_list;
	struct mutex mtx;

	/* overall info */
	uint32_t md_num;

	uint64_t magic;
	uint8_t cmd_version;
	uint64_t dev_bmp;
	uint8_t dev_num[APUSYS_DEVICE_MAX];
};

static struct mdw_dev_mgr md_mgr;

#define MDW_CMD_IPI_TIMEOUT (2*1000) //ms
#define MDW_CMD_DEFAULT_TIMEOUT (30 * 1000) //ms

static void mdw_dev_show(struct mdw_dev *ud)
{
	int i = 0;

	mdw_drv_debug("---------------------------\n");
	mdw_drv_debug(" mdw device information\n");
	mdw_drv_debug("---------------------------\n");
	mdw_drv_debug(" magic = 0x%llx\n", ud->magic);
	mdw_drv_debug(" cmd version = %u\n", ud->version);
	mdw_drv_debug(" dev bmp = 0x%llx\n", ud->dev_bmp);
	for (i = 0; i < sizeof(ud->dev_num)/
		sizeof(ud->dev_num[0]); i++) {
		if (!ud->dev_num[i])
			continue;
		mdw_drv_debug(" dev num(%d) = %u\n", i, ud->dev_num[i]);
	}
	mdw_drv_debug("---------------------------\n");
}

void mdw_dev_show_all(void)
{
	int i = 0;

	for (i = 0; i < md_mgr.md_num; i++)
		mdw_dev_show(md_mgr.md_arr[i]);
}

static int mdw_dev_set_power(struct mdw_dev *md, uint32_t type, uint8_t idx)
{
	return 0;
}

unsigned long long mdw_dev_get_magic(void)
{
	return md_mgr.magic;
}

unsigned int mdw_dev_get_ver(void)
{
	return md_mgr.cmd_version;
}

unsigned long long mdw_dev_get_dev_bmp(void)
{
	return md_mgr.dev_bmp;
}

int mdw_dev_get_dev_num(uint32_t type)
{
	return (int)md_mgr.dev_num[type];
}

struct mdw_dev *mdw_dev_get_md(void)
{
	return list_first_entry_or_null(&md_mgr.md_list,
		struct mdw_dev, m_item);
}

static struct mdw_ipi_msg_sync *mdw_dev_get_msg(struct mdw_dev *md,
	uint64_t sync_id)
{
	struct mdw_ipi_msg_sync *s_msg = NULL;
	struct list_head *tmp = NULL, *list_ptr = NULL;

	mdw_drv_debug("get msg(0x%llx)\n", sync_id);

	mutex_lock(&md->msg_mtx);
	list_for_each_safe(list_ptr, tmp, &md->s_list) {
		s_msg = list_entry(list_ptr, struct mdw_ipi_msg_sync, ud_item);
		if (s_msg->msg.sync_id == sync_id)
			break;
		s_msg = NULL;
	}
	mutex_unlock(&md->msg_mtx);

	return s_msg;
}

static int mdw_dev_send_msg(struct mdw_dev *md, struct mdw_ipi_msg_sync *s_msg)
{
	int ret = 0;

	s_msg->msg.sync_id = (uint64_t)s_msg;
	mdw_drv_debug("sync id(0x%llx)\n", s_msg->msg.sync_id);

	mutex_lock(&md->msg_mtx);
	list_add_tail(&s_msg->ud_item, &md->s_list);
	mutex_unlock(&md->msg_mtx);

	/* send */
	ret = apu_ctrl_send_msg(MDW_SEND_CMD_ID,
		&s_msg->msg, sizeof(struct mdw_ipi_msg), 0);
	if (ret) {
		mdw_drv_err("send msg(0x%llx) fail\n", s_msg->msg.sync_id);
		mutex_lock(&md->msg_mtx);
		list_del(&s_msg->ud_item);
		mutex_unlock(&md->msg_mtx);
	}

	return ret;
}

static int mdw_dev_send_sync(struct mdw_dev *md, struct mdw_ipi_msg *msg)
{
	int ret = 0;
	struct mdw_ipi_msg_sync *s_msg = NULL;
	unsigned long timeout = msecs_to_jiffies(MDW_CMD_IPI_TIMEOUT);

	s_msg = vzalloc(sizeof(*s_msg));
	if (!s_msg)
		return -ENOMEM;

	memcpy(&s_msg->msg, msg, sizeof(*s_msg));
	init_completion(&s_msg->cmplt);

	mutex_lock(&md->mtx);
	/* send */
	ret = mdw_dev_send_msg(md, s_msg);
	if (ret) {
		mdw_drv_err("send msg fail\n");
		goto fail_send_sync;
	}
	mutex_unlock(&md->mtx);

	/* wait for response */
	if (!wait_for_completion_timeout(&s_msg->cmplt, timeout)) {
		mdw_drv_err("ipi no response\n");
		mutex_lock(&md->msg_mtx);
		list_del(&s_msg->ud_item);
		mutex_unlock(&md->msg_mtx);
		ret = -ETIME;
	} else {
		memcpy(msg, &s_msg->msg, sizeof(*msg));
		ret = msg->ret;
		if (ret)
			mdw_drv_warn("up return fail(%d)\n", ret);
	}

	goto out;

fail_send_sync:
	mutex_unlock(&md->mtx);
out:
	vfree(s_msg);

	return ret;
}

static int mdw_dev_send_cmd(struct mdw_dev *md, struct mdw_apu_cmd *c)
{
	int ret = 0;

	mdw_drv_debug("pid(%d) run cmd(0x%llx/0x%llx)\n", current->pid, c->u_hdr->uid, c->kid);

	c->s_msg.msg.id = MDW_IPI_APU_CMD;
	c->s_msg.msg.c.iova = c->buf.kmem.iova;
	c->s_msg.msg.c.size = c->buf.kmem.size;
	c->s_msg.msg.c.start_ts_ns = c->start_ts_ns;

	/* send */
	ret = mdw_dev_send_msg(md, &c->s_msg);
	if (ret)
		mdw_drv_err("pid(%d) send msg fail\n", current->pid);

	return ret;
}

static int mdw_dev_run_cmd(struct mdw_dev *md, struct mdw_apu_cmd *c)
{
	int ret = 0;


	mutex_lock(&md->mtx);
	if (atomic_read(&md->clock_flag))
		list_add_tail(&c->d_item, &md->c_list);
	else
		ret = mdw_dev_send_cmd(md, c);
	mutex_unlock(&md->mtx);

	return ret;
}

static int mdw_dev_wait_cmd(struct mdw_dev *md, struct mdw_apu_cmd *c)
{
	int ret = 0, retry = 100, retry_time = 50;
	unsigned long timeout = msecs_to_jiffies(MDW_CMD_DEFAULT_TIMEOUT);

rewait:
	ret = wait_for_completion_interruptible_timeout(
		&c->s_msg.cmplt, timeout);
	if (ret == -ERESTARTSYS) { //restart
		if (retry) {
			if (!(retry % 20))
				mdw_drv_warn("cmd(0x%llx) rewait(%d)\n",
					c->kid, retry);

			retry--;
			msleep(retry_time);
			goto rewait;
		} else {
			mdw_drv_warn("cmd(0x%llx) leak\n", c->kid);
		}

	} else if (ret == 0) { //timeout
		mdw_drv_err("pid(%d) cmd(0x%llx) timeout ms(%u)\n",
			current->pid, c->kid, jiffies_to_msecs(timeout));
		ret = -ETIME;

	} else if (ret < 0) { //error
		mdw_drv_err("pid(%d) cmd(0x%llx) fail(%d)\n",
			current->pid, c->kid, ret);
	} else { //success
		mdw_drv_debug("pid(%d) wait cmd(0x%llx/0x%llx) ok\n", current->pid, c->u_hdr->uid, c->kid);
		ret = 0;
	}

	if (ret) {
		mutex_lock(&md->msg_mtx);
		if (list_empty_careful(&c->d_item))
			list_del(&c->s_msg.ud_item);
		else
			list_del(&c->d_item);
		mutex_unlock(&md->msg_mtx);
	} else if (c->s_msg.msg.c.status){
		ret = -ETIME;
	}

	return ret;
}

static int mdw_dev_lock_msg(struct mdw_dev *md)
{
	int ret = 0;

	mutex_lock(&md->mtx);
	/* check flag */
	if (atomic_read(&md->clock_flag)) {
		mdw_drv_err("md_msg lock twice\n");
		ret = -EINVAL;
		goto out;
	}

	/* check msg list empty */
	mutex_lock(&md->msg_mtx);
	if (!list_empty_careful(&md->s_list))
		ret = -EBUSY;
	else
		atomic_set(&md->clock_flag, 1);
	mutex_unlock(&md->msg_mtx);

out:
	mutex_unlock(&md->mtx);
	return ret;
}

static int mdw_dev_unlock_msg(struct mdw_dev *md)
{
	int ret = 0;

	mutex_lock(&md->mtx);
	/* check flag */
	if (!atomic_read(&md->clock_flag)) {
		mdw_drv_err("md msg unlock twice\n");
		ret = -EINVAL;
		goto out;
	}

	atomic_set(&md->clock_flag, 0);
	schedule_work(&(md->c_wk));

out:
	mutex_unlock(&md->mtx);
	return ret;
}

static void mdw_dev_unlock_msg_func(struct work_struct *wk)
{
	struct mdw_apu_cmd *c = NULL;
	struct list_head *tmp = NULL, *list_ptr = NULL;
	struct mdw_dev *md =
		container_of(wk, struct mdw_dev, c_wk);

	mutex_lock(&md->mtx);

	if (atomic_read(&md->clock_flag))
		goto out;

	list_for_each_safe(list_ptr, tmp, &md->c_list) {
		c = list_entry(list_ptr, struct mdw_apu_cmd, d_item);

		mdw_flw_debug("re-trigger cmd(0x%llx)\n", c->kid);
		if (mdw_dev_send_cmd(md, c))
			mdw_drv_err("send cmd(0x%llx) fail\n", c->kid);
		else
			list_del(&c->d_item);
	}

out:
	mutex_unlock(&md->mtx);
}

static void mdw_ipi_callback(u32 id, void *priv, void *data, u32 len)
{
	struct mdw_ipi_msg *msg = (struct mdw_ipi_msg *)data;
	struct mdw_dev *md = (struct mdw_dev *)priv;
	struct mdw_ipi_msg_sync *s_msg = NULL;

	mdw_drv_debug("callback msg(%d/0x%llx)\n", msg->id, msg->sync_id);

	s_msg = mdw_dev_get_msg(md, msg->sync_id);
	if (!s_msg)
		mdw_drv_err("get msg fail(0x%llx)\n", msg->sync_id);
	else {
		memcpy(&s_msg->msg, msg, sizeof(*msg));
		mutex_lock(&md->msg_mtx);
		list_del(&s_msg->ud_item);
		mutex_unlock(&md->msg_mtx);
		complete(&s_msg->cmplt);
	}
}

static int mdw_dev_set_param(struct mdw_dev *md, uint32_t idx, uint32_t val)
{
	struct mdw_ipi_msg msg;
	int ret = 0;

	memset(&msg, 0, sizeof(msg));
	msg.id = MDW_IPI_PARAM;
	memcpy(&msg.p, &md->param, sizeof(msg.p));
	switch (idx) {
	case MDW_PARAM_UPLOG:
		msg.p.uplog = val;
		break;
	case MDW_PARAM_PREEMPT_POLICY:
		msg.p.preempt_policy = val;
		break;
	case MDW_PARAM_SCHED_POLICY:
		msg.p.sched_policy = val;
		break;
	default:
		return -EINVAL;
	}

	ret = mdw_dev_send_sync(md, &msg);
	if (!ret)
		memcpy(&md->param, &msg.p, sizeof(msg.p));

	return ret;
}

static uint32_t mdw_dev_get_param(struct mdw_dev *md, uint32_t idx)
{
	uint32_t ret = 0;

	switch (idx) {
	case MDW_PARAM_UPLOG:
		ret = (int)md->param.uplog;
		break;
	case MDW_PARAM_PREEMPT_POLICY:
		ret = (int)md->param.preempt_policy;
		break;
	case MDW_PARAM_SCHED_POLICY:
		ret = (int)md->param.sched_policy;
		break;
	default:
		ret = -EINVAL;
	}

	return ret;
}

static int mdw_dev_handshake(struct mdw_dev *md)
{
	struct mdw_ipi_msg msg;
	int ret = 0, type = 0;

	if (atomic_read(&md->is_init)) {
		mdw_flw_debug("ready inited\n");
		goto out;
	}

	memset(&msg, 0, sizeof(msg));
	msg.id = MDW_IPI_HANDSHAKE;
	msg.h.h_id = MDW_IPI_HANDSHAKE_BASIC_INFO;
	ret = mdw_dev_send_sync(md, &msg);
	if (ret)
		goto out;

	if (msg.id != MDW_IPI_HANDSHAKE ||
		msg.h.h_id != MDW_IPI_HANDSHAKE_BASIC_INFO) {
		ret = -EINVAL;
		goto out;
	}

	md->magic = msg.h.basic.magic;
	md->version = msg.h.basic.version;
	md->dev_bmp = msg.h.basic.dev_bmp;
	mutex_lock(&md_mgr.mtx);
	md_mgr.magic = md->magic;
	md_mgr.cmd_version = md->version;
	md_mgr.dev_bmp |= md->dev_bmp;
	mutex_unlock(&md_mgr.mtx);
	mdw_drv_debug("ud info(0x%llx/%u/0x%llx)\n",
		md->magic, md->version, md->dev_bmp);

	do {
		type = find_next_bit((unsigned long *)&md->dev_bmp, APUSYS_DEVICE_MAX, type);
		if (type >= APUSYS_DEVICE_MAX)
			break;

		memset(&msg, 0, sizeof(msg));
		msg.id = MDW_IPI_HANDSHAKE;
		msg.h.h_id = MDW_IPI_HANDSHAKE_DEV_NUM;
		msg.h.dev.type = type;
		ret = mdw_dev_send_sync(md, &msg);
		if (ret)
			break;

		if (msg.id != MDW_IPI_HANDSHAKE ||
			msg.h.h_id != MDW_IPI_HANDSHAKE_DEV_NUM) {
			ret = -EINVAL;
			break;
		}

		md->dev_num[msg.h.dev.type] = msg.h.dev.num;
		mdw_drv_debug("type(%d) num(%u)\n", type, msg.h.dev.num);
		mutex_lock(&md_mgr.mtx);
		md_mgr.dev_num[msg.h.dev.type] += md->dev_num[msg.h.dev.type];
		mutex_unlock(&md_mgr.mtx);
		type++;
	} while (type < APUSYS_DEVICE_MAX);

	atomic_set(&md->is_init,  1);
out:
	return ret;
}

static void mdw_dev_destroy(struct mdw_dev *md)
{
	mdw_flw_debug("%d\n", __LINE__);
	apu_ctrl_unregister_channel(MDW_RECV_CMD_ID);
	apu_ctrl_unregister_channel(MDW_SEND_CMD_ID);

	vfree(md);
}

struct mdw_dev *mdw_dev_create(struct platform_device *pdev)
{
	struct mdw_dev *md = NULL;
	int ret = 0;

	if (md_mgr.md_num >= sizeof(md_mgr.md_arr)/
		sizeof(md_mgr.md_arr[0]))
		return NULL;

	//md = devm_kzalloc(&pdev->dev, sizeof(struct mdw_dev), GFP_KERNEL);
	md = vzalloc(sizeof(struct mdw_dev));
	if (!md)
		return NULL;

	md->dev = &pdev->dev;
	dev_set_drvdata(&pdev->dev, md);

	/* register ipi for cmd send */
	ret = apu_ctrl_register_channel(MDW_SEND_CMD_ID, NULL, md,
		&md->tmp_msg, sizeof(md->tmp_msg));
	if (ret) {
		mdw_drv_err("register send ipi fail\n");
		goto fail_register_send_ipi;
	}

	/* register ipi for cmd send */
	ret = apu_ctrl_register_channel(MDW_RECV_CMD_ID, mdw_ipi_callback,
		md, &md->msg, sizeof(md->msg));
	if (ret) {
		mdw_drv_err("register recv ipi fail\n");
		goto fail_register_recv_ipi;
	}

	/* init up dev */
	mutex_init(&md->mtx);
	mutex_init(&md->msg_mtx);
	INIT_LIST_HEAD(&md->s_list);
	atomic_set(&md->is_init, 0);
	INIT_LIST_HEAD(&md->c_list);
	atomic_set(&md->clock_flag, 0);
	INIT_WORK(&(md->c_wk), &mdw_dev_unlock_msg_func);
	md->show = mdw_dev_show;
	md->handshake = mdw_dev_handshake;
	md->set_param = mdw_dev_set_param;
	md->get_param = mdw_dev_get_param;
	md->set_power = mdw_dev_set_power;
	md->run_async = mdw_dev_run_cmd;
	md->wait_cmd = mdw_dev_wait_cmd;
	md->lock = mdw_dev_lock_msg;
	md->unlock = mdw_dev_unlock_msg;
	md->destroy = mdw_dev_destroy;

	list_add_tail(&md->m_item, &md_mgr.md_list);
	md_mgr.md_arr[md_mgr.md_num] = md;
	md_mgr.md_num++;

fail_register_recv_ipi:
fail_register_send_ipi:
	return md;
}

int mdw_dev_lock(void)
{
	struct list_head *tmp = NULL, *list_ptr = NULL;
	struct mdw_dev *md = NULL;
	int ret = 0;

	mutex_lock(&md_mgr.mtx);

	list_for_each_safe(list_ptr, tmp, &md_mgr.md_list) {
		md = list_entry(list_ptr, struct mdw_dev, m_item);
		ret = md->lock(md);
		if (ret)
			break;
	}

	mutex_unlock(&md_mgr.mtx);
	return ret;
}

int mdw_dev_unlock(void)
{
	struct list_head *tmp = NULL, *list_ptr = NULL;
	struct mdw_dev *md = NULL;
	int ret = 0;

	mutex_lock(&md_mgr.mtx);

	list_for_each_safe(list_ptr, tmp, &md_mgr.md_list) {
		md = list_entry(list_ptr, struct mdw_dev, m_item);
		ret = md->unlock(md);
		if (ret)
			break;
	}

	mutex_unlock(&md_mgr.mtx);
	return ret;
}

int mdw_dev_init(void)
{
	memset(&md_mgr, 0, sizeof(struct mdw_dev_mgr));
	mutex_init(&md_mgr.mtx);
	INIT_LIST_HEAD(&md_mgr.md_list);

	return 0;
}

void mdw_dev_exit(void)
{
}
