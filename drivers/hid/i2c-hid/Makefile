# SPDX-License-Identifier: GPL-2.0-only
#
# Makefile for the I2C input drivers
#

obj-$(CONFIG_I2C_HID_CORE)			+= i2c-hid.o

i2c-hid-objs					=  i2c-hid-core.o
i2c-hid-$(CONFIG_DMI)				+= i2c-hid-dmi-quirks.o

obj-$(CONFIG_I2C_HID_ACPI)			+= i2c-hid-acpi.o

obj-$(CONFIG_I2C_HID_OF_ILITEK)			+= i2c-hid-of-ilitek.o \
		                                   ilitek_v3.o \
		                                   ilitek_v3_i2c.o \
		                                   ilitek_v3_core.o \
		                                   ilitek_v3_ic.o \
		                                   ilitek_v3_touch.o \
		                                   ilitek_v3_flash.o \
		                                   ilitek_v3_mp.o \
		                                   ilitek_v3_node.o

obj-$(CONFIG_I2C_HID_OF_GOODIX)			+= i2c-hid-of-goodix.o
