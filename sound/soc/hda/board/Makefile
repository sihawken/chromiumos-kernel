#ccflags-y += -Werror
ccflags-y := -DDEBUG
EXTRA_CFLAGS += -DDEBUG

snd-mach_hda_generic-objs := mach_hda_generic.o
snd-mrgfld_dpcm_florida-objs := mrgfld_dpcm_florida.o
snd-skl_dpcm_realtek-objs := skl_dpcm_realtek.o
snd-skl_rt286-objs := skl_rt286.o
snd-skl_nau8825-objs := skl_nau8825.o
snd-skl_glados-objs := skl_glados.o

obj-$(CONFIG_SND_SOC_HDA_GENERIC_MACH) += snd-mach_hda_generic.o
obj-$(CONFIG_SND_SOC_HDA_MRGFLD_MACH) += snd-mrgfld_dpcm_florida.o
obj-$(CONFIG_SND_SOC_HDA_SKL_HDA_MACH) += snd-skl_dpcm_realtek.o
obj-$(CONFIG_SND_SOC_HDA_SKL_I2S_MACH) += snd-skl_rt286.o
obj-$(CONFIG_SND_SOC_HDA_SKL_NAU88L25_MACH) += snd-skl_nau8825.o
obj-$(CONFIG_SND_SOC_HDA_SKL_GLADOS_MACH) += snd-skl_glados.o
