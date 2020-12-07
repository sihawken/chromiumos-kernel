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

APUSYS_VERSION_MNOC = 1.0
APUSYS_VERSION_MIDWARE = 2.0
APUSYS_VERSION_REVISER = 1.0

UTIL_DIR = ../util

ccflags-y += -I$(srctree)/drivers/staging/android/ion
ccflags-y += -I$(srctree)/drivers/misc/mediatek/m4u/$(MTK_PLATFORM)/
ccflags-y += -I$(srctree)/drivers/misc/mediatek/include/mt-plat/$(MTK_PLATFORM)/include
ccflags-y += -I$(srctree)/drivers/misc/mediatek/include/mt-plat/$(MTK_PLATFORM)/include/mach
ccflags-y += -I$(srctree)/drivers/iommu/
ccflags-y += -I$(obj)/../include/
ccflags-y += -I$(obj)/../mnoc/$(APUSYS_VERSION_MNOC)/
ccflags-y += -I$(obj)/../reviser/$(APUSYS_VERSION_REVISER)/
ccflags-y += -I$(obj)/../power/3.0/
ccflags-y += -I$(obj)/../power/3.0/$(MTK_PLATFORM)/
ccflags-y += -I$(obj)/$(MTK_PLATFORM)/
ccflags-y += -I$(obj)/$(APUSYS_VERSION_MIDWARE)/
ccflags-y += -I$(obj)/$(UTIL_DIR)/
ccflags-y += -I$(obj)/../ipi/

ifeq (0,1)
obj-m += apusys.o
apusys-objs += $(APUSYS_VERSION_MIDWARE)/mdw_drv.o
apusys-objs += $(APUSYS_VERSION_MIDWARE)/mdw_cmn.o
apusys-objs += $(APUSYS_VERSION_MIDWARE)/mdw_dbg.o
apusys-objs += $(APUSYS_VERSION_MIDWARE)/mdw_dev.o
apusys-objs += $(APUSYS_VERSION_MIDWARE)/mdw_usr.o
apusys-objs += $(APUSYS_VERSION_MIDWARE)/mdw_cmd.o
apusys-objs += $(APUSYS_VERSION_MIDWARE)/mdw_fence.o
apusys-objs += $(APUSYS_VERSION_MIDWARE)/mdw_mem.o
apusys-objs += $(APUSYS_VERSION_MIDWARE)/mdw_mem_ion.o
apusys-objs += $(APUSYS_VERSION_MIDWARE)/mdw_mem_dma.o
else
obj-y += $(APUSYS_VERSION_MIDWARE)/mdw_drv.o
obj-y += $(APUSYS_VERSION_MIDWARE)/mdw_cmn.o
obj-y += $(APUSYS_VERSION_MIDWARE)/mdw_dbg.o
obj-y += $(APUSYS_VERSION_MIDWARE)/mdw_dev.o
obj-y += $(APUSYS_VERSION_MIDWARE)/mdw_usr.o
obj-y += $(APUSYS_VERSION_MIDWARE)/mdw_cmd.o
obj-y += $(APUSYS_VERSION_MIDWARE)/mdw_fence.o
obj-y += $(APUSYS_VERSION_MIDWARE)/mdw_mem.o
obj-y += $(APUSYS_VERSION_MIDWARE)/mdw_mem_ion.o
obj-y += $(APUSYS_VERSION_MIDWARE)/mdw_mem_dma.o
obj-y += $(APUSYS_VERSION_MIDWARE)/mdw_sysfs.o
endif
