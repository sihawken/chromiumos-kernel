# SPDX-License-Identifier: GPL-2.0-only

APUSYS_VERSION_DEBUG = 1.0
APUSYS_VERSION_MIDWARE = 2.0

ifeq ($(CONFIG_MTK_APUSYS_POWER_MT6873),y)
APUSYS_VERSION_POWER_PLATFORM = mar
endif

# target object
#obj-$(CONFIG_MTK_APUSYS_SUPPORT) += apusys.o
obj-m += apusys.o

# midware include path
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/midware/2.0/

# common include path
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/include/

# core makefile
apusys-objs += core/apusys_core.o

# debug makefile
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/debug/$(APUSYS_VERSION_DEBUG)/common/
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/debug/$(APUSYS_VERSION_DEBUG)/interface/
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/debug/$(APUSYS_VERSION_DEBUG)/platform/

# power driver makefile
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/debug/
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/include/
ifeq ($(APUSYS_VERSION_POWER_PLATFORM),mar)
subdir-ccflags-y += -DCONFIG_MACH_MT6873
endif

ifeq ($(CONFIG_MTK_APUSYS_POWER_MT6873),y)
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/power/2.0/
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/power/2.0/$(APUSYS_VERSION_POWER_PLATFORM)/
apusys-objs += power/2.0/apusys_power_driver.o
apusys-objs += power/2.0/apusys_power_ctl.o
apusys-objs += power/2.0/apusys_power_debug.o
apusys-objs += power/2.0/mar/hal_config_power.o
apusys-objs += power/2.0/mar/apu_power_regulator.o
apusys-objs += power/2.0/mar/apu_power_clock.o
apusys-objs += power/2.0/mar/apusys_power_cust.o
apusys-objs += power/2.0/mar/apu_power_table.o
apusys-objs += power/2.0/mar/apu_platform_resource.o
apusys-objs += power/2.0/mar/apu_platform_debug.o
apusys-objs += power/2.0/mar/apusys_power_rule_check.o
apusys-objs += power/2.0/mar/apu_power_tag.o
obj-$(CONFIG_MTK_APUSYS_SUPPORT) += apu_top/

apusys-objs += midware/$(APUSYS_VERSION_MIDWARE)/mdw_cmd.o
apusys-objs += midware/$(APUSYS_VERSION_MIDWARE)/mdw_cmn.o
apusys-objs += midware/$(APUSYS_VERSION_MIDWARE)/mdw_dbg.o
apusys-objs += midware/$(APUSYS_VERSION_MIDWARE)/mdw_dev.o
apusys-objs += midware/$(APUSYS_VERSION_MIDWARE)/mdw_drv.o
apusys-objs += midware/$(APUSYS_VERSION_MIDWARE)/mdw_fence.o
apusys-objs += midware/$(APUSYS_VERSION_MIDWARE)/mdw_mem.o
#apusys-objs += midware/$(APUSYS_VERSION_MIDWARE)/mdw_mem_ion.o
apusys-objs += midware/$(APUSYS_VERSION_MIDWARE)/mdw_mem_dma.o
apusys-objs += midware/$(APUSYS_VERSION_MIDWARE)/mdw_sysfs.o
apusys-objs += midware/$(APUSYS_VERSION_MIDWARE)/mdw_usr.o

endif

