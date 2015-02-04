/****************************************************************************
*
*    Copyright (C) 2005 - 2014 by Vivante Corp.
*
*    This program is free software; you can redistribute it and/or modify
*    it under the terms of the GNU General Public License as published by
*    the Free Software Foundation; either version 2 of the license, or
*    (at your option) any later version.
*
*    This program is distributed in the hope that it will be useful,
*    but WITHOUT ANY WARRANTY; without even the implied warranty of
*    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
*    GNU General Public License for more details.
*
*    You should have received a copy of the GNU General Public License
*    along with this program; if not write to the Free Software
*    Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
*
*****************************************************************************/


#include <linux/version.h>
#include <linux/module.h>

#include "drmP.h"
#include "vivante_drv.h"

#include "drm_pciids.h"

static struct platform_device platformdev={0};

static char platformdevicename[] = "Vivante GCCore";
static struct platform_device *pplatformdev=NULL;

#if LINUX_VERSION_CODE > KERNEL_VERSION(3,13,0)
static int vivante_drm_load(struct drm_device *dev, unsigned long flags)
{
    platform_set_drvdata(dev->platformdev, dev);

    return 0;
}
#endif

#if LINUX_VERSION_CODE > KERNEL_VERSION(3,2,0)
static const struct file_operations vivante_drm_fops = {
    .owner = THIS_MODULE,
    .open = drm_open,
    .release = drm_release,
    .unlocked_ioctl = drm_ioctl,
    .mmap = drm_mmap,
    .poll = drm_poll,
    .llseek = noop_llseek,
};
#endif

static struct drm_driver driver = {
#if LINUX_VERSION_CODE > KERNEL_VERSION(3,13,0)
    .load = vivante_drm_load,
#endif
#if LINUX_VERSION_CODE > KERNEL_VERSION(3,11,0)
    .driver_features = 0,
#elif LINUX_VERSION_CODE > KERNEL_VERSION(2,6,38)
    .driver_features = DRIVER_USE_MTRR,
#else
    .driver_features = DRIVER_USE_MTRR | DRIVER_USE_PLATFORM_DEVICE,
#endif
#if LINUX_VERSION_CODE < KERNEL_VERSION(3,5,0)
    .reclaim_buffers = drm_core_reclaim_buffers,
#endif
#if LINUX_VERSION_CODE > KERNEL_VERSION(3,2,0)
    .fops = &vivante_drm_fops,
#else
    .fops = {
         .owner = THIS_MODULE,
         .open = drm_open,
         .release = drm_release,
         .unlocked_ioctl = drm_ioctl,
         .mmap = drm_mmap,
         .poll = drm_poll,
         .fasync = drm_fasync,
         .llseek = noop_llseek,
    },
#endif
    .name = DRIVER_NAME,
    .desc = DRIVER_DESC,
    .date = DRIVER_DATE,
    .major = DRIVER_MAJOR,
    .minor = DRIVER_MINOR,
    .patchlevel = DRIVER_PATCHLEVEL,
};

static int __init vivante_init(void)
{
#if LINUX_VERSION_CODE > KERNEL_VERSION(2,6,38)
    int retcode;

    pplatformdev=platform_device_register_simple(platformdevicename,-1,NULL,0);
    if (pplatformdev==NULL) printk(KERN_ERR"Platform device is null\n");

    retcode=drm_platform_init(&driver,pplatformdev);

    return retcode;
#else
    platformdev.name = platformdevicename;
    driver.platform_device = &platformdev;
    return drm_init(&driver);
#endif
}

static void __exit vivante_exit(void)
{
#if LINUX_VERSION_CODE > KERNEL_VERSION(2,6,38)
    if (pplatformdev) {
#if LINUX_VERSION_CODE > KERNEL_VERSION(3,13,0)
        drm_put_dev(platform_get_drvdata(pplatformdev));
#else
        drm_platform_exit(&driver,pplatformdev);
#endif
        platform_device_unregister(pplatformdev);
        pplatformdev=NULL;
    }
#else
    drm_exit(&driver);
#endif
}

module_init(vivante_init);
module_exit(vivante_exit);

MODULE_AUTHOR(DRIVER_AUTHOR);
MODULE_DESCRIPTION(DRIVER_DESC);
MODULE_LICENSE("GPL and additional rights");
