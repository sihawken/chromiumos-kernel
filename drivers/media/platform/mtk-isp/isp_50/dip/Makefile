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
$(info $(srctree))
ccflags-y += -I$(srctree)/drivers/media/platform/mtk-mdp3

obj-$(CONFIG_VIDEO_MEDIATEK_ISP_DIP) += mtk_dip-v4l2.o

# To provide alloc context managing memory shared
# between CPU and ISP coprocessor
mtk_dip_smem-objs := \
mtk_dip-smem.o

obj-$(CONFIG_VIDEO_MEDIATEK_ISP_DIP) += mtk_dip_smem.o

# Utilities to provide frame-based streaming model
# with v4l2 user interfaces
mtk_dip_util-objs := \
mtk_dip-dev.o \
mtk_dip-sys.o \
mtk_dip-ctrl.o \

obj-$(CONFIG_VIDEO_MEDIATEK_ISP_DIP) += mtk_dip_util.o
