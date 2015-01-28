uccp420wlan-objs		:= src/80211_if.o src/core.o src/umac_if.o src/tx.o src/hal_hostport.o src/fwldr.o
ccflags-y += -DCONFIG_HAL_HOSTPORT
ccflags-y += -DFWLDR_SUPPORT
ccflags-y += -DCONFIG_VHT_SUPPORT
ccflags-y += -DCONFIG_BEACON_TIMESTAMP
ccflags-y += -DCONFIG_UCCP_DMA_ZONE
obj-$(CONFIG_UCCP420WLAN)	+= uccp420wlan.o
ccflags-y += -I$(src)/inc


