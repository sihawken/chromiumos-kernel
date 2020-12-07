// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/types.h>
#include <linux/errno.h>
#include <linux/delay.h>
#include <linux/list.h>
#include <linux/slab.h>
#include <linux/vmalloc.h>

#ifdef CONFIG_PM_SLEEP
#include <linux/device.h>
#include <linux/pm_wakeup.h>
#endif

#include "apusys_drv.h"
#include "mdw_dbg.h"
#include "mdw_cmn.h"
#include "mdw_dev.h"
#include "mdw_cmd.h"
#include "mdw_mem.h"
#include "mdw_usr.h"

#define MDW_CMD_DEFAULT_TIMEOUT (30*1000) //30s

struct mdw_usr_mgr {
	struct list_head list;
	struct mutex mtx;
};

#ifdef CONFIG_PM_SLEEP
static struct wakeup_source *mdw_usr_ws;
static uint32_t ws_cnt;
static struct mutex ws_mtx;
#endif

static struct mdw_usr_mgr u_mgr;

#define LINEBAR \
	"|--------------------------------------------------------"\
	"---------------------------------------------------------|\n"

static void mdw_usr_dump_sdev(struct seq_file *s, struct mdw_usr *u)
{
}

static void mdw_usr_dump_mem(struct seq_file *s, struct mdw_usr *u)
{
	int cnt = 0;
	struct mdw_mem *mm = NULL;
	struct list_head *tmp = NULL, *list_ptr = NULL;

	mdw_con_info(s,
	"|%-10s|%-6s|%-6s|%-20s|%-12s|%-20s|%-12s|%-20s|\n",
		" mem",
		" type",
		" fd",
		" uva",
		" size",
		" iova",
		" iova size",
		" kva");
	mdw_con_info(s, LINEBAR);
	list_for_each_safe(list_ptr, tmp, &u->mem_list) {
		mm = list_entry(list_ptr, struct mdw_mem, u_item);

		mdw_con_info(s,
		"| #%-8d| %-5u| %-5u| 0x%-17llx| %-11d| 0x%-17x| 0x%-9x| 0x%-17llx|\n",
			cnt,
			mm->kmem.mem_type,
			mm->kmem.fd,
			mm->kmem.uva,
			mm->kmem.size,
			mm->kmem.iova,
			mm->kmem.iova_size,
			mm->kmem.kva);
		cnt++;
	}
	mdw_con_info(s, LINEBAR);
}

static void mdw_usr_dump_cmd(struct seq_file *s, struct mdw_usr *u)
{
}

void mdw_usr_dump(struct seq_file *s)
{
	struct list_head *tmp = NULL, *list_ptr = NULL;
	struct mdw_usr *u = NULL;
	int u_cnt = 0;

	mdw_con_info(s, LINEBAR);
	mdw_con_info(s, "|%-113s|\n",
		" apusys user table");
	mdw_con_info(s, LINEBAR);

	mutex_lock(&u_mgr.mtx);
	list_for_each_safe(list_ptr, tmp, &u_mgr.list) {
		u = list_entry(list_ptr, struct mdw_usr, m_item);
		mutex_lock(&u->mtx);

		mdw_con_info(s, "| user (#%-3d)(%-16s)%83s|\n",
			u_cnt, u->comm,
			"");
		mdw_con_info(s, "| pid           = %-96d|\n",
			u->pid);
		mdw_con_info(s, "| tgid          = %-96d|\n",
			u->tgid);
		mdw_con_info(s, "| iova size max = %-96u|\n",
			u->iova_size_max);
		mdw_con_info(s, "| iova size     = %-96u|\n",
			u->iova_size);
		mdw_con_info(s, LINEBAR);

		mdw_usr_dump_cmd(s, u);
		mdw_usr_dump_mem(s, u);
		mdw_usr_dump_sdev(s, u);

		mdw_con_info(s, LINEBAR);
		u_cnt++;
		mutex_unlock(&u->mtx);
	}
	mutex_unlock(&u_mgr.mtx);
}
#undef LINEBAR


//----------------------------------------
static void mdw_usr_ws_init(void)
{
#if defined CONFIG_PM_SLEEP
	char ws_name[16];

	if (snprintf(ws_name, sizeof(ws_name)-1, "apusys_usr") < 0) {
		mdw_drv_err("init rsc wakeup source fail\n");
		return;
	}
	ws_cnt = 0;
	mutex_init(&ws_mtx);
	mdw_usr_ws = wakeup_source_register(NULL, ws_name);
	if (!mdw_usr_ws)
		mdw_drv_err("register ws lock fail!\n");
#else
	mdw_drv_debug("not support pm wakelock\n");
#endif
}

static void mdw_usr_ws_destroy(void)
{
#if defined CONFIG_PM_SLEEP
	ws_cnt = 0;
	wakeup_source_unregister(mdw_usr_ws);
#else
	mdw_drv_debug("not support pm wakelock\n");
#endif
}

void mdw_usr_ws_lock(void)
{
#ifdef CONFIG_PM_SLEEP
	mutex_lock(&ws_mtx);
	if (mdw_usr_ws && !ws_cnt) {
		mdw_flw_debug("lock\n");
		__pm_stay_awake(mdw_usr_ws);
	}
	ws_cnt++;
	mutex_unlock(&ws_mtx);
#else
	mdw_flw_debug("not support pm wakelock\n");
#endif
}

void mdw_usr_ws_unlock(void)
{
#ifdef CONFIG_PM_SLEEP
	mutex_lock(&ws_mtx);
	ws_cnt--;
	if (mdw_usr_ws && !ws_cnt) {
		mdw_flw_debug("unlock\n");
		__pm_relax(mdw_usr_ws);
	}
	mutex_unlock(&ws_mtx);
#else
	mdw_flw_debug("not support pm wakelock\n");
#endif
}

static struct mdw_mem *mdw_usr_mem_create(struct apusys_mem *um, int mem_op)
{
	int ret = 0;
	struct mdw_mem *mm = NULL;

	mm = vzalloc(sizeof(struct mdw_mem));
	if (!mm)
		return NULL;

	/* alloc mem */
	mdw_mem_u2k(um, &mm->kmem);
	switch (mem_op) {
	case APUSYS_MEM_PROP_ALLOC:
		ret = mdw_mem_alloc(mm);
		break;
	case APUSYS_MEM_PROP_IMPORT:
		ret = mdw_mem_import(mm);
		break;
	case APUSYS_MEM_PROP_MAP:
		ret = mdw_mem_map(mm);
		break;
	default:
		ret = -EINVAL;
		break;
	}

	if (ret) {
		vfree(mm);
		mm = NULL;
	} else {
		mdw_mem_k2u(&mm->kmem, um);
	}

	return mm;
}

static int mdw_usr_mem_delete(struct mdw_mem *mm)
{
	int ret = 0;

	if (!mm)
		return -ENODATA;

	switch (mm->kmem.property) {
	case APUSYS_MEM_PROP_ALLOC:
		ret = mdw_mem_free(mm);
		break;
	case APUSYS_MEM_PROP_IMPORT:
		ret = mdw_mem_unimport(mm);
		break;
	case APUSYS_MEM_PROP_MAP:
		ret = mdw_mem_unmap(mm);
		break;
	default:
		ret = -EINVAL;
		break;
	}
	vfree(mm);

	return ret;
}

int mdw_usr_mem_alloc(struct apusys_mem *um, struct mdw_usr *u)
{
	struct mdw_mem *mm = NULL;

	mm = mdw_usr_mem_create(um, APUSYS_MEM_PROP_ALLOC);
	if (!mm)
		return -ENOMEM;

	/* add to user list */
	mutex_lock(&u->mtx);
	list_add_tail(&mm->u_item, &u->mem_list);

	u->iova_size = u->iova_size + mm->kmem.iova_size;
	if (u->iova_size_max < u->iova_size)
		u->iova_size_max = u->iova_size;

	mutex_unlock(&u->mtx);

	return 0;
}

int mdw_usr_mem_free(struct apusys_mem *um, struct mdw_usr *u)
{
	struct list_head *tmp = NULL, *list_ptr = NULL;
	struct mdw_mem *mm = NULL;

	/* get mem from usr list */
	mutex_lock(&u->mtx);
	list_for_each_safe(list_ptr, tmp, &u->mem_list) {
		mm = list_entry(list_ptr, struct mdw_mem, u_item);

		if (mm->kmem.fd == um->fd &&
			mm->kmem.mem_type == um->mem_type) {
			mdw_flw_debug("get mem fd(%d) type(%d)\n",
				mm->kmem.fd, mm->kmem.mem_type);
			list_del(&mm->u_item);
			break;
		}
		mm = NULL;
	}

	if (mm)
		u->iova_size = u->iova_size - mm->kmem.iova_size;

	mutex_unlock(&u->mtx);

	return mdw_usr_mem_delete(mm);
}

int mdw_usr_mem_import(struct apusys_mem *um, struct mdw_usr *u)
{
	struct mdw_mem *mm = NULL;

	mm = mdw_usr_mem_create(um, APUSYS_MEM_PROP_IMPORT);
	if (!mm)
		return -ENOMEM;

	/* add to user list */
	mutex_lock(&u->mtx);
	list_add_tail(&mm->u_item, &u->mem_list);

	u->iova_size = u->iova_size + mm->kmem.iova_size;
	if (u->iova_size_max < u->iova_size)
		u->iova_size_max = u->iova_size;

	mutex_unlock(&u->mtx);

	return 0;
}

int mdw_usr_mem_map(struct apusys_mem *um, struct mdw_usr *u)
{
	struct mdw_mem *mm = NULL;

	mm = mdw_usr_mem_create(um, APUSYS_MEM_PROP_MAP);
	if (!mm)
		return -ENOMEM;

	/* add to user list */
	mutex_lock(&u->mtx);
	list_add_tail(&mm->u_item, &u->mem_list);

	u->iova_size = u->iova_size + mm->kmem.iova_size;
	if (u->iova_size_max < u->iova_size)
		u->iova_size_max = u->iova_size;

	mutex_unlock(&u->mtx);

	return 0;
}

int mdw_usr_ucmd(struct apusys_ioctl_ucmd *uc)
{
	mdw_flw_debug("\n");
	return 0;
}

int mdw_usr_set_pwr(struct apusys_ioctl_power *pwr)
{
	mdw_flw_debug("\n");
	return 0;
}

int mdw_usr_run_cmd_async(struct mdw_usr *u, struct apusys_ioctl_cmd *in)
{
	struct mdw_apu_cmd *c = NULL;
	struct mdw_dev *md = NULL;
	int ret = 0;

	c = mdw_cmd_create(in->mem_fd, in->size, in->offset);
	if (!c)
		return -EINVAL;
	mdw_flw_debug("c(%p)\n", c);

	in->cmd_id = c->kid;
	c->usr = u;
	c->pid = u->pid;
	c->tgid = u->tgid;

	mutex_lock(&u->mtx);
	mdw_flw_debug("\n");
	list_add_tail(&c->u_item, &u->cmd_list);
	mdw_flw_debug("\n");
	md = mdw_dev_get_md();
	if (!md) {
		ret = -ENODEV;
		goto fail_get_dev;
	}
	ret = md->run_async(md, c);
	/* fail */
	if (ret)
		goto fail_cmd_exec;

	goto out;

fail_cmd_exec:
	list_del(&c->u_item);
	mdw_cmd_delete(c);
fail_get_dev:
out:
	mutex_unlock(&u->mtx);

	return ret;
}

int mdw_wait_cmd(struct mdw_apu_cmd *c)
{
	int ret = 0;
	struct mdw_dev *md = NULL;

	md = mdw_dev_get_md();
	if (!md)
		return -ENODEV;

	mdw_usr_ws_lock();

	ret = md->wait_cmd(md, c);
	if (ret)
		mdw_dbg_aee("apusys midware wait timeout");

	/* Remove u_item anyway */
	mutex_lock(&c->usr->mtx);
	list_del(&c->u_item);
	if (c->file)
		c->file->private_data = NULL;
	mutex_unlock(&c->usr->mtx);

	/* return busy from rv status */
	if (c->s_msg.msg.c.status == MDW_IPI_MSG_STATUS_BUSY) {
		mdw_drv_warn("up busy\n");
		ret = -EBUSY;
	}

	mdw_cmd_delete(c);

	mdw_usr_ws_unlock();

	return ret;
}

int mdw_usr_wait_cmd(struct mdw_usr *u, struct apusys_ioctl_cmd *in)
{
	struct mdw_apu_cmd *c = NULL;
	struct list_head *tmp = NULL, *list_ptr = NULL;

	mdw_flw_debug("\n");

	/* get mem from usr list */
	mutex_lock(&u->mtx);
	list_for_each_safe(list_ptr, tmp, &u->cmd_list) {
		c = list_entry(list_ptr, struct mdw_apu_cmd, u_item);
		mdw_flw_debug("cmd(0x%llx/0x%llx) matching...\n",
			c->kid, in->cmd_id);

		if (c->kid == in->cmd_id)
			break;

		c = NULL;
	}
	mutex_unlock(&u->mtx);

	if (!c) {
		mdw_drv_err("no cmd(0x%llx) to wait\n", in->cmd_id);
		return -EINVAL;
	}
	mdw_flw_debug("wait cmd(0x%llx)\n", c->kid);

	return mdw_wait_cmd(c);
}

int mdw_usr_run_cmd_sync(struct mdw_usr *u, struct apusys_ioctl_cmd *in)
{
	int ret = 0;

	ret = mdw_usr_run_cmd_async(u, in);
	if (ret)
		return ret;

	return mdw_usr_wait_cmd(u, in);
}

struct mdw_usr *mdw_usr_create(void)
{
	struct mdw_usr *u = NULL;
	struct mdw_dev *md = NULL;

	u = vzalloc(sizeof(struct mdw_usr));
	if (!u)
		return NULL;

	md = mdw_dev_get_md();
	if (md)
		md->handshake(md);

	INIT_LIST_HEAD(&u->cmd_list);
	INIT_LIST_HEAD(&u->sdev_list);
	INIT_LIST_HEAD(&u->mem_list);
	mutex_init(&u->mtx);
	get_task_comm(u->comm, current);
	u->pid = current->pid;
	u->tgid = current->tgid;

	mutex_lock(&u_mgr.mtx);
	list_add_tail(&u->m_item, &u_mgr.list);
	mutex_unlock(&u_mgr.mtx);

	return u;
}

void mdw_usr_destroy(struct mdw_usr *u)
{
	struct list_head *tmp = NULL, *list_ptr = NULL;
	struct mdw_mem *mm = NULL;
	struct mdw_apu_cmd *c = NULL;

	mutex_lock(&u_mgr.mtx);
	mutex_lock(&u->mtx);

	list_for_each_safe(list_ptr, tmp, &u->cmd_list) {
		c = list_entry(list_ptr, struct mdw_apu_cmd, u_item);
		list_del(&c->u_item);
		mdw_drv_warn("residual cmd(0x%llx)\n", c->kid);
		mdw_cmd_delete(c);
	}

	list_for_each_safe(list_ptr, tmp, &u->mem_list) {
		mm = list_entry(list_ptr, struct mdw_mem, u_item);
		list_del(&mm->u_item);
		mdw_drv_warn("residual mem(0x%x)\n", mm->kmem.iova);
		mdw_usr_mem_delete(mm);
	}

	mutex_unlock(&u->mtx);
	list_del(&u->m_item);
	mutex_unlock(&u_mgr.mtx);

	vfree(u);
}

int mdw_usr_init(void)
{
	memset(&u_mgr, 0, sizeof(u_mgr));
	INIT_LIST_HEAD(&u_mgr.list);
	mutex_init(&u_mgr.mtx);
	mdw_usr_ws_init();

	return 0;
}

void mdw_usr_exit(void)
{
	mdw_usr_ws_destroy();
}
