# SPDX-License-Identifier: GPL-2.0

obj-$(CONFIG_MTK_APU_PM) += mtk-apu-pm.o

ccflags-y += -I$(srctree)/drivers/soc/mediatek/apusys/apusys_rv/

obj-$(CONFIG_MTK_APU) += apu.o
apu-objs += apu-core.o

apu-objs += apu-pwr.o
apu-objs += apu-pwr-ipi.o
apu-$(CONFIG_MTK_APU_DEBUG) += apu-pwr-dbg.o

apu-objs += sw-logger.o
apu-objs += apusys_rv/apu_rproc.o
apu-objs += apusys_rv/apu_procfs.o
apu-objs += apusys_rv/apu_mem.o
apu-objs += apusys_rv/apu_coredump.o
apu-objs += apusys_rv/apu_excep.o
apu-objs += apusys_rv/apu_config.o
apu-objs += apusys_rv/apu_ipi.o
apu-objs += apusys_rv/apu_mbox.o
apu-objs += apusys_rv/apu_timesync.o
apu-objs += apusys_rv/apu_deepidle.o
apu-objs += apusys_rv/mt8192_plat.o

apu-objs += mdw_drv.o
apu-objs += mdw_dev.o
apu-objs += mdw_ioctl.o
apu-objs += mdw_mem.o
apu-objs += mdw_mem_dma.o
apu-objs += mdw_cmd.o
apu-objs += mdw_hs.o
apu-objs += mdw_util.o
apu-objs += mdw_mem_drv.o
apu-objs += mdw_mem_rsc.o
apu-objs += mdw_rv.o
apu-objs += mdw_rv_cmd.o
apu-objs += mdw_rv_dev.o
apu-$(CONFIG_DEBUG_FS) += mdw_sysfs.o

obj-$(CONFIG_MTK_APU_VPU) += vpu.o
vpu-objs += vpu/5.0/vpu_debug.o
vpu-objs += vpu/5.0/vpu_main.o
vpu-objs += vpu/5.0/vpu_mem.o
vpu-objs += vpu/5.0/vpu_cfg.o
vpu-objs += vpu/5.0/vpu_algo.o
vpu-objs += vpu/5.0/vpu_hw.o
vpu-objs += vpu/5.0/vpu_loadimage.o

