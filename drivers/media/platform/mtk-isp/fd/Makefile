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

$(info "FD: makefile start srctree: $(srctree)")
ccflags-y += -I$(srctree)/drivers/media/platform/mtk-vpu
ccflags-y += -I$(srctree)/drivers/media/platform/mtk-isp/fd
#ccflags-y += -I$(srctree)/drivers/media/platform/mtk-isp/common

obj-y += mtk_fd.o
obj-y += mtk_fd-v4l2.o

# To provide alloc context managing memory shared
# between CPU and ISP coprocessor
mtk_fd_smem-objs := \
mtk_fd-smem-drv.o

obj-y += mtk_fd_smem.o

# Utilits to provide frame-based streaming model
# with v4l2 user interfaces
mtk_fd_util-objs := \
mtk_fd-dev.o \
mtk_fd-v4l2-util.o \
mtk_fd-dev-ctx-core.o

obj-y += mtk_fd_util.o

$(info "FD: makefile end")
