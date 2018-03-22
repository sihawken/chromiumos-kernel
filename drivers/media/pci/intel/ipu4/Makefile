#
#  Copyright (c) 2010 - 2018, Intel Corporation.
#
#  This program is free software; you can redistribute it and/or modify it
#  under the terms and conditions of the GNU General Public License,
#  version 2, as published by the Free Software Foundation.
#
#  This program is distributed in the hope it will be useful, but WITHOUT
#  ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
#  FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
#  more details.
#

ifneq ($(EXTERNAL_BUILD), 1)
srcpath := $(srctree)
endif


ccflags-y += -DHAS_DUAL_CMD_CTX_SUPPORT=0

intel-ipu4p-objs			+= ../ipu.o \
					   ../ipu-bus.o \
					   ../ipu-dma.o \
					   ../ipu-buttress.o \
					   ../ipu-trace.o \
					   ../ipu-cpd.o \
					   ../ipu-fw-com.o \
					   ipu4p.o

obj-$(CONFIG_VIDEO_INTEL_IPU)		+= intel-ipu4p.o

intel-ipu4p-mmu-objs			+= ../ipu-mmu.o
obj-$(CONFIG_VIDEO_INTEL_IPU)		+= intel-ipu4p-mmu.o

intel-ipu4p-isys-objs			+= ../ipu-isys.o \
					   ../ipu-isys-csi2.o \
					   ipu4p-isys.o \
					   ipu4p-isys-csi2.o \
					   ../ipu-isys-csi2-be-soc.o \
					   ../ipu-isys-csi2-be.o \
					   ../ipu-fw-isys.o \
                                           ipu4p-isys-isa.o \
					   ../ipu-isys-video.o \
					   ../ipu-isys-queue.o \
					   ../ipu-isys-subdev.o \
					   ../ipu-isys-tpg.o
obj-$(CONFIG_VIDEO_INTEL_IPU)		+= intel-ipu4p-isys.o

intel-ipu4p-psys-objs			+= ../ipu-psys.o \
					   ../ipu-resources.o \
					   ipu4p-psys.o \
					   ipu4p-resource-tables.o \

intel-ipu4p-psys-objs			+= ipu4p-fw-resources.o \
					   ../ipu-fw-psys.o

ifeq ($(CONFIG_COMPAT),y)
intel-ipu4p-psys-objs			+= ../ipu-psys-compat32.o
endif

obj-$(CONFIG_VIDEO_INTEL_IPU)		+= intel-ipu4p-psys.o


ccflags-y += -I$(srcpath)/$(src)/../../../../../include/
ccflags-y += -I$(srcpath)/$(src)/../
ccflags-y += -I$(srcpath)/$(src)/

ccflags-y += -DPARAMETER_INTERFACE_V2
