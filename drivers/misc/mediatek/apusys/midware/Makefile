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

APUSYS_VERSION_MIDWARE = 2.0

UTIL_DIR = ../util

ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/ipi/
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/include/
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/midware/$(APUSYS_VERSION_MIDWARE)/
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/mem_alloc/

obj-y := apu_mdw.o
apu_mdw-y += $(APUSYS_VERSION_MIDWARE)/mdw_cmd.o
apu_mdw-y += $(APUSYS_VERSION_MIDWARE)/mdw_cmn.o
apu_mdw-y += $(APUSYS_VERSION_MIDWARE)/mdw_dbg.o
apu_mdw-y += $(APUSYS_VERSION_MIDWARE)/mdw_dev.o
apu_mdw-y += $(APUSYS_VERSION_MIDWARE)/mdw_drv.o
apu_mdw-y += $(APUSYS_VERSION_MIDWARE)/mdw_sysfs.o
apu_mdw-y += $(APUSYS_VERSION_MIDWARE)/mdw_usr.o
apu_mdw-y += $(APUSYS_VERSION_MIDWARE)/mdw_fence.o
apu_mdw-y += $(APUSYS_VERSION_MIDWARE)/mdw_mem.o
apu_mdw-y += $(APUSYS_VERSION_MIDWARE)/mdw_mem_dma.o

