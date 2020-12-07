// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/kernel.h>
#include <linux/miscdevice.h>
#include <linux/platform_device.h>
#include <linux/module.h>
#include <linux/uaccess.h>
#include <linux/of.h>

#include "apusys_core.h"
#include "apusys_drv.h"
#include "mdw_sysfs.h"
#include "mdw_drv.h"
#include "mdw_dbg.h"
#include "mdw_cmn.h"
#include "mdw_mem.h"
#include "mdw_usr.h"
#include "mdw_dev.h"

#define APU_MDW_DEV_NAME "apusys"


static int mdw_handshake(struct apusys_ioctl_hs *hs)
{
	int ret = 0;

	hs->magic_num = mdw_dev_get_magic();
	hs->cmd_version = mdw_dev_get_ver();
	switch (hs->type) {
	case APUSYS_HANDSHAKE_BEGIN:
		hs->begin.mem_support = mdw_mem_get_support();
		hs->begin.dev_support = mdw_dev_get_dev_bmp();
		hs->begin.dev_type_max = 64;
		if (hs->begin.mem_support & (1UL << APUSYS_MEM_VLM)) {
			mdw_mem_get_vlm(&hs->begin.vlm_start,
				&hs->begin.vlm_size);
		} else {
			hs->begin.vlm_start = 0;
			hs->begin.vlm_size = 0;
		}

		mdw_drv_debug("support dev(0x%llx)mem(0x%x/0x%x/%u)\n",
			hs->begin.dev_support,
			hs->begin.mem_support,
			hs->begin.vlm_start,
			hs->begin.vlm_size);
		break;

	case APUSYS_HANDSHAKE_QUERY_DEV:
		hs->dev.num = mdw_dev_get_dev_num(hs->dev.type);
		if (hs->dev.num <= 0)
			ret = -ENODEV;
		mdw_drv_debug("dev(%u) num(%u)\n", hs->dev.type, hs->dev.num);
		break;

	default:
		mdw_drv_debug("wrong handshake type(%d)\n",
			hs->type);
		ret = -EINVAL;
		break;
	}

	return ret;
}

static long mdw_ioctl(struct file *filp, unsigned int cmd, unsigned long arg)
{
	int ret = 0;
	struct apusys_mem um;
	struct apusys_ioctl_cmd ucmd;
	struct apusys_ioctl_hs hs;
	struct mdw_usr *u;
	struct apusys_ioctl_power upwr;
	struct apusys_ioctl_ucmd uc;

	u = (struct mdw_usr *)filp->private_data;

	mdw_drv_err("ioctl function cmd %x\n", cmd);
	switch (cmd) {
	case APUSYS_IOCTL_HANDSHAKE:
		/* handshaking, pass kernel apusys information */
		if (copy_from_user(&hs, (void *)arg,
			sizeof(struct apusys_ioctl_hs))) {
			mdw_drv_err("copy handshake struct fail\n");
			ret = -EINVAL;
			goto out;
		}

		ret = mdw_handshake(&hs);
		if (ret)
			goto out;

		if (copy_to_user((void *)arg, &hs,
			sizeof(struct apusys_ioctl_hs))) {
			mdw_drv_err("handshake with user fail\n");
			ret = -EINVAL;
		}
		break;

	case APUSYS_IOCTL_MEM_ALLOC:
		if (copy_from_user(&um, (void *)arg,
			sizeof(struct apusys_mem))) {
			mdw_drv_err("copy mem struct fail\n");
			ret = -EINVAL;
			goto out;
		}

		ret = mdw_usr_mem_alloc(&um, u);
		if (ret)
			goto out;

		if (copy_to_user((void *)arg, &um,
			sizeof(struct apusys_mem))) {
			mdw_drv_err("copy mem struct to u fail\n");
			ret = -EINVAL;
		}
		break;

	case APUSYS_IOCTL_MEM_IMPORT:
		if (copy_from_user(&um, (void *)arg,
			sizeof(struct apusys_mem))) {
			mdw_drv_err("copy mem struct fail\n");
			ret = -EINVAL;
			goto out;
		}

		ret = mdw_usr_mem_import(&um, u);
		if (ret)
			goto out;

		if (copy_to_user((void *)arg, &um,
			sizeof(struct apusys_mem))) {
			mdw_drv_err("copy mem struct to u fail\n");
			ret = -EINVAL;
		}
		break;

	case APUSYS_IOCTL_MEM_MAP:
		if (copy_from_user(&um, (void *)arg,
			sizeof(struct apusys_mem))) {
			mdw_drv_err("copy mem struct fail\n");
			ret = -EINVAL;
			goto out;
		}

		ret = mdw_usr_mem_map(&um, u);
		if (ret)
			goto out;

		if (copy_to_user((void *)arg, &um,
			sizeof(struct apusys_mem))) {
			mdw_drv_err("copy mem struct to u fail\n");
			ret = -EINVAL;
		}
		break;

	case APUSYS_IOCTL_MEM_FREE:
	case APUSYS_IOCTL_MEM_UNIMPORT:
	case APUSYS_IOCTL_MEM_UNMAP:
		if (copy_from_user(&um, (void *)arg,
			sizeof(struct apusys_mem))) {
			mdw_drv_err("copy mem struct fail\n");
			ret = -EINVAL;
			goto out;
		}

		ret = mdw_usr_mem_free(&um, u);
		break;

	case APUSYS_IOCTL_RUN_CMD_SYNC:
		if (copy_from_user(&ucmd, (void *)arg,
			sizeof(struct apusys_ioctl_cmd))) {
			mdw_drv_err("copy cmd struct fail\n");
			ret = -EINVAL;
			goto out;
		}

		ret = mdw_usr_run_cmd_sync(u, &ucmd);
		break;

	case APUSYS_IOCTL_RUN_CMD_ASYNC:
		if (copy_from_user(&ucmd, (void *)arg,
			sizeof(struct apusys_ioctl_cmd))) {
			mdw_drv_err("copy cmd struct fail\n");
			ret = -EINVAL;
			goto out;
		}

		ret = mdw_usr_run_cmd_async(u, &ucmd);

		if (copy_to_user((void *)arg, &ucmd,
			sizeof(struct apusys_ioctl_cmd))) {
			mdw_drv_err("copy cmd struct to u fail\n");
			ret = -EINVAL;
		}
		break;

	case APUSYS_IOCTL_WAIT_CMD:
		if (copy_from_user(&ucmd, (void *)arg,
			sizeof(struct apusys_ioctl_cmd))) {
			mdw_drv_err("copy cmd struct fail\n");
			ret = -EINVAL;
			goto out;
		}

		ret = mdw_usr_wait_cmd(u, &ucmd);
		break;

	case APUSYS_IOCTL_SET_POWER:
		ret = copy_from_user(&upwr, (void *)arg,
			sizeof(struct apusys_ioctl_power));
		if (ret) {
			mdw_drv_err("copy power struct fail\n");
			goto out;
		}

		ret = mdw_usr_set_pwr(&upwr);
		break;

	case APUSYS_IOCTL_DEVICE_ALLOC:
		ret = -EINVAL;
		break;

	case APUSYS_IOCTL_DEVICE_FREE:
		ret = -EINVAL;
		break;

	case APUSYS_IOCTL_FW_LOAD:
		mdw_drv_warn("not support fw load\n");
		ret = -EINVAL;
		break;

	case APUSYS_IOCTL_FW_UNLOAD:
		mdw_drv_warn("not support fw unload\n");
		ret = -EINVAL;
		break;

	case APUSYS_IOCTL_USER_CMD:
		ret = copy_from_user(&uc, (void *)arg,
			sizeof(struct apusys_ioctl_ucmd));
		if (ret) {
			mdw_drv_err("copy ucmd struct fail\n");
			goto out;
		}

		ret = mdw_usr_ucmd(&uc);
		break;

	case APUSYS_IOCTL_SEC_DEVICE_LOCK:
		mdw_drv_warn("not support sec device lock\n");
		ret = -EINVAL;
		break;

	case APUSYS_IOCTL_SEC_DEVICE_UNLOCK:
		mdw_drv_warn("not support sec device lock\n");
		ret = -EINVAL;
		break;

	default:
		ret = -EINVAL;
		break;
	}

out:
	mdw_flw_debug("cmd(%u)ret(%d)\n", _IOC_NR(cmd), ret);
	return ret;
}

static int mdw_open(struct inode *inode, struct file *filp)
{
	struct mdw_usr *u;

	u = mdw_usr_create();
	if (!u) {
		mdw_drv_debug("+Fail");
		return -ENOMEM;
	}


	filp->private_data = u;

	mdw_drv_debug("+");
	return 0;
}

static int mdw_release(struct inode *inode, struct file *filp)
{
	struct mdw_usr *u;

	u = filp->private_data;
	mdw_usr_destroy(u);

	return 0;
}

#ifdef CONFIG_COMPAT
static long mdw_compat_ioctl (struct file *filp, unsigned int cmd, unsigned long arg)
{
    return mdw_ioctl(filp, cmd, (unsigned long)compat_ptr(arg));
}
#endif

static const struct file_operations mdw_fops = {
	.unlocked_ioctl	= mdw_ioctl,
	.open		= mdw_open,
	.release	= mdw_release,
#ifdef CONFIG_COMPAT
 	.compat_ioctl = mdw_compat_ioctl,
#endif
};

static int mdw_probe(struct platform_device *pdev)
{
	struct mdw_dev *mdw_dev = NULL;
	int ret = 0;

	mdw_drv_info("+\n");
	mdw_dbg_init();
	mdw_mem_init();
	mdw_usr_init();
	mdw_dev_init();
	mdw_sysfs_init(&pdev->dev);

	mdw_dev = mdw_dev_create(pdev);
	if (!mdw_dev)
		return -ENODEV;

	/* register misc device */
	mdw_dev->misc.minor = MISC_DYNAMIC_MINOR;
	mdw_dev->misc.fops = &mdw_fops;
	mdw_dev->misc.name = "apusys";
	mdw_dev->misc.parent = pdev->dev.parent;

	ret = misc_register(&mdw_dev->misc);
	if (ret)
		mdw_drv_err("misc_register failed\n");

	mdw_drv_info("-\n");

	return ret;
}

static int mdw_remove(struct platform_device *pdev)
{
	struct mdw_dev *md = dev_get_drvdata(&pdev->dev);

	mdw_drv_info("+\n");
	misc_deregister(&md->misc);
	md->destroy(md);
	mdw_sysfs_exit();
	mdw_dev_exit();
	mdw_usr_exit();
	mdw_mem_exit();
	mdw_dbg_exit();

	mdw_drv_info("-\n");

	return 0;
}

static struct platform_driver mdw_pdrv = {
	.probe = mdw_probe,
	.remove = mdw_remove,
	.driver = {
		.name = APU_MDW_DEV_NAME,
		.owner = THIS_MODULE,
#if 0//def CONFIG_PM
		.pm = &mdw_pm_ops,
#endif
	},
};

static void mdw_dev_release(struct device *dev)
{
}

static struct platform_device mdw_pdev = {
	.name = APU_MDW_DEV_NAME,
	.id = -1,
	.dev = {
			.release = mdw_dev_release,
		},
};

int mdw_init(struct apusys_core_info *info)
{
	if (platform_driver_register(&mdw_pdrv)) {
		mdw_drv_err("failed to register apusys midware driver");
		return -ENODEV;
	}

	if (platform_device_register(&mdw_pdev)) {
		mdw_drv_err("failed to register apusys midware device");
		platform_driver_unregister(&mdw_pdrv);
		return -ENODEV;
	}

	return 0;
}

void mdw_exit(void)
{
	mdw_drv_info("%d\n", __LINE__);
	platform_device_unregister(&mdw_pdev);
	mdw_drv_info("%d\n", __LINE__);
	platform_driver_unregister(&mdw_pdrv);
	mdw_drv_info("%d\n", __LINE__);
}
