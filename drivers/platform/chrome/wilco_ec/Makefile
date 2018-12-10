# SPDX-License-Identifier: GPL-2.0

wilco_ec-objs				:= core.o mailbox.o sysfs.o legacy.o \
					   event.o properties.o adv_power.o \
					   telemetry.o
obj-$(CONFIG_WILCO_EC)			+= wilco_ec.o

wilco_rfkill-objs			:= rfkill.o
obj-$(CONFIG_WILCO_EC_RFKILL)		+= wilco_rfkill.o
