# common part
ccflags-y += -I$(srctree)/drivers/soc/mediatek/
ccflags-y += -I$(srctree)/drivers/soc/mediatek/include
ccflags-y += -I$(srctree)/drivers/soc/mediatek/apusys/debug/
ccflags-y += -I$(srctree)/drivers/soc/mediatek/apusys/include/

# apusys power driver v3.0
ccflags-y += -I$(srctree)/drivers/soc/mediatek/apusys/power/
ccflags-y += -I$(srctree)/drivers/soc/mediatek/apusys/power/3.0/inc/
ccflags-y += -I$(srctree)/drivers/soc/mediatek/apusys/power/3.0/inc/platform/

SRC += 3.0/aputop_drv.o
SRC += 3.0/aputop_rpmsg.o

ifneq ($(wildcard $(srctree)/drivers/soc/mediatek/apusys/power/3.0/platform/mt8188_aputop.c),)
subdir-ccflags-y += -DMT8188_PLAT_DATA
SRC += 3.0/platform/mt8188_aputop.o
endif
ifneq ($(wildcard $(srctree)/drivers/soc/mediatek/apusys/power/3.0/platform/mt8188_pwr_func.c),)
SRC += 3.0/platform/mt8188_pwr_func.o
endif

SRC += apu_top_entry.o

obj-$(CONFIG_MTK_APUSYS_SUPPORT) += apu_top.o
apu_top-objs = $(SRC)
