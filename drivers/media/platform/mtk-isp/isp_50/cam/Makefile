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

ccflags-y += -I$(srctree)/drivers/media/platform/mtk-vpu
ccflags-y += -I$(srctree)/drivers/media/platform/mtk-isp/isp_50/cam

obj-y += mtk_cam-vpu.o
obj-y += mtk_cam.o
obj-y += mtk_cam-v4l2.o
obj-y += mtk_cam-ctrl.o

# To provide alloc context managing memory shared
# between CPU and ISP coprocessor
mtk_cam_smem-objs := \
mtk_cam-smem-drv.o

obj-y += mtk_cam_smem.o

# Utilits to provide frame-based streaming model
# with v4l2 user interfaces
mtk_cam_util-objs := \
mtk_cam-dev.o \
mtk_cam-v4l2-util.o \
mtk_cam-dev-ctx-core.o \

obj-y += mtk_cam_util.o
