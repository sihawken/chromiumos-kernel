#
# Copyright (C) 2018 MediaTek Inc.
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

# To Provides alloc context managing memory shared
# between CPU and ISP coprocessor
mtk_isp_smem-objs := mtk_isp-smem-drv.o

obj-$(CONFIG_VIDEO_MEDIATEK_ISP_COMMON) += mtk_isp_smem.o

# Common utilits to provide frame-based streaming model
# with v4l2 user interfaces
mtk_isp_util-objs := \
mtk_isp-dev.o \
mtk_isp-v4l2.o \
mtk_isp-dev-ctx-core.o \
mtk_isp-ctrl.o \

ccflags-y += -I$(srctree)/drivers/media/platform/mtk-isp/

obj-$(CONFIG_VIDEO_MEDIATEK_ISP_COMMON) +=mtk_isp_util.o


