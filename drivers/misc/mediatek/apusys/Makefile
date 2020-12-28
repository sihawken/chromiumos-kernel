# SPDX-License-Identifier: GPL-2.0-only

APUSYS_VERSION_DEBUG = 1.0
APUSYS_VERSION_MIDWARE = 2.0

ifeq ($(CONFIG_MTK_APUSYS_POWER_MT6873),y)
APUSYS_VERSION_POWER_PLATFORM = mar
endif

# target object
obj-$(CONFIG_MTK_APUSYS_SUPPORT) += apusys.o

# midware include path
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/midware/2.0/

apusys-objs += mem_alloc/mem_alloc_driver.o
apusys-objs += mem_alloc/mem_alloc_dbgfs.o
apusys-objs += mem_alloc/mem_alloc_ioctl.o
apusys-objs += mem_alloc/vpubuf-core.o
apusys-objs += mem_alloc/vpubuf-dma-contig.o
apusys-objs += mem_alloc/vpubuf-memops.o

# common include path
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/include/

# common include path
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/mem_alloc/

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

obj-$(CONFIG_MTK_APUSYS_SUPPORT) += sw_logger/
obj-$(CONFIG_MTK_APUSYS_SUPPORT) += apusys_rv/
obj-$(CONFIG_MTK_APUSYS_SUPPORT) += ipi/
obj-$(CONFIG_MTK_APUSYS_SUPPORT) += midware/
endif

