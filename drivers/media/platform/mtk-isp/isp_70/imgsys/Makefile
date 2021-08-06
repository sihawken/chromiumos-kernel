# SPDX-License-Identifier: GPL-2.0
#
# Copyright (C) 2018 MediaTek Inc.
#
export MTK_IMGSYS_VER := $(subst ",,$(CONFIG_MTK_IMGSYS_VER))
ccflags-y += -I$(srctree)/drivers/media/platform/mtk-isp/isp_70/mtk-hcp
ccflags-$(CONFIG_MTK_CMDQ_MBOX_EXT) += -I$(srctree)/drivers/misc/mediatek/cmdq/mailbox/
#ccflags-y += -I$(srctree)/drivers/media/platform/mtk-isp/isp_70/imgsys/platforms/$(MTK_IMGSYS_VER)
ccflags-y += -I$(srctree)/drivers/media/platform/mtk-isp/isp_70/imgsys/platforms/isp70
ccflags-y += -I$(srctree)/drivers/misc/mediatek/mtk-interconnect/

obj-y += mtk_imgsys-v4l2.o

# Utilities to provide frame-based streaming model
# with v4l2 user interfaces and alloc context managing
# memory shared between ISP and coprocessor
mtk_imgsys_util-objs := \
mtk_imgsys-dev.o \
mtk_imgsys-sys.o

obj-y += mtk_imgsys_util.o
#obj-y += platforms/$(MTK_IMGSYS_VER)/
obj-y += platforms/isp70/
#obj-y += mtk_imgsys-cmdq.o     //walter.hsiao 20210806
obj-y += mtk_imgsys-of.o
obj-y += mtk_imgsys-trace.o
