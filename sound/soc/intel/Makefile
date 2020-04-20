# SPDX-License-Identifier: GPL-2.0-only
ccflags-y += -DDEBUG
EXTRA_CFLAGS += -DDEBUG

# Core support
obj-$(CONFIG_SND_SOC) += common/

# Platform Support
obj-$(CONFIG_SND_SOC_INTEL_HASWELL) += haswell/
obj-$(CONFIG_SND_SOC_INTEL_BAYTRAIL) += baytrail/
obj-$(CONFIG_SND_SST_ATOM_HIFI2_PLATFORM) += atom/
obj-$(CONFIG_SND_SOC_INTEL_SKYLAKE) += skylake/
obj-$(CONFIG_SND_SOC_INTEL_KEEMBAY) += keembay/

# Machine support
obj-$(CONFIG_SND_SOC) += boards/
