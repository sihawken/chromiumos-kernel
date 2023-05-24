// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2023 MediaTek Inc.
 */

#include <linux/slab.h>
#include <linux/uaccess.h>

#include "mdw.h"
#include "mdw_ioctl.h"

int mdw_util_ioctl(struct mdw_fpriv *mpriv, void *data)
{
	union mdw_util_args *args = (union mdw_util_args *)data;
	struct mdw_util_in *in = (struct mdw_util_in *)args;
	struct mdw_device *mdev = mpriv->mdev;
	void *mem_ucmd = NULL;
	int ret = 0;

	pr_debug("s(0x%llx) op::%d\n", (uint64_t)mpriv, args->in.op);

	switch (args->in.op) {
	case MDW_UTIL_IOCTL_SETPOWER:
		ret = mdev->dev_funcs->set_power(mdev, in->power.dev_type,
			in->power.core_idx, in->power.boost);
		break;

	case MDW_UTIL_IOCTL_UCMD:
		if (!in->ucmd.size || !in->ucmd.handle) {
			dev_err(mpriv->mdev->dev, "[error] invalid ucmd(%u/0x%llx) param\n",
					in->ucmd.size, in->ucmd.handle);
			ret = -EINVAL;
			break;
		}

		if (args->in.ucmd.size > MDW_UTIL_CMD_MAX_SIZE) {
			dev_err(mpriv->mdev->dev, "[error] util cmd over size(%u/%u)\n",
					args->in.ucmd.size, MDW_UTIL_CMD_MAX_SIZE);
			ret = -EINVAL;
			break;
		}

		mem_ucmd = vzalloc(args->in.ucmd.size);
		if (!mem_ucmd) {
			ret = -ENOMEM;
			break;
		}

		if (copy_from_user(mem_ucmd,
			(void __user *)in->ucmd.handle,
			in->ucmd.size)) {
			ret = -EFAULT;
			goto free_ucmd;
		}
		ret = mdev->dev_funcs->ucmd(mdev, in->ucmd.dev_type,
			mem_ucmd, in->ucmd.size);
		if (ret) {
			dev_err(mpriv->mdev->dev, "[error] dev(%d) ucmd fail\n", in->ucmd.dev_type);
			goto free_ucmd;
		}

		if (copy_to_user((void __user *)in->ucmd.handle,
				mem_ucmd, in->ucmd.size))
			ret = -EFAULT;

free_ucmd:
		vfree(mem_ucmd);
		break;

	default:
		dev_err(mpriv->mdev->dev, "[error] invalid util op code(%d)\n", args->in.op);
		ret = -EINVAL;
		break;
	}

	return ret;
}

int mdw_hs_ioctl(struct mdw_fpriv *mpriv, void *data)
{
	union mdw_hs_args *args = (union mdw_hs_args *)data;
	struct mdw_device *mdev = mpriv->mdev;
	unsigned int type = 0;
	int ret = 0;

	pr_debug("s(0x%llx) op:%d\n", (uint64_t)mpriv, args->in.op);

	switch (args->in.op) {
	case MDW_HS_IOCTL_OP_BASIC:
		/* assign basic infos */
		memset(args, 0, sizeof(*args));
		args->out.basic.version = mdev->uapi_ver;
		memcpy(&args->out.basic.dev_bitmask,
			mdev->dev_mask, sizeof(mdev->dev_mask));
		memcpy(&args->out.basic.mem_bitmask,
			mdev->mem_mask, sizeof(mdev->mem_mask));
		args->out.basic.meta_size = MDW_DEV_META_SIZE;
		pr_debug("version(%llu) dev mask(0x%llx) mem mask(0x%llx)\n",
			args->out.basic.version,
			args->out.basic.dev_bitmask,
			args->out.basic.mem_bitmask);
		break;

	case MDW_HS_IOCTL_OP_DEV:
		/* check type valid */
		type = args->in.dev.type;
		if (type >= MDW_DEV_MAX) {
			ret = -EINVAL;
			break;
		}

		/* assign dev infos */
		memset(args, 0, sizeof(*args));
		args->out.dev.type = type;
		if (mdev->dinfos[type] == NULL) {
			ret = -EINVAL;
			dev_err(mpriv->mdev->dev, "[error] dev type(%u) not support\n", type);
			break;
		}

		args->out.dev.num = mdev->dinfos[type]->num;
		memcpy(args->out.dev.meta, mdev->dinfos[type]->meta,
			sizeof(args->out.dev.meta));
		pr_debug("dev(%u) num(%u) meta(%s)\n",
			args->out.dev.type, args->out.dev.num,
			mdev->dinfos[type]->meta);
		break;

	case MDW_HS_IOCTL_OP_MEM:
		/* check type valid */
		type = args->in.mem.type;
		if (type >= MDW_MEM_TYPE_MAX) {
			dev_err(mpriv->mdev->dev, "[error] unknown mem type(%u)\n", type);
			ret = -EINVAL;
			break;
		}

		/* assign mem infos */
		memset(args, 0, sizeof(*args));
		args->out.mem.type = type;

		args->out.mem.start = mdev->minfos[type].device_va;
		args->out.mem.size = mdev->minfos[type].dva_size;
		pr_debug("mem(%u) start(0x%llx) size(0x%x)\n",
			args->out.mem.type,
			args->out.mem.start,
			args->out.mem.size);
		break;

	default:
		dev_err(mpriv->mdev->dev, "[error] invalid handshake op code(%d)\n", args->in.op);
		ret = -EINVAL;
		break;
	}

	return ret;
}

long mdw_ioctl(struct file *filp, unsigned int cmd, unsigned long arg)
{
	int ret = 0;
	unsigned int usize = 0;
	void *kdata = NULL;
	struct mdw_fpriv *mpriv = filp->private_data;

	/* allocate for user data */
	usize = _IOC_SIZE(cmd);
	kdata = kzalloc(usize, GFP_KERNEL);
	if (!kdata)
		return -ENOMEM;
	/* copy from user data */
	if (cmd & IOC_IN) {
		if (copy_from_user(kdata, (void __user *)arg, usize)) {
			ret = -EFAULT;
			goto out;
		}
	}

	switch (cmd) {
	case APU_MDW_IOCTL_HANDSHAKE:
		ret = mdw_hs_ioctl(mpriv, kdata);
		break;
	case APU_MDW_IOCTL_MEM:
		ret = mdw_mem_ioctl(mpriv, kdata);
		break;
	case APU_MDW_IOCTL_CMD:
		ret = mdw_cmd_ioctl(mpriv, kdata);
		break;
	case APU_MDW_IOCTL_UTIL:
		ret = mdw_util_ioctl(mpriv, kdata);
		break;
	default:
		ret = -EFAULT;
		goto out;
	}

	/* copy to user data */
	if (cmd & IOC_OUT) {
		if (copy_to_user((void __user *)arg, kdata, usize)) {
			ret = -EFAULT;
			goto out;
		}
	}

out:
	kfree(kdata);

	return ret;
}
