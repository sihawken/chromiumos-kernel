# SPDX-License-Identifier: GPL-2.0-only

APUSYS_VERSION_MIDWARE = 2.0

# midware include path
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/midware/2.0/

# common include path
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/include/

# common include path
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/mem_alloc/

obj-$(CONFIG_MTK_APUSYS_SUPPORT) += apu_top/
obj-$(CONFIG_MTK_APUSYS_SUPPORT) += power/
obj-$(CONFIG_MTK_APUSYS_SUPPORT) += sw_logger/
obj-$(CONFIG_MTK_APUSYS_SUPPORT) += apusys_rv/
obj-$(CONFIG_MTK_APUSYS_SUPPORT) += ipi/
obj-$(CONFIG_MTK_APUSYS_SUPPORT) += midware/
obj-$(CONFIG_MTK_APUSYS_SUPPORT) += dma_buf/

