
APUSYS_VERSION_POWER = 3.0

ccflags-y += -I$(obj)/../power/3.0/
ccflags-y += -I$(obj)/../power/3.0/$(MTK_PLATFORM)/
ccflags-y += -I$(obj)/../midware/2.0/
ccflags-y += -I$(obj)/../include/
ccflags-y += -I$(obj)/../mdla/rv/
ccflags-y += -I$(obj)/../reviser/2.0/common

ccflags-y += -I$(srctree)/drivers/rpmsg/

obj-y += apu_mbox.o
obj-y += apu_ctrl_rpmsg.o
obj-y += apusys_core.o
obj-y += mtk_apu_rpmsg.o

