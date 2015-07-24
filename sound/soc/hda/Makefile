#ccflags-y += -Werror
ccflags-y := -DDEBUG
EXTRA_CFLAGS += -DDEBUG

snd-soc-hda-bus-objs := soc-hda-bus.o

snd-soc-hda-intel-objs := intel-ssp-config.o soc-hda-core.o soc-hda-pcm.o soc-hda-sst-pipe.o soc-hda-controls.o soc-hda-dsp.o

obj-$(CONFIG_SND_SOC_HDA_BUS) += snd-soc-hda-bus.o
obj-$(CONFIG_SND_SOC_HDA_INTEL) += snd-soc-hda-intel.o

# DSP library
obj-$(CONFIG_SND_SOC_HDA_SST_DSP) += intel/

# Machine driver directory
obj-$(CONFIG_SND_SOC_HDA_MACHINE) += board/
