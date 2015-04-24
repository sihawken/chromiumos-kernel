export CPTCFG_MAC80211=m
export CPTCFG_MAC80211_LEDS=y
export CPTCFG_ATH10K=m
export CPTCFG_ATH10K_PCI=m
export CPTCFG_ATH10K_TRACING=y
export CPTCFG_ATH10K_DEBUGFS=y
export CPTCFG_ATH_COMMON=m
export CPTCFG_MAC80211_DEBUGFS=y
export CPTCFG_MAC80211_RC_MINSTREL=y
export CPTCFG_MAC80211_RC_MINSTREL_HT=y
export CPTCFG_NL80211_TESTMODE=$(CONFIG_NL80211_TESTMODE)

export CPTCFG_KERNEL_3_14=$(shell test $(VERSION) -le 3 && test $(PATCHLEVEL) -lt 14 && echo y || echo n)
export CPTCFG_KERNEL_3_15=$(shell test $(VERSION) -le 3 && test $(PATCHLEVEL) -lt 15 && echo y || echo n)
export CPTCFG_BPAUTO_RHASHTABLE=$(shell test $(VERSION) -le 3 && test $(PATCHLEVEL) -lt 17 && echo y || echo n)

# FIXME: This should have some reasonable values perhaps? ;-)
subdir-ccflags-y += -DCPTCFG_KERNEL_NAME=\"foo\"
subdir-ccflags-y += -DCPTCFG_KERNEL_VERSION=\"bar\"
subdir-ccflags-y += -DCPTCFG_VERSION=\"baz\"

# FIXME: debug and DFS

subdir-ccflags-y += -I$(src)/backports/backport-include/
subdir-ccflags-y += -I$(src)
subdir-ccflags-y += -include "backports/backport-include/linux/version.h"
subdir-ccflags-y += -include "backports/backport-include/backport/backport.h"
subdir-ccflags-y += -include "hdrs/ath-chrome.h"

ifeq ($(WIFIVERSION),-3.8)
	subdir-ccflags-y += -DCFG80211_VERSION=$(shell expr '(' 3 '*' 65536 ')' + '(' 8 '*' 256 ')' + 0)
endif

obj-$(CONFIG_AR10K) += backports/
obj-$(CONFIG_AR10K) += ath/
obj-$(CONFIG_AR10K) += mac80211/
