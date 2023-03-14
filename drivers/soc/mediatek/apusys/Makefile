#
# Copyright (C) 2019 MediaTek Inc.
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License version 2 as
# published by the Free Software Foundation.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
# GNU General Public License for more details.
#

ccflags-y += -I$(srctree)/drivers/soc/mediatek/include/mt-plat/
ccflags-y += -I$(srctree)/drivers/soc/mediatek/apusys/power/3.0/inc/
ccflags-y += -I$(srctree)/drivers/soc/mediatek/apusys/power/3.0/inc/platform/
obj-$(CONFIG_MTK_APUSYS_PM) += mtk_apu_pm.o

################################################################################
# apu_top_3 (origin apusys/power/Makefile)
################################################################################
# common part
ccflags-y += -I$(srctree)/drivers/soc/mediatek/
ccflags-y += -I$(srctree)/drivers/soc/mediatek/apusys/include/

# apusys power driver v3.0 (mtk_apu_pwr.ko)
ccflags-y += -I$(srctree)/drivers/soc/mediatek/apusys/
ccflags-y += -I$(srctree)/drivers/soc/mediatek/apusys/power/
ccflags-y += -I$(srctree)/drivers/soc/mediatek/apusys/power/3.0/inc/
ccflags-y += -I$(srctree)/drivers/soc/mediatek/apusys/power/3.0/inc/platform/

obj-$(CONFIG_MTK_APUSYS_SUPPORT) += mtk_apu_pwr.o
mtk_apu_pwr-objs += power/apu_top_entry.o
mtk_apu_pwr-objs += power/3.0/aputop_drv.o
mtk_apu_pwr-objs += apu-pwr-ipi.o

ifneq ($(wildcard $(srctree)/drivers/soc/mediatek/apusys/power/3.0/platform/mt8188_aputop.c),)
subdir-ccflags-y += -DMT8188_PLAT_DATA
mtk_apu_pwr-objs += power/3.0/platform/mt8188_aputop.o
endif
ifneq ($(wildcard $(srctree)/drivers/soc/mediatek/apusys/power/3.0/platform/mt8188_pwr_func.c),)
mtk_apu_pwr-objs += power/3.0/platform/mt8188_pwr_func.o
endif
