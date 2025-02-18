<<<<<<< HEAD   (e03bde FROMGIT: drm/i915/hdcp: Pin the hdcp gsc message high in ggt)
||||||| BASE
# SPDX-License-Identifier: GPL-2.0 OR BSD-3-Clause
obj-$(CPTCFG_IWLMLD)   += iwlmld.o

iwlmld-y += mld.o notif.o mac80211.o fw.o power.o iface.o link.o rx.o mcc.o session-protect.o phy.o
iwlmld-y += scan.o sta.o tx.o
iwlmld-$(CPTCFG_IWLWIFI_DEBUGFS) += debugfs.o
iwlmld-$(CPTCFG_IWLWIFI_LEDS) += led.o

# non-upstream things
iwlmld-$(CPTCFG_IWL_VENDOR_CMDS) += vendor-cmd.o

subdir-ccflags-y += -I$(srctree)/$(src)/../
=======
# SPDX-License-Identifier: GPL-2.0 OR BSD-3-Clause
obj-$(CPTCFG_IWLMLD)   += iwlmld.o

iwlmld-y += mld.o notif.o mac80211.o fw.o power.o iface.o link.o rx.o mcc.o session-protect.o phy.o
iwlmld-y += scan.o sta.o tx.o coex.o tlc.o agg.o key.o regulatory.o ap.o thermal.o
iwlmld-$(CPTCFG_IWLWIFI_DEBUGFS) += debugfs.o
iwlmld-$(CPTCFG_IWLWIFI_LEDS) += led.o
iwlmld-$(CONFIG_PM_SLEEP) += d3.o

# non-upstream things
iwlmld-$(CPTCFG_IWL_VENDOR_CMDS) += vendor-cmd.o

subdir-ccflags-y += -I$(srctree)/$(src)/../
>>>>>>> CHANGE (349f5f CHROMIUM: iwl7000: Merge "core93-90" driver updates)
