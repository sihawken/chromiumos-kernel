#ccflags-y += -Werror
ccflags-y := -DDEBUG
EXTRA_CFLAGS += -DDEBUG

snd-soc-hda-sst-dsp-objs := soc-hda-sst-dsp.o soc-hda-sst-ipc.o\
soc-hda-sst-cldma.o soc-hda-sst-skl.o soc-hda-sst-bxt.o soc-hda-sst-debug.o

# SST DSP Library
obj-$(CONFIG_SND_SOC_HDA_SST_DSP) += snd-soc-hda-sst-dsp.o
